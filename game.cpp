//----------------------------------------------------------------------------
//! @file   game.cpp
//! @brief  ゲーム全体の初期化・1フレームの進行・終了処理と、起動時の設定の読み込み
//! @detail 起動時の設定は、コマンドライン引数、dev_settings.ini、既定値の順に参照します。
//!         引数も dev_settings.ini も無い場合は、ゲームループあり・デバッグ表示なし・フレームの上限 120 で動きます。
//----------------------------------------------------------------------------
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
#include    "system/EnemyPreload.h"

//============================================================================
//! @name 高性能 GPU の指定
//============================================================================
//!@{

extern "C"
{
//! NVIDIA のドライバーから読み出される指定。1 で、内蔵 GPU も載ったノート PC でも NVIDIA の GPU で描画する
//! 変数の名前と、実行ファイルから公開することがドライバー側の取り決め。指定が無いと、省電力の内蔵 GPU で描画される
__declspec(dllexport) DWORD NvOptimusEnablement = 0x00000001;

//! AMD のドライバーから読み出される指定。1 で、内蔵 GPU も載ったノート PC でも AMD の高性能な GPU で描画する
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

//!@}

namespace
{
//! dev_settings.ini の mute=1 で起動したか。音声の出力先を開かず、終了時の後片付けもしない
bool g_soundMuted = false;


//----------------------------------------------------------------------------
//! dev_settings.ini から、指定したキーの設定値を1つ読み出す
//! @param  [in] key 設定のキー名。ファイルの各行は「キー=値」の形式
//! @return 値の文字列。末尾の改行・空白・タブは除く。ファイルかキーが無い場合は空文字列
//! @detail dev_settings.ini が無い場合は空文字列が返り、呼び出し側で各設定の既定値が使われます。
//----------------------------------------------------------------------------
std::string LoadSetting(const std::string& key)
{
    // 環境変数 DX11_SETTING_<キー> があれば、ファイルより優先する (GameScene の設定の読み出しと同じ決まり)
    // 自動で試合を繰り返して難易度を測るとき、dev_settings.ini を書き換えずに設定を渡すため
    {
        char* env = nullptr;
        size_t length = 0;
        if (_dupenv_s(&env, &length, ("DX11_SETTING_" + key).c_str()) == 0 && env)
        {
            std::string value(env);
            free(env);
            if (!value.empty())
                return value;
        }
    }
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

//----------------------------------------------------------------------------
//! コマンドライン引数に、指定した文字列と完全に一致する引数があるかを調べる
//! @param  [in] name 探す引数の文字列（--loop など）
//! @retval true      見つかった
//! @retval false     見つからない、または引数の取得に失敗した
//! @detail __argv はこの環境では null のままで、読むとアクセス違反になるため、
//!         GetCommandLineW で取得したコマンドラインを分解して調べます。
//----------------------------------------------------------------------------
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

//----------------------------------------------------------------------------
//! 進行の形（ゲームループか本編だけか）をウィンドウのタイトルに表示する
//! @detail 画面へ文字を描く仕組みを増やさずに、どちらの進行で動いているかを確認できるようにするためです。
//----------------------------------------------------------------------------
void UpdateWindowTitle()
{
    SetWindowText(
        Application::GetWindow(),
        GameFlow::useGameLoop
            ? TEXT("就職作品")
            : TEXT("就職作品 ［本編だけ］ F5でゲームループへ"));
}

//----------------------------------------------------------------------------
//! タイトルとリザルトを含むゲームループで進めるかを、起動時の設定から決める
//! @retval true  タイトル → ゲーム → リザルト → タイトル の順に進める
//! @retval false ゲーム本編だけで進め、決着がついたら同じ戦いをやり直す
//! @detail 引数 --game と --timeline は false、--loop は true になります。
//!         --timeline は攻撃のタイムラインエディターを開いた状態で始める起動で、本編だけで進めます。
//!         引数が無い場合は dev_settings.ini の gameloop を参照し、0 のときだけ false になります。
//!         引数も設定も無い場合は true です。デバッグ表示の有無とは別に決めます。
//----------------------------------------------------------------------------
bool ResolveUseGameLoop()
{
    if (HasArg(L"--game") || HasArg(L"--timeline"))
        return false;
    if (HasArg(L"--loop"))
        return true;
    return LoadSetting("gameloop") != "0";
}

//----------------------------------------------------------------------------
//! 起動時からデバッグ表示を出すかを、起動時の設定から決める
//! @retval true  起動時からデバッグ表示を出す
//! @retval false 起動時はデバッグ表示を出さない
//! @detail 引数 --nodebug は false、--debug は true になります。
//!         引数が無い場合は dev_settings.ini の devmode を参照し、1 のときだけ true になります。
//!         引数も設定も無い場合は false です。進行の形とは別に決めます。
//----------------------------------------------------------------------------
bool ResolveDebugVisible()
{
    if (HasArg(L"--nodebug"))
        return false;
    if (HasArg(L"--debug"))
        return true;
    return LoadSetting("devmode") == "1";
}

//----------------------------------------------------------------------------
//! フレームの上限（1秒あたりのフレーム数）を dev_settings.ini の fps_limit から決める
//! @return フレームの上限。0 は上限なし。設定が無い場合と数値として読めない場合は 120、負の値は 0
//----------------------------------------------------------------------------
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
}    // namespace

//----------------------------------------------------------------------------
//! レンダラー・入力・デバッグ表示・サウンド・シーンを初期化し、最初のシーンを開始する
//----------------------------------------------------------------------------
void gameinit()
{
    LogStartup("gameinit start");
    Renderer::Init();
    LogStartup("Renderer::Init done");

    CDirectInput::GetInstance().Init(Application::GetHInstance(), 
        Application::GetWindow(),
        Application::GetWidth(),
        Application::GetHeight());

    DebugUI::Init(Renderer::GetDevice(), Renderer::GetDeviceContext());
    // 処理時間の計測。dev_settings.ini の perf_log にファイル名がある場合だけ、1秒ごとのまとめと、
    // perf_hitch_ms（既定 25 ミリ秒）以上かかったフレームの内訳をそのファイルへ書き出す
    // perf_exit_seconds が 0 より大きい場合は、その秒数が経過した時点で終了する
    {
        const std::string hitch = LoadSetting("perf_hitch_ms");
        const std::string exitSeconds = LoadSetting("perf_exit_seconds");
        FrameProfiler::Get().Init(Renderer::GetDevice(), Renderer::GetDeviceContext(),
            LoadSetting("perf_log"), hitch.empty() ? 25.0f : std::stof(hitch),
            exitSeconds.empty() ? 0.0f : std::stof(exitSeconds));
    }
    // 調整用: mute=1 で音を鳴らさず、音声の出力先も開かない。自動で試合を何十回も繰り返して難易度を測るとき、早回しの音が鳴り続けないようにする
    // 出力先を開かないのは、何本も同時に起動して出力先を開くと Windows Audio のサービスが落ち、以降の起動が音声の初期化で止まるため
    // 開いていないので終了時の音量の保存もしない (audio_settings.ini を既定の音量で上書きしないため)
    g_soundMuted = LoadSetting("mute") == "1";
    SoundManager::SetMuted(g_soundMuted);
    if (!g_soundMuted)
        SoundManager::Init();
    LogStartup("DebugUI/Sound init done");

    SceneManager::Init();

#ifdef _DEBUG
    GameFlow::useGameLoop = ResolveUseGameLoop();
    GameFlow::openAttackTimelineOnStart = HasArg(L"--timeline");
    // 最初のシーンの初期化でデバッグ表示の既定値が参照されるため、シーンを作るより先に決める
    const bool debugVisible = ResolveDebugVisible();
    GameFlow::developerKeysEnabled = true;
#else
    // Release ビルドは提出する実行ファイルのため、起動引数や dev_settings.ini の指定に関係なく、
    // デバッグ表示の ImGui のウィンドウ、タイムラインエディター、開発用のキーを使えないようにする
    // 最初のシーンは必ずタイトル画面にし、タイトル → ゲーム → リザルト → タイトル の順に進める
    GameFlow::useGameLoop = true;
    GameFlow::openAttackTimelineOnStart = false;
    const bool debugVisible = false;
    GameFlow::developerKeysEnabled = false;
#endif
    GameFlow::autoStart = LoadSetting("auto_start") == "1";
    DebugUI::SetGameplayDefaultVisible(debugVisible);
    SceneManager::SetCurrentScene(GameFlow::useGameLoop ? "TitleScene" : "GameScene");
    LogStartup("first scene init done");
    UpdateWindowTitle();
    if (debugVisible)
    {
        DebugUI::SetVisible(true);
    }

}

//----------------------------------------------------------------------------
//! 入力を読み、シーンを1フレーム進める
//----------------------------------------------------------------------------
void gameupdate(uint64_t deltatime)
{
    auto& input = CInputManager::GetInstance();
    input.Update();
    // キーボード・マウスとゲームパッドの入力を、攻撃・回避などの行動へまとめる
    // CInputManager で更新した入力の状態を読むため、input.Update の後に呼ぶ
    GameInput::Get().Update();
    SoundManager::Update();

    // 開発中の確認用のキー操作。F1 はゲームシーンへ直接移り、F4 はデバッグ表示を切り替え、
    // F5 は進行の形（ゲームループか本編だけか）を切り替える。F5 と F4 は互いに独立している
    // どのキーも GameFlow::developerKeysEnabled が true の場合だけ受け付ける。Release ビルドでは受け付けない
    if (!GameFlow::developerKeysEnabled)
    {
        // 提出する実行ファイルでは、開発用のキーで場面を飛ばしたり進行の形を変えたりしない
    }
    else if (input.IsKeyTriggered(DIK_F1))
    {
        SceneManager::SetCurrentScene("GameScene");
    }
    else if (input.IsKeyTriggered(DIK_F4))
    {
        DebugUI::ToggleVisible();
    }
    else if (input.IsKeyTriggered(DIK_F5))
    {
        // 起動引数や dev_settings.ini を渡せない環境でも、実行中に進行の形を切り替えられるようにする
        // 決着がついた時点でこの値が参照されるため、戦闘中に押した場合は次の決着から反映される
        GameFlow::useGameLoop = !GameFlow::useGameLoop;
        UpdateWindowTitle();
    }

    SceneManager::Update(deltatime);

    const std::string requestedScene = GameFlow::ConsumeRequestedScene();
    if (!requestedScene.empty())
    {
        SceneManager::SetCurrentScene(requestedScene);
    }
    // 本編だけで進める場合の、決着後のやり直し
    // シーンを作り直すことで、体力・位置・AI の状態をまとめて初期状態へ戻す
    else if (GameFlow::ConsumeRestart())
    {
        SceneManager::SetCurrentScene(SceneManager::GetCurrentSceneName(), true);
    }
}

//----------------------------------------------------------------------------
//! シーンとデバッグ表示を描画して画面へ表示する
//----------------------------------------------------------------------------
void gamedraw(uint64_t deltatime) 
{
    Renderer::Begin();
    {
        PROFILE_CPU("ImGui開始");
        DebugUI::BeginFrame();
    }

    {
        PROFILE_SCOPE("描画");
        SceneManager::Draw(deltatime);
    }
    // 起動時間の記録で、最初のフレームを描き終えた時点を1度だけ記録する
    static bool firstFrameLogged = false;
    if (!firstFrameLogged)
    {
        firstFrameLogged = true;
        LogStartup("first frame drawn");
    }

    {
        PROFILE_SCOPE("ImGui描画");
        DebugUI::Render();
    }

    FrameProfiler::Get().EndGpuFrame();
    {
        PROFILE_CPU("Present待ち");
        Renderer::End();
        FrameProfiler::Get().OnPresented(Renderer::GetSwapChain());
    }
}

//----------------------------------------------------------------------------
//! gameinit で初期化したものを解放する
//----------------------------------------------------------------------------
void gamedispose() 
{
    DebugUI::DisposeUI();

    SceneManager::Dispose();
    // 敵のモデルの先読みはテクスチャの作成に描画のデバイスを使うため、デバイスを解放する前に終わらせて捨てる
    EnemyPreload::Discard();
    if (!g_soundMuted)
        SoundManager::Shutdown();

    FrameProfiler::Get().Shutdown();
    Renderer::Dispose();

}

//----------------------------------------------------------------------------
//! 1フレームの更新と描画を行い、フレームの上限に合わせて待つ
//----------------------------------------------------------------------------
void gameloop()
{
    uint64_t delta_time = 0;    // 前のフレームの開始からの経過時間（マイクロ秒）

    // フレームの上限に合わせて待つための計時。上限は dev_settings.ini の fps_limit で決まり、0 は上限なし
    // 垂直同期を使う設定（vsync=1）の場合は、画面の更新の周期にも揃う
    static FPS fpsrate(ResolveFpsLimit());

    // 表示待ちのフレームがたまらないよう、次のフレームを描画できるまで待つ（フリップ方式の場合）
    // 入力はこの待ちの後に読むため、操作してから画面に表示されるまでの時間が短くなる
    Renderer::WaitForNextFrame();

    delta_time = fpsrate.BeginFrame();
    // 調整用: fixed_step=1 で、実際にかかった時間によらず毎フレーム 1/60 秒ずつ進める
    // fps_limit=0 と組み合わせると、60fps で遊んだときと同じ刻みのまま、処理が間に合う分だけ早回しになる
    // 自動で試合を繰り返して難易度を測るとき、試合の数を稼ぐために使う
    static const bool fixedStep = LoadSetting("fixed_step") == "1";
    if (fixedStep)
        delta_time = 16667;
    FrameProfiler::Get().BeginFrame();

    {
        PROFILE_CPU("更新");
        gameupdate(delta_time);
    }
    gamedraw(delta_time);

    // 処理が早く終わった場合は、フレームの上限に合わせて残りの時間を待つ
    {
        PROFILE_CPU("FPS上限の待ち");
        fpsrate.EndFrame();
    }
    FrameProfiler::Get().EndFrame();

}
