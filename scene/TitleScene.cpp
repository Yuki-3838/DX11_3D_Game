//----------------------------------------------------------------------------
//! @file  TitleScene.cpp
//! @brief タイトル画面のシーンの、出発の演出、室内の描画、メニュー、読み込み
//----------------------------------------------------------------------------
#include "TitleScene.h"

#include "../system/GameFlow.h"
#include "../system/Inputmanager.h"
#include "../system/GameInput.h"
#include "../system/CShader.h"
#include "../system/DebugUI.h"
#include "../system/SoundManager.h"
#include "../system/meshmanager.h"
#include "../system/imgui/imgui.h"

#include <algorithm>
#include <cmath>
#include <dinput.h>
#include <Windows.h>
#include "../system/StartupLog.h"
#include "../system/EnemyPreload.h"

namespace
{
    //============================================================================
    //! @name モデルのフォルダー
    //============================================================================
    //!@{

    //! ギルドの室内のモデルを置いたフォルダー。テクスチャも同じフォルダーから読む
    constexpr const char* kGuildAssetDirectory = "assets/model/KayKitGuild/";

    //!@}
    //============================================================================
    //! @name 出発の演出の時間
    //============================================================================
    //!@{

    //! 出発の演出の開始から、画面の外へ歩き始めるまでの時間（秒）
    constexpr float kWalkStartSeconds = 2.20f;

    //! 契約書を受け取った位置から画面の外まで歩く時間（秒）
    constexpr float kWalkDurationSeconds = 3.10f;

    //! 出発の演出の開始から、画面と曲を暗く小さくし始めるまでの時間（秒）
    constexpr float kFadeStartSeconds = 4.40f;

    //! 暗くし始めてから真っ暗になるまでの時間（秒）
    constexpr float kFadeSeconds = 0.70f;

    //!@}

    //----------------------------------------------------------------------------
    //! 出発の演出を始める。決定の入力と START のボタンの両方から呼ぶ
    //! @param [out] starting          出発の演出の最中かを書き込む先
    //! @param [out] transitionSeconds 出発の演出の経過時間（秒）を書き込む先
    //----------------------------------------------------------------------------
    void StartTitleTransition(bool& starting, float& transitionSeconds)
    {
        starting = true;
        transitionSeconds = 0.0f;
    }
}    // namespace

//----------------------------------------------------------------------------
//! 0〜1 に切り詰めた値を、両端で変化が緩やかになる3次式で 0〜1 へ変換する
//----------------------------------------------------------------------------
float TitleScene::SmoothStep(float value)
{
    const float t = std::clamp(value, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

//----------------------------------------------------------------------------
//! 2点の間を線形に補間する
//----------------------------------------------------------------------------
Vector3 TitleScene::Lerp(const Vector3& from, const Vector3& to, float amount)
{
    const float t = std::clamp(amount, 0.0f, 1.0f);
    return Vector3(
        from.x + (to.x - from.x) * t,
        from.y + (to.y - from.y) * t,
        from.z + (to.z - from.z) * t);
}

//----------------------------------------------------------------------------
//! ギルドの室内のモデルを、ライティングありのシェーダーで描画する
//----------------------------------------------------------------------------
void TitleScene::DrawStaticMesh(CStaticMeshRenderer& renderer, const SRT& transform)
{
    Matrix4x4 world = transform.GetMatrix();
    Renderer::SetWorldMatrix(&world);
    ShaderManager::Get<CShader>("Shader3D")->SetGPU();
    renderer.Draw();
}

//----------------------------------------------------------------------------
//! 出発の演出を進め、決定の入力で出発の演出を始める
//----------------------------------------------------------------------------
void TitleScene::update(uint64_t deltatime)
{
    const float deltaSeconds = static_cast<float>(deltatime) / 1000000.0f;
    m_timeSeconds += deltaSeconds;

    if (m_starting)
    {
        m_transitionSeconds += deltaSeconds;

        const Vector3 startingPosition(20.0f, 0.75f, 5.0f);

        // テーブルの手前を通って近づく。椅子の占める範囲を通らない位置へ目標地点を置き、
        // 受け渡しのときにプレイヤーが椅子やテーブルを突き抜けて見えないようにする
        const Vector3 contractPosition(10.0f, 0.75f, 4.5f);

        // 剣を納めてから歩き始める。移動距離を短くして速さを抑え、足運びが飛んで見えないようにする
        // 画面の外まで歩かせ、画面の端でキャラクターが途切れて見えないようにする
        const Vector3 exitPosition(50.0f, 0.75f, -42.0f);

        // 歩きのクリップの進む向きであるローカルの -Z 軸を出ていく向きへ合わせ、
        // 移動の向きと足の向きがずれて横滑りに見えないようにする
        const Vector3 exitDirection = exitPosition - contractPosition;
        const float walkHeading = std::atan2(-exitDirection.x, -exitDirection.z);

        if (m_transitionSeconds < 0.85f)
        {
            const float progress = SmoothStep(m_transitionSeconds / 0.85f);
            m_playerSrt.pos = Lerp(startingPosition, contractPosition, progress);
        }
        else if (m_transitionSeconds < kWalkStartSeconds)
        {
            m_playerSrt.pos = contractPosition;
        }
        else
        {
            const float progress = SmoothStep(
                (m_transitionSeconds - kWalkStartSeconds) / kWalkDurationSeconds);
            m_playerSrt.pos = Lerp(contractPosition, exitPosition, progress);

            // モデルの前の向きを移動の向きへ合わせ、接地した足が同じ向きへ進むようにする
            m_playerSrt.rot.y = walkHeading;
        }

        if (m_playerAnimationMesh)
        {
            const bool useWalkAnimation =
                m_transitionSeconds >= kWalkStartSeconds &&
                m_playerWalkAnimation != nullptr;
            if (useWalkAnimation)
            {
                // 2回の更新に1回だけ歩きのキーフレームを進め、
                // タイトルの演出のゆっくりした移動に対して足の動きが速くなりすぎないようにする
                if ((m_playerWalkTick++ % 2) == 0)
                    ++m_playerWalkFrame;
            }
            // 剣を納める、契約書へ手を伸ばす、剣を抜く動きの進み具合（0〜1）
            // 演出の開始から、納刀は0〜0.45秒、手を伸ばすのは0.42〜1.2秒、抜刀は1.52〜2.24秒で進む
            const float reachAmount = SmoothStep((m_transitionSeconds - 0.42f) / 0.78f);
            const float sheatheAmount = SmoothStep(m_transitionSeconds / 0.45f);
            const float drawAmount = SmoothStep((m_transitionSeconds - 1.52f) / 0.72f);

            // 上半身はタイトル専用の受け渡しの姿勢を保ち、出ていくときだけ
            // 読み込んだ歩きのクリップで脚と足を動かす
            m_playerAnimator.UpdateTitleContractPose(
                *m_playerAnimationMesh,
                m_playerBoneComb,
                reachAmount,
                sheatheAmount,
                drawAmount,
                std::max(0.0f, m_timeSeconds - kWalkStartSeconds),
                useWalkAnimation ? m_playerWalkAnimation : nullptr,
                m_playerWalkFrame);
        }

        // 画面が暗くなるのに合わせて曲の音量も下げ、シーンの切り替えで曲が急に途切れないようにする
        SoundManager::SetBgmFade(1.0f - SmoothStep((m_transitionSeconds - kFadeStartSeconds) / kFadeSeconds));

        // 真っ暗になったらすぐゲームシーンへ切り替える。残りの読み込みは、竜が飛んでいる場面の間に裏で行う
        if (m_transitionSeconds >= kFadeStartSeconds + kFadeSeconds)
        {
            GameFlow::RequestFlightIntro();
            GameFlow::RequestScene("GameScene");
        }
        return;
    }

    // キーボード（Enter、Space）でもゲームパッド（A、Start）でも始められる
    // 自動で始める設定では、0.5秒だけタイトル画面を見せてから始める
    if (GameInput::Get().IsTriggered(GameAction::Confirm) ||
        (GameFlow::autoStart && m_timeSeconds > 0.5f))
    {
        StartTitleTransition(m_starting, m_transitionSeconds);
    }
}

//----------------------------------------------------------------------------
//! 契約書と紐と封蝋を、テーブルの上からプレイヤーの手へ移る位置に描画する
//----------------------------------------------------------------------------
void TitleScene::DrawQuestDocument()
{
    // 契約書をテーブルの手前の右側へ置き、テーブル全体を横切らずに
    // 自然な距離で手を伸ばせるようにする
    const Vector3 tablePosition(4.5f, 17.2f, 8.0f);
    Vector3 handPosition(m_playerSrt.pos.x + 3.5f,
        m_playerSrt.pos.y + 16.0f,
        m_playerSrt.pos.z + 0.8f);
    if (m_playerAnimationMesh)
    {
        const auto& bones = m_playerAnimationMesh->GetDebugBoneMatrices();
        const auto handIt = bones.find("mixamorig:LeftHand");
        if (handIt != bones.end())
        {
            // デバッグ用の骨の行列はプレイヤーのローカル空間のため、
            // タイトルの姿勢とプレイヤーの SRT を合成した実際の手の位置を使い、
            // 契約書が腕の横や腕の中に浮いて見えないようにする
            // 手の位置はこのまま保ち、紙を腕の外側へ出すための余白だけを後で加える
            const Matrix4x4 handWorld = handIt->second * m_playerSrt.GetMatrix();
            handPosition = Vector3::Transform(
                Vector3(0.0f, 0.10f, 0.04f), handWorld);
        }
    }

    // 契約書がテーブルから手へ移る進み具合（0〜1）。演出の開始から0.85〜1.5秒で進む
    const float takeProgress = m_starting
        ? SmoothStep((m_transitionSeconds - 0.85f) / 0.65f)
        : 0.0f;

    SRT document{};
    // 契約書はテーブルの上では水平に置き、手へ渡すときに立てる
    // カメラに近い向きを保ち、紙が板の側面に見えないようにする
    document.rot = Vector3(-1.57f * takeProgress,
        0.02f * takeProgress, 0.10f * takeProgress);
    const Matrix4x4 documentRotation = Matrix4x4::CreateFromYawPitchRoll(
        document.rot.y, document.rot.x, document.rot.z);

    // 剣を持たない手に近い紙の下の角を握る位置にし、紙を胴体の前へ広げて、腕の横に垂れ下がらないようにする
    // 握る位置を紙のローカル座標で変換するため、歩いている間も手と紙の角が一致する
    const Vector3 localGripPoint(2.15f, 0.0f, -2.45f);
    Vector3 documentHandPosition = handPosition -
        Vector3::TransformNormal(localGripPoint, documentRotation);

    // 運んでいる間はカメラの側へ少しだけ離し、歩く姿勢で手が胴体へ入り込んでも深度テストで紙が隠れないようにする
    // 紙がキャラクター全体を覆わないように、離す量は小さくする
    documentHandPosition += Vector3(0.0f, 0.0f, -0.30f);
    Vector3 towardCamera = m_camera.GetPosition() - documentHandPosition;
    if (towardCamera.LengthSquared() > 0.0001f)
    {
        towardCamera.Normalize();
        documentHandPosition += towardCamera * (1.60f * takeProgress);
    }
    document.pos = Lerp(tablePosition, documentHandPosition, takeProgress);
    const Matrix4x4 documentWorld = document.GetMatrix();
    m_questDocument.Draw(documentWorld, Color(0.95f, 0.80f, 0.52f, 1.0f));

    // 紐と封蝋は紙の子要素として紙の行列で描画する
    // ワールド座標の固定のずれで置くと、紙を傾けたときに紙から離れるため
    const Matrix4x4 bandWorld =
        Matrix4x4::CreateTranslation(0.18f, 0.14f, 0.0f) * documentWorld;
    m_questDocumentBand.Draw(bandWorld, Color(0.31f, 0.07f, 0.05f, 1.0f));

    const Matrix4x4 sealWorld =
        Matrix4x4::CreateTranslation(0.58f, 0.28f, 0.82f) * documentWorld;
    m_questSeal.Draw(sealWorld, Color(0.62f, 0.07f, 0.04f, 1.0f));
}

//----------------------------------------------------------------------------
//! ギルドの室内、プレイヤー、契約書、タイトルとメニューを描画する
//----------------------------------------------------------------------------
void TitleScene::draw(uint64_t)
{
    m_camera.Draw();

    SRT foundation{};
    foundation.pos = Vector3(0.0f, -0.55f, 8.0f);
    m_guildFoundation.Draw(foundation, Color(0.09f, 0.06f, 0.055f, 1.0f));

    SRT backdrop{};
    backdrop.pos = Vector3(0.0f, 24.0f, 37.0f);
    m_guildBackdrop.Draw(backdrop, Color(0.075f, 0.055f, 0.065f, 1.0f));
    SRT ceiling{};
    ceiling.pos = Vector3(0.0f, 48.0f, 10.0f);
    m_guildCeiling.Draw(ceiling, Color(0.11f, 0.075f, 0.055f, 1.0f));

    SRT floor{};
    floor.pos = Vector3(0.0f, 0.0f, 0.0f);
    floor.scale = Vector3(12.0f, 12.0f, 12.0f);
    DrawStaticMesh(m_guildFloorRenderer, floor);

    SRT backWall{};
    backWall.pos = Vector3(0.0f, 0.0f, 24.0f);
    backWall.scale = Vector3(12.0f, 12.0f, 12.0f);
    DrawStaticMesh(m_guildBackWallRenderer, backWall);

    SRT sideWall{};
    sideWall.pos = Vector3(-30.0f, 0.0f, 20.0f);
    sideWall.scale = Vector3(12.0f, 12.0f, 12.0f);
    DrawStaticMesh(m_guildSideWallRenderer, sideWall);
    SRT oppositeWall = sideWall;
    oppositeWall.pos = Vector3(30.0f, 0.0f, 20.0f);
    oppositeWall.rot.y = 3.14159f;
    DrawStaticMesh(m_guildSideWallRenderer, oppositeWall);

    SRT doorway{};
    doorway.pos = Vector3(22.0f, 0.0f, 24.0f);
    doorway.scale = Vector3(12.0f, 12.0f, 12.0f);
    DrawStaticMesh(m_guildDoorwayRenderer, doorway);

    SRT table{};
    table.pos = Vector3(0.0f, 0.65f, 10.0f);
    table.scale = Vector3(7.0f, 7.0f, 7.0f);
    DrawStaticMesh(m_guildTableRenderer, table);

    SRT chair{};
    chair.pos = Vector3(-11.0f, 0.65f, 8.0f);
    chair.scale = Vector3(10.0f, 10.0f, 10.0f);
    chair.rot.y = 1.57f;
    DrawStaticMesh(m_guildChairRenderer, chair);

    SRT secondChair = chair;
    secondChair.pos = Vector3(15.0f, 0.65f, 13.0f);
    secondChair.rot.y = -1.57f;
    DrawStaticMesh(m_guildChairRenderer, secondChair);

    SRT banner{};
    banner.pos = Vector3(12.0f, 15.0f, 23.2f);
    banner.scale = Vector3(8.0f, 8.0f, 8.0f);
    DrawStaticMesh(m_guildBannerRenderer, banner);

    SRT torch{};
    torch.pos = Vector3(-17.5f, 12.0f, 22.0f);
    torch.scale = Vector3(12.0f, 12.0f, 12.0f);
    torch.rot.y = -1.57f;
    DrawStaticMesh(m_guildTorchRenderer, torch);

    SRT barrel{};
    barrel.pos = Vector3(16.0f, 0.65f, 19.0f);
    barrel.scale = Vector3(8.0f, 8.0f, 8.0f);
    DrawStaticMesh(m_guildBarrelRenderer, barrel);

    SRT shelf{};
    shelf.pos = Vector3(-17.5f, 15.0f, 22.0f);
    shelf.scale = Vector3(12.0f, 12.0f, 12.0f);
    DrawStaticMesh(m_guildShelfRenderer, shelf);

    SRT chest{};
    chest.pos = Vector3(15.0f, 0.65f, 11.0f);
    chest.scale = Vector3(8.0f, 8.0f, 8.0f);
    DrawStaticMesh(m_guildChestRenderer, chest);

    // プレイヤーのモデルの剣はスキニングされたメッシュに含まれているため、
    // 納刀を分かりやすく見せる暗い鞘を別のモデルとして描画する
    // タイトルの姿勢では、剣を持つ腕を鞘の位置まで下げる
    SRT sheath{};
    sheath.pos = Vector3(m_playerSrt.pos.x - 2.7f, m_playerSrt.pos.y + 6.7f,
        m_playerSrt.pos.z + 0.7f);
    sheath.rot = Vector3(0.0f, 0.0f, -0.38f);
    sheath.scale = Vector3(0.78f, 0.62f, 0.78f);
    m_sheath.Draw(sheath, Color(0.12f, 0.035f, 0.018f, 1.0f));

    // 紙をキャラクターより先に描画する
    // カメラの側へ少し離して胴体の前に紙を置き、前腕と手は深度テストで
    // 紙の下の角より手前に表示する
    DrawQuestDocument();

    if (m_playerAnimationMesh)
    {
        Matrix4x4 world = m_playerSrt.GetMatrix();
        Renderer::SetWorldMatrix(&world);
        ShaderManager::Get<CShader>("Shader3DSkin")->SetGPU();
        m_playerBoneComb.Update();
        m_playerBoneComb.SetGPU();
        m_playerAnimationMesh->Draw();
    }

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* drawList = ImGui::GetForegroundDrawList(viewport);
    const ImVec2 min = viewport->WorkPos;
    const ImVec2 max(min.x + viewport->WorkSize.x, min.y + viewport->WorkSize.y);
    const float w = viewport->WorkSize.x;
    const float h = viewport->WorkSize.y;
    const ImU32 gold = IM_COL32(224, 190, 128, 255);

    // 画面全体へ薄い暗色を重ねる。タイトル画面に出すのは 3D のギルドの背景、作品名、START と END のメニューだけにする
    drawList->AddRectFilled(min, max, IM_COL32(7, 9, 15, 38));

    // 作品名を画面の中央の上へ表示する。メニューの情報量は増やさず、作品名だけをタイトルとして見せる
    // 黒い文字を右下へ少しずらして先に描き、影にする
    const char* gameTitle = "DragonHunt";
    ImFont* titleFont = ImGui::GetFont();
    const float titleFontSize = 56.0f;
    const ImVec2 titleSize = titleFont->CalcTextSizeA(
        titleFontSize, 1000.0f, 0.0f, gameTitle);
    const ImVec2 titlePosition(
        min.x + (w - titleSize.x) * 0.5f,
        min.y + h * 0.12f);
    drawList->AddText(
        titleFont,
        titleFontSize,
        ImVec2(titlePosition.x + 2.0f, titlePosition.y + 3.0f),
        IM_COL32(0, 0, 0, 180),
        gameTitle);
    drawList->AddText(
        titleFont,
        titleFontSize,
        titlePosition,
        gold,
        gameTitle);

    const float buttonW = std::min(300.0f, w * 0.32f);
    const float buttonH = 54.0f;
    const float buttonGap = 18.0f;
    const float menuX = min.x + (w - buttonW) * 0.5f;
    const float menuY = min.y + h * 0.68f;

    if (!m_starting)
    {
        const float menuHeight = buttonH * 2.0f + 44.0f;
        ImGui::SetNextWindowPos(ImVec2(menuX, menuY), ImGuiCond_Always);
        ImGui::SetNextWindowSize(ImVec2(buttonW, menuHeight), ImGuiCond_Always);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.05f, 0.06f, 0.08f, 0.92f));
        ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.88f, 0.75f, 0.50f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.42f, 0.09f, 0.06f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.65f, 0.16f, 0.10f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.78f, 0.24f, 0.13f, 1.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(18.0f, 12.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8.0f, 14.0f));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0.0f, 6.0f));
        if (ImGui::Begin("Title Menu", nullptr,
            ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings))
        {
            const float contentWidth = ImGui::GetContentRegionAvail().x;
            if (ImGui::Button("START", ImVec2(contentWidth, buttonH)))
                StartTitleTransition(m_starting, m_transitionSeconds);
            // 決定に使うボタン名は START のボタンの中の右端に小さく出す
            // START と END の間に別の行を置くと、3つ目の項目に見えるため
            {
                // ゲームパッドがつながっていればパッドのボタン名を出す
                const char* prompt = GameInput::Get().GetDisplayDevice() == InputDevice::Gamepad
                    ? "A" : "ENTER";
                const ImVec2 buttonMin = ImGui::GetItemRectMin();
                const ImVec2 buttonMax = ImGui::GetItemRectMax();
                const ImVec2 promptSize = ImGui::CalcTextSize(prompt);
                ImGui::GetWindowDrawList()->AddText(
                    ImVec2(buttonMax.x - promptSize.x - 14.0f,
                        (buttonMin.y + buttonMax.y - promptSize.y) * 0.5f),
                    IM_COL32(235, 200, 160, 150), prompt);
            }
            ImGui::Dummy(ImVec2(0.0f, 8.0f));

            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.12f, 0.13f, 0.16f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonHovered, ImVec4(0.24f, 0.26f, 0.30f, 1.0f));
            ImGui::PushStyleColor(ImGuiCol_ButtonActive, ImVec4(0.34f, 0.36f, 0.40f, 1.0f));
            if (ImGui::Button("END", ImVec2(contentWidth, buttonH)))
                PostQuitMessage(0);
            ImGui::PopStyleColor(3);
        }
        ImGui::End();
        ImGui::PopStyleVar(3);
        ImGui::PopStyleColor(5);
    }

    if (m_starting)
    {
        // 不透明度を 255 まで上げて真っ黒にする。少しでも透けていると、読み込みで止まった画面が次の場面へ続いて見えるため
        const float fadeProgress = SmoothStep((m_transitionSeconds - kFadeStartSeconds) / kFadeSeconds);
        drawList->AddRectFilled(min, max,
            IM_COL32(0, 0, 0, static_cast<int>(fadeProgress * 255.0f)));
    }
}

//----------------------------------------------------------------------------
//! シェーダー、プレイヤーのモデルと歩きのクリップ、ギルドの室内のモデルを読み込む
//----------------------------------------------------------------------------
void TitleScene::init()
{
    DebugUI::SetCursorVisible(true);
    SoundManager::PlayTitleBgm();

    auto shader = std::make_unique<CShader>();
    shader->Create("shader/vertexLightingVS.hlsl", "shader/vertexLightingPS.hlsl");
    ShaderManager::Register<CShader>("Shader3D", std::move(shader));

    // 登録済みの名前は登録し直されない (ResourceManager::Register) ため、ここで登録したシェーダーが本編でも使われる
    // GameScene と必ず同じシェーダーにする。違うシェーダーにすると、タイトルから始めたときだけ本編の見た目が変わる
    auto skinShader = std::make_unique<CShader>();
    skinShader->Create("shader/vertexLightingOneSkinVSHybrid.hlsl", "shader/vertexLightingSkinPS.hlsl");
    ShaderManager::Register<CShader>("Shader3DSkin", std::move(skinShader));

    LogStartup("title: shaders done");
    m_camera.Init();
    m_camera.SetPosition(Vector3(10.0f, 24.0f, -66.0f));
    m_camera.SetLookat(Vector3(3.0f, 16.0f, 10.0f));

    m_playerAnimationMesh = std::make_unique<CAnimationMesh>();
    m_playerAnimationMesh->Load("assets/model/SwordShieldPack/runtime/SwordShieldPack_Player.glb",
        "assets/model/SwordShieldPack/runtime/");
    LogStartup("title: player mesh loaded");
    m_playerAnimator.Initialize(*m_playerAnimationMesh);
    m_playerBoneComb.Create();

    // キャラクターに付属する歩きのクリップを使う
    // モデルのパックには別名の候補もあるため、読み込みに失敗したら2つ目を試す
    bool walkLoaded = m_playerAnimationData.LoadAnimation(
        "assets/motion/sword and shield walk.fbx", "walk");
    if (!walkLoaded)
    {
        walkLoaded = m_playerAnimationData.LoadAnimation(
            "assets/motion/sword and shield walk (2).fbx", "walk");
    }
    if (walkLoaded)
        m_playerWalkAnimation = m_playerAnimationData.GetAnimation("walk", 0);

    LogStartup("title: walk clip loaded");
    m_playerSrt.scale = Vector3(18.0f, 18.0f, 18.0f);
    m_playerSrt.pos = Vector3(20.0f, 0.75f, 5.0f);
    m_playerSrt.rot.y = 0.46f;
    // 最初は剣をプレイヤーの脇へ下げておく
    // START の後で剣を納める動きを見せ、出ていくときに剣を抜いた状態へ戻す
    m_playerAnimator.UpdateTitleContractPose(
        *m_playerAnimationMesh,
        m_playerBoneComb,
        0.0f,
        0.0f,
        0.0f);

    m_guildFloor.Load(std::string(kGuildAssetDirectory) + "floor_wood_large_dark.gltf.glb", kGuildAssetDirectory);
    m_guildFloorRenderer.Init(m_guildFloor);
    m_guildBackWall.Load(std::string(kGuildAssetDirectory) + "wall_archedwindow_open.gltf.glb", kGuildAssetDirectory);
    m_guildBackWallRenderer.Init(m_guildBackWall);
    m_guildSideWall.Load(std::string(kGuildAssetDirectory) + "wall_corner.gltf.glb", kGuildAssetDirectory);
    m_guildSideWallRenderer.Init(m_guildSideWall);
    m_guildDoorway.Load(std::string(kGuildAssetDirectory) + "wall_doorway.glb", kGuildAssetDirectory);
    m_guildDoorwayRenderer.Init(m_guildDoorway);
    m_guildTable.Load(std::string(kGuildAssetDirectory) + "table_long_tablecloth_decorated_A.gltf.glb", kGuildAssetDirectory);
    m_guildTableRenderer.Init(m_guildTable);
    m_guildChair.Load(std::string(kGuildAssetDirectory) + "chair.gltf.glb", kGuildAssetDirectory);
    m_guildChairRenderer.Init(m_guildChair);
    m_guildBanner.Load(std::string(kGuildAssetDirectory) + "banner_red.gltf.glb", kGuildAssetDirectory);
    m_guildBannerRenderer.Init(m_guildBanner);
    m_guildTorch.Load(std::string(kGuildAssetDirectory) + "torch_mounted.gltf.glb", kGuildAssetDirectory);
    m_guildTorchRenderer.Init(m_guildTorch);
    m_guildBarrel.Load(std::string(kGuildAssetDirectory) + "barrel_large.gltf.glb", kGuildAssetDirectory);
    m_guildBarrelRenderer.Init(m_guildBarrel);
    m_guildShelf.Load(std::string(kGuildAssetDirectory) + "shelf_large.gltf.glb", kGuildAssetDirectory);
    m_guildShelfRenderer.Init(m_guildShelf);
    m_guildChest.Load(std::string(kGuildAssetDirectory) + "chest.glb", kGuildAssetDirectory);
    m_guildChestRenderer.Init(m_guildChest);

    LogStartup("title: guild props loaded");
    // タイトルを見せている間に、戦う敵のモデルを裏で読み込んでおく
    // START を押してから飛来の場面が出るまでの黒い画面が、Wyvern の読み込み（Debug 版で約3.6秒）の分だけ短くなる
    EnemyPreload::StartForNextBattle();
    DebugUI::SetVisible(false);
}

//----------------------------------------------------------------------------
//! プレイヤーのモデルを解放し、デバッグ表示を戻す
//----------------------------------------------------------------------------
void TitleScene::dispose()
{
    m_playerAnimationMesh.reset();
    m_playerWalkAnimation = nullptr;
    m_camera.Dispose();
    DebugUI::SetVisible(true);
}
