//----------------------------------------------------------------------------
//! @file   CDirectInput.h
//! @brief  DirectInput8 でキーボードとマウスの状態を読み出すシングルトン
//----------------------------------------------------------------------------
#pragma once

#include    <dinput.h>

#pragma comment(lib,"dinput8.lib")
#pragma comment(lib,"dxguid.lib")

//============================================================================
//! DirectInput8 のキーボードとマウスのデバイスを保持し、フレームごとの入力の状態を読み出すシングルトン
//! @detail キーとマウスのボタンは、前のフレームの状態と比べて、押されたフレームだけを判定することもできます。
//============================================================================
class CDirectInput{
private:
    //--------------------------------------------------------------
    //! @name DirectInput のデバイス
    //--------------------------------------------------------------
    //!@{

    LPDIRECTINPUT8          m_dinput{};             //!< DirectInput8 の本体。キーボードとマウスのデバイスの作成に使う
    LPDIRECTINPUTDEVICE8    m_dikeyboard{};         //!< キーボードのデバイス
    LPDIRECTINPUTDEVICE8    m_dimouse{};            //!< マウスのデバイス

    //!@}
    //--------------------------------------------------------------
    //! @name 入力の状態
    //--------------------------------------------------------------
    //!@{

    char                    m_keybuffer[256]{};     //!< このフレームのキーの状態。DIK_ の定数を添字とし、最上位ビットが立っていれば押されている
    char                    m_oldkeybuffer[256]{};  //!< 前のフレームのキーの状態。押されたフレームだけを判定するために残す
    DIMOUSESTATE2           m_MouseState{};         //!< このフレームのマウスの状態。lX、lY、lZ は前のフレームからの移動量
    DIMOUSESTATE2           m_MouseStateTrigger{};  //!< rgbButtons だけを使い、このフレームで押されたボタンの最上位ビットが立つ
    POINT                   m_MousePoint{};         //!< クライアント領域の左上を原点としたマウスカーソルの座標（ピクセル）
    int                     m_width{};              //!< Init で受け取った幅（ピクセル）。マウスの X 座標の範囲の上限は m_width - 1
    int                     m_height{};             //!< Init で受け取った高さ（ピクセル）。マウスの Y 座標の範囲の上限は m_height - 1
    HWND                    m_hwnd{};               //!< 入力を受け取るウィンドウ。カーソル座標のクライアント座標への変換と、前面への移動に使う

    //!@}
    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

    //  インスタンスを GetInstance で返す1つだけにするため、外からは呼べないコンストラクター
    CDirectInput() :m_dinput(nullptr), m_dikeyboard(nullptr), m_dimouse(nullptr) {
    }

public:
    //  インスタンスが1つだけであることを保つため、コピーとムーブを禁止する
    CDirectInput(const CDirectInput&) = delete;
    CDirectInput& operator=(const CDirectInput&) = delete;
    CDirectInput(CDirectInput&&) = delete;
    CDirectInput& operator=(CDirectInput&&) = delete;

    //  唯一のインスタンスを返す。最初の呼び出しで作られる
    static CDirectInput& GetInstance(){
        static CDirectInput Instance;
        return Instance;
    }

    //  プログラムの終了時にデバイスを解放する
    ~CDirectInput(){
        Dispose();
    }

    //  DirectInput8 を作り、キーボードとマウスのデバイスを用意する
    //! @param  [in] hInst  アプリケーションのインスタンスハンドル
    //! @param  [in] hwnd   入力を受け取るウィンドウ
    //! @param  [in] width  マウスの X 座標の範囲の幅（ピクセル）
    //! @param  [in] height マウスの Y 座標の範囲の高さ（ピクセル）
    //! @retval true  全てのデバイスの用意に成功
    //! @retval false いずれかのデバイスの作成または設定に失敗
    bool Init(HINSTANCE hInst,HWND hwnd,int width,int height){
        HRESULT hr;
        hr = DirectInput8Create(hInst, DIRECTINPUT_VERSION, IID_IDirectInput8, (void **)&m_dinput, NULL);
        if(FAILED(hr)) {
            return false;
        }

        m_dinput->CreateDevice(GUID_SysKeyboard, &m_dikeyboard, NULL);
        if(FAILED(hr)) {
            return false;
        }

        hr = m_dikeyboard->SetDataFormat(&c_dfDIKeyboard);
        if(FAILED(hr)) {
            return false;
        }

        // ウィンドウが前面にある間だけ入力を受け取り、他のアプリケーションともデバイスを共有する
        hr = m_dikeyboard->SetCooperativeLevel(hwnd, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE);
        if(FAILED(hr)) {
            return false;
        }

        m_dinput->CreateDevice(GUID_SysMouse, &m_dimouse, NULL);
        if(FAILED(hr)) {
            return false;
        }

        // ボタンを8個まで読み出せる DIMOUSESTATE2 の形式を使う
        hr = m_dimouse->SetDataFormat(&c_dfDIMouse2);
        if(FAILED(hr)) {
            return false;
        }

        // ウィンドウが前面にある間だけ入力を受け取り、他のアプリケーションともデバイスを共有する
        hr = m_dimouse->SetCooperativeLevel(hwnd, DISCL_FOREGROUND | DISCL_NONEXCLUSIVE);
        if(FAILED(hr)) {
            return false;
        }

        // マウスの軸を相対値にし、lX、lY、lZ に前のフレームからの移動量が入るようにする
        DIPROPDWORD diprop;
        diprop.diph.dwSize = sizeof(diprop);                        // ヘッダーを含むプロパティの構造体全体の大きさ
        diprop.diph.dwHeaderSize = sizeof(diprop.diph);             // ヘッダーの DIPROPHEADER の大きさ
        diprop.diph.dwObj = 0;                                      // dwHow が DIPH_DEVICE の場合は 0
        diprop.diph.dwHow = DIPH_DEVICE;                            // 個々の軸ではなくデバイス全体に設定する
        diprop.dwData = DIPROPAXISMODE_REL;                         // 軸を相対値にする
        m_dimouse->SetProperty(DIPROP_AXISMODE, &diprop.diph);


        // マウスの座標の範囲を、X は 0 から width - 1、Y は 0 から height - 1 にする
        DIPROPRANGE diprg;
        diprg.diph.dwSize = sizeof(diprg);                  // ヘッダーを含むプロパティの構造体全体の大きさ
        diprg.diph.dwHeaderSize = sizeof(diprg.diph);       // ヘッダーの DIPROPHEADER の大きさ
        diprg.diph.dwObj = DIJOFS_X;                        // X 軸を対象にする
        diprg.diph.dwHow = DIPH_BYOFFSET;                   // dwObj をデータ形式の中のオフセットとして扱う
        diprg.lMin = 0;                                     // X 座標の最小値
        diprg.lMax = width - 1;                             // X 座標の最大値（ピクセル）

        m_dimouse->SetProperty(DIPROP_RANGE, &diprg.diph);
        diprg.diph.dwObj = DIJOFS_Y;                        // 同じ構造体で続けて Y 軸を設定する
        diprg.diph.dwHow = DIPH_BYOFFSET;                   // dwObj をデータ形式の中のオフセットとして扱う
        diprg.lMin = 0;                                     // Y 座標の最小値
        diprg.lMax = height - 1;                            // Y 座標の最大値（ピクセル）
        m_dimouse->SetProperty(DIPROP_RANGE, &diprg.diph);

        m_hwnd = hwnd;

        m_height = height;
        m_width  = width;

        return true;
    }

    //!@}
    //--------------------------------------------------------------
    //! @name マウス
    //--------------------------------------------------------------
    //!@{

    //  マウスカーソルの座標とマウスの状態を読み出し、このフレームで押されたボタンを求める。1フレームに1回呼ぶ
    void GetMouseState(){
        HRESULT hr;

        DIMOUSESTATE2       mouseStateOld = m_MouseState;

        GetCursorPos(&m_MousePoint);
        ScreenToClient(m_hwnd, &m_MousePoint);

        // ウィンドウが背面へ回るとデバイスの入力の取得権が外れるため、読み出す前に毎回取得し直す
        hr = m_dimouse->Acquire();

        hr = m_dimouse->GetDeviceState(sizeof(m_MouseState),&m_MouseState);
        if (SUCCEEDED(hr)){
            // 前のフレームで離されていて、このフレームで押されたボタンだけ最上位ビットが立つ。DIMOUSESTATE2 のボタンは8個
            for (int cnt = 0; cnt < 8; cnt++)
            {
                m_MouseStateTrigger.rgbButtons[cnt] = ((mouseStateOld.rgbButtons[cnt] ^ m_MouseState.rgbButtons[cnt]) & m_MouseState.rgbButtons[cnt]);
            }
        }
        else{
            // 読み出しに失敗したフレームは前のフレームの移動量が残るため 0 にする
            // 残ったままだと、マウスを動かしていないのに視点が回り続ける
            m_MouseState.lX = 0;
            m_MouseState.lY = 0;
            m_MouseState.lZ = 0;
            if(hr == DIERR_INPUTLOST){
                // 入力の取得権が失われているため、次のフレームから読み出せるよう取得し直す
                hr = m_dimouse->Acquire();
            }
        }
    }

    //  クライアント領域の左上を原点としたマウスカーソルの X 座標（ピクセル）
    int GetMousePosX() const{
        return m_MousePoint.x;
    }

    //  クライアント領域の左上を原点としたマウスカーソルの Y 座標（ピクセル）
    int GetMousePosY() const{
        return m_MousePoint.y;
    }

    //  前のフレームからのホイールの回転量
    int GetMouseWheelDelta() const {
        return m_MouseState.lZ;
    }

    //  前のフレームからのマウスの X 方向の移動量
    int GetMouseDeltaX() const { return m_MouseState.lX; }

    //  前のフレームからのマウスの Y 方向の移動量
    int GetMouseDeltaY() const { return m_MouseState.lY; }

    //  左ボタンが押されている間は true を返す
    bool GetMouseLButtonCheck() const{
        if(m_MouseState.rgbButtons[0] & 0x80){
            return true;
        }else{
            return false;
        }
    }

    //  右ボタンが押されている間は true を返す
    bool GetMouseRButtonCheck() const{
        if(m_MouseState.rgbButtons[1] & 0x80){
            return true;
        }else{
            return false;
        }
    }

    //  中ボタンが押されている間は true を返す
    bool GetMouseCButtonCheck() const{
        if(m_MouseState.rgbButtons[2] & 0x80){
            return true;
        }else{
            return false;
        }
    }

    //  左ボタンが押されたフレームだけ true を返す
    bool GetMouseLButtonTrigger() const {
        if (m_MouseStateTrigger.rgbButtons[0] & 0x80) {
            return true;
        }
        else {
            return false;
        }
    }

    //  右ボタンが押されたフレームだけ true を返す
    bool GetMouseRButtonTrigger() const {
        if (m_MouseStateTrigger.rgbButtons[1] & 0x80) {
            return true;
        }
        else {
            return false;
        }
    }

    //  中ボタンが押されたフレームだけ true を返す
    bool GetMouseCButtonTrigger() const {
        if (m_MouseStateTrigger.rgbButtons[2] & 0x80) {
            return true;
        }
        else {
            return false;
        }
    }

    //!@}
    //--------------------------------------------------------------
    //! @name キーボード
    //--------------------------------------------------------------
    //!@{

    //  キーボードの状態を読み出し、前のフレームの状態を m_oldkeybuffer に残す。1フレームに1回呼ぶ
    void GetKeyBuffer(){
        HRESULT hr;
        // ウィンドウが背面へ回るとデバイスの入力の取得権が外れるため、読み出す前に毎回取得し直す
        hr = m_dikeyboard->Acquire();
        // 押されたフレームだけを判定するため、読み出す前に前のフレームの状態を残す
        memcpy(&m_oldkeybuffer,m_keybuffer,sizeof(m_keybuffer));
        hr = m_dikeyboard->GetDeviceState(sizeof(m_keybuffer),(LPVOID)&m_keybuffer);
        if(hr == DIERR_INPUTLOST){
            // 入力の取得権が失われているため、次のフレームから読み出せるよう取得し直す
            hr = m_dikeyboard->Acquire();
        }
    }

    //  キーが押されているかを判定する
    //! @param  [in] keyno DIK_ で始まるキーの定数
    //! @retval true  キーが押されている
    //! @retval false キーが押されていない
    bool CheckKeyBuffer(int keyno){
        if(m_keybuffer[keyno] & 0x80){
            return true;
        }
        else{
            return false;
        }
    }

    //  前のフレームで離されていたキーが、このフレームで押されたかを判定する
    //! @param  [in] keyno DIK_ で始まるキーの定数
    //! @retval true  このフレームで押された
    //! @retval false 押されていないか、前のフレームから押され続けている
    bool CheckKeyBufferTrigger(int keyno){
        if(((m_keybuffer[keyno]^m_oldkeybuffer[keyno]) & m_keybuffer[keyno]) & 0x80){
            return true;
        }
        else{
            return false;
        }
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 終了
    //--------------------------------------------------------------
    //!@{

    //  キーボードとマウスのデバイスと DirectInput8 の本体を解放する
    void Dispose(){
        if(m_dikeyboard!=nullptr){
            m_dikeyboard->Release();
        }
        if(m_dimouse!=nullptr){
            m_dimouse->Release();
        }
        if(m_dinput!=nullptr){
            m_dinput->Release();
        }
    }

    //!@}
    //--------------------------------------------------------------
    //! @name マウスカーソルの移動
    //--------------------------------------------------------------
    //!@{

    //  ウィンドウを前面へ出して入力を受け取れる状態にし、マウスカーソルをメインのディスプレイの中央へ移動する
    void SetCursorPosition() {

        int x = GetSystemMetrics(SM_CXSCREEN);
        int y = GetSystemMetrics(SM_CYSCREEN);
        SetForegroundWindow(m_hwnd);
        SetActiveWindow(m_hwnd);
        SetFocus(m_hwnd);
        SetCursorPos(x/2, y/2);
    }

    //!@}
};
