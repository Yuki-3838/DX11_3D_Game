//----------------------------------------------------------------------------
//! @file   enemy.cpp
//! @brief  竜の敵の AI の状態の進行、攻撃の選択、怯み・怒り・弱り具合、描画用の構えの計算
//----------------------------------------------------------------------------
#include <cstdint>
#include <cmath>
#include <algorithm>
#include "enemy.h"
#include "player.h"
#include "../system/transform.h"

namespace
{
    //----------------------------------------------------------------------------
    //! 角度（ラジアン）を -π〜π の範囲へ収める
    //! @param  [in] angle 収める前の角度
    //! @return 収めた後の角度
    //----------------------------------------------------------------------------
    float WrapAngle(float angle)
    {
        while (angle > PI) angle -= PI * 2.0f;
        while (angle < -PI) angle += PI * 2.0f;
        return angle;
    }
}    // namespace

//----------------------------------------------------------------------------
//! 所属するシーンを受け取って作る
//----------------------------------------------------------------------------
enemy::enemy(IScene* scene)
    : gameobject(scene)
{
}

//----------------------------------------------------------------------------
//! 狙うプレイヤーを設定する
//----------------------------------------------------------------------------
void enemy::setTarget(player* target)
{
    m_target = target;
}

//----------------------------------------------------------------------------
//! このフレームの移動量を返す
//----------------------------------------------------------------------------
Vector3 enemy::getVel() const
{
    return m_move;
}

//----------------------------------------------------------------------------
//! このフレームの移動量を設定する
//----------------------------------------------------------------------------
void enemy::setVel(const Vector3& vel)
{
    m_move = vel;
}

//----------------------------------------------------------------------------
//! 今の AI の状態を返す
//----------------------------------------------------------------------------
enemy::MotionState enemy::getMotionState() const
{
    return m_motionState;
}

//----------------------------------------------------------------------------
//! AI の状態と怯み・怒り・弱り具合を戦闘の開始時の値へ戻す
//----------------------------------------------------------------------------
void enemy::resetEncounter()
{
    m_motionState = MotionState::Approach;
    m_stateTime = 0.0f;
    m_move = Vector3(0.0f, 0.0f, 0.0f);
    m_locomotionSpeed = 0.0f;
    m_brakingForAttack = false;
    m_spacingDistance = 0.0f;
    m_spacingBraking = false;
    m_spacingHop = false;
    m_circleDirection = 1.0f;
    m_posture = 0.0f;
    m_rageDamage = 0.0f;
    m_rageSeconds = 0.0f;
    m_rageCount = 0;
    m_flinchCount = 0;
    m_condition = Combat::EnemyCondition::Healthy;
    m_conditionTime = 0.0f;
    m_rangedCooldown = 0.0f;
    m_chargeStunned = false;
    m_playerFallen = false;
    m_victoryRoarDone = false;
}

//----------------------------------------------------------------------------
//! 体力が 0 になったときに呼ぶ。倒れるクリップの再生へ移り、以後は動かない
//----------------------------------------------------------------------------
void enemy::beginDeath()
{
    // changeState の後では状態が変わって求められないため、先に今の傾きを残す
    m_deathPoseStart = getAttackPoseOffset();
    m_move = Vector3(0.0f, 0.0f, 0.0f);
    m_locomotionSpeed = 0.0f;
    changeState(MotionState::Dead);
}

//----------------------------------------------------------------------------
//! 攻撃の後の隙 (Recovery) の最中なら true を返す
//----------------------------------------------------------------------------
bool enemy::isInRecovery() const
{
    return m_motionState == MotionState::Recovery;
}

//----------------------------------------------------------------------------
//! 今の状態に入ってからの時間（秒）を返す
//----------------------------------------------------------------------------
float enemy::getStateTime() const
{
    return m_stateTime;
}

//----------------------------------------------------------------------------
//! 攻撃の予兆を始めてからの時間（秒）を返す
//----------------------------------------------------------------------------
float enemy::getAttackElapsedSeconds() const
{
    return m_attackElapsed;
}

//----------------------------------------------------------------------------
//! 選択中の攻撃の種類を返す
//----------------------------------------------------------------------------
Combat::EnemyAttackKind enemy::getAttackKind() const
{
    return m_attackKind;
}

//----------------------------------------------------------------------------
//! 選択中の攻撃の時間と威力のデータを返す
//----------------------------------------------------------------------------
const Combat::AttackData& enemy::getAttackData() const
{
    return Combat::EnemyAttackOf(m_attackKind);
}

//----------------------------------------------------------------------------
//! 予兆の長さ（秒）を返す
//----------------------------------------------------------------------------
float enemy::windupSeconds() const
{
    return getAttackData().frames.anticipationSeconds;
}

//----------------------------------------------------------------------------
//! 判定が出ている長さ（秒）を返す
//----------------------------------------------------------------------------
float enemy::activeSeconds() const
{
    // 尾回転は「半回転 → 一拍 → 半回転」で、回数によって長さが変わる
    // 1回なら 0.80 秒、2回なら 0.80 + 0.60 + 0.80 = 2.20 秒
    // 戦闘判定 (OneVsOneCombat) も同じ計算をするため、判定とアニメーションの時間はそろう
    if (m_attackKind == Combat::EnemyAttackKind::TailSpin)
        return Combat::EnemySpinActiveSeconds(m_spinHalfTurns);
    // 叩き付けの2連は、右の判定・間・左の判定を足した長さ。戦闘判定と同じ関数で求めて時刻をそろえる
    if (isSlamCombo())
        return Combat::EnemySlamComboActiveSeconds();
    return getAttackData().frames.activeSeconds;
}

//----------------------------------------------------------------------------
//! 尾回転で回っている最中 (Active) なら true を返す
//----------------------------------------------------------------------------
bool enemy::isTailSpinning() const
{
    return m_motionState == MotionState::Active &&
        m_attackKind == Combat::EnemyAttackKind::TailSpin;
}

//----------------------------------------------------------------------------
//! 半回転と半回転の間で一拍おいている最中なら true を返す
//----------------------------------------------------------------------------
bool enemy::isTailSpinPausing() const
{
    if (!isTailSpinning())
        return false;
    return Combat::EnemySpinPhaseAt(m_stateTime, m_spinHalfTurns).pausing;
}

//----------------------------------------------------------------------------
//! 突進で走っている最中 (Active) なら true を返す
//----------------------------------------------------------------------------
bool enemy::isChargeRunning() const
{
    return m_motionState == MotionState::Active &&
        m_attackKind == Combat::EnemyAttackKind::Charge;
}

//----------------------------------------------------------------------------
//! 走り終えて滑りながら止まっている最中なら true を返す
//----------------------------------------------------------------------------
bool enemy::isChargeSkidding() const
{
    return m_motionState == MotionState::Recovery &&
        m_attackKind == Combat::EnemyAttackKind::Charge &&
        !m_chargeStunned &&
        m_stateTime < Combat::Tuning::ENEMY_CHARGE_SKID_SECONDS;
}

//----------------------------------------------------------------------------
//! 壁にぶつかってよろめいている最中なら true を返す
//----------------------------------------------------------------------------
bool enemy::isChargeStunned() const
{
    return m_motionState == MotionState::Recovery && m_chargeStunned;
}

//----------------------------------------------------------------------------
//! 走っている最中に壁で止められたことを知らせる。走るのをやめ、その場で長くよろめく
//----------------------------------------------------------------------------
bool enemy::notifyChargeBlocked()
{
    if (!isChargeRunning())
        return false;
    // 走りを打ち切って隙へ移る。よろめきの分だけ隙が長くなる (recoverySeconds)
    const Combat::EnemyPoseOffset before = getAttackPoseOffset();
    const float chestBefore = getAttackChestLift();
    changeState(MotionState::Recovery);
    m_chargeStunned = true;
    // よろめきは怯みと同じ動きを使う。顔を背ける向きは毎回入れ替える
    m_flinchYawSign = -m_flinchYawSign;
    // よろめきの姿勢へ切り替えた後で、傾きのつなぎを取り直す
    carryPoseFrom(before, chestBefore);
    return true;
}

//----------------------------------------------------------------------------
//! 構えを求めるために渡す、尾回転の状態 (回る向き・半回転の回数・判定の長さ) を返す
//----------------------------------------------------------------------------
Combat::EnemySpinState enemy::getSpinState() const
{
    Combat::EnemySpinState state;
    state.sign = m_spinSign;                   // 回る向き。+1 か -1
    state.halfTurns = m_spinHalfTurns;         // 半回転の回数
    state.activeSeconds = activeSeconds();     // 判定が出ている長さ（秒）
    return state;
}

//----------------------------------------------------------------------------
//! 回転の進み具合（0〜1）を返す。回転の前は 0、隙では 1
//----------------------------------------------------------------------------
float enemy::getSpinProgress() const
{
    if (m_attackKind != Combat::EnemyAttackKind::TailSpin)
        return 0.0f;
    if (m_motionState == MotionState::Recovery)
        return 1.0f;
    if (m_motionState != MotionState::Active)
        return 0.0f;
    const int turns = std::max(1, m_spinHalfTurns);
    return Combat::EnemySpinPhaseAt(m_stateTime, turns).turnedHalfTurns /
        static_cast<float>(turns);
}

//----------------------------------------------------------------------------
//! 尾回転のモーションの再生位置（秒）を返す。尾回転の溜め・判定・隙の間でなければ負の値
//----------------------------------------------------------------------------
float enemy::getTailSpinClipSeconds() const
{
    if (m_attackKind != Combat::EnemyAttackKind::TailSpin)
        return -1.0f;
    switch (m_motionState)
    {
    case MotionState::Windup:
        return Combat::EnemySpinClipSeconds(0, m_stateTime, windupSeconds(), m_spinHalfTurns);
    case MotionState::Active:
        return Combat::EnemySpinClipSeconds(1, m_stateTime, 0.0f, m_spinHalfTurns);
    case MotionState::Recovery:
        return Combat::EnemySpinClipSeconds(2, m_stateTime, recoverySeconds(), m_spinHalfTurns);
    default:
        return -1.0f;
    }
}

//----------------------------------------------------------------------------
//! 尾回転の溜めに入ったときに回る向きを決める
//----------------------------------------------------------------------------
void enemy::chooseTailSpinSign(const Vector3& targetPosition)
{
    // 尾は正面の反対を向いている。回す向きは、尾がプレイヤーへ早く届く側を選ぶ
    const float tailYawNow = WrapAngle(m_srt.rot.y + PI);
    const float delta = WrapAngle(angleToTarget(targetPosition) - tailYawNow);
    // 予兆の間は正面をプレイヤーへ向けているため、尾はほぼ真後ろ (差が ±180 度付近) になる
    // その場合はどちらへ回しても尾が通るため、前回と逆向きにして、いつも同じ側から尾が来ると覚えられないようにする
    constexpr float AMBIGUOUS_ANGLE = 2.6f;    // ほぼ真後ろとみなす角度の差（ラジアン、約 150 度）
    if (std::abs(delta) >= AMBIGUOUS_ANGLE)
        m_spinSign = -m_spinSign;
    else
        m_spinSign = delta >= 0.0f ? 1.0f : -1.0f;
    m_spinSignChosen = true;
}

//----------------------------------------------------------------------------
//! 尾回転に入る瞬間に、回り始めの向きを決める
//----------------------------------------------------------------------------
void enemy::beginTailSpin(const Vector3& targetPosition)
{
    // 溜めを飛ばして入ったときなど、溜めの始めに決めていなければここで決める
    if (!m_spinSignChosen)
        chooseTailSpinSign(targetPosition);
    m_spinSignChosen = false;    // 次の尾回転の溜めでまた決める
    m_spinStartYaw = m_srt.rot.y;
}

//----------------------------------------------------------------------------
//! 攻撃の後の隙の長さ（秒）を返す
//----------------------------------------------------------------------------
float enemy::recoverySeconds() const
{
    // 弱っているほど攻撃の後の隙が長い。攻撃が効いていることが隙の長さからも伝わり、終盤ほど反撃しやすくなる
    const float scale =
        m_condition == Combat::EnemyCondition::Dying ? Combat::Tuning::ENEMY_DYING_RECOVERY_SCALE :
        m_condition == Combat::EnemyCondition::Tired ? Combat::Tuning::ENEMY_TIRED_RECOVERY_SCALE :
        1.0f;
    // 突進で壁にぶつかったときは、よろめいている分だけ長く動けない
    const float stun = m_chargeStunned ? Combat::Tuning::ENEMY_CHARGE_WALL_STUN_SECONDS : 0.0f;
    return getAttackData().frames.recoverySeconds * scale + stun;
}

//----------------------------------------------------------------------------
//! 予兆の間にプレイヤーの方へ向き直る速さ (差の何割を1秒で詰めるか) を返す
//----------------------------------------------------------------------------
float enemy::windupTurnRate() const
{
    const float windupRatio = m_stateTime / std::max(0.01f, windupSeconds());
    switch (m_attackKind)
    {
    // 尾回転はその場で踏ん張って回る準備をする攻撃のため、向き直りを遅くする
    case Combat::EnemyAttackKind::TailSpin:
        return 2.2f;
    // 火球と突進は、予兆の終わり際で向き直りを止めて狙いを決める
    // 最後まで追いかけると、吐いた瞬間や走り出した瞬間の向きが常にプレイヤーの方になり、溜めを見て横へずれる避け方が成り立たない
    // 止めた後にプレイヤーが動いた分だけ外れる
    case Combat::EnemyAttackKind::Fireball:
        return windupRatio >= Combat::Tuning::ENEMY_FIREBALL_AIM_LOCK_RATIO ? 0.0f : 3.5f;
    case Combat::EnemyAttackKind::Charge:
        return windupRatio >= Combat::Tuning::ENEMY_CHARGE_AIM_LOCK_RATIO ? 0.0f : 3.0f;
    default:
        return 3.5f;
    }
}

//----------------------------------------------------------------------------
//! 離れた相手への攻撃を出せる状態なら true を返す
//----------------------------------------------------------------------------
bool enemy::canUseRangedAttack() const
{
    return m_rangedCooldown <= 0.0f;
}

//----------------------------------------------------------------------------
//! 攻撃すると決めたときに呼ぶ。向きがそろっていれば攻撃を選んで予兆へ入り、そろっていなければ向き直る
//----------------------------------------------------------------------------
void enemy::requestAttack(float distance, const Vector3& targetPosition)
{
    // 歩いている最中なら、まず歩きながら止まる (update の m_brakingForAttack の処理)。止まりきったらここへ戻る
    if (!m_brakingForAttack && std::abs(m_locomotionSpeed) > BRAKE_DONE_SPEED &&
        (m_motionState == MotionState::Approach || m_motionState == MotionState::Circle ||
         m_motionState == MotionState::Retreat))
    {
        m_brakingForAttack = true;
        return;
    }
    const float facingError = facingErrorTo(targetPosition);
    // 背後の近くにいる相手には、2回に1回は向き直らずに尾回転で応じる
    // 毎回向き直るだけだと、背後に回れば必ず安全な時間ができてしまう
    if (!m_forceAttackKind &&
        facingError >= BEHIND_ANGLE &&
        distance <= Combat::Tuning::ENEMY_SPIN_HIT_RANGE)
    {
        m_behindDecisionCounter = (m_behindDecisionCounter + 1) % 2;
        if (m_behindDecisionCounter == 0)
        {
            selectNextAttack(distance, true);
            beginChosenAttack(distance, targetPosition);
            return;
        }
    }
    // 正面が向いていなければ、まずその場で向き直る。攻撃は向きがそろってから選ぶ (Turn の処理)
    if (facingError > ATTACK_ALIGN_ANGLE)
    {
        changeState(MotionState::Turn);
        return;
    }
    selectNextAttack(distance);
    beginChosenAttack(distance, targetPosition);
}

//----------------------------------------------------------------------------
//! 選んだ攻撃を始める。部位が届く距離より近い相手 (懐) なら、予兆の前に下がって間合いを取り直す
//----------------------------------------------------------------------------
void enemy::beginChosenAttack(float distance, const Vector3& targetPosition)
{
    // 下がってから振るため、懐へ入るだけでは安全にならない。予兆を見てもう一度踏み込めば外せる
    // 火球は、顎の下の相手へ吐くと前へ外れるため、後ろへ飛び退いて口の先に相手が来る距離を取ってから吐く
    // 歩いて下がると近い相手に付いて来られるため、普通の後退と同じ飛び退く速さで一気に離れる
    if (m_attackKind == Combat::EnemyAttackKind::Fireball &&
        distance < Combat::Tuning::ENEMY_CLOSE_FIREBALL_MIN_DISTANCE)
    {
        changeState(MotionState::Retreat);
        m_spacingDistance = Combat::Tuning::ENEMY_CLOSE_FIREBALL_STAND_DISTANCE;
        m_spacingHop = true;
        return;
    }
    const size_t index = static_cast<size_t>(m_attackKind);
    const float minStand = index < ATTACK_KIND_COUNT ? s_attackMinStandDistance[index] : 0.0f;
    if (minStand > 0.0f && distance < minStand)
    {
        changeState(MotionState::Retreat);
        m_spacingDistance = std::max(minStand, s_attackStandDistance[index]);
        return;
    }
    enterWindup(targetPosition);
}

//----------------------------------------------------------------------------
//! 移動の速さの倍率を返す。弱っているほど遅く、怒っている間は速い
//----------------------------------------------------------------------------
float enemy::moveSpeedScale() const
{
    const float condition =
        m_condition == Combat::EnemyCondition::Dying ? Combat::Tuning::ENEMY_DYING_MOVE_SCALE :
        m_condition == Combat::EnemyCondition::Tired ? Combat::Tuning::ENEMY_TIRED_MOVE_SCALE :
        1.0f;
    // 怒っている間は速い。弱っていても、怒れば一時的に持ち直して見える
    return condition * (isEnraged() ? Combat::Tuning::ENEMY_RAGE_MOVE_SCALE : 1.0f);
}

//----------------------------------------------------------------------------
//! 怒りに入るダメージのしきい値を返す
//----------------------------------------------------------------------------
float enemy::getRageThreshold() const
{
    // 怯み耐性と同じく、怒るたびに必要なダメージが増える
    return Combat::Tuning::ENEMY_RAGE_DAMAGE_THRESHOLD *
        std::pow(Combat::Tuning::ENEMY_RAGE_THRESHOLD_GROWTH, static_cast<float>(m_rageCount));
}

//----------------------------------------------------------------------------
//! ダメージを与えずに怒らせる
//----------------------------------------------------------------------------
void enemy::forceRage()
{
    m_rageDamage = 0.0f;
    m_rageSeconds = Combat::Tuning::ENEMY_RAGE_SECONDS;
    ++m_rageCount;
    changeState(MotionState::Roar);
}

//----------------------------------------------------------------------------
//! 受けたダメージを溜め、一定を超えたら怒る
//----------------------------------------------------------------------------
bool enemy::addRageDamage(float damage)
{
    m_rageDamage += std::max(0.0f, damage);
    // 怒りが途切れず続かないよう、怒っている最中は怒り直さない
    if (isEnraged() || m_rageDamage < getRageThreshold())
        return false;

    m_rageDamage = 0.0f;
    m_rageSeconds = Combat::Tuning::ENEMY_RAGE_SECONDS;
    ++m_rageCount;
    // 咆哮で知らせる。咆哮の間は攻撃が来ないため、プレイヤーが距離を取り直せる
    changeState(MotionState::Roar);
    return true;
}

//----------------------------------------------------------------------------
//! 攻撃の種類を固定する。nullptr で固定を解く
//----------------------------------------------------------------------------
void enemy::setForcedAttackKind(const Combat::EnemyAttackKind* kind)
{
    m_forceAttackKind = kind != nullptr;
    if (kind != nullptr)
        m_forcedAttackKind = *kind;
}

//----------------------------------------------------------------------------
//! 距離と直前の攻撃から次の攻撃を選ぶ
//----------------------------------------------------------------------------
void enemy::selectNextAttack(float distance, bool playerBehind)
{
    // 尾回転の回転数の出し分けに使う巡回の数。近接攻撃の種類は pickMeleeAttack で重みから選ぶ
    m_attackSelectCounter = (m_attackSelectCounter + 1) % 7;

    // 攻撃の種類を固定しているときは、固定した攻撃だけを出す。射程の条件も見ない
    if (m_forceAttackKind)
    {
        m_previousAttackKind = m_attackKind;
        m_attackKind = m_forcedAttackKind;
    }
    else if (distance >= Combat::Tuning::ENEMY_RANGED_MIN_DISTANCE)
    {
        // 離れた相手には火球か突進を出す。近接の4種類は届かないため候補に入れない
        // 基本は交互に出し、交互だけでは次が読めてしまうため、3回に1回だけ同じものを続ける
        m_rangedSelectCounter = (m_rangedSelectCounter + 1) % 3;
        const bool repeat = m_rangedSelectCounter == 0;
        const Combat::EnemyAttackKind other =
            m_previousRangedKind == Combat::EnemyAttackKind::Fireball
                ? Combat::EnemyAttackKind::Charge
                : Combat::EnemyAttackKind::Fireball;
        m_previousAttackKind = m_attackKind;
        m_attackKind = repeat ? m_previousRangedKind : other;
        // 突進が届かない遠さなら火球にする
        if (distance > Combat::Tuning::ENEMY_CHARGE_MAX_DISTANCE)
            m_attackKind = Combat::EnemyAttackKind::Fireball;
        m_previousRangedKind = m_attackKind;
    }
    else if (playerBehind)
    {
        // 背後の相手には向き直らずに尾回転を出す。正面の攻撃は向き直らないと届かない
        m_previousAttackKind = m_attackKind;
        m_attackKind = Combat::EnemyAttackKind::TailSpin;
    }
    else
    {
        m_previousAttackKind = m_attackKind;
        m_attackKind = pickMeleeAttack(distance);
        // 近くで火球か突進を出したときも、離れた相手への攻撃の交互の並びに数える
        if (m_attackKind == Combat::EnemyAttackKind::Fireball || m_attackKind == Combat::EnemyAttackKind::Charge)
            m_previousRangedKind = m_attackKind;
    }

    // 尾回転の回転数。半々で「半回転1回」と「半回転 → 一拍 → 半回転」を出し分ける
    // 予兆は1回でも2回でも同じため、回り切って止まるのを見てから踏み込むのが正しい応じ方になる
    // 一拍の後にもう半回転来るかどうかは、止まった体勢を見ないと分からない
    if (m_attackKind == Combat::EnemyAttackKind::TailSpin)
    {
        // 怒っている間は必ず2回続ける。回転が長くなり、踏み込める時間が減る
        m_spinHalfTurns = (isEnraged() || m_attackSelectCounter % 2 != 0)
            ? Combat::Tuning::ENEMY_SPIN_MAX_HALF_TURNS
            : 1;
    }

    // 怒っている間の叩き付けは、右の前脚の後に左の前脚でも振り下ろす
    // 1発目を避けた直後に踏み込むと2発目に当たるため、怒る前と同じ間合いでは反撃できない
    // 予兆は怒る前と同じ右の振り上げのため、2発目が来るかは怒っているかどうかで見分ける
    m_slamCombo = s_slamComboEnabled && isEnraged() &&
        m_attackKind == Combat::EnemyAttackKind::Slam;

    // 離れた相手への攻撃を出したら、しばらくは出さずに歩いて近づく。怒っている間は間隔が短い
    if (m_attackKind == Combat::EnemyAttackKind::Fireball ||
        m_attackKind == Combat::EnemyAttackKind::Charge)
    {
        m_rangedCooldown = RANGED_ATTACK_INTERVAL_SECONDS *
            (isEnraged() ? Combat::Tuning::ENEMY_RAGE_CIRCLE_SCALE : 1.0f);
    }
}

//----------------------------------------------------------------------------
//! 近接の候補から、状況で決めた重みに比例した確率で1つ選ぶ
//----------------------------------------------------------------------------
Combat::EnemyAttackKind enemy::pickMeleeAttack(float distance)
{
    // 完全なランダムでは同じ攻撃が続いて予兆を読む意味が薄れ、順番を固定すると暗記で避けられる
    // そのため、直前と同じ攻撃は選ばず、最近よく出した攻撃は出にくくしたうえで、状況に合う攻撃を出しやすくする
    using Combat::EnemyAttackKind;
    namespace T = Combat::Tuning;

    const player::MotionState playerMotion =
        m_target != nullptr ? m_target->getMotionState() : player::MotionState::Idle;
    const bool slamReaches = distance <= T::ENEMY_HIT_RANGE;

    struct Candidate
    {
        EnemyAttackKind kind;
        double weight;
    };
    constexpr int MAX_CANDIDATES = 6;
    Candidate candidates[MAX_CANDIDATES];
    int candidateCount = 0;

    // 叩き付け。届かない距離では出しにくくする。怒っている間は2連になるため出しやすくする
    {
        double w = T::ENEMY_PICK_WEIGHT_SLAM;
        if (!slamReaches)
            w *= T::ENEMY_PICK_SLAM_OUT_OF_RANGE_SCALE;
        if (isEnraged())
            w *= T::ENEMY_PICK_SLAM_RAGE_SCALE;
        candidates[candidateCount++] = { EnemyAttackKind::Slam, w };
    }
    // 薙ぎ払い。射程が広いため、叩き付けが届かない距離や、走り回る相手に出しやすくする
    {
        double w = T::ENEMY_PICK_WEIGHT_SWEEP;
        if (!slamReaches)
            w *= T::ENEMY_PICK_SWEEP_FAR_SCALE;
        if (playerMotion == player::MotionState::Run)
            w *= T::ENEMY_PICK_SWEEP_RUNNING_SCALE;
        candidates[candidateCount++] = { EnemyAttackKind::Sweep, w };
    }
    // 尾回転は距離を問わず候補に入れる。危ないのは正面ではなく側面と背後のため、正面の攻撃を避けた後に横へ回り込んで待つ立ち回りへの対策になる
    // 懐のプレイヤーには当たらないが、それは避け方として残す。重みを下げるだけにし、近ければ必ず安全とはしない
    {
        double w = T::ENEMY_PICK_WEIGHT_TAIL_SPIN;
        if (distance < T::ENEMY_SPIN_MIN_HIT_RANGE)
            w *= T::ENEMY_PICK_SPIN_TOO_CLOSE_SCALE;
        candidates[candidateCount++] = { EnemyAttackKind::TailSpin, w };
    }
    // 噛みつきは射程が短いため、近いときだけ候補に入れる。遠くから出しても当たらず、予兆を読む意味がなくなる
    // 足を止めて様子を見る相手には、予兆の短い噛みつきを出しやすくする
    if (distance <= T::ENEMY_BITE_HIT_RANGE)
    {
        double w = T::ENEMY_PICK_WEIGHT_BITE;
        if (playerMotion == player::MotionState::Idle)
            w *= T::ENEMY_PICK_BITE_IDLE_SCALE;
        candidates[candidateCount++] = { EnemyAttackKind::Bite, w };
    }
    // 近い相手にも、ときどき火球と突進を出す。離れたときだけに限ると、近くにいれば来ないと覚えられる
    // 離れた相手への攻撃と同じ待ち時間を使い、近くで出した直後に遠くからまた出す連発を防ぐ (待ち時間は selectNextAttack で入れる)
    if (canUseRangedAttack())
    {
        // 火球は、顎の下の相手には飛び退いて間合いを取ってから吐く (beginChosenAttack)
        candidates[candidateCount++] = { EnemyAttackKind::Fireball, T::ENEMY_PICK_WEIGHT_CLOSE_FIREBALL };
        candidates[candidateCount++] = { EnemyAttackKind::Charge, T::ENEMY_PICK_WEIGHT_CLOSE_CHARGE };
    }

    double weights[MAX_CANDIDATES] = {};
    double total = 0.0;
    for (int i = 0; i < candidateCount; ++i)
    {
        const size_t kindIndex = static_cast<size_t>(candidates[i].kind);
        double w = candidates[i].weight;
        // 直前に実際に出した攻撃は選ばない
        // m_attackKind とは比べない。選んだのに咆哮や怯みで取りやめた攻撃が入っていることがあり、その1つ前に出した攻撃が続いてしまう
        if (m_hasStartedAttack && candidates[i].kind == m_lastStartedAttackKind)
            w = 0.0;
        // 最近よく出した攻撃ほど出にくくし、しばらく出していない攻撃ほど出しやすくする
        // 重みの低い尾回転や近くでの火球は、出しやすくしないと1回の戦闘で一度も出ないことがある
        // 初めて遊ぶ人が1回の戦闘で竜の技をひと通り見られるようにするため
        else if (kindIndex < ATTACK_KIND_COUNT)
        {
            w /= 1.0 + T::ENEMY_PICK_RECENT_PENALTY * m_recentAttackUse[kindIndex];
            const int sinceUse = m_startedAttackCount - m_lastStartedAttackNumber[kindIndex];
            const int waited = std::clamp(sinceUse - T::ENEMY_PICK_WAIT_GRACE, 0, T::ENEMY_PICK_WAIT_MAX);
            w *= 1.0 + T::ENEMY_PICK_WAIT_GAIN * waited;
        }
        weights[i] = w;
        total += w;
    }
    // 候補がすべて重み 0 になることは無いが (候補は3つ以上で、0 にするのは直前の1つだけ)、念のため叩き付けにする
    if (total <= 0.0)
        return EnemyAttackKind::Slam;

    const size_t picked = m_attackRandom.weightedIndex(
        std::span<const double>(weights, static_cast<size_t>(candidateCount)));
    return candidates[picked].kind;
}

//----------------------------------------------------------------------------
//! 描画に使う位置・向き・大きさを返す
//----------------------------------------------------------------------------
SRT enemy::getRenderSRT() const
{
    SRT renderSrt = m_srt;
    // ドラゴンのモデルは傾いた姿勢で作られているため、描画の姿勢にだけピッチを加えて頭部と胴体を正しく見せる
    renderSrt.rot.x += PI * 0.5f;
    renderSrt.pos.y += m_visualGroundOffsetY;

    // 攻撃の種類ごとに違う構えを、描画の姿勢にだけ足す
    // 構えを足さないと、同じクリップを使う攻撃が再生速度の違いにしか見えず、プレイヤーは HUD の文字でしか区別できない
    // 壁との衝突・接地・敵の AI の判断に影響させないため、物理の SRT は変えない
    // m_visualGroundOffsetY は GameScene でこの傾きを含めて計算する。傾けると足元の最下点が変わるため、含めないと攻撃のたびに地面へ埋まる
    const Combat::EnemyPoseOffset pose = getAttackPoseOffset();
    renderSrt.rot.x += pose.pitch;
    renderSrt.rot.y += pose.yaw;
    // 尾回転のモーションには体の向きの回転 (半回転) まで入っている
    // 回っている間と隙の間は、物理の向き (当たり判定が見る、回り始めから回った向き) ではなく回り始めの向きで描き、回転はクリップで見せる
    // クリップの回転と物理の向きは、半回転の始めと終わりで同じになるように作ってある
    // 状態ではなく、骨に当てている姿勢が尾回転のクリップかどうかで決める (GameScene で更新のたびに設定する)
    // 状態はアニメーションの更新の後で変わるため、状態で決めると、回っている途中で怯んだ1フレームだけ回転の途中の姿勢を物理の向きで描き、体が一瞬別の向きを向く
    if (m_renderSpinFromClip)
    {
        renderSrt.rot.y = m_spinStartYaw + pose.yaw;
    }
    else if (m_spinExitYawWeight > 0.0f)
    {
        renderSrt.rot.y -= m_spinExitYawWeight * WrapAngle(m_srt.rot.y - m_spinStartYaw);
    }
    return renderSrt;
}

//----------------------------------------------------------------------------
//! モデルの足元を地面に合わせるための、描画の高さのずれを設定する
//----------------------------------------------------------------------------
void enemy::setVisualGroundOffsetY(float offsetY)
{
    m_visualGroundOffsetY = offsetY;
}

//----------------------------------------------------------------------------
//! 位置・向き・大きさを原点の既定値に置き、AI の状態を近づく状態へ戻す
//----------------------------------------------------------------------------
void enemy::init()
{
    m_srt.pos = Vector3(0, 0, 0);
    m_srt.scale = Vector3(1.0f, 1.0f, 1.0f);
    m_srt.rot = Vector3(0, 0, 0);
    m_move = Vector3(0, 0, 0);
    m_locomotionSpeed = 0.0f;
    m_motionState = MotionState::Approach;
    m_stateTime = 0.0f;
    m_poseCarry = {};
    m_chestCarry = 0.0f;
    m_circleDirection = 1.0f;
}

//----------------------------------------------------------------------------
//! AI の状態を1フレームぶん進める
//----------------------------------------------------------------------------
void enemy::update(uint64_t dt)
{
    if (m_target == nullptr) return;

    const float deltaSec = std::clamp(static_cast<float>(dt) * 0.000001f, 0.0f, MAX_DELTA_SECONDS);
    const Vector3 targetPosition = m_target->getSRT().pos;
    const float distance = distanceToTarget(targetPosition);
    m_stateTime += deltaSec;
    {
        const float keep = std::exp(-deltaSec / POSE_CARRY_SECONDS);
        m_poseCarry.pitch *= keep;
        m_poseCarry.yaw *= keep;
        m_chestCarry *= keep;
    }
    // 予兆から隙までを1本のクリップとして再生するため、攻撃の間はまとめて時間を数える
    if (m_motionState == MotionState::Windup ||
        m_motionState == MotionState::Active ||
        m_motionState == MotionState::Recovery)
    {
        m_attackElapsed += deltaSec;
    }
    m_move = Vector3(0, 0, 0);
    m_conditionTime += deltaSec;
    // 決着の後。倒れた敵は何もしない
    if (m_motionState == MotionState::Dead)
        return;
    if (m_motionState == MotionState::Standby)
    {
        // 歩いていた勢いは、その場でぴたりと止めずに数歩で止める
        driveLocomotion(0.0f, deltaSec, LOCOMOTION_ACCEL, LOCOMOTION_DECEL);
        m_srt.pos += m_move;
        // 一拍おいて勝利の咆哮を上げる。咆哮の後はここへ戻り、立っているだけになる
        if (!m_victoryRoarDone && m_stateTime >= VICTORY_ROAR_DELAY_SECONDS)
        {
            m_victoryRoarDone = true;
            changeState(MotionState::Roar);
        }
        return;
    }
    // プレイヤーを倒したら、出している攻撃 (判定中・隙) だけは最後まで動かす
    // 誰もいないところへ攻撃を出さないよう、予兆は取り消す
    if (m_playerFallen &&
        m_motionState != MotionState::Active &&
        m_motionState != MotionState::Recovery &&
        m_motionState != MotionState::Roar)
    {
        changeState(MotionState::Standby);
        return;
    }
    // 怒っている時間を減らす。切れたら普通の動きへ戻る
    m_rageSeconds = std::max(0.0f, m_rageSeconds - deltaSec);
    // 離れた相手への攻撃の待ち時間は、その攻撃を出し終わってから数える
    // 出している最中から数えると、近くから突進して遠くで止まった時点で待ち時間が明けていて、すぐ火球が続いてしまう
    const bool rangedAttackInProgress =
        (m_attackKind == Combat::EnemyAttackKind::Fireball || m_attackKind == Combat::EnemyAttackKind::Charge) &&
        (m_motionState == MotionState::Windup || m_motionState == MotionState::Active ||
         m_motionState == MotionState::Recovery || (m_motionState == MotionState::Retreat && m_spacingHop));
    if (!rangedAttackInProgress)
        m_rangedCooldown = std::max(0.0f, m_rangedCooldown - deltaSec);
    // 攻撃を当てない時間が続くと怯み値は減っていく
    m_posture = std::max(
        0.0f, m_posture - Combat::Tuning::ENEMY_POSTURE_RECOVERY_PER_SECOND * deltaSec);

    // 攻撃させない設定のときは、その場でプレイヤーの方を向くだけにする
    // 咆哮 (怒り) と怯みはどちらも攻撃ではなく、見た目の確認に使うため、この設定でも出す
    if (m_passive && m_motionState != MotionState::Flinch && m_motionState != MotionState::Roar)
    {
        if (m_motionState != MotionState::Circle)
            changeState(MotionState::Circle);
        m_locomotionSpeed = 0.0f;
        faceTarget(targetPosition, deltaSec, 4.0f, APPROACH_TURN_SPEED);
        return;
    }

    // 咆哮の間は何もせず、攻撃の判断もしない
    // 咆哮の終わりの判定は必ずここで行う。下の switch へは咆哮の間に届かないため、switch に書くと一度吠えた敵が二度と動かなくなる
    if (m_motionState == MotionState::Roar)
    {
        if (m_stateTime < Combat::Tuning::ENEMY_RAGE_ROAR_SECONDS)
        {
            // 歩いている最中に怒ったときは、勢いを短い時間で止め、踏みとどまってから吠える
            driveLocomotion(0.0f, deltaSec, LOCOMOTION_ACCEL, LOCOMOTION_STOP_DECEL);
            m_srt.pos += m_move;
            return;
        }
        // 勝利の咆哮の後は立っているだけ
        if (m_playerFallen)
        {
            changeState(MotionState::Standby);
            return;
        }
        // 吠え終わったら周回へ戻す。この先は通常どおり動く
        changeState(MotionState::Circle);
    }

    // 攻撃すると決めて、歩きながら止まっている最中。プレイヤーの方へ向きながら減速し、止まりきったら攻撃へ移る
    if (m_brakingForAttack)
    {
        faceTarget(targetPosition, deltaSec, 6.0f, APPROACH_TURN_SPEED * moveSpeedScale());
        driveLocomotion(0.0f, deltaSec, LOCOMOTION_ACCEL, BRAKE_DECEL);
        m_srt.pos += m_move;
        if (std::abs(m_locomotionSpeed) <= BRAKE_DONE_SPEED)
        {
            m_brakingForAttack = false;
            m_locomotionSpeed = 0.0f;
            requestAttack(distanceToTarget(targetPosition), targetPosition);
        }
        return;
    }

    if (m_motionState == MotionState::Approach && distance <= ATTACK_DISTANCE)
    {
        // 大型の敵は衝突の押し戻しで攻撃を決める距離の少し外側で止まることがあるため、敵の中心がその距離へ完全に入ることは条件にしない
        requestAttack(distance, targetPosition);
    }
    // 怒っている間は周回が短く、次の攻撃がすぐ来る
    const float circleScale =
        isEnraged() ? Combat::Tuning::ENEMY_RAGE_CIRCLE_SCALE : 1.0f;
    const bool rangedReady =
        canUseRangedAttack() && distance >= Combat::Tuning::ENEMY_RANGED_MIN_DISTANCE;
    // 離れた相手へ近づいている最中。しばらく近づけなければ火球か突進に切り替える
    // 追いかけ続けるだけでは、離れて待つプレイヤーが常に安全になる
    if (m_motionState == MotionState::Approach && rangedReady &&
        m_stateTime >= Combat::Tuning::ENEMY_RANGED_APPROACH_SECONDS * circleScale)
    {
        requestAttack(distance, targetPosition);
    }
    if (m_motionState == MotionState::Circle &&
        m_stateTime >= MIN_CIRCLE_SECONDS * circleScale)
    {
        if (distance <= ATTACK_DISTANCE)
        {
            requestAttack(distance, targetPosition);
        }
        // 大きく離れた (逃げた) 相手には、周回の時間を待たずに火球か突進を出す
        else if (rangedReady && distance >= Combat::Tuning::ENEMY_RANGED_FAR_DISTANCE)
        {
            requestAttack(distance, targetPosition);
        }
        // 大きく離れているのに離れた相手への攻撃を出せない (出した直後) ときは、歩いて近づく
        // 周回のままでは前へ出る速さが遅く、いつまでも近づけない
        else if (!rangedReady && distance >= Combat::Tuning::ENEMY_RANGED_FAR_DISTANCE)
        {
            changeState(MotionState::Approach);
        }
        else if (m_stateTime >= MAX_CIRCLE_SECONDS * circleScale)
        {
            // 周回を終える。近接が届かない距離なら火球か突進、そうでなければ近接の攻撃を出す
            if (rangedReady || distance <= ATTACK_DISTANCE + 32.0f)
                requestAttack(distance, targetPosition);
        }
    }

    // 回る速さの上限にも、移動の速さの倍率 (怒りで速く、弱ると遅く) を掛ける
    const float turnScale = moveSpeedScale();
    switch (m_motionState)
    {
    case MotionState::Approach:
        // 向きは上限つきで回すため、真横や後ろの相手へは弧を描きながら近づく
    {
        faceTarget(targetPosition, deltaSec, 8.0f, APPROACH_TURN_SPEED * turnScale);
        // 攻撃の予兆に入ると足を止めるため、最高速のまま入ると急に止まって見える
        // 攻撃を決める距離の 16 手前から歩みをゆるめ始め、入る瞬間は約 4 割の速さにしておく
        const float arrive = std::clamp(0.4f + (distance - ATTACK_DISTANCE) / 16.0f * 0.6f, 0.4f, 1.0f);
        driveLocomotion(APPROACH_SPEED * moveSpeedScale() * arrive, deltaSec, LOCOMOTION_ACCEL, LOCOMOTION_DECEL);
        break;
    }
    case MotionState::Circle:
    {
        // 周回はプレイヤーを向いたまま真横へ滑るのではなく、前へ歩きながら弧を描く
        // プレイヤーを見続けたまま横へ動かすと、前歩きのモーションのまま横へ滑り、常にこちらを見ている不自然な敵になる
        // 歩く向きはプレイヤーの方向から横へずらした向きで、ずらす量は距離で変える
        //   遠い     : 15 度ずらす (ほぼ近づく)
        //   好む距離 : 75 度ずらす (横腹を見せながら回る)
        //   近すぎる : 115 度ずらす (少し離れながら回る)
        const float t = std::clamp((distance - PREFERRED_DISTANCE) / 40.0f, -1.0f, 1.0f);
        const float offset = t >= 0.0f
            ? 1.31f + (0.26f - 1.31f) * t
            : 1.31f + (2.00f - 1.31f) * -t;
        const float desiredYaw = angleToTarget(targetPosition) + m_circleDirection * offset;
        // 止まった状態 (威嚇・怯みの後など) から歩き出すときは、少し待ってから速さと回る速さを上げていく
        // 描画は直前の姿勢から歩きへ 0.3 秒かけてつなぐため、その間に最初から全力で加速して向きを変えると、脚を運ばないまま体だけが横へ流れる
        float startRamp = 1.0f;
        if (m_circleFromStill)
        {
            const float r = std::clamp((m_stateTime - CIRCLE_START_DELAY) / CIRCLE_START_RAMP, 0.0f, 1.0f);
            startRamp = r * r * (3.0f - 2.0f * r);
        }
        turnTowardYaw(desiredYaw, deltaSec, 4.0f, CIRCLE_TURN_SPEED * turnScale * startRamp);
        driveLocomotion(CIRCLE_SPEED * moveSpeedScale() * startRamp, deltaSec, LOCOMOTION_ACCEL, LOCOMOTION_DECEL);
        break;
    }
    case MotionState::Turn:
    {
        // その場で足を踏み替えて向き直る。動かないため、この間が側面と背後を攻撃する機会になる
        // 向きがそろったら、その時の距離で攻撃を選ぶ。向き直っている間に離れられたら火球か突進になる
        faceTarget(targetPosition, deltaSec, 6.0f, TURN_IN_PLACE_SPEED * turnScale);
        // 歩いてきた勢いを数歩で止めながら向き直る
        driveLocomotion(0.0f, deltaSec, LOCOMOTION_ACCEL, LOCOMOTION_STOP_DECEL);
        if (facingErrorTo(targetPosition) <= ATTACK_ALIGN_ANGLE)
        {
            selectNextAttack(distance);
            beginChosenAttack(distance, targetPosition);
        }
        else if (m_stateTime >= TURN_TIMEOUT_SECONDS)
        {
            changeState(MotionState::Circle);
        }
        break;
    }
    case MotionState::Windup:
    {
        if (m_attackKind == Combat::EnemyAttackKind::TailSpin && !m_spinSignChosen)
            chooseTailSpinSign(targetPosition);
        const float turnRate = windupTurnRate();
        if (turnRate > 0.0f)
            faceTarget(targetPosition, deltaSec, turnRate, WINDUP_TURN_SPEED);
        // 予兆の間は動かない。攻撃のクリップは足を地面に着けた構えから始まるため、歩いてきた勢いで動かすと足が床を滑って見える
        // そのため、ここではすぐ止める。止まる瞬間の姿勢の変化は、歩きから攻撃へのクリップのつなぎで和らげる
        m_locomotionSpeed = 0.0f;
        if (m_stateTime >= windupSeconds())
        {
            if (m_attackKind == Combat::EnemyAttackKind::TailSpin)
                beginTailSpin(targetPosition);
            // 攻撃の踏み込みは攻撃ごとに決めた速さで動かす。歩きの勢いは持ち越さない
            m_locomotionSpeed = 0.0f;
            changeState(MotionState::Active);
        }
        break;
    }
    case MotionState::Active:
        if (m_attackKind == Combat::EnemyAttackKind::TailSpin)
        {
            // 体ごと回す。当たり判定も描画もこの物理の向きを見ているため、尾が通ったところに当たり、見た目と一致する
            // 見た目だけ回すと判定の向きとずれて、予兆と実際の攻撃が食い違う
            // 「半回転 → 一拍おいて構え直す → もう半回転」の拍子で回す。一続きに回すと、どこで止まるか読めない
            // 半回転ごとに出だしと止まり際をなめらかにして、止まった瞬間を見て取れるようにする
            const Combat::EnemySpinPhase spin =
                Combat::EnemySpinPhaseAt(m_stateTime, m_spinHalfTurns);
            m_srt.rot.y = WrapAngle(m_spinStartYaw + m_spinSign * PI * spin.turnedHalfTurns);
            // 回りながら少し流れる。踏み込みではないため小さくする
            // 止まって見せることがこの攻撃の読み合いのため、止まっている間は動かさない
            // 着いた足を引きずらないよう、流れるのは跳んで足が地面から離れている間だけにし、流れる距離が変わらないよう、その区間の短さの分だけ速くする
            // 尾回転のモーションがあるモデルは軸足を地面に着けたまま回るため流さない。流すと軸足が床を滑る
            if (!s_tailSpinFromClip && !spin.pausing && Combat::EnemySpinHopProgress(spin.segmentT) >= 0.0f)
                moveInFacingDirection(Combat::Tuning::ENEMY_SPIN_LUNGE_SPEED * deltaSec /
                    (Combat::Tuning::ENEMY_SPIN_HOP_END - Combat::Tuning::ENEMY_SPIN_HOP_START));
        }
        else if (m_attackKind == Combat::EnemyAttackKind::Charge)
        {
            // 予兆の終わりで決めた向きのまま、一直線に走る。向き直らないため、プレイヤーが横へ避けたらそのまま通り過ぎる
            // いきなり最高速にすると溜めから瞬間移動したように見えるため、走り出しは少しずつ速くする
            const float accel = std::clamp(
                m_stateTime / Combat::Tuning::ENEMY_CHARGE_ACCEL_SECONDS, 0.0f, 1.0f);
            moveInFacingDirection(
                Combat::Tuning::ENEMY_CHARGE_SPEED * accel * (2.0f - accel) * deltaSec);
        }
        else if (isSlamCombo())
        {
            // クリップで見せる攻撃のうち、叩き付けの2連だけは2発目の前に体を動かす
            // 地面に着いた足が床を滑らないよう、描画の側で振っていない3本の足を地面に留めて踏み替えさせる
            trackForSlamComboSecondHit(targetPosition, distance, deltaSec);
        }
        else if (!isAttackFromClip())
        {
            // 判定が出ている間は踏み込ませ、攻撃の有効時間を動きでも分かるようにする
            // 速さは攻撃ごとの表から求める。踏み込む距離が短いと、距離を取るだけで避けられてしまう
            moveInFacingDirection(Combat::EnemyLungeSpeedOf(m_attackKind) * deltaSec);
        }
        // 攻撃ごとのクリップで見せている攻撃は、体を動かさない
        // クリップは後ろ足を地面に着けたまま上体を前へ突き出す動き (噛みつきで約 16、爪で約 24 前へ出る) のため、
        // 踏み込みの移動を重ねると、足が地面に着いたまま床を滑って見える。前へ届く分はクリップの上体の動きで出す
        if (m_stateTime >= activeSeconds()) changeState(MotionState::Recovery);
        break;
    case MotionState::Recovery:
        // 突進の後は、走った勢いのまま滑って止まる。速さは二乗で落ち、約 28 進む
        // 走りの最高速から始めるため、走りから隙へ移る瞬間に速さが途切れない
        if (isChargeSkidding())
        {
            const float remain =
                1.0f - m_stateTime / Combat::Tuning::ENEMY_CHARGE_SKID_SECONDS;
            moveInFacingDirection(
                Combat::Tuning::ENEMY_CHARGE_SPEED * remain * remain * deltaSec);
        }
        if (m_stateTime >= recoverySeconds())
        {
            // 尾回転の後は後退させない。半回転1回なら背中を向けたまま止まっているため、そこから下がるとプレイヤーの方へ突っ込む動きになる
            // 後退は自分の正面の反対へ動く処理のため、向きが逆のときは前へ出る
            // 突進の後も、相手を通り過ぎて背中を向けているため同じ。火球の後はもともと離れている
            // 怒っている間は下がらずに次の攻撃へ移り、攻め続ける
            const bool keepDistance =
                m_attackKind == Combat::EnemyAttackKind::TailSpin ||
                m_attackKind == Combat::EnemyAttackKind::Charge ||
                m_attackKind == Combat::EnemyAttackKind::Fireball;
            if (shouldThreatenAfterRecovery(targetPosition))
                changeState(MotionState::Threat);
            else
                changeState(
                    (isEnraged() || keepDistance)
                        ? MotionState::Circle
                        : MotionState::Retreat);
        }
        break;
    // 咆哮 (Roar) はここへ来ない。上で先に処理し、終わりの判定も済ませている
    case MotionState::Flinch:
        // 怯んでいる間は何もしない。向き直りもしないため、背後へ回り込む機会になる
        // 明けたら周回へ戻す。後退させると、反撃に踏み込んだプレイヤーから逃げてしまい、怯ませた手応えが薄れる
        // 歩いている最中に怯んだときは、勢いでたたらを踏んで止まる
        driveLocomotion(0.0f, deltaSec, LOCOMOTION_ACCEL, LOCOMOTION_STOP_DECEL);
        if (m_stateTime >= Combat::Tuning::ENEMY_FLINCH_SECONDS)
            changeState(MotionState::Circle);
        break;
    case MotionState::Threat:
        // 威嚇。その場でうなって頭を振る。攻撃は来ないため、プレイヤーが大きく攻撃できる好機になる
        // 足を地面に着けたままのクリップのため、回すと足が滑る。体は回さない
        if (m_stateTime >= THREAT_SECONDS)
            changeState(MotionState::Circle);
        break;
    case MotionState::Retreat:
        faceTarget(targetPosition, deltaSec, 6.0f, APPROACH_TURN_SPEED * turnScale);
        if (m_spacingDistance > 0.0f)
        {
            // 下がる勢いのまま予兆へ入ると、足を地面に着けたクリップの構えが床を滑る
            // 止まるまでに進む距離 (速さの2乗 / 減速の2倍) を見込んで早めに止まり始め、止まりきってから予兆へ入る
            // 壁際やプレイヤーが付いてくる場合は離れられないため、SPACING_MAX_SECONDS でその場で振る
            const float speed = std::abs(m_locomotionSpeed);
            const float brakeDistance = speed * speed / (2.0f * BRAKE_DECEL);
            if (!m_spacingBraking &&
                (distance + brakeDistance >= m_spacingDistance || m_stateTime >= SPACING_MAX_SECONDS))
            {
                m_spacingBraking = true;
            }
            // 火球の前の飛び退きは、普通の後退と同じ速さで一気に下がる。ほかは数歩で下がる後ろ歩き
            const float spacingSpeed = m_spacingHop ? RETREAT_SPEED : SPACING_SPEED;
            driveLocomotion(m_spacingBraking ? 0.0f : -spacingSpeed * moveSpeedScale(),
                deltaSec, RETREAT_ACCEL, BRAKE_DECEL);
            if (m_spacingBraking && std::abs(m_locomotionSpeed) <= BRAKE_DONE_SPEED)
            {
                m_locomotionSpeed = 0.0f;
                enterWindup(targetPosition);
            }
            break;
        }
        driveLocomotion(-RETREAT_SPEED * moveSpeedScale(), deltaSec, RETREAT_ACCEL, LOCOMOTION_DECEL);
        if (m_stateTime >= RETREAT_SECONDS || distance >= RETREAT_DISTANCE)
        {
            m_circleDirection = -m_circleDirection;
            changeState(MotionState::Circle);
        }
        break;
    }

    // シーン側で update の前後の座標の差から壁やほかの敵との衝突を補正するため、ここで決めた移動を仮に反映する
    m_srt.pos += m_move;
}

//----------------------------------------------------------------------------
//! 叩き付けの2連で左の前脚を振り上げている間、プレイヤーへ向き直り、爪が届く距離まで間合いを詰め直す
//----------------------------------------------------------------------------
void enemy::trackForSlamComboSecondHit(const Vector3& targetPosition, float distance, float deltaSec)
{
    // 追い直すのは左の前脚を振り上げている間だけ。振り下ろし始めたら向きと位置を変えず、振り下ろしを見て避ける余地を残す
    const float trackStart = Combat::EnemySlamComboSecondWindupStartSeconds();
    const float trackEnd = Combat::EnemySlamComboSecondStartSeconds();
    if (m_stateTime < trackStart || m_stateTime >= trackEnd)
        return;
    turnTowardYaw(angleToTarget(targetPosition) + COMBO_AIM_YAW_OFFSET, deltaSec, 8.0f,
        COMBO_TRACK_TURN_SPEED * moveSpeedScale());

    // 爪が届く距離のデータが無いモデルは、向き直るだけにする
    const float standDistance = s_attackStandDistance[static_cast<size_t>(Combat::EnemyAttackKind::Slam)];
    if (standDistance <= 0.0f)
        return;
    // 振り上げの始めと終わりで速さを 0 にする山形の重み。急に動き出したり止まったりすると、留めた足の踏み替えが間に合わずに足が床を滑る
    const float progress = (m_stateTime - trackStart) / (trackEnd - trackStart);
    const float envelope = std::sin(std::clamp(progress, 0.0f, 1.0f) * PI);
    const float speed = std::clamp((distance - standDistance) * COMBO_TRACK_GAIN,
        -COMBO_TRACK_BACK_SPEED, COMBO_TRACK_FORWARD_SPEED) * envelope;
    // 向き直りの途中でも、正面ではなくプレイヤーの方向へ動く。横へ抜けた相手に正面へ進むと、離れていくことがある
    const float x = targetPosition.x - m_srt.pos.x;
    const float z = targetPosition.z - m_srt.pos.z;
    const float length = std::sqrt(x * x + z * z);
    if (length < 0.001f)
        return;
    m_move = Vector3(x / length, 0.0f, z / length) * (speed * deltaSec * Combat::EnemyReachScale());
}

//----------------------------------------------------------------------------
//! 隙が明けたときに威嚇するかを返す
//----------------------------------------------------------------------------
bool enemy::shouldThreatenAfterRecovery(const Vector3& targetPosition)
{
    // 攻撃を出し切った後、ときどき立ち止まってうなり、頭を振って威嚇する
    // 攻撃が来ないこの数秒が、プレイヤーが頭を狙って大きく攻撃できる好機になる
    // 毎回では間延びし、出さないと攻撃が途切れず息をつけないため、正面を向いて隙が明けた2回に1回にする
    // 怒っている間は攻め続けるため威嚇しない。背を向けている (尾回転の後など) ときは、向き直らずに威嚇すると見当違いの方へうなることになるため出さない
    if (!s_threatEnabled || m_passive || m_playerFallen || isEnraged())
        return false;
    if (facingErrorTo(targetPosition) > 1.05f)    // 約 60 度
        return false;
    m_threatCounter = (m_threatCounter + 1) % 2;
    return m_threatCounter == 0;
}

//----------------------------------------------------------------------------
//! 咆哮の動きをクリップで見せている最中なら true を返す
//----------------------------------------------------------------------------
bool enemy::isRoarFromClip() const
{
    return s_roarFromClip && (m_introRoarTime >= 0.0f || m_motionState == MotionState::Roar);
}

//----------------------------------------------------------------------------
//! 攻撃の動きをクリップで見せている最中なら true を返す
//----------------------------------------------------------------------------
bool enemy::isAttackFromClip() const
{
    if (currentAttackPhase() == Combat::EnemyAttackPhase::None)
        return false;
    // 尾回転のモーションがあるモデルは、溜め・回転・隙の形をすべてクリップで見せる
    if (s_tailSpinFromClip && m_attackKind == Combat::EnemyAttackKind::TailSpin)
        return true;
    return s_attacksFromClip && Combat::EnemyAttackUsesAttackClip(m_attackKind);
}

//----------------------------------------------------------------------------
//! 演出で加えている体の傾き・ひねり・高さを返す
//----------------------------------------------------------------------------
Combat::EnemyPoseOffset enemy::getAttackPoseOffset() const
{
    Combat::EnemyPoseOffset pose = computePoseOffset();
    pose.pitch += m_poseCarry.pitch;
    pose.yaw += m_poseCarry.yaw;
    return pose;
}

//----------------------------------------------------------------------------
//! 今の状態の式どおりの傾き (m_poseCarry を足す前) を返す
//----------------------------------------------------------------------------
Combat::EnemyPoseOffset enemy::computePoseOffset() const
{
    // 撮影と比較のため、構えを入れる前の見た目を再現する (dev_settings.ini の enemy_attack_pose=0)
    // 怯みと弱り具合の姿勢もまとめて切る。どれも同じ描画用の SRT へ足す演出のため、一部だけ残すと比較にならない
    if (!s_attackPoseEnabled)
        return Combat::EnemyPoseOffset{};
    // 咆哮と攻撃の動きをクリップで見せるモデルでは、全身の傾きを足さない
    if (isRoarFromClip() || isAttackFromClip())
        return Combat::EnemyPoseOffset{};

    // 登場の咆哮。登場の間は AI を進めないため、外から渡された時刻で姿勢を付ける
    if (m_introRoarTime >= 0.0f)
        return Combat::EnemyIntroRoarPose(m_introRoarTime);
    // 倒れた。倒れた瞬間の傾きを短い時間で 0 へ戻し、その後は倒れるクリップで見せる
    if (m_motionState == MotionState::Dead)
    {
        constexpr float DEATH_POSE_FADE_SECONDS = 0.30f;    // 倒れた瞬間の傾きを 0 へ戻す時間（秒）
        const float t = std::clamp(m_stateTime / DEATH_POSE_FADE_SECONDS, 0.0f, 1.0f);
        const float remain = 1.0f - t * t * (3.0f - 2.0f * t);
        Combat::EnemyPoseOffset pose = m_deathPoseStart;
        pose.pitch *= remain;
        pose.yaw *= remain;
        return pose;
    }
    // 咆哮は最優先。吠えている間は攻撃の構えも弱り具合の姿勢も出さない
    if (m_motionState == MotionState::Roar)
        return Combat::EnemyRoarPose(m_stateTime, Combat::Tuning::ENEMY_RAGE_ROAR_SECONDS);
    // 怯みは攻撃の構えより優先する。構えの途中で怯んだら、構えをやめてのけぞる
    if (m_motionState == MotionState::Flinch)
    {
        Combat::EnemyPoseOffset flinch = Combat::EnemyFlinchPose(
            m_stateTime, Combat::Tuning::ENEMY_FLINCH_SECONDS, m_flinchYawSign);
        // のけぞりがクリップにあるモデルは、前後の傾きをクリップで見せ、
        // 攻撃された側と反対へ顔を背ける向き (クリップにはない) だけを残す
        if (s_flinchFromClip)
        {
            flinch.pitch = 0.0f;
            flinch.yaw *= 0.7f;
        }
        return flinch;
    }
    // 威嚇は全身の動きがクリップにあるため、手続きの傾きは足さない
    if (m_motionState == MotionState::Threat)
        return Combat::EnemyPoseOffset{};
    // 突進で壁にぶつかったよろめき。怯みと同じ動きを、隙の長さいっぱいに引き伸ばして使う
    // のけぞりがクリップにあるモデルは、怯みと同じく前後の傾きをクリップで見せ、顔を背ける向きだけを残す
    // 体全体を傾けると、一番低い足だけが床に着き、反対側の足が浮く (記録で後ろ足が最大約20浮いていた)
    if (isChargeStunned())
    {
        Combat::EnemyPoseOffset stun = Combat::EnemyFlinchPose(m_stateTime, recoverySeconds(), m_flinchYawSign);
        if (s_flinchFromClip)
        {
            stun.pitch = 0.0f;
            stun.yaw *= 0.7f;
        }
        return stun;
    }
    // 尾回転は回る向きで構えが左右反転し、一拍の位置も回転数で変わるため、尾回転の状態を渡す
    Combat::EnemyPoseOffset pose = Combat::EnemyAttackPose(
        m_attackKind, currentAttackPhase(), m_stateTime, getSpinState());
    // 足で立たせるモデルの火球と突進は、全身を傾けず、傾きを胸の上下へ移す (getAttackChestLift)
    if (attackTiltGoesToChest())
        pose.pitch = 0.0f;

    // 弱り具合の姿勢は、攻撃の予兆と判定の間には足さない
    // 息で頭が上下すると構えの形が崩れ、何が来るかが読みにくくなるため、予兆の読みやすさを弱り具合の表現より優先する
    const Combat::EnemyAttackPhase phase = currentAttackPhase();
    if (!s_conditionFromClip &&
        (phase == Combat::EnemyAttackPhase::None || phase == Combat::EnemyAttackPhase::Recovery))
    {
        const bool moving =
            m_motionState == MotionState::Approach ||
            m_motionState == MotionState::Circle ||
            m_motionState == MotionState::Retreat ||
            m_motionState == MotionState::Turn;
        const Combat::EnemyPoseOffset condition =
            Combat::EnemyConditionPose(m_condition, moving, m_conditionTime);
        pose.pitch += condition.pitch;
        pose.yaw += condition.yaw;
    }
    return pose;
}

//----------------------------------------------------------------------------
//! 胸の上下へ移す攻撃 (火球と突進。壁にぶつかったよろめきは除く) なら true を返す
//----------------------------------------------------------------------------
bool enemy::attackTiltGoesToChest() const
{
    return s_attackTiltOnChest &&
        (m_attackKind == Combat::EnemyAttackKind::Fireball || m_attackKind == Combat::EnemyAttackKind::Charge) &&
        currentAttackPhase() != Combat::EnemyAttackPhase::None && !isChargeStunned();
}

//----------------------------------------------------------------------------
//! 全身の傾きの代わりに胸を持ち上げる量を返す
//----------------------------------------------------------------------------
float enemy::getAttackChestLift() const
{
    if (!s_attackPoseEnabled)
        return 0.0f;
    return computeChestLift() + m_chestCarry;
}

//----------------------------------------------------------------------------
//! 今の状態の式どおりの胸の上下 (m_chestCarry を足す前) を返す
//----------------------------------------------------------------------------
float enemy::computeChestLift() const
{
    if (!s_attackPoseEnabled || !attackTiltGoesToChest() || isAttackFromClip() || isRoarFromClip())
        return 0.0f;
    // 全身の傾き (負で反る) を、同じ向きの胸の上下へ置き換える
    // 胸だけを回すため、全身の傾きより少し小さくても、首の構え (FIREBALL_NECK_REAR) が重なって頭の上がり下がりは同じくらいに見える
    constexpr float CHEST_PER_BODY_PITCH = 0.7f;    // 全身の傾き1ラジアンあたりの胸の上下の量
    const Combat::EnemyPoseOffset pose = Combat::EnemyAttackPose(
        m_attackKind, currentAttackPhase(), m_stateTime, getSpinState());
    return -pose.pitch * CHEST_PER_BODY_PITCH;
}

//----------------------------------------------------------------------------
//! 攻撃ごとに首・あご・尾・前脚を動かす量を返す
//----------------------------------------------------------------------------
Combat::EnemyTellPose enemy::getAttackTellPose() const
{
    // 全身の傾きと同じ切り替え (dev_settings.ini の enemy_attack_pose=0) で、比較のためにまとめて切る
    if (!s_attackPoseEnabled)
        return Combat::EnemyTellPose{};
    if (isRoarFromClip() || isAttackFromClip())
        return Combat::EnemyTellPose{};
    // 登場の咆哮。音に合わせて口を開け、吠えている間は開けたまま震わせる
    if (m_introRoarTime >= 0.0f)
        return Combat::EnemyIntroRoarTellPose(m_introRoarTime);
    // 咆哮は首を持ち上げてあごを開く
    if (m_motionState == MotionState::Roar)
        return Combat::EnemyRoarTellPose(m_stateTime, Combat::Tuning::ENEMY_RAGE_ROAR_SECONDS);
    // 怯み・倒れた後・よろめき・威嚇の間は、全身の傾きと同じく攻撃の構えを出さない
    if (m_motionState == MotionState::Flinch || m_motionState == MotionState::Dead || isChargeStunned() ||
        m_motionState == MotionState::Threat)
        return Combat::EnemyTellPose{};
    return Combat::EnemyAttackTellPose(
        m_attackKind, currentAttackPhase(), m_stateTime, getSpinState());
}

//----------------------------------------------------------------------------
//! 残りの体力の割合を受け取り、弱り具合を更新する
//----------------------------------------------------------------------------
bool enemy::setHealthRatio(float ratio)
{
    const Combat::EnemyCondition next =
        ratio <= Combat::Tuning::ENEMY_DYING_HP_RATIO ? Combat::EnemyCondition::Dying :
        ratio <= Combat::Tuning::ENEMY_TIRED_HP_RATIO ? Combat::EnemyCondition::Tired :
        Combat::EnemyCondition::Healthy;
    // 体力は減る一方のため、悪くなる向きだけを見る
    if (static_cast<int>(next) <= static_cast<int>(m_condition))
        return false;

    m_condition = next;
    // 姿勢や速さの変化はゆっくりで気付きにくいため、段階が変わった瞬間はよろめかせ、攻撃が効いたと分かるようにする
    // 怯みと同じ動きを使うが、怯み値や怯んだ回数には数えない
    // 倒れたらすぐリザルトへ移るため、体力 0 のときはよろめかせない
    if (ratio > 0.0f && m_motionState != MotionState::Flinch)
    {
        m_flinchYawSign = -m_flinchYawSign;
        changeState(MotionState::Flinch);
    }
    return true;
}

//----------------------------------------------------------------------------
//! 今の弱り具合を返す
//----------------------------------------------------------------------------
Combat::EnemyCondition enemy::getCondition() const
{
    return m_condition;
}

//----------------------------------------------------------------------------
//! 今の弱り具合の名前をデバッグ表示のための文字列で返す
//----------------------------------------------------------------------------
const char* enemy::getConditionName() const
{
    switch (m_condition)
    {
    case Combat::EnemyCondition::Tired: return "疲れ";
    case Combat::EnemyCondition::Dying: return "瀕死";
    case Combat::EnemyCondition::Healthy:
    default: return "通常";
    }
}

//----------------------------------------------------------------------------
//! 攻撃を受けたときに怯み値を溜め、しきい値を超えたら怯む
//----------------------------------------------------------------------------
bool enemy::addPostureDamage(float amount, const Vector3& hitFromPosition)
{
    m_posture += amount;
    // 怯みが途切れず続いて一方的な戦いにならないよう、怯んでいる最中は重ねて怯ませない
    if (m_motionState == MotionState::Flinch ||
        m_posture < getFlinchThreshold())
    {
        return false;
    }

    m_posture = 0.0f;
    ++m_flinchCount;
    startFlinch(hitFromPosition);
    return true;
}

//----------------------------------------------------------------------------
//! ジャスト回避からの反撃を受けたときに、怯み値に関係なく怯む
//----------------------------------------------------------------------------
bool enemy::flinchFromCounter(const Vector3& hitFromPosition)
{
    // 怯みは重ねない。咆哮と倒れる動きは、途中で止めると何が起きたのか分からなくなるため怯ませない
    if (m_motionState == MotionState::Flinch ||
        m_motionState == MotionState::Roar ||
        m_motionState == MotionState::Dead)
    {
        return false;
    }
    startFlinch(hitFromPosition);
    return true;
}

//----------------------------------------------------------------------------
//! 怯みを始める。相手のいる側と反対へ顔を背ける
//----------------------------------------------------------------------------
void enemy::startFlinch(const Vector3& fromPosition)
{
    // 敵の右側から攻撃されたら左へ背ける
    // 敵の右方向は、正面 (-sin, -cos) を上から見て時計回りに 90 度回した向き
    const Vector3 forward(-std::sin(m_srt.rot.y), 0.0f, -std::cos(m_srt.rot.y));
    const Vector3 right(-forward.z, 0.0f, forward.x);
    const float side =
        (fromPosition.x - m_srt.pos.x) * right.x +
        (fromPosition.z - m_srt.pos.z) * right.z;
    m_flinchYawSign = side >= 0.0f ? 1.0f : -1.0f;
    changeState(MotionState::Flinch);
}

//----------------------------------------------------------------------------
//! 怯んでいる最中なら true を返す
//----------------------------------------------------------------------------
bool enemy::isFlinching() const
{
    return m_motionState == MotionState::Flinch;
}

//----------------------------------------------------------------------------
//! 溜まっている怯み値を返す
//----------------------------------------------------------------------------
float enemy::getPosture() const
{
    return m_posture;
}

//----------------------------------------------------------------------------
//! 次に怯むまでに必要な怯み値を返す
//----------------------------------------------------------------------------
float enemy::getFlinchThreshold() const
{
    // 怯んだ回数だけしきい値を上げ、上限で止める
    const float grown = Combat::Tuning::ENEMY_FLINCH_BASE_THRESHOLD *
        std::pow(Combat::Tuning::ENEMY_FLINCH_THRESHOLD_GROWTH, static_cast<float>(m_flinchCount));
    // 怒っている間は怯みにくく、攻撃して止める立ち回りが通りにくくなる
    const float resist = isEnraged() ? Combat::Tuning::ENEMY_RAGE_FLINCH_RESIST : 1.0f;
    return std::min(grown, Combat::Tuning::ENEMY_FLINCH_THRESHOLD_MAX) * resist;
}

//----------------------------------------------------------------------------
//! 怯んだ回数を返す
//----------------------------------------------------------------------------
int enemy::getFlinchCount() const
{
    return m_flinchCount;
}

//----------------------------------------------------------------------------
//! 描画用の構えへ渡すため、AI の状態を攻撃の段階へ変換する
//----------------------------------------------------------------------------
Combat::EnemyAttackPhase enemy::currentAttackPhase() const
{
    switch (m_motionState)
    {
    case MotionState::Windup:   return Combat::EnemyAttackPhase::Windup;
    case MotionState::Active:   return Combat::EnemyAttackPhase::Active;
    case MotionState::Recovery: return Combat::EnemyAttackPhase::Recovery;
    default:                    return Combat::EnemyAttackPhase::None;
    }
}

//----------------------------------------------------------------------------
//! 状態を切り替え、状態の時間を 0 へ戻す
//----------------------------------------------------------------------------
void enemy::changeState(MotionState nextState)
{
    // 切り替わる直前に描いていた傾き。よろめきを解く前に残す
    const Combat::EnemyPoseOffset before = getAttackPoseOffset();
    const float chestBefore = getAttackChestLift();
    // 攻撃の始まり (予兆) でだけ、攻撃の経過時間を数え直す
    if (nextState == MotionState::Windup)
        m_attackElapsed = 0.0f;
    // よろめきは突進で壁にぶつかった隙の間だけ。ほかの状態へ移ったら解く
    m_chargeStunned = false;
    // 止まりかけの最中に怯み・咆哮などで状態が変わったら、止まった後の攻撃は取り消す
    m_brakingForAttack = false;
    // 間合いの取り直しの最中に怯み・咆哮などで状態が変わったら、選んであった攻撃は取り消す
    m_spacingDistance = 0.0f;
    m_spacingBraking = false;
    m_spacingHop = false;
    // 止まった状態から周回の歩きへ入るかを決め、入るときは歩き出しをゆっくりにする
    // 後ずさりの勢いが残っているときは、そのまま歩きへつなぐ
    m_circleFromStill = nextState == MotionState::Circle && std::abs(m_locomotionSpeed) < 1.0f;
    m_motionState = nextState;
    m_stateTime = 0.0f;
    carryPoseFrom(before, chestBefore);
}

//----------------------------------------------------------------------------
//! 切り替わる直前の傾きと今の状態の傾きの差を m_poseCarry と m_chestCarry に残す
//----------------------------------------------------------------------------
void enemy::carryPoseFrom(const Combat::EnemyPoseOffset& before, float chestBefore)
{
    // 残した差は update で短い時間で 0 へ戻す
    const Combat::EnemyPoseOffset after = computePoseOffset();
    m_poseCarry.pitch = before.pitch - after.pitch;
    m_poseCarry.yaw = WrapAngle(before.yaw - after.yaw);
    m_chestCarry = chestBefore - computeChestLift();
}

//----------------------------------------------------------------------------
//! 選んだ攻撃の予兆 (溜め) へ入る。尾回転なら、この時点で回る向きも決める
//----------------------------------------------------------------------------
void enemy::enterWindup(const Vector3& targetPosition)
{
    changeState(MotionState::Windup);
    if (m_attackKind == Combat::EnemyAttackKind::TailSpin)
        chooseTailSpinSign(targetPosition);

    // 実際に出した攻撃として覚える。選んでも、下がって間合いを取り直す間に咆哮や怯みで取りやめることがあるため、選んだ時点ではなくここで覚える
    m_lastStartedAttackKind = m_attackKind;
    m_hasStartedAttack = true;
    // 最近出した回数を減らしてから、今回の攻撃に 1 を足す
    for (float& use : m_recentAttackUse)
        use *= Combat::Tuning::ENEMY_PICK_RECENT_DECAY;
    const size_t startedIndex = static_cast<size_t>(m_attackKind);
    ++m_startedAttackCount;
    if (startedIndex < ATTACK_KIND_COUNT)
    {
        m_recentAttackUse[startedIndex] += 1.0f;
        m_lastStartedAttackNumber[startedIndex] = m_startedAttackCount;
    }
}

//----------------------------------------------------------------------------
//! プレイヤーまでの水平の距離を返す
//----------------------------------------------------------------------------
float enemy::distanceToTarget(const Vector3& targetPosition) const
{
    const float x = targetPosition.x - m_srt.pos.x;
    const float z = targetPosition.z - m_srt.pos.z;
    // 大型のモデルは間合いも大きいため、表の距離と比べられるよう倍率 (Combat::EnemyReachScale) で割る
    return std::sqrt(x * x + z * z) / Combat::EnemyReachScale();
}

//----------------------------------------------------------------------------
//! プレイヤーの方を向くときの Y 軸の回転角（ラジアン）を返す
//----------------------------------------------------------------------------
float enemy::angleToTarget(const Vector3& targetPosition) const
{
    return std::atan2(-(targetPosition.x - m_srt.pos.x), -(targetPosition.z - m_srt.pos.z));
}

//----------------------------------------------------------------------------
//! 目標の向きへ回る。回る速さに上限を設ける
//----------------------------------------------------------------------------
void enemy::turnTowardYaw(float targetYaw, float deltaSec, float turnRate, float maxTurnSpeed)
{
    m_destrot.y = WrapAngle(targetYaw);
    const float diffrot = WrapAngle(m_destrot.y - m_srt.rot.y);
    // 差が小さいときは割合で滑らかに近づけ、大きいときは上限の速さで回る
    const float maxStep = maxTurnSpeed * deltaSec;
    const float step = std::clamp(diffrot * std::min(1.0f, turnRate * deltaSec), -maxStep, maxStep);
    m_srt.rot.y = WrapAngle(m_srt.rot.y + step);
}

//----------------------------------------------------------------------------
//! プレイヤーの方へ回る
//----------------------------------------------------------------------------
void enemy::faceTarget(
    const Vector3& targetPosition, float deltaSec, float turnRate, float maxTurnSpeed)
{
    turnTowardYaw(angleToTarget(targetPosition), deltaSec, turnRate, maxTurnSpeed);
}

//----------------------------------------------------------------------------
//! 正面とプレイヤーへの向きの差（0〜π）を返す
//----------------------------------------------------------------------------
float enemy::facingErrorTo(const Vector3& targetPosition) const
{
    return std::abs(WrapAngle(angleToTarget(targetPosition) - m_srt.rot.y));
}

//----------------------------------------------------------------------------
//! 正面の向きへ指定の距離だけ動く
//----------------------------------------------------------------------------
void enemy::moveInFacingDirection(float distance)
{
    // 大型のモデルは歩幅も大きいため、動く量に倍率 (Combat::EnemyReachScale) を掛ける
    m_move = Vector3(-std::sinf(m_srt.rot.y), 0.0f, -std::cosf(m_srt.rot.y)) * (distance * Combat::EnemyReachScale());
}

//----------------------------------------------------------------------------
//! 歩く速さを目標の速さへ加速と減速で近づけ、その速さで正面へ動く
//----------------------------------------------------------------------------
void enemy::driveLocomotion(float targetSpeed, float deltaSec, float accel, float decel)
{
    // 同じ向きのまま速さの大きさが増えるときは accel、それ以外 (遅くなる・向きが逆になる) は decel を使う
    // 後退から前歩きへ移るときは、いったん止まってから歩き出す
    const bool speedingUp =
        std::abs(targetSpeed) > std::abs(m_locomotionSpeed) && targetSpeed * m_locomotionSpeed >= 0.0f;
    const float maxStep = (speedingUp ? accel : decel) * deltaSec;
    m_locomotionSpeed += std::clamp(targetSpeed - m_locomotionSpeed, -maxStep, maxStep);
    if (std::abs(m_locomotionSpeed) > 0.001f)
        moveInFacingDirection(m_locomotionSpeed * deltaSec);
    else
        m_locomotionSpeed = 0.0f;
}

//----------------------------------------------------------------------------
//! 今の状態の名前をデバッグ表示のための日本語の文字列で返す
//----------------------------------------------------------------------------
const char* enemy::getMotionStateName() const
{
    switch (m_motionState)
    {
    case MotionState::Approach: return "接近";
    case MotionState::Circle: return "様子見(周回)";
    case MotionState::Windup: return "予兆";
    case MotionState::Active: return "攻撃判定中";
    case MotionState::Recovery: return "隙";
    case MotionState::Retreat: return m_spacingDistance > 0.0f ? "後退(間合いの取り直し)" : "後退";
    case MotionState::Flinch: return "怯み";
    case MotionState::Roar: return "咆哮(怒り)";
    case MotionState::Turn: return "向き直り";
    case MotionState::Dead: return "倒れた";
    case MotionState::Standby: return "勝ち残り";
    case MotionState::Threat: return "威嚇";
    default: return "不明";
    }
}

//----------------------------------------------------------------------------
//! 描画はシーン側でモデルを描くため、ここでは描かない
//----------------------------------------------------------------------------
void enemy::draw(uint64_t dt)
{
    (void)dt;
    Matrix4x4 tmtx = Matrix4x4::CreateTranslation(m_srt.pos.x, m_srt.pos.y, 0);
    Matrix4x4 rmtx = Matrix4x4::CreateRotationZ(m_srt.rot.z);
    Matrix4x4 pivotmtx1 = Matrix4x4::CreateTranslation(-m_srt.pivot.x, -m_srt.pivot.y, 0);
    Matrix4x4 pivotmtx2 = Matrix4x4::CreateTranslation(m_srt.pivot.x, m_srt.pivot.y, 0);
    Matrix4x4 smtx = Matrix4x4::CreateScale(m_srt.scale.x, m_srt.scale.y, m_srt.scale.z);
    Matrix4x4 mtx = smtx * pivotmtx1 * rmtx * pivotmtx2 * tmtx;
    (void)mtx;
}

//----------------------------------------------------------------------------
//! 解放するリソースがないため何もしない
//----------------------------------------------------------------------------
void enemy::dispose()
{
}
