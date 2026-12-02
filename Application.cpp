//----------------------------------------------------------------------------
//! @file  Application.cpp
//! @brief ウィンドウの生成とメインループを持つアプリケーションクラスの実装
//----------------------------------------------------------------------------
#include <Windows.h>
#include <cstdint>
#include "Application.h"
#include "game.h"
#include "system/imgui/imgui.h"

//============================================================================
//! @name ウィンドウの名前
//============================================================================
//!@{

//! ウィンドウクラスの登録と解除で共通して使う名前
constexpr auto ClassName = TEXT("就職作品");

constexpr auto WindowName = TEXT("就職作品");    //!< タイトルバーに出す名前

//!@}
//============================================================================
//! @name 静的メンバーの定義
//============================================================================
//!@{

HINSTANCE  Application::m_hInst;
HWND       Application::m_hWnd;
uint32_t   Application::m_Width;
uint32_t   Application::m_Height;

//!@}

//  ImGui の Win32 のメッセージ処理。マウスとキーの入力を ImGui へ渡す
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

//----------------------------------------------------------------------------
//! ウィンドウの大きさを設定し、タイマー精度と省電力の抑制を設定する
//----------------------------------------------------------------------------
Application::Application(uint32_t width, uint32_t height)
{
    m_Height = height;
    m_Width = width;

    // Sleep の待ち時間を 1 ms 単位にする
    timeBeginPeriod(1);

    // Windows 11 の省電力扱い(EcoQoS)を切る
    // 性能コアと省電力コアがある CPU では、省電力扱いになると省電力コアで実行され、
    // timeBeginPeriod(1) も効かなくなる(1フレームの待ちを 4 ms に指定しても 18 ms ほどに延びる)
    // ゲームは常に性能を優先させたいので、実行速度とタイマー精度の両方の抑制を外す
    PROCESS_POWER_THROTTLING_STATE throttling{};
    throttling.Version = PROCESS_POWER_THROTTLING_CURRENT_VERSION;
    throttling.ControlMask =
        PROCESS_POWER_THROTTLING_EXECUTION_SPEED | PROCESS_POWER_THROTTLING_IGNORE_TIMER_RESOLUTION;    // 抑制を管理する対象
    throttling.StateMask = 0;    // 対象のどちらの抑制も無効にする
    SetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &throttling, sizeof(throttling));
}

//----------------------------------------------------------------------------
//! タイマー精度を元に戻す
//----------------------------------------------------------------------------
Application::~Application()
{
    timeEndPeriod(1);
}

//----------------------------------------------------------------------------
//! ウィンドウを作り、WM_QUIT を受け取るまでメインループを回す
//----------------------------------------------------------------------------
void Application::Run()
{
    if (InitApp())
    {
        MainLoop();
    }

    TermApp();
}

//----------------------------------------------------------------------------
//! アプリケーションを初期化する
//----------------------------------------------------------------------------
bool Application::InitApp()
{
    if (!InitWnd())
    {
        return false;
    }

    return true;
}

//----------------------------------------------------------------------------
//! アプリケーションの終了処理を行う
//----------------------------------------------------------------------------
void Application::TermApp()
{
    TermWnd();
}

//----------------------------------------------------------------------------
//! ウィンドウクラスを登録し、ウィンドウを作って表示する
//----------------------------------------------------------------------------
bool Application::InitWnd()
{
    // Windows の表示の拡大(125% など)で、ウィンドウを勝手に引き伸ばされないようにする
    // これがないと、画面の大きさも拡大後の小さな値で見え、ぼやけた表示になる
    SetProcessDPIAware();

    auto hInst = GetModuleHandle(nullptr);
    if (hInst == nullptr)
    {
        return false;
    }

    WNDCLASSEX wc = {};
    wc.cbSize = sizeof(WNDCLASSEX);
    wc.style = CS_HREDRAW | CS_VREDRAW;    // 大きさが変わったときにクライアント領域全体を描き直す
    wc.lpfnWndProc = WndProc;
    wc.hIcon = LoadIcon(hInst, IDI_APPLICATION);    // 専用のアイコンは無いため、既定のアイコンを使う
    wc.hCursor = LoadCursor(hInst, IDC_ARROW);
    wc.hbrBackground = GetSysColorBrush(COLOR_BACKGROUND);
    wc.lpszMenuName = nullptr;    // メニューバーは出さない
    wc.lpszClassName = ClassName;
    wc.hIconSm = LoadIcon(hInst, IDI_APPLICATION);

    if (!RegisterClassEx(&wc))
    {
        return false;
    }

    m_hInst = hInst;

    // 枠付きのウィンドウが画面(タスクバーを除いた範囲)に収まるなら、枠付きで画面の真ん中に置く
    // 収まらないとき(1920x1080 の画面で 1920x1080 のゲームを出すと、タイトルバーのぶんだけ下が切れる)は、
    // 枠なしで画面全体を覆う。画面の大きさとゲームの大きさが同じなら、ぴったり全部が見える
    // 画面のほうが小さいときは、描画は main.h の大きさのまま行い、表示のときに画面へ縮めて出す
    const POINT origin{ 0, 0 };
    MONITORINFO monitor{};
    monitor.cbSize = sizeof(monitor);
    GetMonitorInfo(MonitorFromPoint(origin, MONITOR_DEFAULTTOPRIMARY), &monitor);
    const RECT& screen = monitor.rcMonitor;
    const RECT& work = monitor.rcWork;

    DWORD style = WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
    RECT rc = {};
    rc.right = static_cast<LONG>(m_Width);
    rc.bottom = static_cast<LONG>(m_Height);
    AdjustWindowRect(&rc, style, FALSE);
    int windowWidth = rc.right - rc.left;
    int windowHeight = rc.bottom - rc.top;
    int windowX = 0;
    int windowY = 0;
    const int workWidth = work.right - work.left;
    const int workHeight = work.bottom - work.top;
    if (windowWidth <= workWidth && windowHeight <= workHeight)
    {
        windowX = work.left + (workWidth - windowWidth) / 2;
        windowY = work.top + (workHeight - windowHeight) / 2;
    }
    else
    {
        style = WS_POPUP | WS_SYSMENU | WS_MINIMIZEBOX;
        windowX = screen.left;
        windowY = screen.top;
        windowWidth = screen.right - screen.left;
        windowHeight = screen.bottom - screen.top;
    }

    m_hWnd = CreateWindowEx(
        0,
        ClassName,
        WindowName,
        style,
        windowX,
        windowY,
        windowWidth,
        windowHeight,
        nullptr,
        nullptr,
        m_hInst,
        nullptr);

    if (m_hWnd == nullptr)
    {
        return false;
    }

    ShowWindow(m_hWnd, SW_SHOWNORMAL);

    UpdateWindow(m_hWnd);

    // 起動直後からキー入力をこのウィンドウで受け取る
    SetFocus(m_hWnd);

    return true;
}

//----------------------------------------------------------------------------
//! ウィンドウクラスの登録を解除する
//----------------------------------------------------------------------------
void Application::TermWnd()
{
    if (m_hInst != nullptr)
    {
        UnregisterClass(ClassName, m_hInst);
    }

    m_hInst = nullptr;
    m_hWnd = nullptr;
}

//----------------------------------------------------------------------------
//! ゲームを初期化し、WM_QUIT を受け取るまでメッセージとゲームの更新を交互に処理する
//----------------------------------------------------------------------------
void Application::MainLoop()
{
    MSG msg = {};

    gameinit();

    while (WM_QUIT != msg.message)
    {
        // メッセージが無い間だけゲームを1回ぶん進め、ウィンドウの操作への応答を止めない
        if (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE) == TRUE)
        {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        else {
            gameloop();
        }
    }

    gamedispose();

}

//----------------------------------------------------------------------------
//! ウィンドウに送られたメッセージを処理する
//----------------------------------------------------------------------------
LRESULT CALLBACK Application::WndProc(HWND hWnd, UINT msg, WPARAM wp, LPARAM lp)
{
    // ImGui で処理したメッセージは、ゲーム側へ渡さない
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wp, lp))
        return true;

    switch (msg)
    {
    case WM_DESTROY:
    {
        PostQuitMessage(0);
    }
    break;

    case WM_SYSCOMMAND:
    {
        // Alt を単独で押すと、Windows ではウィンドウのメニューを開くためにキー入力が奪われ、
        // その後の移動キーなどが効かなくなる。ゲームでは Alt をカーソルの出し入れに使うので止める
        if ((wp & 0xFFF0) == SC_KEYMENU)
            return 0;
    }
    break;

    default:
    { }
    break;
    }

    return DefWindowProc(hWnd, msg, wp, lp);
}
