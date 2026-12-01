#include "OneVsOneCombat.h"

#include <algorithm>
#include <array>
#include <cmath>

using DirectX::SimpleMath::Vector3;

namespace
{
    using GM31::GE::Collision::BoundingBoxAABB;
    using GM31::GE::Collision::BoundingBoxOBB;

    float DistanceXZ(const Vector3& left, const Vector3& right)
    {
        Vector3 delta = right - left;
        delta.y = 0.0f;
        return delta.Length();
    }

    BoundingBoxAABB MakePointCloudAabb(
        const Vector3& swordBase,
        const Vector3& swordTip,
        const Vector3& previousSwordTip,
        float padding)
    {
        BoundingBoxAABB result{};
        result.min = Vector3::Min(swordBase, Vector3::Min(swordTip, previousSwordTip)) -
            Vector3(padding, padding, padding);
        result.max = Vector3::Max(swordBase, Vector3::Max(swordTip, previousSwordTip)) +
            Vector3(padding, padding, padding);
        return result;
    }

    BoundingBoxOBB MakeSegmentObb(
        const Vector3& start,
        const Vector3& end,
        float thickness)
    {
        Vector3 axisY = end - start;
        float length = axisY.Length();
        if (length <= 0.0001f)
        {
            axisY = Vector3(0.0f, 1.0f, 0.0f);
            length = 0.0001f;
        }
        else
        {
            axisY /= length;
        }

        const Vector3 helper = std::abs(axisY.y) < 0.95f
            ? Vector3(0.0f, 1.0f, 0.0f)
            : Vector3(1.0f, 0.0f, 0.0f);
        Vector3 axisX = helper.Cross(axisY);
        axisX.Normalize();
        Vector3 axisZ = axisY.Cross(axisX);
        axisZ.Normalize();

        BoundingBoxOBB result{};
        result.worldcenter = (start + end) * 0.5f;
        result.center = Vector3(0.0f, 0.0f, 0.0f);
        result.axisX = axisX;
        result.axisY = axisY;
        result.axisZ = axisZ;
        result.lengthx = thickness;
        // 長さは柄から剣先までの実際の距離にする。
        // ここへ厚みを足すとOBBが両端からはみ出し、方向が正しくても
        // デバッグ表示と見た目の剣が一致しなくなる。
        result.lengthy = std::max(length, 0.001f);
        result.lengthz = thickness;
        return result;
    }

    bool OverlapsAabb(const BoundingBoxAABB& a, const BoundingBoxAABB& b)
    {
        return a.min.x <= b.max.x && a.max.x >= b.min.x &&
            a.min.y <= b.max.y && a.max.y >= b.min.y &&
            a.min.z <= b.max.z && a.max.z >= b.min.z;
    }

    bool SeparatedOnAxis(
        const BoundingBoxOBB& a,
        const BoundingBoxOBB& b,
        Vector3 axis)
    {
        const float lengthSquared = axis.LengthSquared();
        if (lengthSquared <= 0.000001f)
            return false;
        axis /= std::sqrt(lengthSquared);

        const std::array<Vector3, 3> axesA = { a.axisX, a.axisY, a.axisZ };
        const std::array<Vector3, 3> axesB = { b.axisX, b.axisY, b.axisZ };
        const std::array<float, 3> halfA = {
            a.lengthx * 0.5f, a.lengthy * 0.5f, a.lengthz * 0.5f };
        const std::array<float, 3> halfB = {
            b.lengthx * 0.5f, b.lengthy * 0.5f, b.lengthz * 0.5f };

        float radiusA = 0.0f;
        float radiusB = 0.0f;
        for (int i = 0; i < 3; ++i)
        {
            radiusA += halfA[i] * std::abs(axesA[i].Dot(axis));
            radiusB += halfB[i] * std::abs(axesB[i].Dot(axis));
        }
        const float centerDistance = std::abs((b.worldcenter - a.worldcenter).Dot(axis));
        return centerDistance > radiusA + radiusB + 0.0001f;
    }

    bool OverlapsObb(const BoundingBoxOBB& a, const BoundingBoxOBB& b)
    {
        const std::array<Vector3, 3> axesA = { a.axisX, a.axisY, a.axisZ };
        const std::array<Vector3, 3> axesB = { b.axisX, b.axisY, b.axisZ };
        for (const Vector3& axis : axesA)
            if (SeparatedOnAxis(a, b, axis)) return false;
        for (const Vector3& axis : axesB)
            if (SeparatedOnAxis(a, b, axis)) return false;
        for (const Vector3& axisA : axesA)
            for (const Vector3& axisB : axesB)
                if (SeparatedOnAxis(a, b, axisA.Cross(axisB))) return false;
        return true;
    }

    OneVsOneCombat::CollisionDebugState EvaluateSwordCollision(
        const Vector3& swordBase,
        const Vector3& swordTip,
        const Vector3& previousSwordTip,
        bool swordTransformValid,
        const BoundingBoxOBB& playerObb,
        const BoundingBoxOBB& enemyObb,
        const Combat::HitShapeList* enemyHurtShapes)
    {
        OneVsOneCombat::CollisionDebugState result{};
        result.swordTransformValid = swordTransformValid;
        result.playerObb = playerObb;
        result.enemyObb = enemyObb;
        result.playerBroadPhase = GM31::GE::Collision::BuildWorldAABBFromOBB(playerObb);
        result.enemyBroadPhase = GM31::GE::Collision::BuildWorldAABBFromOBB(enemyObb);
        // 部位の形があれば、粗い判定の箱も部位の形を包む箱にする。
        // モデルの休止姿勢の箱だと、振り回した尾や伸ばした首がはみ出すため。
        const bool useParts = enemyHurtShapes != nullptr && !enemyHurtShapes->empty();
        if (useParts)
        {
            result.partShapesUsed = true;
            result.enemyHurtShapes = *enemyHurtShapes;
            Combat::HitShapesBounds(*enemyHurtShapes, result.enemyBroadPhase.min, result.enemyBroadPhase.max);
        }
        if (!swordTransformValid)
            return result;

        result.bladeObb = MakeSegmentObb(swordBase, swordTip, 1.4f);
        result.tipSweepObb = MakeSegmentObb(previousSwordTip, swordTip, 2.2f);
        result.attackBroadPhase = MakePointCloudAabb(
            swordBase, swordTip, previousSwordTip, 1.1f);
        // 剣は「刃(柄→剣先)」「剣先の通り道(前の剣先→今の剣先)」「柄→前の剣先」の3本のカプセルで表す。
        // 太さは箱のとき(刃1.4・通り道2.2)と同じ。3本目は、刃が1フレームで掃いた三角形の
        // もう1辺で、速い振りで細い部位(首・脚)をすり抜けないようにするため。
        // 粗い判定で外れても描けるよう、先に作って残しておく。
        result.swordShapes = {
            { swordBase, swordTip, 0.7f, Combat::HitPart::Claw },
            { previousSwordTip, swordTip, 1.1f, Combat::HitPart::Claw },
            { swordBase, previousSwordTip, 0.7f, Combat::HitPart::Claw },
        };
        result.broadPhaseOverlap = OverlapsAabb(
            result.attackBroadPhase, result.enemyBroadPhase);
        if (!result.broadPhaseOverlap)
            return result;

        result.narrowPhaseTested = true;
        if (useParts)
        {
            const Combat::HitShapeContact contact = Combat::FindFirstOverlap(result.swordShapes, *enemyHurtShapes);
            result.narrowPhaseHit = contact.hit;
            result.swordHitIndex = contact.attackIndex;
            result.enemyHurtHitIndex = contact.hurtIndex;
            result.swordContactPoint = contact.point;
            return result;
        }
        result.narrowPhaseHit = OverlapsObb(result.bladeObb, result.enemyObb) ||
            OverlapsObb(result.tipSweepObb, result.enemyObb);
        return result;
    }
}

void OneVsOneCombat::Reset()
{
    m_playerHp = PLAYER_MAX_HP;
    m_playerRecoverableHp = 0.0f;
    m_playerRecoveryWait = 0.0f;
    m_enemyHp = ENEMY_MAX_HP;
    m_enemyCooldown = 0.7f;
    m_enemyAttackKind = Combat::EnemyAttackKind::Slam;
    m_playerAttack = {};
    m_enemyAttack = {};
    m_collisionDebug = {};
    m_playerHitGrace = 0.0f;
    m_graceContactValid = false;
    m_playerHitContactValid = false;
}

void OneVsOneCombat::ClearEnemyCollisionDebug()
{
    m_collisionDebug.broadPhaseOverlap = false;
    m_collisionDebug.narrowPhaseTested = false;
    m_collisionDebug.narrowPhaseHit = false;
    m_collisionDebug.enemyBroadPhase = {};
    m_collisionDebug.enemyObb = {};
    m_collisionDebug.partShapesUsed = false;
    m_collisionDebug.enemyHurtShapes.clear();
    m_collisionDebug.enemyHurtHitIndex = -1;
    m_collisionDebug.enemyAttackShapes.clear();
    m_collisionDebug.enemyAttackLive = false;
    m_collisionDebug.enemyAttackUsesShapes = false;
    m_collisionDebug.enemyAttackHitIndex = -1;
    m_collisionDebug.playerHurtHitIndex = -1;
}

OneVsOneCombat::CollisionDebugState OneVsOneCombat::EvaluateSwordCollisionPreview(
    const Vector3& swordBase,
    const Vector3& swordTip,
    const Vector3& previousSwordTip,
    const BoundingBoxOBB& playerObb,
    const BoundingBoxOBB& enemyObb,
    const Combat::HitShapeList* enemyHurtShapes)
{
    return EvaluateSwordCollision(
        swordBase, swordTip, previousSwordTip, true, playerObb, enemyObb, enemyHurtShapes);
}

void OneVsOneCombat::UpdatePlayerCollisionDebug(
    const Vector3& swordBase,
    const Vector3& swordTip,
    const Vector3& previousSwordTip,
    bool swordTransformValid,
    const BoundingBoxOBB& playerObb)
{
    ClearEnemyCollisionDebug();
    m_collisionDebug.swordTransformValid = swordTransformValid;
    m_collisionDebug.playerObb = playerObb;
    m_collisionDebug.playerHurtShapes = m_playerHurtShapes;
    m_collisionDebug.playerBroadPhase =
        GM31::GE::Collision::BuildWorldAABBFromOBB(playerObb);
    m_collisionDebug.attackBroadPhase = {};
    m_collisionDebug.bladeObb = {};
    m_collisionDebug.tipSweepObb = {};
    if (!swordTransformValid)
        return;

    m_collisionDebug.bladeObb = MakeSegmentObb(swordBase, swordTip, 1.4f);
    m_collisionDebug.tipSweepObb = MakeSegmentObb(
        previousSwordTip, swordTip, 2.2f);
    m_collisionDebug.attackBroadPhase = MakePointCloudAabb(
        swordBase, swordTip, previousSwordTip, 1.1f);
}

bool OneVsOneCombat::CanCancelPlayerAttack(int cancelEndFrame) const
{
    if (!IsPlayerAttacking() || IsPlayerDefeated() || IsEnemyDefeated())
        return false;
    // 振り終わった後の硬直は、回避で切り上げられる(モンスターハンターの片手剣と同じ)。
    // 硬直を最後まで縛られると、攻撃を振った直後の敵の攻撃を避ける手段が無くなり、
    // 「攻めたら必ず被弾する」戦いになってしまう。
    if (m_playerAttack.phase == Phase::Recovery)
        return true;
    return GetPlayerAttackFrame() <= cancelEndFrame;
}

void OneVsOneCombat::CancelPlayerAttack()
{
    if (IsPlayerAttacking())
        m_playerAttack = {};
}

void OneVsOneCombat::CancelEnemyAttack()
{
    if (IsEnemyAttacking())
        m_enemyAttack = {};
}

int OneVsOneCombat::GetPlayerAttackFrame() const
{
    return static_cast<int>(m_playerAttack.totalElapsed * 60.0f);
}

void OneVsOneCombat::Update(
    uint64_t deltaMicroseconds,
    const Vector3& playerPosition,
    const Vector3& enemyPosition,
    bool playerAttackTriggered,
    bool playerHeavyAttackTriggered,
    bool enemyAttackTriggered,
    bool playerInvincible,
    const Vector3& swordBase,
    const Vector3& swordTip,
    const Vector3& previousSwordTip,
    bool swordTransformValid,
    const BoundingBoxOBB& playerObb,
    const BoundingBoxOBB& enemyObb)
{
    const float deltaSeconds = std::min(
        static_cast<float>(deltaMicroseconds) / 1000000.0f,
        0.1f);
    // 大型の敵は間合いも大きいので、表の距離と比べられるよう倍率で割る。
    const float distance = DistanceXZ(playerPosition, enemyPosition) / Combat::EnemyReachScale();
    m_playerHitLanded = false;
    m_enemyHitLanded = false;
    m_enemyHitCheck.checked = false;

    m_collisionDebug = EvaluateSwordCollision(
        swordBase,
        swordTip,
        previousSwordTip,
        swordTransformValid,
        playerObb,
        enemyObb,
        &m_enemyHurtShapes);
    m_collisionDebug.playerHurtShapes = m_playerHurtShapes;
    m_collisionDebug.enemyAttackShapes = m_enemyAttackShapes;
    m_playerHitContactValid = false;
    m_playerHitGrace = std::max(0.0f, m_playerHitGrace - deltaSeconds);
    if (m_playerHitGrace <= 0.0f)
        m_graceContactValid = false;
    if ((m_playerAttack.phase == Phase::Windup ||
        m_playerAttack.phase == Phase::Active) &&
        m_collisionDebug.narrowPhaseHit)
    {
        // フェーズ境界で発生した短い接触を少しだけ保持する。
        // 60Hz更新では、振りかぶり中に剣が交差して次のダメージ開始フレームで
        // すでに離れていることがあるためである。
        m_playerHitGrace = 0.12f;
        m_graceContactValid = m_collisionDebug.partShapesUsed;
        m_graceContact = m_collisionDebug.swordContactPoint;
    }

    m_enemyCooldown = std::max(0.0f, m_enemyCooldown - deltaSeconds);

    if (IsPlayerDefeated())
    {
        m_playerAttack.phase = Phase::Defeated;
    }
    else if (IsEnemyDefeated())
    {
        m_enemyAttack.phase = Phase::Defeated;
    }
    else
    {
        AdvancePlayerAttack(deltaSeconds, playerAttackTriggered, playerHeavyAttackTriggered, true);

        // 敵の攻撃の時間・威力・射程は、敵AIが選んだ攻撃データから引く。
        // これにより攻撃の種類ごとに「予兆の長さ」「隙の大きさ」が変わり、
        // プレイヤーは予兆を見て回避するか踏み込むかを選べる。
        const Combat::AttackData& enemyAttack = Combat::EnemyAttackOf(m_enemyAttackKind);
        const float enemyWindup = enemyAttack.frames.anticipationSeconds;
        // 尾回転は「半回転 → 一拍 → 半回転」で、回数によって判定の長さが変わる。
        // 敵AI(enemy::activeSeconds)と同じ計算をして、時刻をそろえる。
        const float enemyActive =
            m_enemyAttackKind == Combat::EnemyAttackKind::TailSpin
                ? Combat::EnemySpinActiveSeconds(m_enemySpinHalfTurns)
                : enemyAttack.frames.activeSeconds;
        const float enemyRecovery = enemyAttack.frames.recoverySeconds;

        if (enemyAttackTriggered && m_enemyAttack.phase == Phase::Ready)
        {
            m_enemyAttack = { Phase::Windup, 0.0f, false };
            m_enemyCooldown = enemyAttack.frames.cooldownSeconds;
        }

        m_enemyAttack.elapsed += deltaSeconds;
        if (m_enemyAttack.phase == Phase::Windup &&
            m_enemyAttack.elapsed >= enemyWindup)
        {
            m_enemyAttack.phase = Phase::Active;
            m_enemyAttack.elapsed = 0.0f;
        }
        else if (m_enemyAttack.phase == Phase::Active)
        {
            // ダメージを与えるのは最初の一撃だけにする。
            // その後の踏み込みは移動・アニメーション専用で、二重にヒットさせない。
            const float firstHitTime = Combat::EnemyFirstHitTimeOf(m_enemyAttackKind);
            // 尾回転だけは、当たり判定の基準が敵の正面ではなく**尾の向き(正面の反対)**で、
            // 体の回転につれて危険な向きが動いていく。
            // そのため「当たる瞬間を1回だけ見る」方式では判定できず、
            // 判定時間の間ずっと「いま尾がプレイヤーの方を通ったか」を見る。
            const bool tailArc = Combat::EnemyAttackUsesTailArc(m_enemyAttackKind);
            // 突進も、体ごと走って危険な場所そのものが動くので、判定時間の間ずっと見る。
            const bool continuous = Combat::EnemyAttackHitsContinuously(m_enemyAttackKind);
            // 尾回転は半回転ごとに1回まで当たる。半回転の間の一拍では判定を出さない
            // (尾が止まっているので、そこへ歩いて当たるのは見た目と合わない)。
            const int maxHits = Combat::EnemyMaxHitsOf(m_enemyAttackKind, m_enemySpinHalfTurns);
            const Combat::EnemySpinPhase spinPhase =
                Combat::EnemySpinPhaseAt(m_enemyAttack.elapsed, m_enemySpinHalfTurns);
            const bool spinPausing = tailArc && spinPhase.pausing;
            // 部位の形(攻撃する形とプレイヤーの受ける形)がそろっていれば、それで当たりを見る。
            // 以前の「距離と角度(扇形)」では、前脚を振り下ろす攻撃で爪の内側(懐)に入っていても
            // 扇形の中にいるだけで当たっていた(審査会での指摘)。
            const bool useShapes = !m_enemyAttackShapes.empty() && !m_playerHurtShapes.empty();
            m_collisionDebug.enemyAttackUsesShapes = useShapes;
            if (useShapes &&
                m_enemyAttack.hitCount < maxHits &&
                !spinPausing &&
                // 尾回転は回り始めの時刻から、ほかは判定が出ている間ずっと見る。
                // 判定の時間(Active)そのものが「振り下ろしの前後だけ」に絞ってあるので、
                // その間に爪・頭・尾が実際にプレイヤーの体へ触れたときだけ当てる。
                m_enemyAttack.elapsed >= (tailArc ? firstHitTime : 0.0f))
            {
                // 尾回転は半回転ごとに1回まで(同じ半回転の中で重なり続けても1回)。
                const int segment = tailArc ? spinPhase.segmentIndex : 0;
                if (segment != m_enemyAttack.lastHitSegment)
                {
                    m_collisionDebug.enemyAttackLive = true;
                    const Combat::HitShapeContact contact =
                        Combat::FindFirstOverlap(m_enemyAttackShapes, m_playerHurtShapes);
                    // 尾回転の懐(尾が頭上を通る距離)は、形が重なっても当てない。
                    // 「踏み込んで避ける」答えを残すための決まりで、形の判定より優先する。
                    const float minHitRange = Combat::EnemyMinHitRangeOf(m_enemyAttackKind);
                    const bool wouldHit = contact.hit && distance >= minHitRange;
                    if (wouldHit)
                    {
                        m_collisionDebug.enemyAttackHitIndex = contact.attackIndex;
                        m_collisionDebug.playerHurtHitIndex = contact.hurtIndex;
                        if (!playerInvincible)
                        {
                            m_enemyHitLanded = true;
                            if (!m_playerDebugInvincible)
                                DamagePlayer(static_cast<float>(enemyAttack.damage));
                        }
                        // 当たったとき、または前転の無敵でくぐり抜けたときに権利を使う。
                        // 外れている間は使わない(振っている部位が届いたときだけ当たる)。
                        ++m_enemyAttack.hitCount;
                        m_enemyAttack.lastHitSegment = segment;
                    }
                }
            }
            else if (!useShapes &&
                m_enemyAttack.hitCount < maxHits &&
                !spinPausing &&
                m_enemyAttack.elapsed >= firstHitTime)
            {
                // --- 従来の判定(骨が取れないモデル用): 距離と正面からの角度 ---
                // 射程は攻撃の種類ごとに違う。噛みつきは近距離だけ、薙ぎ払いは広い。
                const float hitRange = enemyAttack.broadPhaseFilter.maxDistance;
                // 尾回転には近すぎて当たらない距離がある(尾が頭上を通る懐)。
                // 「離れて避ける」以外に「踏み込んで避ける」答えを残すためである。
                const float minHitRange = Combat::EnemyMinHitRangeOf(m_enemyAttackKind);
                // 左右の広さも攻撃ごとに変える。以前は距離だけで判定していたため、
                // 真後ろにいても噛みつきが当たっていた。それでは
                // 「予兆の形を見て回り込む」という選択が成立しない。
                // 基準の向きは、尾回転なら尾の向き、ほかは敵の正面
                // (どちらも enemy.cpp と同じ -sin/-cos の向きの取り方)。
                constexpr float HALF_TURN = 3.14159265f;
                const float referenceYaw =
                    tailArc ? m_enemyFacingYaw + HALF_TURN : m_enemyFacingYaw;
                const Vector3 hitDirection(
                    -std::sin(referenceYaw), 0.0f, -std::cos(referenceYaw));
                const float toPlayerX = playerPosition.x - enemyPosition.x;
                const float toPlayerZ = playerPosition.z - enemyPosition.z;
                const float toPlayerLength =
                    std::sqrt(toPlayerX * toPlayerX + toPlayerZ * toPlayerZ);
                // 真上から重なっているときは向きを決められないので、当たり扱いにする。
                float angleToPlayer = 0.0f;
                if (toPlayerLength > 0.0001f)
                {
                    const float cosAngle = std::clamp(
                        (hitDirection.x * toPlayerX + hitDirection.z * toPlayerZ) /
                            toPlayerLength,
                        -1.0f, 1.0f);
                    angleToPlayer = std::acos(cosAngle);
                }
                const bool inHitArc =
                    angleToPlayer <= Combat::EnemyHitHalfAngleOf(m_enemyAttackKind);
                const bool inHitRange = distance <= hitRange && distance >= minHitRange;
                const bool wouldHit = inHitRange && inHitArc;
                if (wouldHit && !playerInvincible)
                {
                    // 当たったことは無敵の設定に関係なく記録する(吹き飛ばしや画面の揺れはこれで出す)。
                    // 撮影・調整用の「プレイヤーを無敵」では、体力だけ減らさない。
                    m_enemyHitLanded = true;
                    if (!m_playerDebugInvincible)
                        DamagePlayer(static_cast<float>(enemyAttack.damage));
                }
                // 判定の権利を使い切るタイミング。
                // ほかの攻撃は「当たる瞬間」に1回だけ見るので、外れてもそこで使い切る。
                // 尾回転は尾がまだ来ていないうちに使い切ってしまうと当たらない攻撃になるため、
                // 尾がプレイヤーの方を通った(避けられた場合も含む)ときだけ使い切る。
                // 権利は半回転ごとに1回(Combat::EnemyMaxHitsOf)。2回目も当たるようにしないと
                // 「1回目を避けたら残りは無視してよい」ことになり、待ちの読み合いが消える。
                // 突進も同じで、走っている間に体がプレイヤーへ届いたときだけ使い切る。
                // 前転の無敵で受けたときも使い切る(尾回転と同じく、合わせてくぐり抜けたら成功)。
                if (!continuous || wouldHit)
                {
                    ++m_enemyAttack.hitCount;
                    m_enemyHitCheck.checked = true;
                    m_enemyHitCheck.distance = distance;
                    m_enemyHitCheck.angleDegrees = angleToPlayer * (180.0f / HALF_TURN);
                    m_enemyHitCheck.minRange = minHitRange;
                    m_enemyHitCheck.maxRange = hitRange;
                    m_enemyHitCheck.halfAngleDegrees =
                        Combat::EnemyHitHalfAngleOf(m_enemyAttackKind) * (180.0f / HALF_TURN);
                    m_enemyHitCheck.inRange = inHitRange;
                    m_enemyHitCheck.inArc = inHitArc;
                    m_enemyHitCheck.playerInvincible = playerInvincible;
                    m_enemyHitCheck.playerDebugInvincible = m_playerDebugInvincible;
                }
            }
            if (m_enemyAttack.elapsed >= enemyActive)
            {
                m_enemyAttack.phase = Phase::Recovery;
                m_enemyAttack.elapsed = 0.0f;
            }
        }
        else if (m_enemyAttack.phase == Phase::Recovery &&
            m_enemyAttack.elapsed >= enemyRecovery)
        {
            m_enemyAttack = {};
        }

        if (IsEnemyDefeated())
            m_enemyAttack = { Phase::Defeated, 0.0f, false };
        if (IsPlayerDefeated())
            m_playerAttack = { Phase::Defeated, 0.0f, false };
    }
}

bool OneVsOneCombat::ApplyEnemyProjectileHit(float damage)
{
    if (IsPlayerDefeated() || IsEnemyDefeated())
        return false;
    // 撮影・調整用の「プレイヤーを無敵」では、体力だけ減らさない(演出は呼び出し側が出す)。
    if (!m_playerDebugInvincible)
        DamagePlayer(damage);
    if (IsPlayerDefeated())
        m_playerAttack = { Phase::Defeated, 0.0f, false };
    return true;
}

void OneVsOneCombat::DamagePlayer(float damage)
{
    const float before = m_playerHp;
    m_playerHp = std::max(0.0f, m_playerHp - damage);
    if (m_playerHp <= 0.0f)
    {
        m_playerRecoverableHp = 0.0f;
        return;
    }
    // 減った分の一部を回復できる体力(赤)に足す。前の被弾の赤も残す(足し合わせる)。
    // 赤と今の体力の合計は最大体力を超えない。
    const float lost = before - m_playerHp;
    m_playerRecoverableHp = std::min(
        m_playerRecoverableHp + lost * std::clamp(PlayerRecoverableRatio, 0.0f, 1.0f),
        PLAYER_MAX_HP - m_playerHp);
    // 食らうたびに回復の待ち時間はやり直し(連続で食らっている間は戻らない)。
    m_playerRecoveryWait = PlayerRecoveryDelaySeconds;
}

void OneVsOneCombat::UpdateWithoutEnemy(
    uint64_t deltaMicroseconds,
    bool playerAttackTriggered,
    bool playerHeavyAttackTriggered)
{
    const float deltaSeconds = std::min(
        static_cast<float>(deltaMicroseconds) / 1000000.0f,
        0.1f);
    // 当たる相手がいないので、境界での接触の保持も持ち越さない。
    m_playerHitGrace = 0.0f;
    m_graceContactValid = false;
    m_playerHitContactValid = false;
    m_playerHitLanded = false;
    m_enemyHitLanded = false;
    if (IsPlayerDefeated())
        return;
    AdvancePlayerAttack(deltaSeconds, playerAttackTriggered, playerHeavyAttackTriggered, false);
}

void OneVsOneCombat::AdvancePlayerAttack(
    float deltaSeconds,
    bool playerAttackTriggered,
    bool playerHeavyAttackTriggered,
    bool canHitEnemy)
{
        if ((playerAttackTriggered || playerHeavyAttackTriggered) && m_playerAttack.phase == Phase::Ready)
        {
            m_playerAttack = {};
            m_playerAttack.phase = Phase::Windup;
            m_playerAttack.kind = playerHeavyAttackTriggered ? AttackKind::Heavy : AttackKind::Normal;
            m_playerAttack.comboStep = 1;
            // 走りながらの弱攻撃はダッシュ攻撃(突進斬り)として出す。
            m_playerAttack.dash = !playerHeavyAttackTriggered && m_playerSprinting;
        }
        else if ((playerAttackTriggered || playerHeavyAttackTriggered) &&
            m_playerAttack.phase != Phase::Ready &&
            m_playerAttack.phase != Phase::Defeated)
        {
            const AttackKind requestedKind = playerHeavyAttackTriggered ? AttackKind::Heavy : AttackKind::Normal;
            const bool sameKind = requestedKind == m_playerAttack.kind;
            // 現在の攻撃中に次の入力を受け付ける。
            // 有効時間や硬直の境界直前に押してもコンボが途切れないようにする。
            const bool canBuffer = m_playerAttack.phase == Phase::Windup ||
                m_playerAttack.phase == Phase::Active ||
                m_playerAttack.phase == Phase::Recovery;
            if (sameKind && canBuffer && m_playerAttack.comboStep < 3)
                m_playerAttack.comboQueued = std::min(2, m_playerAttack.comboQueued + 1);
        }

        m_playerAttack.elapsed += deltaSeconds;
        m_playerAttack.totalElapsed += deltaSeconds;
        // 時間はコンボの段ごとに、再生するクリップの振りの位置から決まっている。
        // アニメーター側も同じ表を見るので、見た目の振りと判定がずれない。
        const Combat::PlayerComboStep& comboStepData = IsPlayerDashAttack()
            ? Combat::PlayerDashAttackStep()
            : Combat::PlayerComboStepOf(m_playerAttack.kind == AttackKind::Heavy, m_playerAttack.comboStep);
        const float playerWindup = comboStepData.WindupSeconds();
        const float playerActive = comboStepData.ActiveSeconds();
        const float playerRecovery = comboStepData.RecoverySeconds();
        if (m_playerAttack.phase == Phase::Windup &&
            m_playerAttack.elapsed >= playerWindup)
        {
            m_playerAttack.phase = Phase::Active;
            m_playerAttack.elapsed = 0.0f;
        }
        else if (m_playerAttack.phase == Phase::Active)
        {
            if (canHitEnemy && !m_playerAttack.hit &&
                (m_collisionDebug.narrowPhaseHit || m_playerHitGrace > 0.0f))
            {
                // 当たったことは無敵の設定に関係なく記録する(火花・ヒットストップ・怯みはこれで出す)。
                // 撮影・調整用の「敵を無敵」では、体力だけ減らさない(倒れず、弱り具合も変わらない)。
                m_playerHitLanded = true;
                // 火花を出す位置。今のフレームで触れていればその点、境界の持ち越しならそのときの点。
                if (m_collisionDebug.narrowPhaseHit && m_collisionDebug.partShapesUsed)
                {
                    m_playerHitContactValid = true;
                    m_playerHitContact = m_collisionDebug.swordContactPoint;
                }
                else if (m_graceContactValid)
                {
                    m_playerHitContactValid = true;
                    m_playerHitContact = m_graceContact;
                }
                if (!m_enemyDebugInvincible)
                {
                    const float damage = m_playerAttack.kind == AttackKind::Heavy ? HEAVY_DAMAGE : PLAYER_DAMAGE;
                    m_enemyHp = std::max(0.0f, m_enemyHp - damage);
                }
                m_playerAttack.hit = true;
                m_playerHitGrace = 0.0f;
            }
            if (m_playerAttack.elapsed >= playerActive)
            {
                m_playerAttack.phase = Phase::Recovery;
                m_playerAttack.elapsed = 0.0f;
            }
        }
        else if (m_playerAttack.phase == Phase::Recovery &&
            (m_playerAttack.elapsed >= playerRecovery ||
             (m_playerAttack.comboQueued && m_playerAttack.comboStep < 3 &&
              m_playerAttack.elapsed >= comboStepData.comboLinkSeconds)))
        {
            // 次の段の入力が予約されていれば、硬直の終わりを待たずに振り終わり直後から次へつなぐ。
            // 以前は硬直が全部終わるまで待っていた。クリップ本来の長さで再生するようにしたため
            // 硬直(戻りの動き)が長くなり、待つと片手剣らしい連撃の速さが出ない。
            if (m_playerAttack.comboQueued && m_playerAttack.comboStep < 3)
            {
                const AttackKind kind = m_playerAttack.kind;
                const int nextStep = m_playerAttack.comboStep + 1;
                const int queuedInputs = m_playerAttack.comboQueued;
                m_playerAttack = {};
                m_playerAttack.phase = Phase::Windup;
                m_playerAttack.kind = kind;
                m_playerAttack.comboStep = nextStep;
                m_playerAttack.comboQueued = std::max(0, queuedInputs - 1);
            }
            else
                m_playerAttack = {};
        }
}

std::string_view OneVsOneCombat::GetStateName() const
{
    if (IsEnemyDefeated()) return "敵を撃破";
    if (IsPlayerDefeated()) return "プレイヤー戦闘不能";
    if (m_playerAttack.phase == Phase::Active) return "プレイヤーの攻撃判定中";
    if (m_enemyAttack.phase == Phase::Active) return "敵の攻撃判定中";
    if (m_playerAttack.phase == Phase::Windup ||
        m_playerAttack.phase == Phase::Recovery) return "プレイヤーの予兆・硬直";
    if (m_enemyAttack.phase == Phase::Windup ||
        m_enemyAttack.phase == Phase::Recovery) return "敵の予兆・硬直";
    return "待機";
}
