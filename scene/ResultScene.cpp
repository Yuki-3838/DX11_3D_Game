//----------------------------------------------------------------------------
//! @file   ResultScene.cpp
//! @brief  リザルト画面のシーンの入力処理と描画
//----------------------------------------------------------------------------
#include "ResultScene.h"

#include "../Application.h"
#include "../system/DebugUI.h"
#include "../system/GameFlow.h"
#include "../system/Inputmanager.h"
#include "../system/GameInput.h"
#include "../system/SoundManager.h"
#include "../system/imgui/imgui.h"
#include <dinput.h>
#include "../system/EnemyPreload.h"

//----------------------------------------------------------------------------
//! 決定の入力でリトライを決め、戻るの入力でタイトル画面への切り替えを要求する
//----------------------------------------------------------------------------
void ResultScene::update(uint64_t deltatime)
{
    // 調整と撮影の実行ではボタンを押さずに一連の流れを通すため、1秒たったら自動でリトライする
    m_elapsedSeconds += static_cast<float>(deltatime) / 1000000.0f;
    if (GameFlow::autoStart && m_elapsedSeconds > 1.0f)
        m_retrying = true;
    // リトライでは、飛来の場面 (ローディング画面) を流してからゲームシーンへ入る
    if (m_retrying)
    {
        GameFlow::RequestFlightIntro();
        GameFlow::RequestScene("GameScene");
        return;
    }
    // GameAction::Confirm はキーボードの Enter と Space、ゲームパッドの A と Start に対応する
    // GameAction::Back はキーボードの Esc とゲームパッドの B に対応する
    const GameInput& input = GameInput::Get();
    if (input.IsTriggered(GameAction::Confirm))
    {
        m_retrying = true;
    }
    else if (input.IsTriggered(GameAction::Back))
    {
        GameFlow::RequestScene("TitleScene");
    }
}

//----------------------------------------------------------------------------
//! 勝敗とリトライの操作を案内するウィンドウを描く。リトライが決まった後は画面全体を黒で覆う
//----------------------------------------------------------------------------
void ResultScene::draw(uint64_t)
{
    // シーンが切り替わって飛来の場面が出るまでの間、リザルトのウィンドウを見せないよう画面全体を黒で覆う
    if (m_retrying)
    {
        ImGuiViewport* viewport = ImGui::GetMainViewport();
        ImGui::GetForegroundDrawList(viewport)->AddRectFilled(
            viewport->WorkPos,
            ImVec2(viewport->WorkPos.x + viewport->WorkSize.x, viewport->WorkPos.y + viewport->WorkSize.y),
            IM_COL32(0, 0, 0, 255));
        return;
    }
    ImGui::SetNextWindowPos(
        ImVec2(Application::GetWidth() * 0.5f, Application::GetHeight() * 0.5f),
        ImGuiCond_Always,
        ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(420.0f, 230.0f), ImGuiCond_Always);

    if (ImGui::Begin("Hunt Result", nullptr,
        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse))
    {
        const bool victory = GameFlow::GetResult() == GameFlow::Result::Victory;
        ImGui::Spacing();
        ImGui::SetWindowFontScale(1.8f);
        ImGui::TextWrapped(victory ? "HUNT COMPLETE" : "HUNT FAILED");
        ImGui::SetWindowFontScale(1.0f);
        ImGui::Spacing();
        ImGui::TextWrapped(victory ? "ドラゴンを討伐した！" : "力尽きてしまった……");
        ImGui::Spacing();
        if (ImGui::Button("RETRY", ImVec2(-1.0f, 48.0f)))
        {
            m_retrying = true;
        }
        ImGui::Spacing();
        // ゲームパッドがつながっている場合は、案内にゲームパッドのボタン名を表示する
        const GameInput& input = GameInput::Get();
        if (input.GetDisplayDevice() == InputDevice::Gamepad)
            ImGui::Text("%s: リトライ   %s: タイトルへ",
                input.GetButtonLabel(GameAction::Confirm), input.GetButtonLabel(GameAction::Back));
        else
            ImGui::Text("Enter / Space: リトライ   Esc: タイトルへ");
    }
    ImGui::End();
}

//----------------------------------------------------------------------------
//! 戦闘中のデバッグ表示を隠してマウスカーソルを表示し、次の戦いの敵のモデルの先読みを始める
//----------------------------------------------------------------------------
void ResultScene::init()
{
    // リザルト画面はマウスでも操作できるようにするため、戦闘中のデバッグ表示を隠してカーソルを表示する
    DebugUI::SetVisible(false);
    DebugUI::SetCursorVisible(true);
    SoundManager::StopBgm();
    // リザルトを表示している間に次の戦いの敵のモデルを読み始め、リトライ後の黒い画面の時間を短くする
    EnemyPreload::StartForNextBattle();
}

//----------------------------------------------------------------------------
//! 解放するリソースがないため何もしない
//----------------------------------------------------------------------------
void ResultScene::dispose() {}
