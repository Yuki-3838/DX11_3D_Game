#pragma once

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <utility>

#include <SimpleMath.h>

#include "collision.h"
#include "CombatAttackTable.h"
#include "CombatHitShapes.h"

class OneVsOneCombat
{
public:
    struct CollisionDebugState
    {
        bool swordTransformValid = false;
        bool broadPhaseOverlap = false;
        bool narrowPhaseTested = false;
        bool narrowPhaseHit = false;
        GM31::GE::Collision::BoundingBoxAABB attackBroadPhase{};
        GM31::GE::Collision::BoundingBoxAABB playerBroadPhase{};
        GM31::GE::Collision::BoundingBoxAABB enemyBroadPhase{};
        GM31::GE::Collision::BoundingBoxOBB bladeObb{};
        GM31::GE::Collision::BoundingBoxOBB tipSweepObb{};
        GM31::GE::Collision::BoundingBoxOBB playerObb{};
        GM31::GE::Collision::BoundingBoxOBB enemyObb{};

        // --- 部位ごとの判定(CombatHitShapes.h) ---
        // partShapesUsed: 剣と敵を、敵の箱ではなく部位の形で見たか。
        // enemyHurtHitIndex: 剣が当たった敵の部位(enemyHurtShapes の番号)。当たっていなければ -1。
        bool partShapesUsed = false;
        Combat::HitShapeList enemyHurtShapes;
        int enemyHurtHitIndex = -1;
        DirectX::SimpleMath::Vector3 swordContactPoint{};
        // 剣の攻撃する形(刃・剣先の通り道・柄→前の剣先の3本)。swordHitIndex は当たった形の番号、無ければ -1。
        Combat::HitShapeList swordShapes;
        int swordHitIndex = -1;
        // 敵の攻撃。enemyAttackLive は、この更新で攻撃する形を当てに行ったか(判定が出ているか)。
        Combat::HitShapeList playerHurtShapes;
        Combat::HitShapeList enemyAttackShapes;
        bool enemyAttackLive = false;
        bool enemyAttackUsesShapes = false;
        int enemyAttackHitIndex = -1;
        int playerHurtHitIndex = -1;
    };

    enum class Phase
    {
        Ready,
        Windup,
        Active,
        Recovery,
        Defeated,
    };

    void Reset();
    // 敵が今から出す攻撃を設定する。敵AI(gameobject/enemy)が選んだものをそのまま渡すことで、
    // 予兆として見えているモーションと、実際のダメージ・射程・タイミングが必ず一致する。
    // 未設定(nullptr)の場合は標準の叩き付けとして扱う。
    void SetEnemyAttackKind(Combat::EnemyAttackKind kind) { m_enemyAttackKind = kind; }
    Combat::EnemyAttackKind GetEnemyAttackKind() const { return m_enemyAttackKind; }
    // 敵の向き(ヨー)。攻撃判定を正面からの角度で絞るために使う。
    // Update()の引数がすでに多いため、攻撃の種類と同じくセッターで渡す。
    void SetEnemyFacingYaw(float yawRadians) { m_enemyFacingYaw = yawRadians; }
    // 尾回転の半回転の回数(1か2)。敵AIが決めたものをそのまま渡す。
    // 判定の長さ(半回転と一拍の合計)も、いつ止まっているかも、ここから同じ計算で求める。
    // 別々に持つと「見た目は止まっているのに当たる」といったずれが生まれる。
    void SetEnemySpinHalfTurns(int halfTurns) { m_enemySpinHalfTurns = halfTurns; }
    // プレイヤーが走っているか。走りながら弱攻撃を押すとダッシュ攻撃になる(Update前に設定する)。
    void SetPlayerSprinting(bool sprinting) { m_playerSprinting = sprinting; }
    // 部位ごとの判定の形(Update前に毎フレーム設定する。骨の位置から作る)。
    //  - 敵の受ける形: 剣が当たるかを、敵の全体を包む箱ではなくこれで見る
    //  - プレイヤーの受ける形と、敵の攻撃する形: 敵の攻撃が当たるかを、距離と角度(扇形)ではなくこれで見る
    // 空のとき(骨が取れないモデル)は従来の判定(箱・扇形)に戻す。
    void SetEnemyHurtShapes(Combat::HitShapeList shapes) { m_enemyHurtShapes = std::move(shapes); }
    void SetPlayerHurtShapes(Combat::HitShapeList shapes) { m_playerHurtShapes = std::move(shapes); }
    void SetEnemyAttackShapes(Combat::HitShapeList shapes) { m_enemyAttackShapes = std::move(shapes); }
    bool IsPlayerDashAttack() const { return m_playerAttack.dash && m_playerAttack.comboStep == 1; }
    void ClearCollisionDebug()
    {
        m_collisionDebug = {};
        m_playerHitGrace = 0.0f;
    }
    void ClearEnemyCollisionDebug();
    // 剣と敵の当たり判定を、戦闘の状態を変えずに計算する(タイムラインエディターのプレビュー用)。
    // 判定の作り方はゲーム中(Update)とまったく同じ。
    static CollisionDebugState EvaluateSwordCollisionPreview(
        const DirectX::SimpleMath::Vector3& swordBase,
        const DirectX::SimpleMath::Vector3& swordTip,
        const DirectX::SimpleMath::Vector3& previousSwordTip,
        const GM31::GE::Collision::BoundingBoxOBB& playerObb,
        const GM31::GE::Collision::BoundingBoxOBB& enemyObb,
        const Combat::HitShapeList* enemyHurtShapes = nullptr);
    void UpdatePlayerCollisionDebug(
        const DirectX::SimpleMath::Vector3& swordBase,
        const DirectX::SimpleMath::Vector3& swordTip,
        const DirectX::SimpleMath::Vector3& previousSwordTip,
        bool swordTransformValid,
        const GM31::GE::Collision::BoundingBoxOBB& playerObb);

    void Update(
        uint64_t deltaMicroseconds,
        const DirectX::SimpleMath::Vector3& playerPosition,
        const DirectX::SimpleMath::Vector3& enemyPosition,
        bool playerAttackTriggered,
        bool playerHeavyAttackTriggered,
        bool enemyAttackTriggered,
        bool playerInvincible,
        const DirectX::SimpleMath::Vector3& swordBase,
        const DirectX::SimpleMath::Vector3& swordTip,
        const DirectX::SimpleMath::Vector3& previousSwordTip,
        bool swordTransformValid,
        const GM31::GE::Collision::BoundingBoxOBB& playerObb,
        const GM31::GE::Collision::BoundingBoxOBB& enemyObb);
    // 敵がいないとき(素振り)の更新。プレイヤーの攻撃の段・判定・硬直だけを進め、ダメージは出さない。
    // 敵がいないとUpdate()を呼べず、攻撃が1段目のまま進まずコンボも出なかったため。
    void UpdateWithoutEnemy(
        uint64_t deltaMicroseconds,
        bool playerAttackTriggered,
        bool playerHeavyAttackTriggered);

    float GetPlayerHp() const { return m_playerHp; }
    // 回復できる体力(体力バーの赤い部分)。今の体力の上に、この量だけ時間で戻る。
    float GetPlayerRecoverableHp() const { return m_playerRecoverableHp; }
    // 回復できる体力を時間で戻す。戦闘中だけ呼ぶ(一時停止・演出の間は呼ばない)。
    void UpdatePlayerRecovery(float deltaSeconds)
    {
        if (IsPlayerDefeated())
        {
            m_playerRecoverableHp = 0.0f;
            return;
        }
        if (m_playerRecoveryWait > 0.0f)
        {
            m_playerRecoveryWait -= deltaSeconds;
            return;
        }
        const float heal = std::min(m_playerRecoverableHp, PlayerRecoveryPerSecond * std::max(deltaSeconds, 0.0f));
        m_playerHp = std::min(PLAYER_MAX_HP, m_playerHp + heal);
        m_playerRecoverableHp -= heal;
    }
    // 調整用(デバッグ表示)。初期値は Combat::Tuning の PLAYER_RECOVERY_*。
    float PlayerRecoveryDelaySeconds = Combat::Tuning::PLAYER_RECOVERY_DELAY_SECONDS;
    float PlayerRecoveryPerSecond = Combat::Tuning::PLAYER_RECOVERY_PER_SECOND;
    float PlayerRecoverableRatio = Combat::Tuning::PLAYER_RECOVERABLE_RATIO;
    float GetEnemyHp() const { return m_enemyHp; }
    float GetPlayerMaxHp() const { return PLAYER_MAX_HP; }
    float GetEnemyMaxHp() const { return ENEMY_MAX_HP; }
    // 調整用。敵の体力を直接設定する(弱り具合の見た目を確かめるため。デバッグ表示から使う)。
    void SetEnemyHpForDebug(float hp) { m_enemyHp = std::clamp(hp, 1.0f, ENEMY_MAX_HP); }
    // 調整・撮影用。決着の演出を、戦い切らずに確かめるために体力を0にする。
    void ForceDefeatForDebug(bool enemyDefeated) { (enemyDefeated ? m_enemyHp : m_playerHp) = 0.0f; }
    // 撮影・調整用の無敵。攻撃は当たって演出(火花・怯み・吹き飛ばし)も出るが、体力だけ減らない。
    // 仕切り直し(Reset)をしても設定は残す。
    void SetEnemyDebugInvincible(bool invincible) { m_enemyDebugInvincible = invincible; }
    bool IsEnemyDebugInvincible() const { return m_enemyDebugInvincible; }
    void SetPlayerDebugInvincible(bool invincible) { m_playerDebugInvincible = invincible; }
    bool IsPlayerDebugInvincible() const { return m_playerDebugInvincible; }
    // この更新でプレイヤーの攻撃が敵に当たったか / 敵の攻撃がプレイヤーに当たったか。
    // 命中の演出は体力の増減ではなくこれで出す(無敵でも演出は出したいため)。
    bool DidPlayerHitLand() const { return m_playerHitLanded; }
    bool DidEnemyHitLand() const { return m_enemyHitLanded; }
    // この更新で剣が当たった位置(部位の形で判定したときの接触点)。箱で判定したときは false。
    bool GetPlayerHitContact(DirectX::SimpleMath::Vector3& out) const
    {
        if (!m_playerHitLanded || !m_playerHitContactValid)
            return false;
        out = m_playerHitContact;
        return true;
    }
    // この更新で敵の攻撃判定を「使った」ときの中身(戦闘記録用)。
    // 当たったか・無敵で受けたか・射程外か・角度外かを後から数えるために残す。
    // 通常の近接は判定の瞬間に1回、尾回転・突進はプレイヤーの方を通ったときだけ記録される。
    struct EnemyHitCheck
    {
        bool checked = false;          ///< この更新で判定を使ったか
        float distance = 0.0f;         ///< 敵中心からプレイヤーまで(水平)
        float angleDegrees = 0.0f;     ///< 判定の基準の向きからの角度
        float minRange = 0.0f;
        float maxRange = 0.0f;
        float halfAngleDegrees = 0.0f;
        bool inRange = false;
        bool inArc = false;
        bool playerInvincible = false; ///< 前転・吹き飛ばしの無敵(調整用の無敵は含まない)
        bool playerDebugInvincible = false;
    };
    const EnemyHitCheck& GetEnemyHitCheck() const { return m_enemyHitCheck; }
    bool IsPlayerDefeated() const { return m_playerHp <= 0.0f; }
    bool IsEnemyDefeated() const { return m_enemyHp <= 0.0f; }
    bool CanStartPlayerAttack() const { return m_playerAttack.phase == Phase::Ready && !IsPlayerDefeated() && !IsEnemyDefeated(); }
    bool IsPlayerAttacking() const { return m_playerAttack.phase == Phase::Windup || m_playerAttack.phase == Phase::Active || m_playerAttack.phase == Phase::Recovery; }
    bool CanCancelPlayerAttack(int cancelEndFrame) const;
    void CancelPlayerAttack();
    // 敵が怯んだときに、進行中の攻撃を取り消す。
    // 敵AIだけ怯ませて戦闘側の攻撃を残すと、のけぞっている敵からダメージが飛んでくる。
    void CancelEnemyAttack();
    // 敵が撃った火球がプレイヤーに当たったときのダメージ。
    // 火球は吐いた後も飛び続けるので、敵の攻撃の段階(予兆・判定・隙)とは関係なく当たる。
    // そのため Update() の判定には乗せず、着弾したときにシーン側から呼ぶ。
    // 当たりとして扱った(どちらも倒れていない)ときtrueを返す。
    bool ApplyEnemyProjectileHit(float damage);
    int GetPlayerAttackFrame() const;
    bool IsPlayerAttackActive() const { return m_playerAttack.phase == Phase::Active; }
    int GetPlayerComboStep() const { return m_playerAttack.comboStep; }
    bool IsPlayerHeavyAttack() const { return m_playerAttack.kind == AttackKind::Heavy; }
    bool IsPlayerComboQueued() const { return m_playerAttack.comboQueued > 0; }
    const CollisionDebugState& GetCollisionDebugState() const { return m_collisionDebug; }
    bool IsEnemyAttacking() const { return m_enemyAttack.phase == Phase::Windup || m_enemyAttack.phase == Phase::Active || m_enemyAttack.phase == Phase::Recovery; }
    bool IsEnemyAttackActive() const { return m_enemyAttack.phase == Phase::Active; }
    std::string_view GetStateName() const;

private:
    // プレイヤーの攻撃の入力受付と段の進行。敵の有無に関係なく同じ処理を通す。
    // canHitEnemy=false のときは判定中でもダメージを与えない。
    void AdvancePlayerAttack(
        float deltaSeconds,
        bool playerAttackTriggered,
        bool playerHeavyAttackTriggered,
        bool canHitEnemy);

    enum class AttackKind { Normal, Heavy };
    struct AttackState
    {
        Phase phase = Phase::Ready;
        float elapsed = 0.0f;
        bool hit = false;
        int hitCount = 0;
        AttackKind kind = AttackKind::Normal;
        float totalElapsed = 0.0f;
        int comboStep = 1;
        int comboQueued = 0;
        // 走りから出したダッシュ攻撃か。1段目だけダッシュ攻撃のクリップと時間を使う。
        bool dash = false;
        // 敵の尾回転で、最後に当てた(またはくぐり抜けられた)半回転の番号。半回転ごとに1回だけ当てる。
        int lastHitSegment = -1;
    };

    // 攻撃の時間・威力の定義元は system/CombatAttackTable.h に集約している。
    // 敵AI(gameobject/enemy)も同じテーブルを参照するため、
    // 「アニメーションの予備動作」と「実際の攻撃判定」が必ず一致する。
    static constexpr float PLAYER_MAX_HP = Combat::Tuning::PLAYER_MAX_HP;
    static constexpr float ENEMY_MAX_HP = Combat::Tuning::ENEMY_MAX_HP;
    static constexpr float PLAYER_DAMAGE =
        static_cast<float>(Combat::Tuning::PLAYER_WEAK_DAMAGE);
    static constexpr float ENEMY_DAMAGE =
        static_cast<float>(Combat::Tuning::ENEMY_DAMAGE);
    static constexpr float ENEMY_ATTACK_RANGE = Combat::Tuning::ENEMY_HIT_RANGE;
    // プレイヤーの攻撃の時間(予兆・判定・硬直)はコンボの段ごとに違うので、
    // Combat::PlayerComboStepOf() から都度引く。
    static constexpr float HEAVY_DAMAGE =
        static_cast<float>(Combat::Tuning::PLAYER_HEAVY_DAMAGE);
    // 敵の移動も攻撃に合わせる。予備動作を見やすくし、攻撃後の硬直を十分に取ることで、
    // 空振りや命中後にプレイヤーが反撃できるようにする。
    static constexpr float ENEMY_WINDUP = Combat::Tuning::ENEMY_ANTICIPATION;
    static constexpr float ENEMY_ACTIVE = Combat::Tuning::ENEMY_ACTIVE;
    static constexpr float ENEMY_RECOVERY = Combat::Tuning::ENEMY_RECOVERY;
    static constexpr float ENEMY_COOLDOWN = Combat::Tuning::ENEMY_COOLDOWN;
    // 1回の攻撃で当てられる回数は Combat::EnemyMaxHitsOf() が決める
    // (通常は1回。尾回転だけ半回転ごとに1回)。

    float m_playerHp = PLAYER_MAX_HP;
    float m_playerRecoverableHp = 0.0f;
    float m_playerRecoveryWait = 0.0f;
    // プレイヤーの体力を減らし、減った分の一部を回復できる体力(赤)にする。
    void DamagePlayer(float damage);
    float m_enemyHp = ENEMY_MAX_HP;
    float m_enemyCooldown = 0.7f;
    // 敵が現在出している攻撃の種類。時間・威力・射程はここから引く。
    Combat::EnemyAttackKind m_enemyAttackKind = Combat::EnemyAttackKind::Slam;
    float m_enemyFacingYaw = 0.0f;
    int m_enemySpinHalfTurns = 1;
    bool m_playerSprinting = false;
    AttackState m_playerAttack{};
    AttackState m_enemyAttack{};
    CollisionDebugState m_collisionDebug{};
    float m_playerHitGrace = 0.0f;
    bool m_enemyDebugInvincible = false;
    bool m_playerDebugInvincible = false;
    bool m_playerHitLanded = false;
    bool m_enemyHitLanded = false;
    bool m_playerHitContactValid = false;
    DirectX::SimpleMath::Vector3 m_playerHitContact{};
    // 判定の境界で剣が触れた位置(m_playerHitGrace の間だけ持ち越す)。
    bool m_graceContactValid = false;
    DirectX::SimpleMath::Vector3 m_graceContact{};
    Combat::HitShapeList m_enemyHurtShapes;
    Combat::HitShapeList m_playerHurtShapes;
    Combat::HitShapeList m_enemyAttackShapes;
    EnemyHitCheck m_enemyHitCheck{};
};
