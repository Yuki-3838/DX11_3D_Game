//----------------------------------------------------------------------------
//! @file  ThirdPersonCamera.cpp
//! @brief プレイヤーを追う三人称の戦闘カメラの実装
//----------------------------------------------------------------------------
#include "ThirdPersonCamera.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace
{
    //----------------------------------------------------------------------------
    //! 角度を -PI〜PI へ収める。そのまま引くと、-179度と179度の差が358度になり逆回りするため
    //! @param  [in] radians 角度 (ラジアン)
    //! @return -PI〜PI へ収めた角度
    //----------------------------------------------------------------------------
    float WrapAngle(float radians)
    {
        const float twoPi = PI * 2.0f;
        radians = std::fmod(radians + PI, twoPi);
        if (radians < 0.0f)
            radians += twoPi;
        return radians - PI;
    }

    //----------------------------------------------------------------------------
    //! 経過時間に対する指数補間の係数を返す。フレームの頻度が違っても、同じ秒数で同じだけ近づく
    //! @param  [in] rate         近づく速さ (1/秒)
    //! @param  [in] deltaSeconds 経過時間 (秒)。負の値は0として扱う
    //! @return 0〜1 の補間の係数
    //----------------------------------------------------------------------------
    float ExpBlend(float rate, float deltaSeconds)
    {
        return 1.0f - std::exp(-rate * std::max(deltaSeconds, 0.0f));
    }

    //============================================================================
    //! @name 自動追従の調整値
    //============================================================================
    //!@{

    //! 視点を最後に操作してから、自動追従で回し始めるまでの秒数
    //! 自分で合わせた視点を勝手に戻されると、操作を奪われたように感じるため待つ。マウスは手を一瞬離すことが多く、0.8秒では走り出した直後に回り始めて滑って感じるため、長めにする
    constexpr float AUTO_FOLLOW_DELAY = 1.5f;

    //! 待ち時間が過ぎてから、効きが最大になるまでの秒数
    constexpr float AUTO_FOLLOW_RAMP_SECONDS = 1.0f;

    //! 自動追従の最大の速さ (ラジアン/秒。約29度/秒)。真横へ全力で走ったときにこの速さになる
    //! 約57度/秒では、ダッシュで横へ走り続けたときに半径約46 (身長の2.5倍) の円を約6秒で一周し、カメラに振り回される。この値では半径約90、一周約12秒になる
    constexpr float AUTO_FOLLOW_MAX_RATE = 0.5f;

    //! カメラ側へ向かって走る角度がこれを超えたら回さない (ラジアン。約130度)
    //! 手前へ走るたびにカメラが半回転すると、前後の移動が成り立たないため
    constexpr float AUTO_FOLLOW_MAX_ANGLE = 2.3f;

    //! 自動追従が最大の速さになるプレイヤーの水平の速さ (ワールド単位/秒)
    constexpr float AUTO_FOLLOW_FULL_SPEED = 45.0f;

    //!@}
    //============================================================================
    //! @name 追従点と距離の調整値
    //============================================================================
    //!@{

    //! 追従点の水平の追従の速さ (1/秒)
    constexpr float ANCHOR_HORIZONTAL_RATE = 14.0f;

    //! 追従点の上下の追従の速さ (1/秒)。回避や吹き飛ばしで画面が上下に揺れないよう、水平より遅くする
    constexpr float ANCHOR_VERTICAL_RATE = 6.0f;

    //! 衝突で寄るときの速さ (1/秒)。壁にめり込む瞬間を見せないよう速くする
    constexpr float DISTANCE_PULL_IN_RATE = 20.0f;

    //! 衝突が解けて離れるときの速さ (1/秒)
    constexpr float DISTANCE_RELEASE_RATE = 3.5f;

    //!@}
    //============================================================================
    //! @name ロックオンの調整値
    //============================================================================
    //!@{

    //! 向きの補間の速さ (1/秒)
    constexpr float LOCK_ON_YAW_RATE = 8.0f;

    //! 向きが変わる速さの上限 (ラジアン/秒)。上限が無いと、敵がプレイヤーの真横や頭上を横切ったときにカメラが一瞬で半回転する
    constexpr float LOCK_ON_MAX_YAW_SPEED = 3.5f;

    //! 高さの角度の補間の速さ (1/秒)
    constexpr float LOCK_ON_PITCH_RATE = 5.0f;

    //! 注視点をプレイヤーから敵の方へ寄せる割合。0.5 で中間
    //! プレイヤーを画面の下寄りに、敵を上寄りに置き、両者の足元と敵の予兆を同時に読めるようにする
    constexpr float LOCK_ON_LOOK_TOWARD_TARGET = 0.45f;

    //! 注視点のずれの補間の速さ (1/秒)
    constexpr float LOOK_OFFSET_RATE = 8.0f;

    constexpr float LOCK_ON_MIN_DISTANCE = 64.0f;     //!< 距離の下限
    constexpr float LOCK_ON_MAX_DISTANCE = 112.0f;    //!< 距離の上限

    //! 肩越しにずらす横の量 (ワールド単位)
    constexpr float LOCK_ON_SHOULDER_OFFSET = 5.0f;

    //! 背後へ向き直す速さ (1/秒)
    constexpr float RECENTER_RATE = 12.0f;

    //!@}
    //============================================================================
    //! @name 壁沿いの回り込みの調整値
    //============================================================================
    //!@{

    //! 欲しい水平距離のうち、この割合が取れる向きを探す
    //! 距離を縮めるだけだと、壁際では追従点のすぐ後ろまで寄り、プレイヤーが画面から消えて敵の体で画面が埋まる
    //! 上へ逃がすと、密着した大型の敵の頭 (予兆) が画面の上へ切れる。横へ回れば、プレイヤーと敵を横から並べて映せる
    constexpr float WALL_SLIDE_ROOM_RATIO = 0.75f;

    //! 回り込む角度の上限 (ラジアン。約100度)。壁際では真横 (90度) まで回らないと余地が出ないことが多い
    constexpr float WALL_SLIDE_MAX = 1.75f;

    //! 回り込む角度を探す刻み (ラジアン)
    constexpr float WALL_SLIDE_SEARCH_STEP = 0.1f;

    //! 回り込むときの速さ (1/秒)。速くするが、向きの速さの上限 LOCK_ON_MAX_YAW_SPEED は掛かる
    constexpr float WALL_SLIDE_ENGAGE_RATE = 8.0f;

    //! 回り込みから戻るときの速さ (1/秒)
    constexpr float WALL_SLIDE_RELEASE_RATE = 1.5f;

    //! 壁の判定に使う円を、追従点より外まで広げる量 (ワールド単位)。壁の衝突判定と同じ考え方
    constexpr float WALL_ROOM_BEYOND_ANCHOR = 6.0f;

    //!@}
    //============================================================================
    //! @name スティックの調整値
    //============================================================================
    //!@{

    //! スティックで横に回る最高の速さ (ラジアン/秒。約150度/秒)
    constexpr float STICK_YAW_SPEED = 2.6f;

    //! スティックで縦に回る最高の速さ (ラジアン/秒。約92度/秒)
    constexpr float STICK_PITCH_SPEED = 1.6f;

    //! 倒したときに回る速さが追いつく速さ (1/秒)。約60ミリ秒で立ち上がる
    constexpr float STICK_ACCEL_RATE = 16.0f;

    //! 離したときに回る速さが落ちる速さ (1/秒)。約25ミリ秒で止まる
    constexpr float STICK_DECEL_RATE = 40.0f;

    //!@}

    //----------------------------------------------------------------------------
    //! スティックの倒し具合を回る速さの割合へ変える。直線と3乗の中間の曲線
    //! @param  [in] value 倒し具合 (-1〜1)
    //! @return 回る速さの割合 (-1〜1)。少し倒したときは細かく合わせやすいよう遅く、倒し切ると1
    //----------------------------------------------------------------------------
    float StickCurve(float value)
    {
        const float v = std::clamp(value, -1.0f, 1.0f);
        return 0.4f * v + 0.6f * v * v * v;
    }

    //----------------------------------------------------------------------------
    //! スティックで回る速さを目標へ近づける。目標の絶対値が小さくなる (離す) ときは速く止める
    //! @param  [in] current      今の速さ (ラジアン/秒)
    //! @param  [in] target       目標の速さ (ラジアン/秒)
    //! @param  [in] deltaSeconds 経過時間 (秒)
    //! @return 次の速さ (ラジアン/秒)
    //----------------------------------------------------------------------------
    float ApproachStickSpeed(float current, float target, float deltaSeconds)
    {
        const bool slowingDown = std::abs(target) < std::abs(current) || target * current < 0.0f;
        const float rate = slowingDown ? STICK_DECEL_RATE : STICK_ACCEL_RATE;
        const float next = current + (target - current) * ExpBlend(rate, deltaSeconds);
        // 指数で近づけると0にいつまでも届かず、ごくわずかに回り続けるため切り捨てる
        return (target == 0.0f && std::abs(next) < 0.001f) ? 0.0f : next;
    }

    //----------------------------------------------------------------------------
    //! プレイヤーの背後から、プレイヤーと同じ向きを見るカメラの Yaw を返す
    //! @param  [in] playerYaw プレイヤーの向き (ラジアン)
    //! @return カメラの Yaw (ラジアン)
    //! @detail プレイヤーの正面は (-sin, -cos)、カメラの見る向きは (-sin, cos) なので、両者が一致するのは PI - プレイヤーの Yaw です。
    //!         プレイヤーの Yaw + PI では、Yaw が0のときしか一致しません。
    //----------------------------------------------------------------------------
    float BehindPlayerYaw(float playerYaw)
    {
        return WrapAngle(PI - playerYaw);
    }
}    // namespace

//----------------------------------------------------------------------------
//! カメラを作り、原点のプレイヤーの背後へ置く
//----------------------------------------------------------------------------
void ThirdPersonCamera::Init()
{
    m_camera.Init();
    m_camera.SetUP(Vector3(0.0f, 1.0f, 0.0f));
    Reset(Vector3(0.0f, 0.0f, 0.0f));
}

//----------------------------------------------------------------------------
//! 追従点 (プレイヤーの注視する高さ) を滑らかに動かす。水平は速く、上下はゆっくり追う
//----------------------------------------------------------------------------
void ThirdPersonCamera::UpdateAnchor(const Vector3& playerPosition, float deltaSeconds)
{
    const Vector3 desired = playerPosition + Vector3(0.0f, m_targetHeight, 0.0f);
    if (!m_anchorInitialized || deltaSeconds <= 0.0f)
    {
        m_anchor = desired;
        m_anchorInitialized = true;
        return;
    }
    const float horizontal = ExpBlend(ANCHOR_HORIZONTAL_RATE, deltaSeconds);
    const float vertical = ExpBlend(ANCHOR_VERTICAL_RATE, deltaSeconds);
    m_anchor.x += (desired.x - m_anchor.x) * horizontal;
    m_anchor.z += (desired.z - m_anchor.z) * horizontal;
    m_anchor.y += (desired.y - m_anchor.y) * vertical;
}

//----------------------------------------------------------------------------
//! 衝突による距離の制限を反映した、実際に使う距離を滑らかに動かす
//----------------------------------------------------------------------------
void ThirdPersonCamera::UpdateDistance(float desiredDistance, float deltaSeconds)
{
    m_desiredDistance = desiredDistance;
    const float limited = m_collisionDistance >= 0.0f
        ? std::min(desiredDistance, m_collisionDistance)
        : desiredDistance;
    if (deltaSeconds <= 0.0f)
    {
        m_currentDistance = limited;
        return;
    }
    const float rate = limited < m_currentDistance ? DISTANCE_PULL_IN_RATE : DISTANCE_RELEASE_RATE;
    m_currentDistance += (limited - m_currentDistance) * ExpBlend(rate, deltaSeconds);
}

//----------------------------------------------------------------------------
//! 今の向きと高さで、追従点からカメラへの位置の差を返す
//----------------------------------------------------------------------------
Vector3 ThirdPersonCamera::BoomOffset(float distance) const
{
    const float cosPitch = std::cos(m_pitch);
    return Vector3(
        std::sin(m_cameraYaw) * cosPitch * distance,
        std::sin(m_pitch) * distance,
        -std::cos(m_cameraYaw) * cosPitch * distance);
}

//----------------------------------------------------------------------------
//! ロックオンしていないときの更新。視点操作・背後への向き直し・自動追従を反映する
//----------------------------------------------------------------------------
void ThirdPersonCamera::Update(
    const Vector3& playerPosition,
    const Vector3& playerVelocity,
    const CameraLookInput& look,
    float deltaSeconds)
{
    // 壁に沿った回り込みはロックオン中だけ。次にロックオンしたときに前回の分から始まらないよう捨てる
    m_wallSlideYaw = 0.0f;

    //--------------------------------------------------------------
    // 視点操作
    //--------------------------------------------------------------
    // マウスを右へ動かすと画面が右へ回る。カメラは (-sin, cos) の向きを見ているため、右へ回すには Yaw を減らす
    // マウスを下へ動かすと見下ろす (カメラが上がる)
    const float dt = std::max(deltaSeconds, 0.0f);
    const bool mouseMoved = look.active &&
        (std::abs(look.deltaX) > 0.0f || std::abs(look.deltaY) > 0.0f);
    const bool stickHeld = std::abs(look.stickX) > 0.0f || std::abs(look.stickY) > 0.0f;

    //---- マウスは動かした量をそのまま角度にする。経過時間に依存しないため、フレームの頻度が揺れても回る量は同じ ----
    float yawStep = 0.0f;
    float pitchStep = 0.0f;
    if (mouseMoved)
    {
        const float mouseYaw = -look.deltaX * m_mouseSensitivity;
        const float mousePitch = look.deltaY * m_mouseSensitivity;
        if (m_mouseSmoothSeconds > 0.0f)
        {
            m_pendingYaw += mouseYaw;
            m_pendingPitch += mousePitch;
        }
        else
        {
            yawStep += mouseYaw;
            pitchStep += mousePitch;
        }
    }
    else if (!look.active)
    {
        // カーソルを出した後に視点が動かないよう、溜めていた分は捨てる
        m_pendingYaw = 0.0f;
        m_pendingPitch = 0.0f;
    }
    if (m_mouseSmoothSeconds > 0.0f &&
        (std::abs(m_pendingYaw) > 0.000001f || std::abs(m_pendingPitch) > 0.000001f))
    {
        // 慣らしを調整用に有効にした場合だけ通る。上限があると使い切れない分が溜まり、手を止めた後も回り続けるため、速さの上限は設けない
        const float use = 1.0f - std::exp(-dt / m_mouseSmoothSeconds);
        yawStep += m_pendingYaw * use;
        pitchStep += m_pendingPitch * use;
        m_pendingYaw *= 1.0f - use;
        m_pendingPitch *= 1.0f - use;
        // いつまでもわずかに回り続けないよう、残りが小さくなったら捨てる
        if (std::abs(m_pendingYaw) < 0.0005f) m_pendingYaw = 0.0f;
        if (std::abs(m_pendingPitch) < 0.0005f) m_pendingPitch = 0.0f;
    }

    //---- スティックは倒した量を回る速さにする ----
    // マウスと同じく、右へ倒すと画面が右へ回る。上へ倒すと見上げる (カメラが下がり、Pitch が減る)
    m_stickYawSpeed = ApproachStickSpeed(
        m_stickYawSpeed, -StickCurve(look.stickX) * STICK_YAW_SPEED, dt);
    m_stickPitchSpeed = ApproachStickSpeed(
        m_stickPitchSpeed, -StickCurve(look.stickY) * STICK_PITCH_SPEED, dt);
    yawStep += m_stickYawSpeed * dt;
    pitchStep += m_stickPitchSpeed * dt;

    if (mouseMoved || stickHeld)
    {
        m_timeSinceManualLook = 0.0f;
        m_autoFollowWeight = 0.0f;
        m_recenterActive = false;
    }
    else
    {
        m_timeSinceManualLook += dt;
    }

    if (yawStep != 0.0f || pitchStep != 0.0f)
    {
        m_cameraYaw = WrapAngle(m_cameraYaw + yawStep);
        const float newPitch = std::clamp(m_pitch + pitchStep, MIN_PITCH, MAX_PITCH);
        // 上下の端で止まったら、溜めた分とスティックの速さを捨てる。残すと、手を離した後に逆向きへ動かしても端から離れない
        if (newPitch != m_pitch + pitchStep)
        {
            m_pendingPitch = 0.0f;
            m_stickPitchSpeed = 0.0f;
        }
        m_pitch = newPitch;
    }

    //--------------------------------------------------------------
    // 背後への向き直しと自動追従
    //--------------------------------------------------------------
    if (m_recenterActive)
    {
        const float diff = WrapAngle(m_recenterYaw - m_cameraYaw);
        const float blend = ExpBlend(RECENTER_RATE, deltaSeconds);
        m_cameraYaw = WrapAngle(m_cameraYaw + diff * blend);
        m_pitch += (CAMERA_DEFAULT_PITCH - m_pitch) * blend;
        if (std::abs(diff) < 0.005f)
            m_recenterActive = false;
    }
    else if (m_autoFollowEnabled && m_timeSinceManualLook >= AUTO_FOLLOW_DELAY)
    {
        m_autoFollowWeight = std::min(1.0f, m_autoFollowWeight + dt / AUTO_FOLLOW_RAMP_SECONDS);
        // 効き始めを smoothstep で滑らかにする
        const float weight = m_autoFollowWeight * m_autoFollowWeight * (3.0f - 2.0f * m_autoFollowWeight);
        // 走っている向きの真後ろへ、横方向の速さに比例した速さで少しずつ回す
        // 奥へまっすぐ走っているとき (横の成分なし) はほとんど回らず、真横へ走るほど回る
        const float speed = std::sqrt(
            playerVelocity.x * playerVelocity.x + playerVelocity.z * playerVelocity.z);
        if (speed > 5.0f)
        {
            // カメラの見る向きを移動方向に合わせる Yaw
            const float desiredYaw = std::atan2(-playerVelocity.x, playerVelocity.z);
            const float diff = WrapAngle(desiredYaw - m_cameraYaw);
            if (std::abs(diff) < AUTO_FOLLOW_MAX_ANGLE)
            {
                const float lateral = std::abs(std::sin(diff));
                const float speedRatio = std::clamp(speed / AUTO_FOLLOW_FULL_SPEED, 0.0f, 1.0f);
                const float step = AUTO_FOLLOW_MAX_RATE * weight * lateral * speedRatio * dt;
                m_cameraYaw = WrapAngle(
                    m_cameraYaw + std::copysign(std::min(std::abs(diff), step), diff));
            }
        }
    }

    //--------------------------------------------------------------
    // 位置と注視点
    //--------------------------------------------------------------
    UpdateAnchor(playerPosition, deltaSeconds);
    UpdateDistance(m_lookDistance, deltaSeconds);

    // ロックオンを外した直後は、注視点を敵寄りからプレイヤーへゆっくり戻す
    if (deltaSeconds > 0.0f)
        m_lookOffset *= 1.0f - ExpBlend(LOOK_OFFSET_RATE, deltaSeconds);
    else
        m_lookOffset = Vector3(0.0f, 0.0f, 0.0f);

    ApplyView(m_anchor + BoomOffset(m_currentDistance), m_anchor + m_lookOffset, deltaSeconds);
}

//----------------------------------------------------------------------------
//! ロックオン中の更新。カメラをプレイヤーの敵と反対側へ置き、敵の方へ注視点を寄せる
//----------------------------------------------------------------------------
void ThirdPersonCamera::UpdateLockOn(
    const Vector3& playerPosition,
    const Vector3& targetPosition,
    float targetHeight,
    float deltaSeconds)
{
    m_recenterActive = false;
    // ロックオン中はマウスで向きを変えないため、解除した直後に自動追従で回らないよう数え直す
    // ロックオンする直前の操作の残り (溜めた回転・スティックの速さ) も、解除した瞬間に反映されないよう捨てる
    m_timeSinceManualLook = 0.0f;
    ClearLookState();

    UpdateAnchor(playerPosition, deltaSeconds);

    Vector3 flatDelta = targetPosition - playerPosition;
    flatDelta.y = 0.0f;
    const float targetDistance = flatDelta.Length();
    const Vector3 toTarget = targetDistance > 0.001f
        ? flatDelta / targetDistance
        : Vector3(-std::sin(m_cameraYaw), 0.0f, std::cos(m_cameraYaw));

    //--------------------------------------------------------------
    // 距離。敵から離れているほど引いて、プレイヤーと敵を同時に収める
    //--------------------------------------------------------------
    const float framingDistance = std::clamp(
        targetDistance * 0.66f, 76.0f * m_framingScale, LOCK_ON_MAX_DISTANCE * m_framingScale);
    // 攻撃中に呼び出し側で m_lookDistance を少し縮めて寄る分を、ロックオンにも反映する
    const float distanceScale = std::clamp(m_lookDistance / (70.0f * m_framingScale), 0.85f, 1.0f);
    // 近すぎるとプレイヤーのモデルが画面いっぱいになるため、下限を設ける
    const float desiredDistance = std::clamp(
        framingDistance * distanceScale, LOCK_ON_MIN_DISTANCE * m_framingScale, LOCK_ON_MAX_DISTANCE * m_framingScale);

    //--------------------------------------------------------------
    // 向き。カメラをプレイヤーから見て敵と反対側に置く
    //--------------------------------------------------------------
    // 重なるほど近いときは向きを変えない
    if (targetDistance > 2.0f)
    {
        const float behindYaw = std::atan2(-toTarget.x, toTarget.z);
        // 壁を背にしているときは、余地のある横の向きへずらす
        const float slideTarget = FindWallSlideYaw(behindYaw, desiredDistance * std::cos(m_pitch));
        const float slideRate = std::abs(slideTarget) > std::abs(m_wallSlideYaw)
            ? WALL_SLIDE_ENGAGE_RATE
            : WALL_SLIDE_RELEASE_RATE;
        m_wallSlideYaw += (slideTarget - m_wallSlideYaw) * ExpBlend(slideRate, deltaSeconds);
        const float desiredYaw = WrapAngle(behindYaw + m_wallSlideYaw);
        const float diff = WrapAngle(desiredYaw - m_cameraYaw);
        float step = diff * ExpBlend(LOCK_ON_YAW_RATE, deltaSeconds);
        const float maxStep = LOCK_ON_MAX_YAW_SPEED * std::max(deltaSeconds, 0.0f);
        step = std::clamp(step, -maxStep, maxStep);
        m_cameraYaw = WrapAngle(m_cameraYaw + step);
    }

    //--------------------------------------------------------------
    // 高さの角度。大型の敵に密着しても頭の予兆が画面に入るように見上げる
    //--------------------------------------------------------------
    // 敵の胴の高さがプレイヤーの注視点より高く、近いほど、カメラを下げて見上げる
    // 見下ろしたままだと、頭 (噛みつき・叩き付けの予兆) が画面の上へ切れる
    const Vector3 targetFocus = targetPosition + Vector3(0.0f, targetHeight * 0.5f, 0.0f);
    const float elevation = std::atan2(
        targetFocus.y - m_anchor.y,
        std::max(targetDistance, 1.0f));
    const float desiredPitch = std::clamp(CAMERA_DEFAULT_PITCH - elevation * 0.75f, 0.04f, 0.55f);
    m_pitch += (desiredPitch - m_pitch) * ExpBlend(LOCK_ON_PITCH_RATE, deltaSeconds);

    UpdateDistance(desiredDistance, deltaSeconds);

    //--------------------------------------------------------------
    // 注視点。プレイヤーと敵の間へ寄せる
    //--------------------------------------------------------------
    // 切り替えの瞬間に画面が跳ねないよう、追従点からのずれを補間する
    // 注視点の位置そのものを補間すると、走っている間は注視点が遅れて付いて来て画面が揺れる
    // 壁に沿って横へ回り込んでいる間は、寄せる量を減らす。横から見ているのに敵の方へ大きく寄せると、プレイヤーが画面の端から外れる (敵が遠いと特に外れやすい)
    const float slideLookScale = 0.35f + 0.65f * std::max(std::cos(m_wallSlideYaw), 0.0f);
    // 壁や敵の体でカメラが引き寄せられている間も減らす。近い位置から敵の方を見ると、プレイヤーが画面の下へ外れる (回避で壁へ飛び込み、回り込みが追いつくまでの間など)
    const float pulledIn = std::clamp(m_currentDistance / std::max(desiredDistance, 1.0f), 0.0f, 1.0f);
    const float pullLookScale = 0.3f + 0.7f * pulledIn;
    const Vector3 desiredOffset = (targetFocus - m_anchor) *
        (LOCK_ON_LOOK_TOWARD_TARGET * slideLookScale * pullLookScale);
    if (deltaSeconds > 0.0f)
        m_lookOffset += (desiredOffset - m_lookOffset) * ExpBlend(LOOK_OFFSET_RATE, deltaSeconds);
    else
        m_lookOffset = desiredOffset;

    // カメラはプレイヤー (追従点) を基準に置く。注視点を基準にすると、敵と離れたときにカメラがプレイヤーより前へ出る
    // わずかに肩越しへずらす
    const Vector3 shoulder(-toTarget.z, 0.0f, toTarget.x);
    const Vector3 cameraPosition = m_anchor + BoomOffset(m_currentDistance) +
        shoulder * LOCK_ON_SHOULDER_OFFSET;
    ApplyView(cameraPosition, m_anchor + m_lookOffset, deltaSeconds);
}

//----------------------------------------------------------------------------
//! ビュー行列とプロジェクション行列を描画へ設定する
//----------------------------------------------------------------------------
void ThirdPersonCamera::Draw()
{
    m_camera.Draw();
}

//----------------------------------------------------------------------------
//! 補間を使わずに、プレイヤーの背後の既定の構図へすぐ置き直す。揺れと視点操作の途中の状態も捨てる
//----------------------------------------------------------------------------
void ThirdPersonCamera::Reset(const Vector3& playerPosition, float playerYaw)
{
    m_battleTransitionActive = false;
    m_battleTransitionTime = 0.0f;
    m_cameraYaw = BehindPlayerYaw(playerYaw);
    m_pitch = CAMERA_DEFAULT_PITCH;
    m_lookDistance = 70.0f * m_framingScale;
    m_desiredDistance = m_lookDistance;
    m_currentDistance = m_lookDistance;
    m_collisionDistance = -1.0f;
    m_targetHeight = 25.0f * m_framingTargetScale;
    m_timeSinceManualLook = 10.0f;
    m_recenterActive = false;
    ClearLookState();
    m_wallSlideYaw = 0.0f;
    // 揺れと補間の状態も初期化する。残っていると、再戦の1フレーム目に前回の揺れが加わる
    m_shakeStrength = 0.0f;
    m_shakeTime = 0.0f;
    m_shakeDuration = 0.0f;
    m_anchorInitialized = false;
    UpdateAnchor(playerPosition, 0.0f);
    m_lookOffset = Vector3(0.0f, 0.0f, 0.0f);
    ApplyView(m_anchor + BoomOffset(m_currentDistance), m_anchor, 0.0f);
}

//----------------------------------------------------------------------------
//! 登場演出の今のカメラを始点として保持し、戦闘用の背後のカメラへ短い時間で移る
//----------------------------------------------------------------------------
void ThirdPersonCamera::BeginBattleTransition(
    const Vector3& playerPosition,
    float playerYaw)
{
    // 直前の演出の構図を始点として保存する。Reset ですぐに背後へ置くと、咆哮の終わりに画面が跳ねるため、戦闘のカメラへ補間する
    m_battleTransitionStartPosition = m_camera.GetPosition();
    m_battleTransitionStartLookat = m_camera.GetLookat();
    m_battleTransitionTime = 0.0f;
    m_battleTransitionActive = true;

    m_cameraYaw = BehindPlayerYaw(playerYaw);
    m_pitch = CAMERA_DEFAULT_PITCH;
    m_lookDistance = 70.0f * m_framingScale;
    m_desiredDistance = m_lookDistance;
    m_currentDistance = m_lookDistance;
    m_collisionDistance = -1.0f;
    m_targetHeight = 25.0f * m_framingTargetScale;
    m_timeSinceManualLook = 10.0f;
    m_recenterActive = false;
    ClearLookState();
    m_wallSlideYaw = 0.0f;
    m_anchorInitialized = false;
    UpdateAnchor(playerPosition, 0.0f);
    m_lookOffset = Vector3(0.0f, 0.0f, 0.0f);
}

//----------------------------------------------------------------------------
//! 追従点から yaw の向き (カメラ側) へ、壁の安全円まで取れる水平距離を返す
//----------------------------------------------------------------------------
float ThirdPersonCamera::HorizontalRoom(float yaw) const
{
    if (m_wallSafeRadius <= 0.0f)
        return std::numeric_limits<float>::max();
    // 追従点からカメラ側へ伸ばした水平の半直線と、壁の安全円の交点までの距離を求める
    // 追従点が円の外へ出ていても必ず内側になるよう、円を追従点より少し外まで広げる
    const float anchorRadius = std::sqrt(m_anchor.x * m_anchor.x + m_anchor.z * m_anchor.z);
    const float safeRadius = std::max(m_wallSafeRadius, anchorRadius + WALL_ROOM_BEYOND_ANCHOR);
    const float dirX = std::sin(yaw);
    const float dirZ = -std::cos(yaw);
    const float dot = m_anchor.x * dirX + m_anchor.z * dirZ;
    const float constant = anchorRadius * anchorRadius - safeRadius * safeRadius;
    return -dot + std::sqrt(std::max(dot * dot - constant, 0.0f));
}

//----------------------------------------------------------------------------
//! 壁を背にしているとき、背後の向きからどれだけ横へずらせば余地が取れるかを返す
//----------------------------------------------------------------------------
float ThirdPersonCamera::FindWallSlideYaw(float behindYaw, float wantedHorizontal) const
{
    if (m_wallSafeRadius <= 0.0f)
        return 0.0f;
    const float needed = wantedHorizontal * WALL_SLIDE_ROOM_RATIO;
    if (HorizontalRoom(behindYaw) >= needed)
        return 0.0f;
    // 今回り込んでいる側を優先する。左右を行き来すると、カメラが敵の向こうを半周する
    // まだ回り込んでいなければ、少し回したときに余地が多い側から探す
    float preferred = 1.0f;
    if (std::abs(m_wallSlideYaw) > 0.05f)
        preferred = m_wallSlideYaw > 0.0f ? 1.0f : -1.0f;
    else if (HorizontalRoom(behindYaw - 0.5f) > HorizontalRoom(behindYaw + 0.5f))
        preferred = -1.0f;

    // 優先する側を端まで探してから、反対側を探す
    // 角度の小さい順に左右を交互に探すと、反対側に少しでも近い解があるたびに切り替わり、カメラが壁の方向を横切って振れる
    float bestOffset = 0.0f;
    float bestRoom = HorizontalRoom(behindYaw);
    for (float sign : { preferred, -preferred })
    {
        for (float offset = WALL_SLIDE_SEARCH_STEP; offset <= WALL_SLIDE_MAX + 0.001f; offset += WALL_SLIDE_SEARCH_STEP)
        {
            const float room = HorizontalRoom(behindYaw + sign * offset);
            if (room >= needed)
                return sign * offset;
            if (room > bestRoom + 0.5f)
            {
                bestRoom = room;
                bestOffset = sign * offset;
            }
        }
    }
    // どこにも十分な余地が無ければ、最も余地のある向きにする。足りない分は距離を縮めて収める
    return bestOffset;
}

//----------------------------------------------------------------------------
//! 視点操作の途中の状態 (溜めた回転・スティックの速さ・自動追従の効き) を捨てる
//----------------------------------------------------------------------------
void ThirdPersonCamera::ClearLookState()
{
    m_pendingYaw = 0.0f;
    m_pendingPitch = 0.0f;
    m_stickYawSpeed = 0.0f;
    m_stickPitchSpeed = 0.0f;
    m_autoFollowWeight = 0.0f;
}

//----------------------------------------------------------------------------
//! カメラをプレイヤーの背後へ回す。ロックオンできる敵がいないときにロックオンの入力を押した場合に使う
//----------------------------------------------------------------------------
void ThirdPersonCamera::RequestRecenter(float playerYaw)
{
    m_recenterYaw = BehindPlayerYaw(playerYaw);
    m_recenterActive = true;
}

//----------------------------------------------------------------------------
//! ロックオンしていないときのカメラの距離を設定する
//----------------------------------------------------------------------------
void ThirdPersonCamera::SetLookDistance(float distance)
{
    m_lookDistance = std::clamp(distance, 3.0f, 100.0f);
}

//----------------------------------------------------------------------------
//! 闘技場の壁や敵の体がプレイヤーとカメラの間に入る場合に、カメラを引き寄せる距離を設定する
//----------------------------------------------------------------------------
void ThirdPersonCamera::SetCollisionDistance(float distance)
{
    // 上限を通常時の距離 m_lookDistance で切ると、ロックオン中 (最大112) の衝突で、ぶつかっていない分まで縮むため、上限は設けない
    m_collisionDistance = distance < 0.0f ? -1.0f : std::max(distance, 3.0f);
}

//----------------------------------------------------------------------------
//! 命中の手応えとして、カメラを短く揺らす
//----------------------------------------------------------------------------
void ThirdPersonCamera::TriggerShake(float strength, float duration)
{
    if (strength <= 0.0f || duration <= 0.0f)
        return;
    // 連続で命中したときに揺れが累積して画面が見えなくならないよう、強い方だけを使う
    if (strength >= m_shakeStrength)
    {
        m_shakeStrength = strength;
        m_shakeDuration = duration;
        m_shakeTime = 0.0f;
    }
}

//----------------------------------------------------------------------------
//! 戦闘への遷移の補間・命中の揺れ・範囲の制限を加えて、カメラの位置と注視点を設定する
//----------------------------------------------------------------------------
void ThirdPersonCamera::ApplyView(
    const Vector3& position,
    const Vector3& lookat,
    float deltaSeconds)
{
    Vector3 basePosition = position;
    Vector3 baseLookat = lookat;
    if (m_battleTransitionActive)
    {
        m_battleTransitionTime += std::max(deltaSeconds, 0.0f);
        const float linearT = std::clamp(
            m_battleTransitionTime / BATTLE_TRANSITION_SECONDS,
            0.0f,
            1.0f);
        // smoothstep で始まりと終わりの速さを落とし、演出から操作のカメラへの切り替えを滑らかに見せる
        const float t = linearT * linearT * (3.0f - 2.0f * linearT);
        basePosition = Vector3::Lerp(m_battleTransitionStartPosition, position, t);
        baseLookat = Vector3::Lerp(m_battleTransitionStartLookat, lookat, t);
        if (linearT >= 1.0f)
            m_battleTransitionActive = false;
    }

    // 命中の揺れは、補間を終えた位置へ最後に足す。補間の始点に含めると揺れが減衰せずに残るため
    Vector3 shakeOffset(0.0f, 0.0f, 0.0f);
    if (m_shakeStrength > 0.0f && m_shakeDuration > 0.0f)
    {
        m_shakeTime += std::max(deltaSeconds, 0.0f);
        const float progress = std::clamp(m_shakeTime / m_shakeDuration, 0.0f, 1.0f);
        if (progress >= 1.0f)
        {
            m_shakeStrength = 0.0f;
        }
        else
        {
            // 残り時間の割合の2乗で減衰させ、最初を強く、収まりを速くする
            const float decay = (1.0f - progress) * (1.0f - progress);
            const float amplitude = m_shakeStrength * decay;
            // 軸ごとに周波数をずらし、単純な往復ではなく不規則な揺れに見せる
            const float t = m_shakeTime;
            shakeOffset = Vector3(
                std::sinf(t * 62.0f) * amplitude,
                std::sinf(t * 48.0f + 1.7f) * amplitude * 0.8f,
                std::sinf(t * 55.0f + 3.1f) * amplitude * 0.6f);
        }
    }

    Vector3 finalPosition = basePosition + shakeOffset;
    if (m_boundaryRadius > 0.0f)
    {
        // 中心へ向かって押し戻す。入力に対して連続な変換なので、円に触れても画面は跳ねない
        const float radius = std::sqrt(finalPosition.x * finalPosition.x + finalPosition.z * finalPosition.z);
        if (radius > m_boundaryRadius)
        {
            const float scale = m_boundaryRadius / radius;
            finalPosition.x *= scale;
            finalPosition.z *= scale;
        }
    }
    m_camera.SetPosition(finalPosition);
    // 注視点も少しだけ揺らす。位置だけ動かすと視線の向きが変わらず、揺れではなく平行移動に見える
    m_camera.SetLookat(baseLookat + shakeOffset * 0.35f);
}
