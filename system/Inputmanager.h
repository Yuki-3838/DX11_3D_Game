//----------------------------------------------------------------------------
//! @file   Inputmanager.h
//! @brief  CDirectInput で読み出したキーとマウスボタンの状態から、押された時間と押し始め・離した瞬間を判定するシングルトン
//! @detail CDirectInput::GetInstance().Init の後、各フレームの先頭で CInputManager::GetInstance().Update を1回呼びます。
//!         押されている時間は GetTickCount のミリ秒で測ります。
//----------------------------------------------------------------------------
#pragma once

#include "CDirectInput.h"
#include <windows.h>

//============================================================================
//! キーとマウスボタンごとに、押されているか、押されている時間、最後に押されていた時間を保持するシングルトン
//============================================================================
class CInputManager {
public:
    //--------------------------------------------------------------
    //! マウスボタンの種類。m_mouseButtons の添字に使う
    //! @detail 値は CDirectInput が読み出す DIMOUSESTATE2 の rgbButtons の添字と同じです。
    //--------------------------------------------------------------
    enum MouseButton {
        MOUSE_LEFT = 0,     //!< 左ボタン
        MOUSE_RIGHT = 1,    //!< 右ボタン
        MOUSE_CENTER = 2,   //!< 中ボタン（ホイールのクリック）
    };

private:
    //--------------------------------------------------------------
    //! 1つのキーまたはマウスボタンの押下の状態
    //--------------------------------------------------------------
    struct KeyInfo {
        bool  isPressed = false;    //!< このフレームで押されている
        bool  wasPressed = false;   //!< 前のフレームで押されていた
        DWORD pressStartTime = 0;   //!< 押し始めた時刻（GetTickCount のミリ秒）
        DWORD pressDuration = 0;    //!< 押し始めてからの時間（ミリ秒）。押されていない間は 0
        DWORD lastHoldTime = 0;     //!< 最後に離されたときに押されていた時間（ミリ秒）。次に離されるまで残る
    };

    //--------------------------------------------------------------
    //! @name 押下の状態
    //--------------------------------------------------------------
    //!@{

    KeyInfo m_keys[256]{};          //!< DIK_ の定数を添字とするキーの状態。DirectInput のキーの状態の配列と同じ 256 個
    KeyInfo m_mouseButtons[8]{};    //!< MouseButton を添字とするマウスボタンの状態。DIMOUSESTATE2 と同じ 8 個のうち、更新するのは左・右・中の 3 個

    //!@}
    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

    //  インスタンスを GetInstance で返す1つだけにするため、外からは呼べないコンストラクター
    CInputManager() = default;

    //!@}
    //--------------------------------------------------------------
    //! @name 状態の更新
    //--------------------------------------------------------------
    //!@{

    //  1つのキーまたはボタンについて、このフレームの押下から押し始めと離した瞬間を判定し、押されている時間を更新する
    //! @param [in,out] info        更新するキーまたはボタンの状態
    //! @param [in]     nowPressed  このフレームで押されているか
    //! @param [in]     currentTime このフレームの時刻（GetTickCount のミリ秒）
    void UpdateKeyInfo(KeyInfo& info, bool nowPressed, DWORD currentTime) {
        // 押し始めと離した瞬間の判定のため、更新する前の状態を前のフレームの状態として残す
        info.wasPressed = info.isPressed;

        if (nowPressed) {
            if (!info.isPressed) {
                // 押し始めたフレームは、時間を測る起点の時刻を記録する
                info.pressStartTime = currentTime;
                info.pressDuration = 0;
            }
            else {
                info.pressDuration = currentTime - info.pressStartTime;
            }
            info.isPressed = true;
        }
        else {
            if (info.isPressed) {
                // 離したフレームは、押されていた時間を GetKeyLastHoldTime と GetMouseLastHoldTime で読み出せるよう残す
                info.lastHoldTime = currentTime - info.pressStartTime;
                info.pressDuration = 0;
            }
            info.isPressed = false;
        }
    }

    //!@}

public:
    //--------------------------------------------------------------
    //! @name インスタンスの取得
    //--------------------------------------------------------------
    //!@{

    //  インスタンスが1つだけであることを保つため、コピーとムーブを禁止する
    CInputManager(const CInputManager&) = delete;
    CInputManager& operator=(const CInputManager&) = delete;
    CInputManager(CInputManager&&) = delete;
    CInputManager& operator=(CInputManager&&) = delete;

    //  唯一のインスタンスを返す。最初の呼び出しで作られる
    static CInputManager& GetInstance() {
        static CInputManager instance;
        return instance;
    }

    //!@}
    //--------------------------------------------------------------
    //! @name フレームごとの更新
    //--------------------------------------------------------------
    //!@{

    //  CDirectInput からキーとマウスの状態を読み出し、全てのキーと左・右・中のマウスボタンの状態を更新する。各フレームの先頭で1回呼ぶ
    void Update() {
        CDirectInput& di = CDirectInput::GetInstance();

        di.GetKeyBuffer();
        di.GetMouseState();

        // 同じフレームの全てのキーとボタンで、押されている時間を同じ時刻から測る
        const DWORD now = GetTickCount();

        for (int i = 0; i < 256; ++i) {
            bool pressed = di.CheckKeyBuffer(i);
            UpdateKeyInfo(m_keys[i], pressed, now);
        }

        UpdateKeyInfo(m_mouseButtons[MOUSE_LEFT], di.GetMouseLButtonCheck(), now);
        UpdateKeyInfo(m_mouseButtons[MOUSE_RIGHT], di.GetMouseRButtonCheck(), now);
        UpdateKeyInfo(m_mouseButtons[MOUSE_CENTER], di.GetMouseCButtonCheck(), now);
    }

    //!@}
    //--------------------------------------------------------------
    //! @name キーボードの判定
    //--------------------------------------------------------------
    //!@{

    //  キーが押されている間は true を返す
    //! @param [in] keyCode DIK_A、DIK_SPACE、DIK_RETURN などの DirectInput のキーの定数。0〜255 の範囲外は false を返す
    bool IsKeyPressed(int keyCode) const {
        if (keyCode < 0 || keyCode >= 256) return false;
        return m_keys[keyCode].isPressed;
    }

    //  キーを押し始めたフレームだけ true を返す
    //! @param [in] keyCode DirectInput のキーの定数。0〜255 の範囲外は false を返す
    bool IsKeyTriggered(int keyCode) const {
        if (keyCode < 0 || keyCode >= 256) return false;
        return m_keys[keyCode].isPressed && !m_keys[keyCode].wasPressed;
    }

    //  キーを離したフレームだけ true を返す
    //! @param [in] keyCode DirectInput のキーの定数。0〜255 の範囲外は false を返す
    bool IsKeyReleased(int keyCode) const {
        if (keyCode < 0 || keyCode >= 256) return false;
        return !m_keys[keyCode].isPressed && m_keys[keyCode].wasPressed;
    }

    //  キーを押し始めてからの時間（ミリ秒）を返す。押されていない間は 0
    //! @param [in] keyCode DirectInput のキーの定数。0〜255 の範囲外は 0 を返す
    DWORD GetKeyHoldTime(int keyCode) const {
        if (keyCode < 0 || keyCode >= 256) return 0;
        return m_keys[keyCode].pressDuration;
    }

    //  キーが最後に離されたときに押されていた時間（ミリ秒）を返す
    //! @param  [in] keyCode DirectInput のキーの定数。0〜255 の範囲外は 0 を返す
    //! @detail IsKeyReleased が true のフレームで呼ぶと、離したばかりの押下の時間が得られます。
    DWORD GetKeyLastHoldTime(int keyCode) const {
        if (keyCode < 0 || keyCode >= 256) return 0;
        return m_keys[keyCode].lastHoldTime;
    }

    //!@}
    //--------------------------------------------------------------
    //! @name マウスボタンの判定
    //--------------------------------------------------------------
    //!@{

    //  マウスボタンが押されている間は true を返す
    bool  IsMousePressed(MouseButton btn) const { return  m_mouseButtons[btn].isPressed && true; }

    //  マウスボタンを押し始めたフレームだけ true を返す
    bool  IsMouseTriggered(MouseButton btn) const { return  m_mouseButtons[btn].isPressed && !m_mouseButtons[btn].wasPressed; }

    //  マウスボタンを離したフレームだけ true を返す
    bool  IsMouseReleased(MouseButton btn) const { return !m_mouseButtons[btn].isPressed && m_mouseButtons[btn].wasPressed; }

    //  マウスボタンを押し始めてからの時間（ミリ秒）を返す。押されていない間は 0
    DWORD GetMouseHoldTime(MouseButton btn) const { return m_mouseButtons[btn].pressDuration; }

    //  マウスボタンが最後に離されたときに押されていた時間（ミリ秒）を返す
    DWORD GetMouseLastHoldTime(MouseButton btn) const { return m_mouseButtons[btn].lastHoldTime; }

    //!@}
    //--------------------------------------------------------------
    //! @name マウスカーソルとホイール
    //--------------------------------------------------------------
    //!@{

    //  クライアント領域の左上を原点としたマウスカーソルの X 座標（ピクセル）
    int GetMouseX() const { return CDirectInput::GetInstance().GetMousePosX(); }

    //  クライアント領域の左上を原点としたマウスカーソルの Y 座標（ピクセル）
    int GetMouseY() const { return CDirectInput::GetInstance().GetMousePosY(); }

    //  前のフレームからのホイールの回転量
    int GetMouseWheelDelta() const { return CDirectInput::GetInstance().GetMouseWheelDelta(); }

    //!@}
};