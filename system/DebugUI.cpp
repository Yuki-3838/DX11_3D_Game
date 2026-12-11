//----------------------------------------------------------------------------
//! @file   DebugUI.cpp
//! @brief  Dear ImGui によるデバッグ表示の初期化と描画、マウスカーソルの表示と閉じ込めの切り替え
//! @detail ShowCursor は呼び出しの回数を数える API のため、非表示にしたかを g_cursorHidden で覚え、
//!         表示と非表示を1回ずつ対にして呼びます。
//----------------------------------------------------------------------------
#include "DebugUI.h"
#include "renderer.h"
#include "FrameProfiler.h"
#include "UIFonts.h"
#include <fstream>

namespace
{
bool g_cursorHidden = false;    //!< ShowCursor(FALSE) でカーソルを非表示にしている

//----------------------------------------------------------------------------
//! ゲームのウィンドウがある画面の、現在の更新の回数を返す
//! @return 1秒あたりの画面の更新の回数 (Hz)。取得できない場合は 0
//----------------------------------------------------------------------------
int CurrentRefreshRate()
{
    // 画面の設定は変わることが少ないため、1秒に1回だけ問い合わせる
    static int cachedHz = 0;
    static ULONGLONG lastQueryMs = 0;
    const ULONGLONG nowMs = GetTickCount64();
    if (lastQueryMs != 0 && nowMs - lastQueryMs < 1000)
        return cachedHz;
    lastQueryMs = nowMs;

    MONITORINFOEXW monitorInfo{};
    monitorInfo.cbSize = sizeof(monitorInfo);
    const HMONITOR monitor = MonitorFromWindow(Application::GetWindow(), MONITOR_DEFAULTTONEAREST);
    DEVMODEW mode{};
    mode.dmSize = sizeof(mode);
    if (GetMonitorInfoW(monitor, &monitorInfo) &&
        EnumDisplaySettingsW(monitorInfo.szDevice, ENUM_CURRENT_SETTINGS, &mode) &&
        mode.dmDisplayFrequency > 1)    // 0 と 1 は「既定の値」を表し、実際の回数ではない
        cachedHz = static_cast<int>(mode.dmDisplayFrequency);
    else
        cachedHz = 0;
    return cachedHz;
}
}    // namespace

std::vector<std::function<void(void)>> DebugUI::m_debugfunction;
//! デバッグ表示を表示する
namespace { bool g_debugVisible = false; }    // namespace
//! 戦闘を始めるときにデバッグ表示を出す
namespace { bool g_gameplayDefaultVisible = false; }    // namespace
//! SetCursorVisible で受け取った、カーソルの表示の要求
namespace { bool g_cursorVisibleRequested = false; }    // namespace
namespace
{
bool g_cursorLockRequested = false;    //!< SetCursorLocked で受け取った、カーソルの閉じ込めの要求
bool g_cursorClipped = false;          //!< このフレームで実際に閉じ込めている。前面にないときとカーソルの表示中は外すため、要求とは一致しない

//----------------------------------------------------------------------------
//! カーソルの閉じ込めを外し、ImGui へマウスの入力を渡す設定に戻す
//----------------------------------------------------------------------------
void ReleaseCursorClip()
{
    if (!g_cursorClipped)
        return;
    ClipCursor(nullptr);
    ImGui::GetIO().ConfigFlags &= ~ImGuiConfigFlags_NoMouse;
    g_cursorClipped = false;
}
}    // namespace

//----------------------------------------------------------------------------
//! ImGui のコンテキスト、日本語のフォント、Win32 と DirectX11 のバックエンドを用意する
//----------------------------------------------------------------------------
void DebugUI::Init(ID3D11Device* device, ID3D11DeviceContext* context)
{

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io = ImGui::GetIO();
    // キーボードのナビゲーションは有効にしない。有効にするとデバッグ表示を表示している間ずっと
    // io.WantCaptureKeyboard が true になり、回避 (Space) やダッシュ (LShift) など、
    // WantCaptureKeyboard で入力を止めているゲーム側の操作が効かなくなる
    // テキストの入力中は WantCaptureKeyboard が true になるため、デバッグ表示への文字入力とゲームの操作は重ならない
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;      // ゲームパッドでデバッグ表示を操作できるようにする
    io.ConfigFlags |= ImGuiConfigFlags_ViewportsEnable;     // デバッグウィンドウをゲームのウィンドウの外へ出せるようにする
    // デバッグウィンドウのタイトルバーを別のウィンドウへ重ねると1つにまとまり、タブで切り替えられるようにする
    // 画面全体を覆うドックスペースは作らない。作るとゲーム画面の上に透明なウィンドウが重なり、左クリックの攻撃などの入力がそのウィンドウで受け取られてしまう
    io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;
#ifndef _DEBUG
    // Release ビルドではデバッグウィンドウを出さないため、ウィンドウの配置を保存する imgui.ini を作らない
    io.IniFilename = nullptr;
#endif

    ImGui::StyleColorsDark();

    io.Fonts->Clear();

    ImFontConfig cfg;
    cfg.OversampleH = 2;      // 横方向は2倍の解像度で字形を作り、小さな文字の横の位置を滑らかにする
    cfg.OversampleV = 1;      // 縦方向は等倍。縦の位置は画素に合わせて描くため、2倍にしても見た目が変わらない
    cfg.MergeMode = false;    // 1つ目のフォントとして登録するため、既存のフォントへ字形を足さない
    // デバッグ表示は日本語で表示するため、日本語の字形を持つフォントが必要になる
    // 同梱のフォントを先に試すのは、別の PC でも確実に読めるようにするためである (メイリオは日本語版の Windows にしか無い)
    // どれも読めなければ ImGui の既定のフォントにする。既定のフォントには日本語が無いため文字は表示されないが、起動はできる
    const char* fontCandidates[] = {
        "assets/font/NotoSansJP-Light.otf",
        "C:\\Windows\\Fonts\\meiryo.ttc",
        "C:\\Windows\\Fonts\\YuGothM.ttc",
        "C:\\Windows\\Fonts\\msgothic.ttc",
    };
    ImFont* debugFont = nullptr;
    for (const char* path : fontCandidates)
    {
        // 存在しないファイルを渡すと ImGui のアサートで止まるため、先に開いて確かめる
        std::ifstream probe(path, std::ios::binary);
        if (!probe.is_open())
            continue;
        probe.close();
        debugFont = io.Fonts->AddFontFromFileTTF(
            path,
            18.0f,                               // 文字の高さ（ピクセル）
            &cfg,
            io.Fonts->GetGlyphRangesJapanese()   // 日本語の常用の漢字と仮名を含む文字の範囲
        );
        if (debugFont != nullptr)
            break;
    }
    if (debugFont == nullptr)
        io.Fonts->AddFontDefault();
    // フォントのアトラスのテクスチャはここでは作らず、DirectX11 のバックエンドの初期化の後、最初の ImGui_ImplDX11_NewFrame で作られる
    // 最初に追加したフォントが既定のフォントになるため、タイトルとリザルトのメニューのフォントはデバッグ表示のフォントの後に追加する
    UIFonts::Load();

    ImGui_ImplWin32_Init(Application::GetWindow());
    ImGui_ImplDX11_Init(device, context);
}

//----------------------------------------------------------------------------
//! カーソルの閉じ込めと非表示を元に戻し、ImGui のバックエンドとコンテキストを破棄する
//----------------------------------------------------------------------------
void DebugUI::DisposeUI() {
    // 閉じ込めたまま終了すると、ゲームを閉じた後もカーソルが元の範囲から出られない
    ReleaseCursorClip();
    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
    if (g_cursorHidden)
    {
        ShowCursor(TRUE);
        g_cursorHidden = false;
    }
}

//----------------------------------------------------------------------------
//! デバッグ表示が有効なフレームに Render から呼び出す、ImGui のウィンドウの描画の関数を登録する
//----------------------------------------------------------------------------
void DebugUI::RedistDebugFunction(std::function<void(void)> f) {
    m_debugfunction.push_back(std::move(f));
}

//----------------------------------------------------------------------------
//! 登録した描画の関数を全て外す。登録した関数が参照するシーンを破棄する前に呼ぶ
//----------------------------------------------------------------------------
void DebugUI::ClearDebugFunctions() {
    m_debugfunction.clear();
}

//----------------------------------------------------------------------------
//! デバッグ表示を表示するかを設定する
//----------------------------------------------------------------------------
void DebugUI::SetVisible(bool visible) {
#ifdef _DEBUG
    g_debugVisible = visible;
#else
    // Release ビルドは提出する実行ファイルのため、デバッグ表示はどこから頼まれても出さない
    (void)visible;
    g_debugVisible = false;
#endif
}

//----------------------------------------------------------------------------
//! デバッグ表示の表示と非表示を切り替える
//----------------------------------------------------------------------------
void DebugUI::ToggleVisible() {
    SetVisible(!g_debugVisible);
}

//----------------------------------------------------------------------------
//! 戦闘を始めるたびにデバッグ表示を出すかを設定する。起動時の devmode、--debug、--nodebug で決める
//----------------------------------------------------------------------------
void DebugUI::SetGameplayDefaultVisible(bool visible) {
    g_gameplayDefaultVisible = visible;
}

//----------------------------------------------------------------------------
//! 戦闘を始めるときにデバッグ表示を出すかを返す
//----------------------------------------------------------------------------
bool DebugUI::IsGameplayDefaultVisible() {
    return g_gameplayDefaultVisible;
}

//----------------------------------------------------------------------------
//! マウスカーソルの表示を要求する。true の要求はカーソルの閉じ込めより優先する
//----------------------------------------------------------------------------
void DebugUI::SetCursorVisible(bool visible) {
    g_cursorVisibleRequested = visible;
}

//----------------------------------------------------------------------------
//! マウスで視点を回す間、カーソルをゲーム画面の中に閉じ込めるよう要求する
//----------------------------------------------------------------------------
void DebugUI::SetCursorLocked(bool locked) {
    g_cursorLockRequested = locked;
}

//----------------------------------------------------------------------------
//! このフレームで実際にカーソルを閉じ込めているかを返す
//----------------------------------------------------------------------------
bool DebugUI::IsCursorLocked() {
    return g_cursorClipped;
}

//----------------------------------------------------------------------------
//! カーソルの閉じ込めと表示を決め、ImGui の新しいフレームを始める。ImGui の呼び出しより前に毎フレーム1回呼ぶ
//----------------------------------------------------------------------------
void DebugUI::BeginFrame() {
    const HWND window = Application::GetWindow();
    const bool gameIsForeground = GetForegroundWindow() == window;

    // ImGui へマウスを渡さない設定は NewFrame の前に決める
    // 後から変えると、そのフレームはデバッグ表示がマウスの入力を受け取ったままになる
    const bool lockCursor = g_cursorLockRequested && !g_cursorVisibleRequested && gameIsForeground;
    if (lockCursor)
    {
        // ウィンドウが動かされても閉じ込める範囲が合うよう、毎フレーム範囲を求め直す
        RECT client{};
        GetClientRect(window, &client);
        POINT topLeft{ client.left, client.top };
        POINT bottomRight{ client.right, client.bottom };
        ClientToScreen(window, &topLeft);
        ClientToScreen(window, &bottomRight);
        RECT clip{ topLeft.x, topLeft.y, bottomRight.x, bottomRight.y };
        ClipCursor(&clip);
        ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NoMouse;
        g_cursorClipped = true;
    }
    else
    {
        ReleaseCursorClip();
    }

    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    // 閉じ込めていない間は、ImGui のウィンドウの上にカーソルがあるときだけ表示してデバッグ表示を操作できるようにする
    // ShowCursor は回数を数えるため、状態が変わったときだけ1回呼ぶ
    const bool showCursor = g_cursorVisibleRequested ||
        !gameIsForeground || (!lockCursor && ImGui::GetIO().WantCaptureMouse);
    if (showCursor && g_cursorHidden)
    {
        ShowCursor(TRUE);
        g_cursorHidden = false;
    }
    else if (!showCursor && !g_cursorHidden)
    {
        ShowCursor(FALSE);
        g_cursorHidden = true;
    }
}

//----------------------------------------------------------------------------
//! デバッグ表示が有効なら登録されたウィンドウを描き、ImGui のフレームを確定して画面へ描画する
//----------------------------------------------------------------------------
void DebugUI::Render() {
    if (g_debugVisible)
    {
        // 位置と大きさは初回だけ決める。ImGuiCond_Always で固定すると、他のウィンドウへドッキングしてまとめられなくなる
        // マルチビューポートが有効なため、位置は画面全体の座標になる
        // 小さな値をそのまま渡すとゲームのウィンドウの外へ別のウィンドウとして開くため、ゲーム画面の左上を基準にする
        // ゲーム画面の左上には体力とスタミナのゲージがあるため、右上へ置く
        const ImGuiViewport* mainViewport = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(
            ImVec2(mainViewport->WorkPos.x + mainViewport->WorkSize.x - 410.0f,
                   mainViewport->WorkPos.y + 10.0f),
            ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(400.0f, 112.0f), ImGuiCond_FirstUseEver);
        // 位置を保存すると画面全体の座標で保存されるため、ゲームのウィンドウの位置が変わるとウィンドウの外に残ってしまう
        ImGui::Begin("動作状況", nullptr, ImGuiWindowFlags_NoSavedSettings);
        ImGuiIO& io = ImGui::GetIO();
        ImGui::Text("フレームレート: %.1f fps", io.Framerate);
        ImGui::Text("1フレームの時間: %.3f ミリ秒", 1000.0f / io.Framerate);
        // 画面に出るのは、ゲームが何フレーム描いても画面の更新の回数 (60 Hz なら毎秒60回) まで
        // Windows の設定で画面が 60 Hz になっていると、上のフレームレートが 120 でも見た目は 60 になる
        {
            const int refreshHz = CurrentRefreshRate();
            if (refreshHz > 0)
                ImGui::Text("画面の更新: %d Hz (画面に出るのは毎秒 %d 枚まで)", refreshHz, refreshHz);
        }
        ImGui::End();
        // 処理ごとに CPU と GPU でかかった時間（ミリ秒）を表示する
        FrameProfiler::Get().DrawImGui();

        for (auto& f : m_debugfunction)
        {
            f();
        }
    }
    // デバッグ表示が無効なフレームでも、BeginFrame で始めた ImGui のフレームは確定させる
    ImGui::Render();
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    ImGui::UpdatePlatformWindows();
    // ゲームのウィンドウの外へ出したデバッグウィンドウの描画で描画先が切り替わるため、メインの描画先に戻す
    ImGui::RenderPlatformWindowsDefault();
    Renderer::RestoreMainRenderTarget();
}
