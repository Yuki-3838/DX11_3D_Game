#include    <cstdint>
#include    <algorithm>
#include    <string>
#include    <fstream>
#include    <cwchar>
#include    <windows.h>
#include    <shellapi.h>
#pragma comment(lib, "shell32.lib")
#include    "system/renderer.h"
#include    "system/DebugUI.h"
#include    "system/CDirectInput.h"
#include    "system/scenemanager.h"
#include    "fpscontrol.h"
#include    "system/Inputmanager.h"
#include    "system/GameInput.h"
#include    "system/GameFlow.h"
#include    "system/SoundManager.h"
#include    "system/StartupLog.h"
#include    "system/FrameProfiler.h"

namespace
{
// dev_settings.ini(未コミット・ローカル専用)から1つの設定を読む。無ければ空文字。
// ファイルが無ければ提出用と同じ挙動になるので、提出前に消す必要はない。
std::string LoadSetting(const std::string& key)
{
    std::ifstream input("dev_settings.ini");
    std::string line;
    const std::string prefix = key + "=";
    while (std::getline(input, line))
    {
        if (line.rfind(prefix, 0) != 0)
            continue;
        std::string value = line.substr(prefix.size());
        while (!value.empty() &&
            (value.back() == '\r' || value.back() == '\n' ||
             value.back() == ' ' || value.back() == '\t'))
        {
            value.pop_back();
        }
        return value;
    }
    return {};
}

// コマンドライン引数に指定の文字列があるか。
// VSではツールバーのコマンドライン引数欄(またはプロジェクトのプロパティ→デバッグ→コマンド引数)で渡す。
// __argv はこの環境では null のまま(読むとアクセス違反)なので、Windowsから直接受け取る。
bool HasArg(const wchar_t* name)
{
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    if (argv == nullptr)
        return false;
    bool found = false;
    for (int i = 1; i < argc && !found; ++i)
    {
        found = (std::wcscmp(argv[i], name) == 0);
    }
    LocalFree(argv);
    return found;
}

// いまの進行の形をウィンドウのタイトルに出す。
// 画面へ文字を描く仕組みを増やさずに、どちらで動いているか一目で分かるようにする。
void UpdateWindowTitle()
{
    SetWindowText(
        Application::GetWindow(),
        GameFlow::useGameLoop
            ? TEXT("就職作品")
            : TEXT("就職作品 ［本編だけ］ F5でゲームループへ"));
}

// 「進行の形」と「デバッグ表示」は別々に決める。
// どちらも 引数 → dev_settings.ini → 既定(提出用) の順に見る。
// 引数も設定ファイルも無ければ提出用と同じ挙動(ゲームループ・デバッグ非表示)。

// タイトルとリザルトを使うか(ゲームループ)。
//   --loop / gameloop=1 : タイトル → ゲーム → リザルト → タイトル
//   --game / gameloop=0 : ゲーム本編だけ。決着がついたら同じ戦いをやり直す。
//   --timeline          : ゲーム本編だけで始め、攻撃のタイムラインエディターを開いておく。
bool ResolveUseGameLoop()
{
    if (HasArg(L"--game") || HasArg(L"--timeline"))
        return false;
    if (HasArg(L"--loop"))
        return true;
    return LoadSetting("gameloop") != "0";
}

// 起動時からデバッグ表示を出すか。
//   --debug   / devmode=1 : 出す
//   --nodebug / devmode=0 : 出さない
bool ResolveDebugVisible()
{
    if (HasArg(L"--nodebug"))
        return false;
    if (HasArg(L"--debug"))
        return true;
    return LoadSetting("devmode") == "1";
}

// フレームの上限(既定120)。
uint64_t ResolveFpsLimit()
{
    const std::string value = LoadSetting("fps_limit");
    if (value.empty())
        return 120;
    try
    {
        return static_cast<uint64_t>((std::max)(0, std::stoi(value)));
    }
    catch (...)
    {
        return 120;
    }
}
}

void gameinit()
{
    // レンダラの初期化
    LogStartup("gameinit start");
    Renderer::Init();
    LogStartup("Renderer::Init done");

    // DirectInputの初期化
    CDirectInput::GetInstance().Init(Application::GetHInstance(), 
        Application::GetWindow(),
        Application::GetWidth(),
        Application::GetHeight());

    // デバッグUIの初期化
    DebugUI::Init(Renderer::GetDevice(), Renderer::GetDeviceContext());
    // 処理時間の計測。perf_log=ファイル名 で1秒ごとのまとめとカクついたフレームの内訳を書く。
    {
        const std::string hitch = LoadSetting("perf_hitch_ms");
        const std::string exitSeconds = LoadSetting("perf_exit_seconds");
        FrameProfiler::Get().Init(Renderer::GetDevice(), Renderer::GetDeviceContext(),
            LoadSetting("perf_log"), hitch.empty() ? 25.0f : std::stof(hitch),
            exitSeconds.empty() ? 0.0f : std::stof(exitSeconds));
    }
    SoundManager::Init();
    LogStartup("DebugUI/Sound init done");

    // シーンマネージャの初期化
    SceneManager::Init();

    //　シーン選択
    // 通常の起動はタイトルシーンから開始する。
    // F1はデバッグ用にゲームシーンへ直接移るショートカットとして残す。
    GameFlow::useGameLoop = ResolveUseGameLoop();
    GameFlow::openAttackTimelineOnStart = HasArg(L"--timeline");
    GameFlow::autoStart = LoadSetting("auto_start") == "1";
    // 最初のシーンの init がこの値を見るので、シーンを作るより先に決めておく。
    const bool debugVisible = ResolveDebugVisible();
    DebugUI::SetGameplayDefaultVisible(debugVisible);
    // ゲームループを使うならタイトルから。本編だけなら直接ゲームへ。
    SceneManager::SetCurrentScene(GameFlow::useGameLoop ? "TitleScene" : "GameScene");
    LogStartup("first scene init done");
    UpdateWindowTitle();
    if (debugVisible)
    {
        DebugUI::SetVisible(true);
    }

}

void gameupdate(uint64_t deltatime)
{
    auto& input = CInputManager::GetInstance();
    input.Update();
    // キーボード・マウスとゲームパッドを「行動」(攻撃・回避など)へまとめる。CInputManagerの後に呼ぶ。
    GameInput::Get().Update();
    SoundManager::Update();

    // F1：ゲームシーン、F4：デバッグ表示切り替え
    // F5：ゲームループ(タイトル→ゲーム→リザルト)と本編だけの切り替え
    //     デバッグ表示とは独立している(デバッグ表示は F4)
    if (input.IsKeyTriggered(DIK_F1))
    {
        SceneManager::SetCurrentScene("GameScene");
    }
    else if (input.IsKeyTriggered(DIK_F4))
    {
        DebugUI::ToggleVisible();
    }
    else if (input.IsKeyTriggered(DIK_F5))
    {
        // 進行の形だけを切り替える(デバッグ表示はそのまま)。
        // 引数や設定ファイルを渡せないPC(お披露目先など)でも、その場で切り替えられるようにする。
        // 決着がついた瞬間にこの値を見るので、戦闘中に押しても次の決着から効く。
        GameFlow::useGameLoop = !GameFlow::useGameLoop;
        UpdateWindowTitle();
    }

    SceneManager::Update(deltatime);

    const std::string requestedScene = GameFlow::ConsumeRequestedScene();
    if (!requestedScene.empty())
    {
        SceneManager::SetCurrentScene(requestedScene);
    }
    // 本編だけのとき、決着後に同じ戦いをやり直す。
    // シーンを作り直すので、体力も位置もAIの状態も初期化される。
    else if (GameFlow::ConsumeRestart())
    {
        SceneManager::SetCurrentScene(SceneManager::GetCurrentSceneName(), true);
    }
}

void gamedraw(uint64_t deltatime) 
{
    // レンダリング前処理
    Renderer::Begin();
    {
        PROFILE_CPU("ImGui開始");
        DebugUI::BeginFrame();
    }

    // シーンマネージャの描画
    {
        PROFILE_SCOPE("描画");
        SceneManager::Draw(deltatime);
    }
    static bool firstFrameLogged = false;
    if (!firstFrameLogged)
    {
        firstFrameLogged = true;
        LogStartup("first frame drawn");
    }

    // デバッグUIの描画
    {
        PROFILE_SCOPE("ImGui描画");
        DebugUI::Render();
    }

    // レンダリング後処理
    FrameProfiler::Get().EndGpuFrame();
    {
        PROFILE_CPU("Present待ち");
        Renderer::End();
        FrameProfiler::Get().OnPresented(Renderer::GetSwapChain());
    }
}

void gamedispose() 
{
    // デバッグUIの終了処理
    DebugUI::DisposeUI();

    // シーンマネージャの終了処理
    SceneManager::Dispose();
    SoundManager::Shutdown();

    // レンダラの終了処理
    FrameProfiler::Get().Shutdown();
    Renderer::Dispose();

}

void gameloop()
{
    uint64_t delta_time = 0;

    // フレームの上限。以前は65(垂直同期で60に揃っていた)。
    // dev_settings.ini の fps_limit で変えられる(0で上限なし)。垂直同期を使う(vsync=1)なら画面の更新に揃う。
    static FPS fpsrate(ResolveFpsLimit());

    // 表示待ちの絵が溜まらないよう、次の絵を描いてよくなるまで待つ(フリップ方式のとき)。
    // 入力を読むのはこの後なので、操作してから画面に出るまでが短くなる。
    Renderer::WaitForNextFrame();

    // 前回実行されてからの経過時間を計算する
    delta_time = fpsrate.BeginFrame();
    FrameProfiler::Get().BeginFrame();

    // 更新処理、描画処理を呼び出す
    {
        PROFILE_CPU("更新");
        gameupdate(delta_time);
    }
    gamedraw(delta_time);

    // 規定時間までWAIT
    {
        PROFILE_CPU("FPS上限の待ち");
        fpsrate.EndFrame();
    }
    FrameProfiler::Get().EndFrame();

}
