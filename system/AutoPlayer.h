//----------------------------------------------------------------------------
//! @file   AutoPlayer.h
//! @brief  難易度の調整に使う、腕前を決めて自動で戦うプレイヤー
//! @detail dev_settings.ini の auto_play=0〜3 で使います。0 が初めて遊ぶ人、1 が2回目、2 が3回目、3 が慣れた人です。
//!         人の腕前の差を、予兆に気付く確率、気付くまでの時間、回避を押す時刻のばらつき、
//!         危ない場面でも攻撃を続ける欲張りの4つで表します。
//!         回避が成功するか、攻撃が当たるかはゲームの当たり判定がそのまま決めます。
//!         試合の結果を腕前ごとに数えて、「1回目は負けても2〜3回目で勝てる」強さかを確かめるために使います。
//----------------------------------------------------------------------------
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <random>
#include <vector>

#include <SimpleMath.h>

#include "CombatAttackTable.h"
#include "CombatHitShapes.h"

namespace AutoPlay
{
//--------------------------------------------------------------
//! 腕前を表す値
//--------------------------------------------------------------
struct Skill
{
    const char* name = "";

    //! 攻撃の予兆に気付いて回避しようとする確率
    float noticeChance = 0.0f;

    //! 予兆が始まってから気付くまでの時間（秒）の平均とばらつき
    float reactionMean = 0.0f;
    float reactionSd = 0.0f;

    //! 当たる瞬間の何秒前に回避を押すかの平均とばらつき。大きいほど早押しで、前転の無敵が先に切れる
    float leadMean = 0.0f;
    float leadSd = 0.0f;

    //! 予兆が見えていても攻撃を始める、続ける確率
    float greed = 0.0f;

    //! 隙の大きい場面で強攻撃を選ぶ確率
    float heavyChance = 0.0f;

    //! 2連の叩き付けの2発目や、尾回転の2回目に気付く確率
    float followupNoticeChance = 0.0f;

    //! 避ける向きを、敵の正面から外れる横へ選ぶ確率。外れると敵から真っすぐ離れるか、敵の方へ転がる
    float sideDodgeChance = 0.0f;

    //! 隙や怯みが始まってから斬りかかり始めるまでの時間（秒）
    float punishDelay = 0.0f;

    //! 剣が届かない距離から振ってしまう幅。0 なら必ず届く距離まで寄ってから振る
    float reachSlop = 0.0f;

    //! その場に立ったまま何もしない (敵の攻撃がその場の相手に当たるかを確かめるため)
    bool standStill = false;

    //! 回避も攻撃もせず、敵の近くを横へ歩いて回り続ける (動いている相手に敵の攻撃が当たるかを確かめるため)
    bool circleAround = false;
};

//  腕前の番号から腕前の値を返す
//! @param  [in] level 0 が初めて遊ぶ人、1 が2回目、2 が3回目、3 が慣れた人。4〜6 は空振りを確かめる相手。範囲外は端の値
//! @return 腕前の値
inline const Skill& SkillOf(int level)
{
    static const Skill skills[] = {
        // 初めて遊ぶ人。予兆の半分ほどしか気付かず、気付いても早押しが多い。攻撃が見えていても振り続けがち
        { "first",   0.50f, 0.42f, 0.10f, 0.30f, 0.20f, 0.55f, 0.10f, 0.30f, 0.35f, 0.45f, 8.0f },
        // 2回目。よく来る攻撃は分かってきたが、まだ早押しと欲張りが残る
        { "second",  0.68f, 0.36f, 0.08f, 0.20f, 0.14f, 0.32f, 0.20f, 0.50f, 0.55f, 0.35f, 5.0f },
        // 3回目。大半の予兆に気付き、隙を待ってから殴る
        { "third",   0.80f, 0.32f, 0.07f, 0.14f, 0.10f, 0.18f, 0.25f, 0.68f, 0.70f, 0.28f, 3.0f },
        // 慣れた人。ほとんど読み違えない
        { "skilled", 0.93f, 0.26f, 0.05f, 0.10f, 0.06f, 0.05f, 0.30f, 0.90f, 0.85f, 0.20f, 1.0f },
        // 以下の2つは腕前ではなく、敵の攻撃の空振りを確かめるためのもの (auto_play=4、5)
        // 回避せず、体に張り付いて斬り続ける。敵の攻撃が懐の相手に当たるかを見る
        { "brawler", 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f },
        // その場に立ったまま何もしない。敵が選んだ攻撃が、動かない相手に当たるかを見る
        { "statue",  0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, true },
        // 敵の近くを横へ歩いて回り続ける。2.5秒ごとに回る向きを変える (auto_play=6)
        { "circler", 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, false, true },
    };
    return skills[std::clamp(level, 0, 6)];
}

//--------------------------------------------------------------
//! 敵の動きの大まかな段階。自動のプレイヤーが判断に使う分だけに絞る
//--------------------------------------------------------------
enum class EnemyPhase
{
    Idle,        //!< 近づく、周回する、下がる。いつ攻撃が来てもおかしくない
    Windup,      //!< 予兆
    Active,      //!< 攻撃判定
    Recovery,    //!< 攻撃の後の隙
    Open,        //!< 怯み、咆哮、向き直り、威嚇。攻撃が来ない
};

//--------------------------------------------------------------
//! 自動のプレイヤーが毎フレーム受け取る、画面から読み取れる情報
//--------------------------------------------------------------
struct Perception
{
    float deltaSeconds = 0.0f;

    DirectX::SimpleMath::Vector3 playerPosition{};
    float stamina = 0.0f;
    bool dodging = false;
    bool knockedBack = false;
    bool attacking = false;
    int comboStep = 0;

    DirectX::SimpleMath::Vector3 enemyPosition{};
    float enemyYaw = 0.0f;
    EnemyPhase phase = EnemyPhase::Idle;
    float stateTime = 0.0f;             //!< 今の段階に入ってからの秒数
    float recoverySeconds = 0.0f;       //!< 隙の全体の長さ（秒）
    Combat::EnemyAttackKind attackKind = Combat::EnemyAttackKind::Slam;
    int spinHalfTurns = 1;
    float spinSign = 1.0f;
    bool slamCombo = false;

    //! 敵の体 (受ける形) のうち、プレイヤーに最も近い点と、その点までの水平の距離
    DirectX::SimpleMath::Vector3 nearestBodyPoint{};
    float bodyDistance = 0.0f;

    //! 敵の口の位置。火球はここから吐かれる。人も口に溜まる火を見て、吐かれる位置と時を読む
    DirectX::SimpleMath::Vector3 mouthPosition{};
    bool mouthValid = false;

    //! 飛んでいる火球。人も飛んでくる火球を見て、届く時を読む
    bool fireballFlying = false;
    DirectX::SimpleMath::Vector3 fireballPosition{};
    DirectX::SimpleMath::Vector3 fireballVelocity{};
};

//--------------------------------------------------------------
//! 自動のプレイヤーがこのフレームに押す操作
//--------------------------------------------------------------
struct Action
{
    DirectX::SimpleMath::Vector3 move{};    //!< 進みたい向き (ワールドの水平の向き)。長さ0なら止まる
    bool sprint = false;
    bool attack = false;
    bool heavy = false;
    bool dodge = false;
};

//--------------------------------------------------------------
//! 1試合ぶんの記録
//--------------------------------------------------------------
struct Stats
{
    int attacksSeen = 0;      //!< 敵が出した攻撃の数
    int attacksNoticed = 0;   //!< そのうち気付いた数
    int dodgesPressed = 0;
    int attacksPressed = 0;
    int seenByKind[6] = {};   //!< 攻撃の種類ごとの、敵が出した数
};

//============================================================================
//! 腕前を決めて自動で戦うプレイヤー
//============================================================================
class Player
{
public:
    //  腕前と乱数のシードを決めて、試合の始めの状態へ戻す
    void Reset(int level, uint32_t seed)
    {
        m_skill = &SkillOf(level);
        m_rng.seed(seed);
        m_time = 0.0f;
        m_prevPhase = EnemyPhase::Idle;
        m_stats = {};
        m_attackPressCooldown = 0.0f;
        m_pressedForStep = -1;
        m_commitHeavy = false;
        m_instance = {};
        m_reach = REACH;
        m_punishWait = 0.0f;
    }

    const Stats& GetStats() const { return m_stats; }
    const Skill& GetSkill() const { return *m_skill; }

    //  1フレームぶん考えて、押す操作を返す
    Action Update(const Perception& p)
    {
        using DirectX::SimpleMath::Vector3;
        Action action{};
        m_time += p.deltaSeconds;
        m_attackPressCooldown = std::max(0.0f, m_attackPressCooldown - p.deltaSeconds);

        TrackEnemyAttack(p);
        if (m_skill->standStill)
            return action;

        const Vector3 toBody = Flat(p.nearestBodyPoint - p.playerPosition);
        const Vector3 toEnemy = Flat(p.enemyPosition - p.playerPosition);
        const float centerDistance = toEnemy.Length();
        const Vector3 towardBody = Normalized(toBody.LengthSquared() > 0.01f ? toBody : toEnemy);

        // 吹き飛ばされている間は何もできない
        if (p.knockedBack)
            return action;

        // 敵の近くを横へ歩いて回る。体の表面から約12の距離を保ち、2.5秒ごとに回る向きを変える
        if (m_skill->circleAround)
        {
            const float side = std::fmod(m_time, 5.0f) < 2.5f ? 1.0f : -1.0f;
            const Vector3 tangent(-towardBody.z * side, 0.0f, towardBody.x * side);
            const float radial = std::clamp((p.bodyDistance - 12.0f) * 0.15f, -1.0f, 1.0f);
            action.move = Normalized(tangent + towardBody * radial);
            return action;
        }

        //---- 回避 ----
        float tti = 0.0f;
        int strike = -1;
        // 火球は吐いた後も飛び続け、敵が隙に入ってから届くことがある。飛んでいる間は避ける対象として残す
        const bool fireballFlying = p.fireballFlying && p.phase == EnemyPhase::Recovery &&
            p.attackKind == Combat::EnemyAttackKind::Fireball;
        const bool threatened = (p.phase == EnemyPhase::Windup || p.phase == EnemyPhase::Active || fireballFlying) &&
            NextStrike(p, centerDistance, tti, strike);
        if (threatened && strike >= 0 && strike < MAX_STRIKES && !m_instance.dodged[strike])
        {
            const bool noticed = strike == 0 ? m_instance.noticed : m_instance.followupNoticed[strike];
            const float sinceStart = m_time - m_instance.windupStartTime;
            if (noticed && sinceStart >= m_instance.reaction &&
                tti <= m_instance.lead[strike] && tti > -0.05f)
            {
                action.dodge = true;
                action.move = DodgeDirection(p, towardBody);
                m_instance.dodged[strike] = true;
                ++m_stats.dodgesPressed;
                return action;
            }
        }

        if (p.dodging)
        {
            // 回避の途中で押した攻撃は回避の後に出る。ここでは向きだけ敵へ向けておく
            action.move = towardBody;
            return action;
        }

        //---- 攻撃するか ----
        const float reach = m_reach;
        const bool inReach = p.bodyDistance <= reach;
        const bool dangerSeen = (p.phase == EnemyPhase::Windup || p.phase == EnemyPhase::Active) &&
            m_instance.noticed && (m_time - m_instance.windupStartTime) >= m_instance.reaction;
        bool safe = true;
        if (dangerSeen)
            safe = m_instance.greedy;
        if (p.phase == EnemyPhase::Recovery)
        {
            // 慎重な人ほど、隙の残りが1振りぶんより短ければ振らない
            const float remaining = p.recoverySeconds - p.stateTime;
            if (remaining < 0.35f && !m_instance.greedy)
                safe = false;
        }
        // 隙や怯みに気付いて斬りかかるまでには少し間がある
        if ((p.phase == EnemyPhase::Recovery || p.phase == EnemyPhase::Open) && p.stateTime < m_punishWait)
            safe = false;

        if (inReach && safe)
        {
            const bool canStart = !p.attacking;
            // コンボの次の段は、今の段に1回だけ予約する。毎フレーム押すと3段まで勝手に予約される
            const bool canQueue = p.attacking && m_pressedForStep != p.comboStep && p.comboStep < 3;
            if ((canStart || canQueue) && m_attackPressCooldown <= 0.0f)
            {
                if (canStart)
                {
                    const bool longOpening =
                        (p.phase == EnemyPhase::Recovery && p.recoverySeconds - p.stateTime > 1.0f) ||
                        p.phase == EnemyPhase::Open;
                    m_commitHeavy = longOpening && Chance(m_skill->heavyChance);
                }
                if (m_commitHeavy)
                    action.heavy = true;
                else
                    action.attack = true;
                action.move = towardBody;
                m_pressedForStep = canStart ? 0 : p.comboStep;
                m_attackPressCooldown = 0.12f;
                m_reach = REACH + std::uniform_real_distribution<float>(0.0f, m_skill->reachSlop)(m_rng);
                ++m_stats.attacksPressed;
                return action;
            }
            return action;
        }
        if (!p.attacking)
            m_pressedForStep = -1;

        //---- 移動 ----
        if (dangerSeen && !m_instance.greedy)
        {
            // 火球と突進は向きが途中で決まるため、横へ歩いて射線から外れる (分かっている人だけ)
            // ほかの攻撃は、回避を押すまでその場で待つ
            const bool aimedAttack = p.attackKind == Combat::EnemyAttackKind::Fireball ||
                p.attackKind == Combat::EnemyAttackKind::Charge;
            if (aimedAttack && m_instance.dodgeStyle == 0)
            {
                const Vector3 away = Normalized(Flat(p.playerPosition - p.enemyPosition));
                action.move = Vector3(-away.z, 0.0f, away.x) * static_cast<float>(m_instance.dodgeSide);
            }
            return action;
        }
        if (!inReach && !p.attacking)
        {
            action.move = towardBody;
            action.sprint = p.bodyDistance > 60.0f && p.stamina > 55.0f;
        }
        return action;
    }

private:
    static constexpr int MAX_STRIKES = 2;
    //! 剣が敵の体に届く距離。体の受ける形の表面からの水平の距離
    static constexpr float REACH = 9.0f;

    //--------------------------------------------------------------
    //! 敵の攻撃1回ぶんの、自動のプレイヤーの判断
    //--------------------------------------------------------------
    struct AttackInstance
    {
        bool active = false;
        bool noticed = false;
        bool followupNoticed[MAX_STRIKES] = {};
        bool greedy = false;
        float reaction = 0.0f;
        float lead[MAX_STRIKES] = {};
        bool dodged[MAX_STRIKES] = {};
        float windupStartTime = 0.0f;
        float activeStartYaw = 0.0f;
        float activeStartTime = 0.0f;    //!< 判定が出始めた時刻 (m_time)
        bool sawActive = false;
        int dodgeSide = 1;
        int dodgeStyle = 0;    //!< 0 は横、1 は敵から離れる、2 は敵の方
    };

    static DirectX::SimpleMath::Vector3 Flat(const DirectX::SimpleMath::Vector3& v)
    {
        return DirectX::SimpleMath::Vector3(v.x, 0.0f, v.z);
    }

    static DirectX::SimpleMath::Vector3 Normalized(const DirectX::SimpleMath::Vector3& v)
    {
        const float length = v.Length();
        return length > 0.0001f ? v / length : DirectX::SimpleMath::Vector3(0.0f, 0.0f, 0.0f);
    }

    static float WrapAngle(float angle)
    {
        constexpr float PI = 3.14159265f;
        while (angle > PI) angle -= 2.0f * PI;
        while (angle < -PI) angle += 2.0f * PI;
        return angle;
    }

    bool Chance(float probability)
    {
        return std::uniform_real_distribution<float>(0.0f, 1.0f)(m_rng) < probability;
    }

    float Normal(float mean, float sd)
    {
        return std::normal_distribution<float>(mean, std::max(sd, 0.0001f))(m_rng);
    }

    //  敵の段階の変わり目を見て、攻撃1回ぶんの判断を決める
    void TrackEnemyAttack(const Perception& p)
    {
        if (p.phase == EnemyPhase::Windup && m_prevPhase != EnemyPhase::Windup)
        {
            m_instance = {};
            m_instance.active = true;
            m_instance.noticed = Chance(m_skill->noticeChance);
            for (int i = 0; i < MAX_STRIKES; ++i)
            {
                m_instance.followupNoticed[i] = Chance(m_skill->followupNoticeChance);
                m_instance.lead[i] = std::max(0.0f, Normal(m_skill->leadMean, m_skill->leadSd));
            }
            m_instance.greedy = Chance(m_skill->greed);
            m_instance.reaction = std::max(0.12f, Normal(m_skill->reactionMean, m_skill->reactionSd));
            m_instance.windupStartTime = m_time - p.stateTime;
            m_instance.dodgeSide = Chance(0.5f) ? 1 : -1;
            m_instance.dodgeStyle = Chance(m_skill->sideDodgeChance) ? 0 : (Chance(0.6f) ? 1 : 2);
            ++m_stats.attacksSeen;
            ++m_stats.seenByKind[std::clamp(static_cast<int>(p.attackKind), 0, 5)];
            if (m_instance.noticed)
                ++m_stats.attacksNoticed;
        }
        if ((p.phase == EnemyPhase::Recovery || p.phase == EnemyPhase::Open) && m_prevPhase != p.phase)
            m_punishWait = std::max(0.0f, Normal(m_skill->punishDelay, m_skill->punishDelay * 0.3f));
        if (p.phase == EnemyPhase::Active && m_prevPhase != EnemyPhase::Active)
        {
            m_instance.activeStartYaw = p.enemyYaw;
            m_instance.activeStartTime = m_time;
            m_instance.sawActive = true;
        }
        m_prevPhase = p.phase;
    }

    //  次に当たる瞬間までの時間（秒）を求める
    //! @retval false この攻撃はもう当たらない
    bool NextStrike(const Perception& p, float centerDistance, float& tti, int& strike) const
    {
        const Combat::AttackData& data = Combat::EnemyAttackOf(p.attackKind);
        const float windup = data.frames.anticipationSeconds;
        // 判定が出始めてからの時間。予兆の間は負の値
        float activeTime = p.phase == EnemyPhase::Windup ? p.stateTime - windup : p.stateTime;
        if (p.attackKind == Combat::EnemyAttackKind::Fireball && m_instance.sawActive)
            activeTime = m_time - m_instance.activeStartTime;

        std::vector<float> strikes;
        switch (p.attackKind)
        {
        case Combat::EnemyAttackKind::Slam:
            strikes.push_back(Combat::Tuning::ENEMY_FIRST_HIT_TIME);
            if (p.slamCombo)
                strikes.push_back(Combat::EnemySlamComboSecondStartSeconds() + Combat::Tuning::ENEMY_FIRST_HIT_TIME);
            break;
        case Combat::EnemyAttackKind::Bite:
            strikes.push_back(Combat::Tuning::ENEMY_BITE_FIRST_HIT_TIME);
            break;
        case Combat::EnemyAttackKind::Sweep:
            strikes.push_back(Combat::Tuning::ENEMY_SWEEP_FIRST_HIT_TIME);
            break;
        case Combat::EnemyAttackKind::Fireball:
        {
            // 届くまでの時間を、口の位置と飛んでいる火球から求める
            // 敵の中心からの距離で見積もると、大きい敵では口が前へ出ている分だけ実際より遅く見積もり、避けるのが間に合わない
            float flight = 0.0f;
            if (p.fireballFlying)
            {
                // 飛んでいる火球が足元へ最も近づくまでの時間
                const float speedSq = p.fireballVelocity.LengthSquared();
                if (speedSq < 1.0e-4f)
                    return false;
                flight = std::max(0.0f,
                    (p.playerPosition - p.fireballPosition).Dot(p.fireballVelocity) / speedSq);
                strikes.push_back(activeTime + flight);
                break;
            }
            // 吐いた後で火球がもう無ければ、着弾し終わっている
            if (m_instance.sawActive)
                return false;
            // 吐く前: 予兆の残りに、口から足元まで飛ぶ時間を足す
            const DirectX::SimpleMath::Vector3 from = p.mouthValid ? p.mouthPosition : p.enemyPosition;
            const float flightDistance = (p.playerPosition - from).Length();
            flight = flightDistance / Combat::EnemyFireballSpeedOf(flightDistance);
            strikes.push_back(flight);
            break;
        }
        case Combat::EnemyAttackKind::Charge:
        {
            // 突進は走る体がプレイヤーに触れたときに当たる。体の表面までの距離を、走る速さで割って届く時を求める
            // 敵の中心からの距離で見積もると、大きい敵では体が前へ出ている分だけ実際より遅く見積もる
            // 近い相手には走り出した瞬間に体が触れて当たるため、届く時は判定の出始め (0) になる
            // 走る速さは敵の大きさの倍率で伸びる (enemy::moveInFacingDirection)
            constexpr float TOUCH_DISTANCE = 4.0f;
            const float runSpeed = Combat::Tuning::ENEMY_CHARGE_SPEED * Combat::EnemyReachScale();
            const float gap = std::max(0.0f, p.bodyDistance - TOUCH_DISTANCE);
            // 走り出しは ENEMY_CHARGE_ACCEL_SECONDS かけて最高速に上がるため、離れていれば少し遅れて届く
            const float travel = gap / std::max(1.0f, runSpeed);
            if (p.phase == EnemyPhase::Windup)
            {
                const float accelDelay = gap > 0.0f ? Combat::Tuning::ENEMY_CHARGE_ACCEL_SECONDS / 3.0f : 0.0f;
                strikes.push_back(accelDelay + travel);
            }
            else
            {
                // 走っている最中は今の体の位置から測るため、今の時刻に残りの時間を足す
                strikes.push_back(activeTime + travel);
            }
            break;
        }
        case Combat::EnemyAttackKind::TailSpin:
            if (centerDistance < Combat::Tuning::ENEMY_SPIN_MIN_HIT_RANGE)
                return false;
            SpinStrikes(p, strikes);
            break;
        default:
            break;
        }
        for (int i = 0; i < static_cast<int>(strikes.size()) && i < MAX_STRIKES; ++i)
        {
            if (strikes[i] + 0.06f >= activeTime && !m_instance.dodged[i])
            {
                tti = strikes[i] - activeTime;
                strike = i;
                return true;
            }
        }
        return false;
    }

    //  尾回転で、尾がプレイヤーの方位を通る時刻を半回転ごとに求める (判定の開始からの秒)
    void SpinStrikes(const Perception& p, std::vector<float>& strikes) const
    {
        constexpr float PI = 3.14159265f;
        const float startYaw = p.phase == EnemyPhase::Active && m_instance.sawActive
            ? m_instance.activeStartYaw : p.enemyYaw;
        const DirectX::SimpleMath::Vector3 toPlayer = Flat(p.playerPosition - p.enemyPosition);
        // 敵の向きの取り方 (正面が -sin, -cos) に合わせた、プレイヤーのいる方位
        const float playerBearing = std::atan2(-toPlayer.x, -toPlayer.z);
        const float total = Combat::EnemySpinActiveSeconds(p.spinHalfTurns);
        int lastSegment = -1;
        for (float t = 0.0f; t <= total; t += 1.0f / 60.0f)
        {
            const Combat::EnemySpinPhase phase = Combat::EnemySpinPhaseAt(t, p.spinHalfTurns);
            if (phase.pausing || phase.segmentIndex == lastSegment)
                continue;
            const float yaw = startYaw + p.spinSign * PI * phase.turnedHalfTurns;
            const float tailBearing = yaw + PI;
            if (std::fabs(WrapAngle(playerBearing - tailBearing)) <= Combat::Tuning::ENEMY_SPIN_HIT_HALF_ANGLE + 0.25f)
            {
                strikes.push_back(t);
                lastSegment = phase.segmentIndex;
            }
        }
    }

    //  回避で転がる向きを決める
    DirectX::SimpleMath::Vector3 DodgeDirection(const Perception& p, const DirectX::SimpleMath::Vector3& towardBody) const
    {
        using DirectX::SimpleMath::Vector3;
        const Vector3 awayFromEnemy = Normalized(Flat(p.playerPosition - p.enemyPosition));
        const Vector3 away = awayFromEnemy.LengthSquared() > 0.0f ? awayFromEnemy : -towardBody;
        const Vector3 side(-away.z * static_cast<float>(m_instance.dodgeSide), 0.0f, away.x * static_cast<float>(m_instance.dodgeSide));
        switch (m_instance.dodgeStyle)
        {
        case 0:  return Normalized(side * 0.85f + away * 0.15f);
        case 1:  return away;
        default: return -away;
        }
    }

    const Skill* m_skill = &SkillOf(0);
    std::mt19937 m_rng{ 1u };
    float m_time = 0.0f;
    EnemyPhase m_prevPhase = EnemyPhase::Idle;
    AttackInstance m_instance{};
    Stats m_stats{};
    float m_attackPressCooldown = 0.0f;
    int m_pressedForStep = -1;
    bool m_commitHeavy = false;
    float m_reach = REACH;    //!< 今振ろうとしている距離。振るたびに選び直す
    float m_punishWait = 0.0f;    //!< 今の隙で斬りかかり始めるまでの時間
};
}    // namespace AutoPlay
