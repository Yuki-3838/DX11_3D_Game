//----------------------------------------------------------------------------
//! @file  TitleScene.cpp
//! @brief タイトル画面のシーンの、メニュー、騎士が依頼書を取って出ていく演出、描画、読み込み
//----------------------------------------------------------------------------
#include "TitleScene.h"

#include "../system/DebugUI.h"
#include "../system/EnemyPreload.h"
#include "../system/GameFlow.h"
#include "../system/GameInput.h"
#include "../system/QuestMenu.h"
#include "../system/SoundManager.h"
#include "../system/StartupLog.h"
#include "../system/imgui/imgui.h"

#include <algorithm>
#include <cmath>
#include <Windows.h>

namespace
{
    //============================================================================
    //! @name 騎士が依頼書を取って出ていく演出の時刻（演出の開始からの秒）
    //============================================================================
    //!@{

    constexpr float APPROACH_END = 1.30f;     //!< カメラが騎士の目の位置まで寄り終わる
    constexpr float REACH_START = 1.35f;      //!< 左手を依頼書へ伸ばし始める
    constexpr float GRAB_TIME = 2.25f;        //!< 依頼書をつかんで掲示板からはがす
    constexpr float GRIP_SECONDS = 0.25f;     //!< 依頼書をつかむ前に、指を曲げて握りきるまでの時間
    constexpr float READ_START = 2.35f;       //!< 依頼書を目の前へ持ってき始める
    constexpr float READ_END = 3.15f;         //!< 依頼書が目の前で止まる
    constexpr float ROLL_REACH_START = 3.85f; //!< 右手を依頼書の右の端へ伸ばし始める
    constexpr float ROLL_START = 4.05f;       //!< 依頼書を右の端から巻き始める
    constexpr float ROLL_END = 4.85f;         //!< 依頼書を左手の所まで巻ききる
    constexpr float ROLL_RELEASE = 5.10f;     //!< 巻いた依頼書から右手を離し終わる
    constexpr float PULL_START = 3.75f;       //!< カメラが騎士の後ろへ引き始める。読み終えた紙を少し見せてから引き、巻く手元は肩の後ろから見せる
    constexpr float PULL_END = 5.90f;         //!< カメラが騎士の後ろへ引き終わる
    constexpr float LOWER_START = 4.95f;      //!< 巻いた依頼書を持った手を下ろし始める
    constexpr float LOWER_END = 5.90f;        //!< 手を下ろし終わる
    constexpr float WALK_START = 5.60f;       //!< 扉へ向かって歩き始める
    constexpr float WALK_LIMIT = 15.0f;       //!< 扉を出られなかった場合でも、この時刻で画面を白くする
    constexpr float EXIT_SECONDS = 1.0f;      //!< 画面を白くし始めてから真っ白になるまでの時間
    constexpr float SKIP_AFTER = 0.6f;        //!< 演出を飛ばす入力を受け付け始める時刻

    //!@}
    //============================================================================
    //! @name 騎士のモデルが無い場合の、依頼書が飛んでくる演出の時刻（演出の開始からの秒）
    //============================================================================
    //!@{

    constexpr float PEEL_START = 0.25f;       //!< 画鋲が外れ、依頼書の下の端が手前へめくれ始める
    constexpr float PEEL_END = 0.60f;         //!< 依頼書のめくれが止まる
    constexpr float FLY_START = 0.45f;        //!< 依頼書が目の前へ動き始める
    constexpr float FLY_END = 1.35f;          //!< 依頼書が目の前で止まる
    constexpr float STAMP_TIME = 1.65f;       //!< 受注の判が押される
    constexpr float FADE_START = 2.75f;       //!< 画面と曲を暗く小さくし始める
    constexpr float FADE_SECONDS = 0.70f;     //!< 暗くし始めてから真っ暗になるまでの時間

    //!@}
    //============================================================================
    //! @name 配置
    //============================================================================
    //!@{

    const Vector3 IDLE_CAMERA_POSITION(0.0f, 16.5f, -17.0f);    //!< メニューを出している間のカメラの位置
    const Vector3 IDLE_CAMERA_LOOKAT(0.0f, 19.5f, 25.0f);       //!< メニューを出している間のカメラの注視点
    const Vector3 NEAR_CAMERA_POSITION(-0.6f, 17.6f, -2.0f);    //!< 依頼書が飛んでくる演出で、掲示板へ寄った後のカメラの位置
    const Vector3 NEAR_CAMERA_LOOKAT(-0.6f, 18.2f, 25.0f);      //!< 依頼書が飛んでくる演出で、掲示板へ寄った後の注視点

    //! 騎士が依頼書を取るときに立つ位置。掲示板の少し右に立ち、左手で中央の依頼書を取る
    const Vector3 KNIGHT_SPOT(1.8f, 0.0f, 18.2f);

    constexpr float DOOR_FRONT = 9.0f;        //!< 扉をくぐる前に向きを揃える位置の、左の壁からの距離
    constexpr float PUSH_DISTANCE = 6.5f;     //!< 足元が左の壁からこの距離まで来たら、右手で扉を押し始める
    constexpr float PUSH_DELAY = 0.35f;       //!< 右手を伸ばし始めてから扉が動き始めるまでの時間（秒）
    constexpr float DOOR_OPEN_SECONDS = 0.8f; //!< 扉が動き始めてから開ききるまでの時間（秒）
    constexpr float DOOR_KEEP_OUT = 3.0f;     //!< 扉がほぼ開くまで足元を止めておく、左の壁からの距離。体の前の面が扉に届かない距離
    constexpr float PUSH_HEIGHT = 11.0f;      //!< 扉を押す手の、床からの高さ
    constexpr float PUSH_FROM_HINGE = 9.0f;   //!< 扉を押す手の、蝶番の辺からの距離。騎士の右手の前に来る、蝶番と反対の端寄り

    constexpr float HOLD_HEIGHT = 8.6f;       //!< 依頼書を提げて歩くときの左手の、床からの高さ
    constexpr float HOLD_FORWARD = 1.2f;      //!< 依頼書を提げて歩くときの左手の、足元からの前への距離
    constexpr float HOLD_SIDE = 4.3f;         //!< 依頼書を提げて歩くときの左手の、体の中心から左への距離。拳に通した筒の後ろの端が、腿と腰の布に埋まらない所
    constexpr float CARRY_TILT = 0.35f;       //!< 提げて歩くときの依頼書の筒の上の端を、拳の穴の前後のどちらへ向けるかを決める向きの、前へ1進むごとに下がる量
    constexpr float ROLL_HAND_FRONT = 0.75f;  //!< 依頼書を巻く右手の、筒の軸から紙の表の側への距離。手の厚みで紙の面に埋まらない距離

    //! 扉を出た先の、騎士が歩いて向かう位置
    const Vector3 OUTSIDE_TARGET = GuildQuestBoard::GetDoorwayPosition() + Vector3(-16.0f, 0.0f, 0.0f);

    constexpr float HELD_DISTANCE = 8.0f;     //!< 依頼書が飛んでくる演出で、目の前に持った依頼書までの距離
    constexpr float READING_DISTANCE = 4.0f;  //!< 騎士が依頼書を読むときの、目から依頼書までの前後の距離
    constexpr float READING_LOOK_UP = 0.3f;   //!< 依頼書を読むときの注視点の、依頼書の中心からの高さ。題字と本文が画面に入る高さ

    //! 目の前に持った依頼書の明るさ。手元の明かりで照らした色
    const Color HELD_BRIGHTNESS(1.10f, 1.00f, 0.86f, 1.0f);

    //!@}

    //! メニューの項目の文字。MenuItem の順に並べる
    constexpr const char* MENU_LABELS[] = { "依頼を受ける", "ゲームを終了する" };

    //----------------------------------------------------------------------------
    //! 2点の間を線形に補間する
    //! @param  [in] from   amount が 0 のときの位置
    //! @param  [in] to     amount が 1 のときの位置
    //! @param  [in] amount 補間の割合
    //! @return 補間した位置
    //----------------------------------------------------------------------------
    Vector3 Lerp(const Vector3& from, const Vector3& to, float amount)
    {
        return from + (to - from) * amount;
    }

    //----------------------------------------------------------------------------
    //! 依頼書の裏の面が向く向きから、依頼書の向きを作る
    //! @param  [in] back 依頼書の裏の面が向く向き。表の面はその反対を向く
    //! @param  [in] roll 裏の面の向きを軸にした傾き（ラジアン）
    //! @return 依頼書の向き。ローカルの Y は上へ向ける
    //----------------------------------------------------------------------------
    Quaternion SheetFacing(Vector3 back, float roll)
    {
        back.Normalize();
        Vector3 right = Vector3(0.0f, 1.0f, 0.0f).Cross(back);
        right.Normalize();
        const Vector3 up = back.Cross(right);
        Matrix4x4 basis = Matrix4x4::Identity;
        basis._11 = right.x; basis._12 = right.y; basis._13 = right.z;
        basis._21 = up.x;    basis._22 = up.y;    basis._23 = up.z;
        basis._31 = back.x;  basis._32 = back.y;  basis._33 = back.z;
        return Quaternion::CreateFromRotationMatrix(Matrix4x4::CreateRotationZ(roll) * basis);
    }

    //----------------------------------------------------------------------------
    //! 依頼書の上の端が向く向きと、裏の面が向く向きから、依頼書の向きを作る
    //! @param  [in] up   依頼書のローカルの Y が向く向き
    //! @param  [in] back 依頼書の裏の面が向くおおよその向き。up と直角になるように直して使う
    //! @return 依頼書の向き
    //----------------------------------------------------------------------------
    Quaternion SheetAxes(Vector3 up, Vector3 back)
    {
        up.Normalize();
        back -= up * back.Dot(up);
        back.Normalize();
        const Vector3 right = up.Cross(back);
        Matrix4x4 basis = Matrix4x4::Identity;
        basis._11 = right.x; basis._12 = right.y; basis._13 = right.z;
        basis._21 = up.x;    basis._22 = up.y;    basis._23 = up.z;
        basis._31 = back.x;  basis._32 = back.y;  basis._33 = back.z;
        return Quaternion::CreateFromRotationMatrix(basis);
    }

    //----------------------------------------------------------------------------
    //! 角度の差を -PI〜PI に収める
    //! @param  [in] angle 角度の差（ラジアン）
    //! @return -PI〜PI の角度の差
    //----------------------------------------------------------------------------
    float WrapAngle(float angle)
    {
        return std::remainder(angle, 2.0f * PI);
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
//! 依頼書をつかむ点を返す
//----------------------------------------------------------------------------
Vector3 TitleScene::GrabPointOnSheet(float roll) const
{
    // 左の端の少し上を握る。左手で取るため、指の付け根が紙の左の端に掛かる位置にする
    // 巻いた筒が左手まで来る頃には、拳の中心に筒の軸が通るように、つかむ点を筒の軸の中ほどへ移す
    const Vector2 size = m_board.GetMainSheetSize();
    const Vector3 edge(-size.x * 0.47f, size.y * 0.12f, 0.0f);
    const Vector3 axis = GuildQuestBoard::GetRollAxisOnSheet(1.0f);
    return Lerp(edge, axis, SmoothStep((roll - 0.7f) / 0.3f));
}

//----------------------------------------------------------------------------
//! 騎士が依頼書を右の端から巻いた割合を返す
//----------------------------------------------------------------------------
float TitleScene::SheetRoll() const
{
    if (!m_starting || !m_useKnight)
        return 0.0f;
    return SmoothStep((m_startSeconds - ROLL_START) / (ROLL_END - ROLL_START));
}

//----------------------------------------------------------------------------
//! 騎士の目の前で依頼書を読む位置と向きを返す
//----------------------------------------------------------------------------
GuildQuestBoard::SheetPose TitleScene::ReadingSheetPose() const
{
    const Vector3 eye = m_knight.GetEyePosition();
    const Vector3 forward = m_knight.GetForward();
    const Vector3 right(forward.z, 0.0f, -forward.x);
    GuildQuestBoard::SheetPose pose;
    // 掲示板より手前の、腕を軽く曲げて届く距離で、目の高さより下に持つ。左手で左の端を持つため、紙は少し右へ寄る
    pose.position = eye + forward * READING_DISTANCE + Vector3(0.0f, -1.2f, 0.0f) + right * 0.4f;
    pose.rotation = SheetFacing(pose.position - eye, -0.05f);
    return pose;
}

//----------------------------------------------------------------------------
//! 依頼書の位置と向きを求める
//----------------------------------------------------------------------------
GuildQuestBoard::SheetPose TitleScene::CurrentSheetPose(Color& brightness) const
{
    const GuildQuestBoard::SheetPose pinned = m_board.GetPinnedMainSheetPose();
    brightness = m_board.LightAt(pinned.position);
    if (!m_starting)
        return pinned;

    if (m_useKnight)
    {
        if (m_startSeconds < GRAB_TIME)
            return pinned;
        // つかんだ後は、つかんだ点が左手の位置に来るように置く
        const GuildQuestBoard::SheetPose reading = ReadingSheetPose();
        const float read = SmoothStep((m_startSeconds - READ_START) / (READ_END - READ_START));
        const float lower = SmoothStep((m_startSeconds - LOWER_START) / (LOWER_END - LOWER_START));
        // 巻いた後に手を下ろすと、筒を握った拳の穴に通して提げる。筒の向きは拳の穴の向きに合わせ、筒が手の甲や指を突き抜けないようにする
        // 穴の向きの前後のどちらへ筒の上の端を向けるかは、前へ少し下げた向きに近い方を選び、手を下ろす間に裏返らないようにする
        const Vector3 forward = m_knight.GetForward();
        const Vector3 right(forward.z, 0.0f, -forward.x);
        Vector3 gripCenter, gripAxis;
        m_knight.GetLeftGrip(gripCenter, gripAxis);
        if (gripAxis.Dot(forward - Vector3(0.0f, CARRY_TILT, 0.0f)) < 0.0f)
            gripAxis = -gripAxis;
        const Quaternion carried = SheetAxes(gripAxis, right);
        GuildQuestBoard::SheetPose pose;
        pose.rotation = Quaternion::Slerp(Quaternion::Slerp(pinned.rotation, reading.rotation, read), carried, lower);
        const Vector3 anchor = Vector3::Lerp(m_knight.GetLeftHandPosition(), gripCenter, lower);
        pose.position = anchor - Vector3::Transform(GrabPointOnSheet(SheetRoll()), pose.rotation);
        brightness = Color::Lerp(m_board.LightAt(pose.position), HELD_BRIGHTNESS, read * (1.0f - lower));
        return pose;
    }

    // 騎士のモデルが無い場合は、画鋲が外れると上の端を軸にして下の端が手前へめくれ、目の前まで飛んでくる
    const float height = m_board.GetMainSheetSize().y;
    const float peelAngle = 0.42f * SmoothStep((m_startSeconds - PEEL_START) / (PEEL_END - PEEL_START));
    const Quaternion peel = Quaternion::CreateFromAxisAngle(Vector3(1.0f, 0.0f, 0.0f), peelAngle);
    GuildQuestBoard::SheetPose peeled;
    peeled.rotation = peel * pinned.rotation;
    const Vector3 hinge = pinned.position + Vector3::Transform(Vector3(0.0f, height * 0.5f, 0.0f), pinned.rotation);
    peeled.position = hinge + Vector3::Transform(Vector3(0.0f, -height * 0.5f, 0.0f), peeled.rotation);

    const float fly = SmoothStep((m_startSeconds - FLY_START) / (FLY_END - FLY_START));
    if (fly <= 0.0f)
        return peeled;
    const GuildQuestBoard::SheetPose held = GuildQuestBoard::HeldSheetPose(m_camera, HELD_DISTANCE, Vector2(0.0f, -0.24f), -0.04f);
    GuildQuestBoard::SheetPose pose;
    pose.rotation = Quaternion::Slerp(peeled.rotation, held.rotation, fly);
    // まっすぐ飛ばさず、少し上へ持ち上げてから手元へ下ろす
    pose.position = Lerp(peeled.position, held.position, fly) + Vector3(0.0f, std::sin(fly * PI) * 0.95f, 0.0f);
    brightness = Color::Lerp(brightness, HELD_BRIGHTNESS, fly);
    return pose;
}

//----------------------------------------------------------------------------
//! 騎士の位置と姿勢、扉の開き具合を進める
//----------------------------------------------------------------------------
void TitleScene::UpdateKnight(float deltaSeconds)
{
    const float t = m_startSeconds;
    if (t >= WALK_START)
    {
        // まず扉の正面の位置まで歩き、そこから扉に向かってまっすぐくぐる。斜めに近づくと扉の脇の壁に体が埋まるため
        // 向きを変える速さには上限を付け、その場で急に回らないようにする
        const Vector3 doorway = GuildQuestBoard::GetDoorwayPosition();
        const Vector3 doorFront = doorway + Vector3(DOOR_FRONT, 0.0f, 0.0f);
        const Vector3 target = (m_knightFeet.x > doorFront.x + 1.0f) ? doorFront : OUTSIDE_TARGET;
        const Vector3 toTarget = target - m_knightFeet;
        const float targetYaw = std::atan2(toTarget.x, toTarget.z);
        const float turn = std::clamp(WrapAngle(targetYaw - m_knightYaw), -2.2f * deltaSeconds, 2.2f * deltaSeconds);
        m_knightYaw += turn;

        // 扉の手前まで来たら右手を扉へ伸ばし、手が届いてから扉が外へ開き始める
        const float gap = m_knightFeet.x - doorway.x;
        if (m_pushSeconds < 0.0f && gap < PUSH_DISTANCE)
            m_pushSeconds = 0.0f;
        if (m_pushSeconds >= 0.0f)
            m_pushSeconds += deltaSeconds;
        m_doorOpen = m_pushSeconds < 0.0f ? 0.0f : std::clamp((m_pushSeconds - PUSH_DELAY) / DOOR_OPEN_SECONDS, 0.0f, 1.0f);

        // 扉がほぼ開くまでは、扉の手前の止まる位置へ近づくほど歩みを緩めて立ち止まる
        // 歩きの割合は実際に進む速さと同じ値にして、止まっている間に歩きの足踏みが続かないようにする
        float walkTarget = 1.0f;
        if (m_doorOpen < 0.9f)
            walkTarget = std::clamp((gap - DOOR_KEEP_OUT) / 3.0f, 0.0f, 1.0f);
        const float rise = deltaSeconds * 1.8f;
        const float fall = deltaSeconds * 3.0f;
        m_walkBlend = std::clamp(walkTarget, m_walkBlend - fall, m_walkBlend + rise);
        const Vector3 forward(std::sin(m_knightYaw), 0.0f, std::cos(m_knightYaw));
        m_knightFeet += forward * (GuildKnight::WALK_SPEED * m_walkBlend * deltaSeconds);
        // 歩みを緩めきれなかった場合でも、開いていない扉へ体が入らないようにする
        if (m_doorOpen < 0.9f)
            m_knightFeet.x = std::max(m_knightFeet.x, doorway.x + DOOR_KEEP_OUT);
        if (m_knightFeet.x < doorway.x - 3.0f || t > WALK_LIMIT)
            BeginExit();
    }
    m_board.SetDoorOpen(SmoothStep(m_doorOpen));

    m_knight.SetPlacement(m_knightFeet, m_knightYaw);
    m_knight.UpdatePose(deltaSeconds, SmoothStep(m_walkBlend));

    // 左手を依頼書へ伸ばし、つかんだら目の前まで持ってきて読み、巻いてから左の脇へ下ろす
    // 下ろした後もクリップの腕の振りには戻さず、体の外側に手を止めて、提げた依頼書が脚や鎧に埋まらないようにする
    const float roll = SheetRoll();
    const GuildQuestBoard::SheetPose pinned = m_board.GetPinnedMainSheetPose();
    const Vector3 grab = pinned.position + Vector3::Transform(GrabPointOnSheet(0.0f), pinned.rotation) + Vector3(0.0f, 0.0f, -0.25f);
    const GuildQuestBoard::SheetPose reading = ReadingSheetPose();
    const Vector3 readingHand = reading.position + Vector3::Transform(GrabPointOnSheet(roll), reading.rotation);
    const Vector3 forward = m_knight.GetForward();
    const Vector3 right(forward.z, 0.0f, -forward.x);
    const Vector3 holdHand = m_knightFeet + Vector3(0.0f, HOLD_HEIGHT, 0.0f) + forward * HOLD_FORWARD - right * HOLD_SIDE;
    const float reach = SmoothStep((t - REACH_START) / (GRAB_TIME - REACH_START));
    const float read = SmoothStep((t - READ_START) / (READ_END - READ_START));
    const float lower = SmoothStep((t - LOWER_START) / (LOWER_END - LOWER_START));
    // 手の向き。つかんで読む間は指を上へ向け、手のひらを紙の中央の側 (右) へ向けて、紙の左の端を親指と人差し指で挟む
    // 下ろした後は指を下へ向け、手のひらを体の側へ向けて提げる。手首を下へ折った鉤のような形にならないようにする
    GuildKnight::HandAim aim;
    aim.finger = Vector3::Lerp(Vector3(0.0f, 0.85f, 0.0f) + forward * 0.45f - right * 0.1f, Vector3(0.0f, -1.0f, 0.0f) + forward * 0.3f, lower);
    aim.finger.Normalize();
    aim.palm = right;
    m_knight.ReachLeftHand(Lerp(Lerp(grab, readingHand, read), holdHand, lower), reach, aim);

    // 読み終えたら右手を紙の右の端へ添え、巻いていく筒に付いて左手の所まで動かす。巻き終えたら手を離す
    const float rollReach = SmoothStep((t - ROLL_REACH_START) / (ROLL_START - ROLL_REACH_START)) *
        (1.0f - SmoothStep((t - ROLL_END) / (ROLL_RELEASE - ROLL_END)));
    if (rollReach > 0.0f)
    {
        // 筒は紙の裏の側へ巻くため、手は筒の手前の面に添え、紙の裏へ手が入り込まないようにする
        // 左手は読む位置まで届ききらない場合があるため、読む位置ではなく、左手に合わせて置いた今の紙の位置から求める
        Color unused;
        const GuildQuestBoard::SheetPose sheet = CurrentSheetPose(unused);
        const Vector3 onRoll = GuildQuestBoard::GetRollAxisOnSheet(roll) + Vector3(0.1f, -0.4f, -ROLL_HAND_FRONT);
        const Vector3 rollHand = sheet.position + Vector3::Transform(onRoll, sheet.rotation);
        m_knight.ReachRightHand(rollHand, rollReach);
    }

    // 扉を押す間は、右手を扉の板の今の位置へ伸ばす。扉が開いていく間は手が板に付いていく
    if (m_pushSeconds >= 0.0f)
    {
        const float pushReach = SmoothStep(m_pushSeconds / PUSH_DELAY) * (1.0f - SmoothStep((m_doorOpen - 0.45f) / 0.4f));
        m_knight.ReachRightHand(m_board.GetDoorPushPoint(PUSH_HEIGHT, PUSH_FROM_HINGE), pushReach);
    }
    // 紙に指が届く直前から握り始め、はがした後は外へ出るまで握ったままにする
    // 巻いた筒を下ろしていく間に、親指を筒の外から指の上へ掛けて拳を閉じる
    m_knight.GripLeftHand(SmoothStep((t - (GRAB_TIME - GRIP_SECONDS)) / GRIP_SECONDS), lower);
}

//----------------------------------------------------------------------------
//! 経過時間に合わせてカメラの位置と注視点を決める
//----------------------------------------------------------------------------
void TitleScene::UpdateCamera(float deltaSeconds)
{
    // 待っている間は、立っている人の視線のようにゆっくり揺らす
    const Vector3 sway(std::sin(m_timeSeconds * 0.31f) * 0.45f, std::sin(m_timeSeconds * 0.23f) * 0.25f, 0.0f);
    Vector3 position = IDLE_CAMERA_POSITION + sway;
    Vector3 lookat = IDLE_CAMERA_LOOKAT + sway * 0.5f;

    if (m_starting && !m_useKnight)
    {
        const float approach = SmoothStep(m_startSeconds / 1.5f);
        position = Lerp(position, NEAR_CAMERA_POSITION, approach);
        lookat = Lerp(lookat, NEAR_CAMERA_LOOKAT, approach);
    }
    else if (m_starting)
    {
        const float t = m_startSeconds;
        const GuildQuestBoard::SheetPose pinned = m_board.GetPinnedMainSheetPose();
        const Vector3 eye = m_knight.GetEyePosition();

        // 騎士の目の位置まで寄る。歩いて近づく視線として、寄る間だけ小さく上下に揺らす
        const float approach = SmoothStep(t / APPROACH_END);
        const float bob = std::sin(t * 9.0f) * 0.22f * approach * (1.0f - approach) * 4.0f;
        // 左手は読む位置まで届ききらない場合があるため、読む位置ではなく、左手が持つ平らな紙の中心を見る。巻いていく間も注視点を動かさない
        const Vector3 heldCenter = m_knight.GetLeftHandPosition() -
            Vector3::Transform(GrabPointOnSheet(0.0f), ReadingSheetPose().rotation);
        const Vector3 readingLookat = heldCenter + Vector3(0.0f, READING_LOOK_UP, 0.0f);
        Vector3 eyeLookat = Lerp(pinned.position, readingLookat, SmoothStep((t - READ_START) / (READ_END - READ_START)));
        Vector3 firstPosition = Lerp(position, eye + Vector3(0.0f, bob, 0.0f), approach);
        Vector3 firstLookat = Lerp(lookat, eyeLookat, approach);

        // 騎士の左の肩の後ろから見るカメラ。左手に提げた依頼書が見える側から見る。歩き出した後は遅れて付いていく
        const float yaw = m_knightYaw;
        const Vector3 forward(std::sin(yaw), 0.0f, std::cos(yaw));
        const Vector3 right(forward.z, 0.0f, -forward.x);
        const Vector3 behind = GuildQuestBoard::ClampInsideRoom(
            m_knightFeet - forward * 20.0f - right * 14.0f + Vector3(0.0f, 19.0f, 0.0f), 3.0f);
        const Vector3 ahead = m_knightFeet + forward * 5.0f + right * 1.0f + Vector3(0.0f, 12.5f, 0.0f);
        if (t < PULL_END)
        {
            m_followPosition = behind;
            m_followLookat = ahead;
        }
        else
        {
            const float follow = 1.0f - std::exp(-deltaSeconds * 2.5f);
            m_followPosition = Lerp(m_followPosition, behind, follow);
            m_followLookat = Lerp(m_followLookat, ahead, follow);
        }
        const float pull = SmoothStep((t - PULL_START) / (PULL_END - PULL_START));
        // 目の位置からまっすぐ後ろへ引くと兜と体の中を通るため、先に左上へよけてから後ろへ引く
        const float aside = SmoothStep((t - PULL_START) / ((PULL_END - PULL_START) * 0.35f));
        firstPosition += (Vector3(0.0f, 3.0f, 0.0f) - right * 6.0f) * aside;
        position = Lerp(firstPosition, m_followPosition, pull);
        lookat = Lerp(firstLookat, m_followLookat, pull);
    }

    // 判を押した瞬間に、手で押した衝撃として少しだけ揺らす
    if (m_shakeSeconds > 0.0f)
    {
        const float strength = m_shakeSeconds / 0.18f * 0.12f;
        const Vector3 shake(std::sin(m_timeSeconds * 90.0f) * strength, std::cos(m_timeSeconds * 77.0f) * strength, 0.0f);
        position += shake;
        lookat += shake;
    }
    m_camera.SetPosition(position);
    m_camera.SetLookat(lookat);
}

//----------------------------------------------------------------------------
//! 選んだ項目を実行する
//----------------------------------------------------------------------------
void TitleScene::Decide(MenuItem item)
{
    if (item == MenuItem::Quit)
    {
        PostQuitMessage(0);
        return;
    }
    m_starting = true;
    m_startSeconds = 0.0f;
    m_pinSeconds = -1.0f;
    m_stampPlayed = false;
    m_exitSeconds = -1.0f;
    // 騎士のモデルが無い環境では、依頼書が飛んでくる演出にする
    m_useKnight = !m_knight.HasFailed();
    m_knightFeet = KNIGHT_SPOT;
    m_knightYaw = 0.0f;
    m_walkBlend = 0.0f;
    m_doorOpen = 0.0f;
    m_pushSeconds = -1.0f;
    m_knight.SetPlacement(m_knightFeet, m_knightYaw);
}

//----------------------------------------------------------------------------
//! 画面を白くして外へ出る終わり方を始める
//----------------------------------------------------------------------------
void TitleScene::BeginExit()
{
    if (m_exitSeconds < 0.0f)
        m_exitSeconds = m_startSeconds;
}

//----------------------------------------------------------------------------
//! メニューの選択と決定を受け付け、依頼を受ける演出を進める
//----------------------------------------------------------------------------
void TitleScene::update(uint64_t deltatime)
{
    const float deltaSeconds = std::min(static_cast<float>(deltatime) / 1000000.0f, 0.1f);
    m_timeSeconds += deltaSeconds;
    m_shakeSeconds = std::max(0.0f, m_shakeSeconds - deltaSeconds);
    m_board.Update(deltaSeconds);
    const bool knightReady = m_knight.IsReady();

    if (!m_starting)
    {
        UpdateCamera(deltaSeconds);
        // 自動で始める設定では、0.5秒だけタイトル画面を見せてから始める
        if (GameFlow::autoStart && m_timeSeconds > 0.5f)
        {
            Decide(MenuItem::Accept);
            return;
        }
        // 画面を出した直後の決定の入力は、前の画面から押し続けている入力のため受け付けない
        if (m_timeSeconds < 0.3f)
            return;
        if (QuestMenu::HandleInput(m_selected, static_cast<int>(MenuItem::Count), m_previousMoveY, m_itemRects.data()))
            Decide(static_cast<MenuItem>(m_selected));
        return;
    }

    if (!m_useKnight)
    {
        // 騎士のモデルが無い場合の、依頼書が飛んできて受注の判が押される演出
        m_startSeconds += deltaSeconds;
        if (m_pinSeconds < 0.0f && m_startSeconds >= PEEL_START)
        {
            SoundManager::PlayPaper();
            m_pinSeconds = PEEL_START;
        }
        if (!m_stampPlayed && m_startSeconds >= STAMP_TIME)
        {
            SoundManager::PlayStamp();
            m_stampPlayed = true;
            m_shakeSeconds = 0.18f;
        }
        SoundManager::SetBgmFade(1.0f - SmoothStep((m_startSeconds - FADE_START) / FADE_SECONDS));
        // 真っ暗になったらすぐゲームシーンへ切り替える。残りの読み込みは、竜が飛んでいる場面の間に裏で行う
        if (m_startSeconds >= FADE_START + FADE_SECONDS)
        {
            GameFlow::RequestFlightIntro();
            GameFlow::RequestScene("GameScene");
        }
        UpdateCamera(deltaSeconds);
        return;
    }

    // 騎士の読み込みが終わるまでは、目の位置へ寄りきる手前で待つ
    if (!knightReady && m_startSeconds + deltaSeconds >= APPROACH_END - 0.05f)
    {
        if (m_knight.HasFailed())
            m_useKnight = false;
        UpdateCamera(deltaSeconds);
        return;
    }
    m_startSeconds += deltaSeconds;
    if (m_pinSeconds < 0.0f && m_startSeconds >= GRAB_TIME)
    {
        SoundManager::PlayPaper();
        m_pinSeconds = GRAB_TIME;
    }
    if (knightReady)
        UpdateKnight(deltaSeconds);
    UpdateCamera(deltaSeconds);

    // 演出の途中で決定か戻るを押すと、残りを飛ばして外へ出る
    const GameInput& input = GameInput::Get();
    if (m_startSeconds > SKIP_AFTER && (input.IsTriggered(GameAction::Confirm) || input.IsTriggered(GameAction::Back)))
        BeginExit();

    if (m_exitSeconds >= 0.0f)
    {
        const float exit = (m_startSeconds - m_exitSeconds) / EXIT_SECONDS;
        // 画面が白くなるのに合わせて曲の音量も下げ、シーンの切り替えで曲が急に途切れないようにする
        SoundManager::SetBgmFade(1.0f - SmoothStep(exit));
        if (exit >= 1.0f)
        {
            GameFlow::RequestFlightIntro();
            GameFlow::RequestScene("GameScene");
        }
    }
}

//----------------------------------------------------------------------------
//! メニューと操作の案内を描く
//----------------------------------------------------------------------------
void TitleScene::DrawMenu(ImDrawList* drawList)
{
    // メニューは演出が始まったら消す。画面を出した直後は少しずつ出す
    const float appear = SmoothStep((m_timeSeconds - 0.2f) / 0.6f);
    const float leave = m_starting ? 1.0f - SmoothStep(m_startSeconds / 0.3f) : 1.0f;
    const float alpha = appear * leave;
    if (alpha <= 0.0f)
        return;
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 origin(viewport->Pos.x + viewport->Size.x * 0.085f, viewport->Pos.y + viewport->Size.y * 0.72f);
    QuestMenu::Draw(drawList, origin, MENU_LABELS, static_cast<int>(MenuItem::Count), m_selected, alpha,
        m_timeSeconds, m_itemRects.data());
    QuestMenu::DrawGuide(drawList, alpha);
}

//----------------------------------------------------------------------------
//! 部屋と掲示板、騎士、動いている依頼書、メニューを描く
//----------------------------------------------------------------------------
void TitleScene::draw(uint64_t)
{
    m_camera.Draw();

    const bool pinAttached = m_pinSeconds < 0.0f;
    m_board.DrawRoom(pinAttached);

    // はがした依頼書から外れた画鋲は、手前へ飛んでから床へ落ちる
    if (!pinAttached)
    {
        const float fall = m_startSeconds - m_pinSeconds;
        if (fall < 0.9f)
        {
            const Vector3 start = m_board.GetMainSheetPinPosition();
            const Vector3 position = start + Vector3(0.6f * fall, 2.2f * fall - 22.0f * fall * fall, -3.0f * fall);
            m_fallingPin.Draw(Matrix4x4::CreateTranslation(position),
                Color(0.55f, 0.10f, 0.07f, 1.0f) * m_board.LightAt(position));
        }
    }

    // 騎士はカメラが目の位置まで寄った後から描く。寄る途中で描くと、掲示板の前に立つ背中で依頼書が隠れるため
    if (m_starting && m_useKnight && m_startSeconds >= APPROACH_END - 0.05f)
        m_knight.Draw(m_board.LightAt(m_knight.GetEyePosition() - Vector3(0.0f, 6.0f, 0.0f)));

    Color brightness;
    const GuildQuestBoard::SheetPose pose = CurrentSheetPose(brightness);
    m_board.DrawMainSheet(pose, brightness, SheetRoll());
    if (m_starting && !m_useKnight && m_startSeconds >= STAMP_TIME)
    {
        // 判は大きく浮いた位置から一気に紙へ押し付ける
        const float press = SmoothStep((m_startSeconds - STAMP_TIME) / 0.09f);
        const float scale = 1.0f + 0.55f * (1.0f - press);
        m_board.DrawStamp(GuildQuestBoard::Stamp::Accepted, pose, scale, press, brightness);
    }
    // 松明の炎は光を足すだけの面のため、不透明な物を全て描いた後に描く
    m_board.DrawFlames(m_camera);

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* drawList = ImGui::GetForegroundDrawList(viewport);
    m_board.DrawAtmosphere(m_camera, drawList);
    DrawMenu(drawList);

    const ImVec2 min = viewport->Pos;
    const ImVec2 max(min.x + viewport->Size.x, min.y + viewport->Size.y);
    if (m_starting && !m_useKnight)
    {
        // 不透明度を 255 まで上げて真っ黒にする。少しでも透けていると、読み込みで止まった画面が次の場面へ続いて見えるため
        const float fade = SmoothStep((m_startSeconds - FADE_START) / FADE_SECONDS);
        drawList->AddRectFilled(min, max, IM_COL32(0, 0, 0, static_cast<int>(fade * 255.0f)));
    }
    else if (m_starting && m_exitSeconds >= 0.0f)
    {
        // 外の光で白くする
        const float fade = SmoothStep((m_startSeconds - m_exitSeconds) / EXIT_SECONDS);
        drawList->AddRectFilled(min, max, IM_COL32(255, 250, 238, static_cast<int>(fade * 255.0f)));
    }
    else if (!m_starting && m_timeSeconds < 0.6f)
    {
        // 前の画面の黒から明るくする
        const float fadeIn = 1.0f - SmoothStep(m_timeSeconds / 0.6f);
        drawList->AddRectFilled(min, max, IM_COL32(0, 0, 0, static_cast<int>(fadeIn * 255.0f)));
    }
}

//----------------------------------------------------------------------------
//! 掲示板と依頼書の画像、部屋のモデルを用意し、騎士の読み込みを始めてタイトルの曲を流す
//----------------------------------------------------------------------------
void TitleScene::init()
{
    DebugUI::SetCursorVisible(true);
    SoundManager::PlayTitleBgm();

    m_board.Init(GuildQuestBoard::MakeDragonQuestText());
    LogStartup("title: guild board ready");
    // 騎士は依頼を受けるまで出てこないため、タイトル画面を見せている間に裏で読み込む
    m_knight.StartLoading();

    m_camera.Init();
    m_timeSeconds = 0.0f;
    m_starting = false;
    m_startSeconds = 0.0f;
    m_pinSeconds = -1.0f;
    m_exitSeconds = -1.0f;
    m_selected = 0;
    m_previousMoveY = 0.0f;
    UpdateCamera(0.0f);

    // タイトルを見せている間に、戦う敵のモデルを裏で読み込んでおく
    // 依頼を受けてから飛来の場面が出るまでの黒い画面が、Wyvern の読み込み（Debug 版で約3.6秒）の分だけ短くなる
    EnemyPreload::StartForNextBattle();
    DebugUI::SetVisible(false);
}

//----------------------------------------------------------------------------
//! 掲示板の画像とモデル、騎士を解放し、デバッグ表示を戻す
//----------------------------------------------------------------------------
void TitleScene::dispose()
{
    m_knight.Dispose();
    m_board.Dispose();
    m_camera.Dispose();
    DebugUI::SetVisible(true);
}
