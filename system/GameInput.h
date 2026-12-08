//----------------------------------------------------------------------------
//! @file   GameInput.h
//! @brief  キーボード・マウスとゲームパッドの入力を、攻撃や回避などのゲームの行動の単位でまとめる仮想コントローラー
//! @detail ゲーム側はキーやボタンではなく行動で入力を問い合わせます。
//!         どの機器のどのボタンを押したかはこのファイルの中だけで扱うため、割り当てを変えるときはこのファイルだけを直します。
//----------------------------------------------------------------------------
#pragma once

#include <Windows.h>
#include <Xinput.h>
#include <dinput.h>
#include <algorithm>
#include <array>
#include <cmath>

#include "CommonTypes.h"
#include "Inputmanager.h"
#include "DebugUI.h"
#include "imgui/imgui.h"
#include "../Application.h"

#pragma comment(lib, "xinput.lib")

//--------------------------------------------------------------
//! ゲームの行動。入力を問い合わせる単位
//--------------------------------------------------------------
enum class GameAction
{
    Attack,         //!< 弱攻撃
    HeavyAttack,    //!< 強攻撃
    Dodge,          //!< 回避
    Sprint,         //!< ダッシュ。押している間だけ有効
    LockOn,         //!< ロックオンの切り替え
    Confirm,        //!< タイトルとリザルトでの決定
    Back,           //!< リザルトからタイトルへ戻る
    Pause,          //!< 戦闘中の一時停止の切り替え
    Count           //!< 行動の数
};

//--------------------------------------------------------------
//! 画面に出す操作説明の表記に使う機器
//--------------------------------------------------------------
enum class InputDevice
{
    KeyboardMouse,
    Gamepad
};

//============================================================================
//! キーボード・マウスとゲームパッド (XInput) をまとめた仮想コントローラー
//! @detail ゲームパッドの割り当ては、左スティックが移動、右スティックが視点、RB が弱攻撃、RT が強攻撃、A が回避、
//!         LB (押し続ける) がダッシュ、右スティックの押し込みがロックオンです。
//!         同じジャンルのアクションゲームでよく使われる配置に合わせています。
//!         ダッシュを LB に割り当てているのは、右手の親指を右スティックの視点の操作に使えるようにしておくためです。
//============================================================================
class GameInput
{
public:
    //--------------------------------------------------------------
    //! @name インスタンスの取得
    //--------------------------------------------------------------
    //!@{

    //  プロセスで1つだけのインスタンスを返す
    static GameInput& Get()
    {
        static GameInput instance;
        return instance;
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 更新
    //--------------------------------------------------------------
    //!@{

    //  ゲームパッドとキーボード・マウスの状態を読み、行動ごとの押下状態を更新する
    //! @detail 毎フレーム、CInputManager::Update の後に呼んでください。
    void Update()
    {
        UpdateGamepad();
        UpdateKeyboardMouse();

        for (int i = 0; i < static_cast<int>(GameAction::Count); ++i)
        {
            m_wasPressed[i] = m_isPressed[i];
            m_isPressed[i] = m_keyboardPressed[i] || m_padPressed[i];
        }
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 入力の取得
    //--------------------------------------------------------------
    //!@{

    //  行動のボタンを押している間は、毎フレーム true を返す。キーボード・マウスとゲームパッドのどちらで押していてもよい
    bool IsPressed(GameAction action) const { return m_isPressed[Index(action)]; }

    //  行動のボタンを押したフレームだけ true を返す
    bool IsTriggered(GameAction action) const
    {
        const int i = Index(action);
        return m_isPressed[i] && !m_wasPressed[i];
    }

    //  移動の入力を返す
    //! @return x は右、y は前 (画面の奥)。長さは 0〜1
    //! @detail キーボードは8方向、スティックはデッドゾーンを除いた倒し具合を 0〜1 へ割り当て直した値です。
    //!         キーボードとスティックを同時に入力した場合は、合わせた長さが1を超えないように正規化します。
    Vector2 GetMove() const
    {
        Vector2 move = m_keyboardMove + m_padMove;
        const float length = move.Length();
        if (length > 1.0f)
            move /= length;
        return move;
    }

    //  右スティックの倒し具合を返す
    //! @return x は右、y は上。長さは 0〜1
    Vector2 GetLookStick() const { return m_padLook; }

    //  ゲームパッドがつながっている間は true を返す
    bool IsGamepadConnected() const { return m_padIndex >= 0; }

    //!@}
    //--------------------------------------------------------------
    //! @name 操作説明の表記
    //--------------------------------------------------------------
    //!@{

    //  画面に出す操作説明の表記に使う機器を返す。ゲームパッドがつながっていればゲームパッド
    //! @detail 最後に触った機器へ表記を合わせると、両方がつながっているときに、スティックを倒したままマウスに触れるだけで表記がフレームごとに入れ替わります。
    //!         ゲームパッドをつないでいるプレイヤーはゲームパッドで遊ぶものとして、ゲームパッドの表記を優先します。
    //!         この関数で決まるのは表記だけで、ゲームパッドの接続中もキーボード・マウスの入力を受け付けます。
    InputDevice GetDisplayDevice() const
    {
        return IsGamepadConnected() ? InputDevice::Gamepad : InputDevice::KeyboardMouse;
    }

    //  画面に出す行動のボタン名を返す。表記の機器は GetDisplayDevice の戻り値
    const char* GetButtonLabel(GameAction action) const
    {
        const bool pad = GetDisplayDevice() == InputDevice::Gamepad;
        switch (action)
        {
        case GameAction::Attack:      return pad ? "RB" : "左クリック";
        case GameAction::HeavyAttack: return pad ? "RT" : "右クリック";
        case GameAction::Dodge:       return pad ? "A" : "Space";
        case GameAction::Sprint:      return pad ? "LB(押し続ける)" : "Shift(押し続ける)";
        case GameAction::LockOn:      return pad ? "右スティック押し込み" : "Tab";
        case GameAction::Confirm:     return pad ? "A" : "Enter";
        case GameAction::Back:        return pad ? "B" : "Esc";
        case GameAction::Pause:       return pad ? "START" : "Esc";
        default:                      return "";
        }
    }

    //  画面に出す移動の操作の名前を返す。表記の機器は GetDisplayDevice の戻り値
    const char* GetMoveLabel() const { return GetDisplayDevice() == InputDevice::Gamepad ? "左スティック" : "WASD"; }

    //  画面に出す視点の操作の名前を返す。表記の機器は GetDisplayDevice の戻り値
    const char* GetLookLabel() const { return GetDisplayDevice() == InputDevice::Gamepad ? "右スティック" : "マウス"; }

    //!@}
    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

private:
    //  インスタンスを Get で返す1つだけに限るため、クラスの外からの構築を禁止する
    GameInput() = default;

    //!@}
    //--------------------------------------------------------------
    //! @name 機器の入力の読み取り
    //--------------------------------------------------------------
    //!@{

    static int Index(GameAction action) { return static_cast<int>(action); }

    //! スティックの倒し具合 (0〜1) のデッドゾーン。XInput の推奨値 (左 7849・右 8689 / 32767) とほぼ同じ
    static constexpr float STICK_DEADZONE = 0.25f;

    //! トリガーを押したとみなす深さ (0〜1)
    static constexpr float TRIGGER_THRESHOLD = 0.35f;

    //  スティックの生の値を倒し具合へ変換する。倒し始めで急に動かないように、デッドゾーンを除いた範囲を 0〜1 へ割り当て直す
    //! @param  [in] rawX XInput の横軸の値 (-32768〜32767)。正の値は右
    //! @param  [in] rawY XInput の縦軸の値 (-32768〜32767)。正の値は上
    //! @return 長さ 0〜1 の倒し具合。デッドゾーンの内側では長さ 0
    static Vector2 ReadStick(SHORT rawX, SHORT rawY)
    {
        Vector2 stick(
            std::clamp(static_cast<float>(rawX) / 32767.0f, -1.0f, 1.0f),
            std::clamp(static_cast<float>(rawY) / 32767.0f, -1.0f, 1.0f));
        const float length = stick.Length();
        if (length <= STICK_DEADZONE)
            return Vector2(0.0f, 0.0f);
        const float scaled = std::min(1.0f, (length - STICK_DEADZONE) / (1.0f - STICK_DEADZONE));
        return stick * (scaled / length);
    }

    //  XInput のゲームパッドの状態を読み、行動の押下状態とスティックの倒し具合を更新する
    void UpdateGamepad()
    {
        m_padPressed.fill(false);
        m_padMove = Vector2(0.0f, 0.0f);
        m_padLook = Vector2(0.0f, 0.0f);

        // 未接続のスロットへの XInputGetState の問い合わせは時間がかかるため、未接続の間は60回の更新ごとにだけ探す
        if (m_padIndex < 0)
        {
            if (m_searchCooldown > 0)
            {
                --m_searchCooldown;
                return;
            }
            m_searchCooldown = 60;
            for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i)
            {
                XINPUT_STATE probe{};
                if (XInputGetState(i, &probe) == ERROR_SUCCESS)
                {
                    m_padIndex = static_cast<int>(i);
                    break;
                }
            }
            if (m_padIndex < 0)
                return;
        }

        XINPUT_STATE state{};
        if (XInputGetState(static_cast<DWORD>(m_padIndex), &state) != ERROR_SUCCESS)
        {
            // ゲームパッドが抜かれた場合は、次の更新からすぐに探し直す
            m_padIndex = -1;
            m_searchCooldown = 0;
            return;
        }

        // 別のアプリケーションを操作している間にゲームが動かないように、ゲームのウィンドウが前面にないときは入力を無視する
        if (GetForegroundWindow() != Application::GetWindow())
            return;

        const XINPUT_GAMEPAD& pad = state.Gamepad;
        const auto button = [&pad](WORD mask) { return (pad.wButtons & mask) != 0; };
        const float rightTrigger = static_cast<float>(pad.bRightTrigger) / 255.0f;

        m_padPressed[Index(GameAction::Attack)] = button(XINPUT_GAMEPAD_RIGHT_SHOULDER);
        m_padPressed[Index(GameAction::HeavyAttack)] = rightTrigger > TRIGGER_THRESHOLD;
        m_padPressed[Index(GameAction::Dodge)] = button(XINPUT_GAMEPAD_A);
        m_padPressed[Index(GameAction::Sprint)] = button(XINPUT_GAMEPAD_LEFT_SHOULDER);
        m_padPressed[Index(GameAction::LockOn)] = button(XINPUT_GAMEPAD_RIGHT_THUMB);
        m_padPressed[Index(GameAction::Confirm)] = button(XINPUT_GAMEPAD_A) || button(XINPUT_GAMEPAD_START);
        m_padPressed[Index(GameAction::Back)] = button(XINPUT_GAMEPAD_B);
        m_padPressed[Index(GameAction::Pause)] = button(XINPUT_GAMEPAD_START);

        m_padMove = ReadStick(pad.sThumbLX, pad.sThumbLY);
        m_padLook = ReadStick(pad.sThumbRX, pad.sThumbRY);
    }

    //  キーボードとマウスの状態を読み、行動の押下状態と移動の入力を更新する
    void UpdateKeyboardMouse()
    {
        auto& input = CInputManager::GetInstance();
        m_keyboardPressed.fill(false);

        // DirectInput ではキーの押下を取りこぼすことがあるため、移動とダッシュは Win32 のキー状態でも読む
        // GetAsyncKeyState は PC 全体のキー状態を返すため、ゲームのウィンドウが前面にあるときだけ使う
        const bool foreground = GetForegroundWindow() == Application::GetWindow();
        const auto keyDown = [&input, foreground](int directInputKey, int virtualKey) {
            return input.IsKeyPressed(directInputKey) ||
                (foreground && virtualKey != 0 && (GetAsyncKeyState(virtualKey) & 0x8000) != 0);
        };
        // 視点をマウスで操作している間 (カーソルをゲーム画面へ固定している間) は、キーボードの入力を必ずゲームへ渡す
        // デバッグ表示へ文字を入力している間 (WantTextInput) だけ、キーボードの入力をゲームへ渡さない
        // ImGui の WantCaptureKeyboard では判断しない。WantCaptureKeyboard はデバッグ表示のウィンドウへキーボードの焦点が移っただけでも真になり、
        // ロックオンの Tab が ImGui の焦点の移動と重なるため、Tab を1回押すと移動・ダッシュ・回避を受け付けなくなる
        const bool keysToGame = DebugUI::IsCursorLocked() || !ImGui::GetIO().WantTextInput;
        // デバッグ表示の上でのクリックは、ゲームへ渡さない
        const bool mouseToGame = !ImGui::GetIO().WantCaptureMouse;

        if (mouseToGame)
        {
            m_keyboardPressed[Index(GameAction::Attack)] = input.IsMousePressed(CInputManager::MOUSE_LEFT);
            m_keyboardPressed[Index(GameAction::HeavyAttack)] = input.IsMousePressed(CInputManager::MOUSE_RIGHT);
        }
        if (keysToGame)
        {
            m_keyboardPressed[Index(GameAction::Dodge)] = input.IsKeyPressed(DIK_SPACE);
            m_keyboardPressed[Index(GameAction::Sprint)] = keyDown(DIK_LSHIFT, VK_LSHIFT);
            m_keyboardPressed[Index(GameAction::LockOn)] = input.IsKeyPressed(DIK_TAB);
        }
        m_keyboardPressed[Index(GameAction::Confirm)] =
            input.IsKeyPressed(DIK_RETURN) || input.IsKeyPressed(DIK_SPACE);
        m_keyboardPressed[Index(GameAction::Back)] = input.IsKeyPressed(DIK_ESCAPE);
        m_keyboardPressed[Index(GameAction::Pause)] = input.IsKeyPressed(DIK_ESCAPE);

        const float forward = static_cast<float>(keyDown(DIK_W, 'W')) - static_cast<float>(keyDown(DIK_S, 'S'));
        const float right = static_cast<float>(keyDown(DIK_D, 'D')) - static_cast<float>(keyDown(DIK_A, 'A'));
        m_keyboardMove = Vector2(right, forward);
        if (m_keyboardMove.LengthSquared() > 1.0f)
            m_keyboardMove.Normalize();
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 入力の状態
    //--------------------------------------------------------------
    //!@{

    static constexpr int ACTION_COUNT = static_cast<int>(GameAction::Count);

    //! キーボード・マウスで押している行動。添字は GameAction の値
    std::array<bool, ACTION_COUNT> m_keyboardPressed{};

    //! ゲームパッドで押している行動。添字は GameAction の値
    std::array<bool, ACTION_COUNT> m_padPressed{};

    //! この更新で押している行動。キーボード・マウスとゲームパッドの論理和
    std::array<bool, ACTION_COUNT> m_isPressed{};

    //! 前の更新で押していた行動。IsTriggered の判定に使う
    std::array<bool, ACTION_COUNT> m_wasPressed{};

    Vector2 m_keyboardMove{ 0.0f, 0.0f };    //!< WASD の入力。長さ0〜1
    Vector2 m_padMove{ 0.0f, 0.0f };         //!< 左スティックの倒し具合
    Vector2 m_padLook{ 0.0f, 0.0f };         //!< 右スティックの倒し具合

    //! 接続中のゲームパッドの XInput のユーザー番号。-1 は未接続
    int m_padIndex = -1;

    //! 未接続の間、次にゲームパッドを探すまでの残りの更新回数
    int m_searchCooldown = 0;

    //!@}
};
