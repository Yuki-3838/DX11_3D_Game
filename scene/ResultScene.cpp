//----------------------------------------------------------------------------
//! @file   ResultScene.cpp
//! @brief  リザルト画面のシーンの、判を押す演出、メニュー、描画
//----------------------------------------------------------------------------
#include "ResultScene.h"

#include "../system/DebugUI.h"
#include "../system/EnemyPreload.h"
#include "../system/GameFlow.h"
#include "../system/QuestMenu.h"
#include "../system/SoundManager.h"
#include "../system/imgui/imgui.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace
{
    //============================================================================
    //! @name 演出の時刻（シーンの開始からの秒）
    //============================================================================
    //!@{

    constexpr float FADE_IN_SECONDS = 0.6f;    //!< 黒から明るくなるまでの時間
    constexpr float RAISE_START = 0.15f;       //!< 依頼書が画面の下から上がり始める
    constexpr float RAISE_END = 0.95f;         //!< 依頼書が止まる
    constexpr float STAMP_TIME = 1.35f;        //!< 結果の判が押される
    constexpr float MENU_START = 1.75f;        //!< メニューが出始める
    constexpr float LEAVE_SECONDS = 0.55f;     //!< 項目を決定してから真っ暗になるまでの時間

    //!@}
    //============================================================================
    //! @name カメラと依頼書の配置
    //============================================================================
    //!@{

    const Vector3 CAMERA_POSITION(-0.6f, 17.6f, -2.0f);    //!< カメラの位置。タイトル画面で掲示板へ寄った後と同じ
    const Vector3 CAMERA_LOOKAT(-0.6f, 18.2f, 25.0f);      //!< カメラの注視点
    constexpr float HELD_DISTANCE = 8.0f;                  //!< 目の前に持った依頼書までの距離

    //! 目の前に持った依頼書の明るさ。手元の明かりで照らした色
    const Color HELD_BRIGHTNESS(1.10f, 1.00f, 0.86f, 1.0f);

    //!@}

    //! メニューの項目の文字。MenuItem の順に並べる
    constexpr const char* MENU_LABELS[] = { "もう一度挑む", "ギルドへ戻る" };

    //----------------------------------------------------------------------------
    //! 秒を「3分42秒」の形の文字にする
    //! @param  [in] seconds 秒
    //! @return 分と秒の文字。1分に満たない場合は秒だけ
    //----------------------------------------------------------------------------
    std::wstring FormatHuntTime(float seconds)
    {
        const int total = std::max(0, static_cast<int>(seconds + 0.5f));
        const int minutes = total / 60;
        const int rest = total % 60;
        if (minutes == 0)
            return std::to_wstring(rest) + L"秒";
        return std::to_wstring(minutes) + L"分" + std::to_wstring(rest) + L"秒";
    }
}    // namespace

//----------------------------------------------------------------------------
//! 0〜1 に切り詰めた値を、両端で変化が緩やかになる3次式で 0〜1 へ変換する
//----------------------------------------------------------------------------
float ResultScene::SmoothStep(float value)
{
    const float t = std::clamp(value, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

//----------------------------------------------------------------------------
//! 選んだ項目を実行する
//----------------------------------------------------------------------------
void ResultScene::Decide(MenuItem item)
{
    m_decided = item;
    m_leaving = true;
    m_leaveSeconds = 0.0f;
}

//----------------------------------------------------------------------------
//! 判を押す演出を進め、メニューの選択と決定を受け付ける
//----------------------------------------------------------------------------
void ResultScene::update(uint64_t deltatime)
{
    const float deltaSeconds = std::min(static_cast<float>(deltatime) / 1000000.0f, 0.1f);
    m_timeSeconds += deltaSeconds;
    m_shakeSeconds = std::max(0.0f, m_shakeSeconds - deltaSeconds);
    m_board.Update(deltaSeconds);

    if (!m_stampPlayed && m_timeSeconds >= STAMP_TIME)
    {
        SoundManager::PlayStamp();
        m_stampPlayed = true;
        m_shakeSeconds = 0.18f;
    }

    // 判を押した瞬間に、手で押した衝撃として少しだけ揺らす
    Vector3 shake(0.0f, 0.0f, 0.0f);
    if (m_shakeSeconds > 0.0f)
    {
        const float strength = m_shakeSeconds / 0.18f * 0.12f;
        shake = Vector3(std::sin(m_timeSeconds * 90.0f) * strength, std::cos(m_timeSeconds * 77.0f) * strength, 0.0f);
    }
    const Vector3 sway(std::sin(m_timeSeconds * 0.31f) * 0.15f, std::sin(m_timeSeconds * 0.23f) * 0.10f, 0.0f);
    m_camera.SetPosition(CAMERA_POSITION + sway + shake);
    m_camera.SetLookat(CAMERA_LOOKAT + sway + shake);

    if (m_leaving)
    {
        m_leaveSeconds += deltaSeconds;
        if (m_leaveSeconds < LEAVE_SECONDS)
            return;
        if (m_decided == MenuItem::Retry)
        {
            // もう一度挑む場合は、飛来の場面 (ローディング画面) を流してからゲームシーンへ入る
            GameFlow::RequestFlightIntro();
            GameFlow::RequestScene("GameScene");
        }
        else
        {
            GameFlow::RequestScene("TitleScene");
        }
        return;
    }

    // 調整と撮影の実行ではボタンを押さずに一連の流れを通すため、メニューが出た後で自動でもう一度挑む
    if (GameFlow::autoStart && m_timeSeconds > MENU_START + 1.5f)
    {
        Decide(MenuItem::Retry);
        return;
    }
    if (m_timeSeconds < MENU_START)
        return;
    if (GameInput::Get().IsTriggered(GameAction::Back))
    {
        Decide(MenuItem::Title);
        return;
    }
    if (QuestMenu::HandleInput(m_selected, static_cast<int>(MenuItem::Count), m_previousMoveY, m_itemRects.data()))
        Decide(static_cast<MenuItem>(m_selected));
}

//----------------------------------------------------------------------------
//! 部屋と掲示板、手に持った依頼書と判、メニューを描く
//----------------------------------------------------------------------------
void ResultScene::draw(uint64_t)
{
    m_camera.Draw();
    // 中央の依頼書は手に持っているため、掲示板にはその依頼書を留めていた画鋲も描かない
    m_board.DrawRoom(false);

    // 依頼書は画面の左寄りに持ち、右にメニューを出す。画面の下から持ち上げて見せる
    const float raise = SmoothStep((m_timeSeconds - RAISE_START) / (RAISE_END - RAISE_START));
    const Vector2 offset(-1.9f, -0.18f - (1.0f - raise) * 6.5f);
    const float roll = -0.05f + (1.0f - raise) * 0.18f;
    const GuildQuestBoard::SheetPose pose = GuildQuestBoard::HeldSheetPose(m_camera, HELD_DISTANCE, offset, roll);
    m_board.DrawMainSheet(pose, HELD_BRIGHTNESS);
    if (m_timeSeconds >= STAMP_TIME)
    {
        // 判は大きく浮いた位置から一気に紙へ押し付ける
        const float press = SmoothStep((m_timeSeconds - STAMP_TIME) / 0.09f);
        const float scale = 1.0f + 0.55f * (1.0f - press);
        const GuildQuestBoard::Stamp stamp = m_victory ? GuildQuestBoard::Stamp::Cleared : GuildQuestBoard::Stamp::Failed;
        m_board.DrawStamp(stamp, pose, scale, press, HELD_BRIGHTNESS);
    }
    // 松明の炎は光を足すだけの面のため、不透明な物を全て描いた後に描く
    m_board.DrawFlames(m_camera);

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* drawList = ImGui::GetForegroundDrawList(viewport);
    m_board.DrawAtmosphere(m_camera, drawList);

    const float menuAlpha = SmoothStep((m_timeSeconds - MENU_START) / 0.5f) *
        (m_leaving ? 1.0f - SmoothStep(m_leaveSeconds / 0.25f) : 1.0f);
    if (menuAlpha > 0.0f)
    {
        // 手に持った依頼書と右の依頼書の間の、何も貼っていない板の上に出す
        const ImVec2 origin(viewport->Pos.x + viewport->Size.x * 0.555f, viewport->Pos.y + viewport->Size.y * 0.47f);
        QuestMenu::Draw(drawList, origin, MENU_LABELS, static_cast<int>(MenuItem::Count), m_selected, menuAlpha,
            m_timeSeconds, m_itemRects.data());
        QuestMenu::DrawGuide(drawList, menuAlpha);
    }

    // 最初は黒から明るくし、項目を決定したら黒へ戻す
    float black = 1.0f - SmoothStep(m_timeSeconds / FADE_IN_SECONDS);
    if (m_leaving)
        black = std::max(black, SmoothStep(m_leaveSeconds / LEAVE_SECONDS));
    if (black > 0.0f)
    {
        const ImVec2 min = viewport->Pos;
        const ImVec2 max(min.x + viewport->Size.x, min.y + viewport->Size.y);
        drawList->AddRectFilled(min, max, IM_COL32(0, 0, 0, static_cast<int>(black * 255.0f)));
    }
}

//----------------------------------------------------------------------------
//! 結果と時間を書いた依頼書の画像と部屋を用意し、次の戦いの敵のモデルの先読みを始める
//----------------------------------------------------------------------------
void ResultScene::init()
{
    // リザルト画面はマウスでも操作できるようにするため、戦闘中のデバッグ表示を隠してカーソルを表示する
    DebugUI::SetVisible(false);
    DebugUI::SetCursorVisible(true);
    SoundManager::StopBgm();

    m_victory = GameFlow::GetResult() == GameFlow::Result::Victory;
    // 勝った場合は討伐にかかった時間を、負けた場合は力尽きるまで戦った時間を書き足す
    QuestPaper::SheetText sheet = GuildQuestBoard::MakeDragonQuestText();
    sheet.recordLabel = m_victory ? L"討伐時間" : L"挑んだ時間";
    sheet.recordValue = FormatHuntTime(GameFlow::GetHuntSeconds());
    m_board.Init(sheet);

    m_camera.Init();
    m_camera.SetPosition(CAMERA_POSITION);
    m_camera.SetLookat(CAMERA_LOOKAT);
    m_timeSeconds = 0.0f;
    m_stampPlayed = false;
    m_selected = 0;
    m_previousMoveY = 0.0f;
    m_leaving = false;

    // リザルトを表示している間に次の戦いの敵のモデルを読み始め、もう一度挑んだ後の黒い画面の時間を短くする
    EnemyPreload::StartForNextBattle();
}

//----------------------------------------------------------------------------
//! 掲示板の画像とモデルを解放する
//----------------------------------------------------------------------------
void ResultScene::dispose()
{
    m_board.Dispose();
    m_camera.Dispose();
}
