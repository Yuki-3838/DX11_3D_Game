//----------------------------------------------------------------------------
//! @file  OneVsOneCombat.cpp
//! @brief プレイヤーと敵の1対1の戦闘の、攻撃の段階の進行と当たり判定の実装
//! @detail 剣の判定は、粗い判定(AABB の重なり)で外れた場合に細かい判定を省きます。
//!         細かい判定は、部位の形があればカプセル同士、なければ OBB 同士の分離軸判定で行います。
//----------------------------------------------------------------------------
#include "OneVsOneCombat.h"

#include <algorithm>
#include <array>
#include <cmath>

using DirectX::SimpleMath::Vector3;

namespace
{
    using GM31::GE::Collision::BoundingBoxAABB;
    using GM31::GE::Collision::BoundingBoxOBB;

    //----------------------------------------------------------------------------
    //! 2点の水平面(XZ)上の距離を求める
    //! @param  [in] left  1つ目の位置
    //! @param  [in] right 2つ目の位置
    //! @return 高さの差を無視した距離
    //----------------------------------------------------------------------------
    float DistanceXZ(const Vector3& left, const Vector3& right)
    {
        Vector3 delta = right - left;
        delta.y = 0.0f;
        return delta.Length();
    }

    //----------------------------------------------------------------------------
    //! 剣の柄、剣先、前の剣先の3点を包む AABB を作る
    //! @param  [in] swordBase        剣の柄の位置
    //! @param  [in] swordTip         剣先の位置
    //! @param  [in] previousSwordTip 前の更新での剣先の位置
    //! @param  [in] padding          3点を包む箱の各面へ足す余白
    //! @return 粗い判定に使う箱
    //----------------------------------------------------------------------------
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

    //----------------------------------------------------------------------------
    //! 線分に太さを持たせた OBB を作る
    //! @param  [in] start     線分の始点
    //! @param  [in] end       線分の終点
    //! @param  [in] thickness 線分に直交する2軸の辺の長さ
    //! @return 線分の方向を Y 軸に持つ OBB
    //----------------------------------------------------------------------------
    BoundingBoxOBB MakeSegmentObb(
        const Vector3& start,
        const Vector3& end,
        float thickness)
    {
        // 長さがほぼ 0 の線分は方向を決められないため、上向きの最小の長さとして扱う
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

        // 線分が上向きに近いと上方向との外積が 0 に近づくため、その場合は X 軸を補助の方向に使う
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
        // 長さは柄から剣先までの実際の距離にする。厚みを足すと OBB が両端からはみ出し、
        // 方向が正しくてもデバッグ表示と見た目の剣が一致しなくなる
        result.lengthy = std::max(length, 0.001f);
        result.lengthz = thickness;
        return result;
    }

    //----------------------------------------------------------------------------
    //! 2つの AABB が重なっているか判定する
    //! @param  [in] a 1つ目の箱
    //! @param  [in] b 2つ目の箱
    //! @retval true  重なっている(面が接している場合を含む)
    //! @retval false 離れている
    //----------------------------------------------------------------------------
    bool OverlapsAabb(const BoundingBoxAABB& a, const BoundingBoxAABB& b)
    {
        return a.min.x <= b.max.x && a.max.x >= b.min.x &&
            a.min.y <= b.max.y && a.max.y >= b.min.y &&
            a.min.z <= b.max.z && a.max.z >= b.min.z;
    }

    //----------------------------------------------------------------------------
    //! 2つの OBB が、指定した軸へ投影したときに離れているか判定する
    //! @param  [in] a    1つ目の箱
    //! @param  [in] b    2つ目の箱
    //! @param  [in] axis 投影する軸。正規化していなくてよい
    //! @retval true  この軸で離れている(分離軸である)
    //! @retval false この軸では重なっているか、軸の長さがほぼ 0 で判定できない
    //----------------------------------------------------------------------------
    bool SeparatedOnAxis(
        const BoundingBoxOBB& a,
        const BoundingBoxOBB& b,
        Vector3 axis)
    {
        // 平行な辺同士の外積は長さがほぼ 0 になり、分離の判定に使えないため、重なっている扱いにする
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
        // 誤差で接している面を離れていると判定しないよう、わずかな余裕を足して比べる
        const float centerDistance = std::abs((b.worldcenter - a.worldcenter).Dot(axis));
        return centerDistance > radiusA + radiusB + 0.0001f;
    }

    //----------------------------------------------------------------------------
    //! 2つの OBB が重なっているか、分離軸判定で判定する
    //! @param  [in] a 1つ目の箱
    //! @param  [in] b 2つ目の箱
    //! @retval true  重なっている
    //! @retval false 離れている
    //! @detail 各箱の3軸と、軸同士の外積9本の合計15本を分離軸の候補として調べます。
    //----------------------------------------------------------------------------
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

    //----------------------------------------------------------------------------
    //! 剣と敵の当たり判定を計算し、途中結果をまとめて返す
    //! @param  [in] swordBase           剣の柄の位置
    //! @param  [in] swordTip            剣先の位置
    //! @param  [in] previousSwordTip    前の更新での剣先の位置
    //! @param  [in] swordTransformValid 剣の柄と剣先の位置が取れたか。false の場合は剣の判定を行わない
    //! @param  [in] playerObb           プレイヤーの OBB
    //! @param  [in] enemyObb            敵の OBB
    //! @param  [in] enemyHurtShapes     敵の受ける形。nullptr か空の場合は OBB で判定する
    //! @return 判定の途中結果
    //----------------------------------------------------------------------------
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
        // 部位の形があれば、粗い判定の箱も部位の形を包む箱にする
        // モデルの休止姿勢の箱では、振り回した尾や伸ばした首がはみ出すため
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
        // 剣は「刃(柄→剣先)」「剣先の通り道(前の剣先→今の剣先)」「柄→前の剣先」の3本のカプセルで表す
        // 太さは箱の場合(刃 1.4、通り道 2.2)と同じ。3本目は刃が1フレームで掃いた三角形のもう1辺で、
        // 速い振りで細い部位(首、脚)をすり抜けないようにするために足す
        // 粗い判定で外れてもデバッグ表示で描けるよう、粗い判定の前に作って残す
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
}    // namespace

//----------------------------------------------------------------------------
//! 体力と攻撃の状態を戦闘の開始時へ戻す
//----------------------------------------------------------------------------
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

//----------------------------------------------------------------------------
//! デバッグ表示のうち、敵に関わる判定の結果だけを消す
//----------------------------------------------------------------------------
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

//----------------------------------------------------------------------------
//! 剣と敵の当たり判定を、戦闘の状態を変えずに計算する
//----------------------------------------------------------------------------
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

//----------------------------------------------------------------------------
//! 敵がいない間に、剣とプレイヤーの判定の箱だけをデバッグ表示へ設定する
//----------------------------------------------------------------------------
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

    // 太さと余白は EvaluateSwordCollision() の箱と同じ値にし、敵がいる場合と同じ大きさで表示する
    m_collisionDebug.bladeObb = MakeSegmentObb(swordBase, swordTip, 1.4f);
    m_collisionDebug.tipSweepObb = MakeSegmentObb(
        previousSwordTip, swordTip, 2.2f);
    m_collisionDebug.attackBroadPhase = MakePointCloudAabb(
        swordBase, swordTip, previousSwordTip, 1.1f);
}

//----------------------------------------------------------------------------
//! プレイヤーの攻撃を回避で取り消せるか
//----------------------------------------------------------------------------
bool OneVsOneCombat::CanCancelPlayerAttack(int cancelEndFrame) const
{
    if (!IsPlayerAttacking() || IsPlayerDefeated() || IsEnemyDefeated())
        return false;
    // 弱攻撃と強攻撃で、回避で切り上げられる範囲を変え、速くて安全な技と重くて危ない技に分ける
    if (m_playerAttack.kind != AttackKind::Heavy)
    {
        // 弱攻撃は、判定が出て当たるまでの短い間だけを縛り、それ以外はいつでも回避で切り上げられる
        // 当てた後や硬直は切り上げられる(モンスターハンターの片手剣と同じ)。硬直を最後まで縛ると、攻撃を振った直後の
        // 敵の攻撃を避ける手段が無くなり、攻めると必ず被弾する戦いになる
        if (m_playerAttack.phase == Phase::Active)
            return m_playerAttack.hit;
        return true;
    }
    // 強攻撃は振りかぶりの始め (cancelEndFrame まで) だけ取り消せ、振り始めたら当たるまで取り消せない
    // 硬直も始めの少しの間は切り上げられず、空振りすると敵の反撃を受ける危険が残る
    if (m_playerAttack.phase == Phase::Recovery)
        return m_playerAttack.elapsed >= Combat::Tuning::PLAYER_HEAVY_RECOVERY_CANCEL_DELAY;
    return m_playerAttack.phase == Phase::Windup && GetPlayerAttackFrame() <= cancelEndFrame;
}

//----------------------------------------------------------------------------
//! 進行中のプレイヤーの攻撃を取り消す
//----------------------------------------------------------------------------
void OneVsOneCombat::CancelPlayerAttack()
{
    if (IsPlayerAttacking())
        m_playerAttack = {};
}

//----------------------------------------------------------------------------
//! 敵が怯んだときに、進行中の敵の攻撃を取り消す
//----------------------------------------------------------------------------
void OneVsOneCombat::CancelEnemyAttack()
{
    if (IsEnemyAttacking())
        m_enemyAttack = {};
}

//----------------------------------------------------------------------------
//! プレイヤーの攻撃を始めてからの経過フレーム(60 fps 基準)を返す
//----------------------------------------------------------------------------
int OneVsOneCombat::GetPlayerAttackFrame() const
{
    // 取り消しの受付フレームと同じ 60 fps 基準の単位へ換算する
    return static_cast<int>(m_playerAttack.totalElapsed * 60.0f);
}

//----------------------------------------------------------------------------
//! プレイヤーと敵の攻撃を1回の更新ぶん進め、当たりを判定する
//----------------------------------------------------------------------------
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
    //--------------------------------------------------------------
    // 剣の判定と、段階の境界での接触の持ち越し
    //--------------------------------------------------------------
    // 処理落ちで経過時間が大きくなっても、攻撃の段階を一度に飛ばさないよう 0.1 秒で切り詰める
    const float deltaSeconds = std::min(
        static_cast<float>(deltaMicroseconds) / 1000000.0f,
        0.1f);
    // 大型の敵は間合いも大きいので、攻撃の表の距離と比べられるよう倍率で割る
    const float distance = DistanceXZ(playerPosition, enemyPosition) / Combat::EnemyReachScale();
    m_playerHitLanded = false;
    m_enemyHitLanded = false;
    m_enemyAttackDodged = false;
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
        // 段階の境界で起きた短い接触を 0.12 秒だけ保持する
        // 60 Hz の更新では、振りかぶり中に剣が交差し、判定が始まるフレームで
        // すでに離れていることがあるため
        m_playerHitGrace = 0.12f;
        m_graceContactValid = m_collisionDebug.partShapesUsed;
        m_graceContact = m_collisionDebug.swordContactPoint;
    }

    m_enemyCooldown = std::max(0.0f, m_enemyCooldown - deltaSeconds);

    //--------------------------------------------------------------
    // 決着がついている間は攻撃を進めない
    //--------------------------------------------------------------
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

        //--------------------------------------------------------------
        // 敵の攻撃の段階の進行と当たりの判定
        //--------------------------------------------------------------
        // 敵の攻撃の時間、威力、射程は、敵AIが選んだ攻撃データから読み出す
        // 攻撃の種類ごとに予兆の長さと隙の大きさが変わり、
        // プレイヤーは予兆を見て回避するか踏み込むかを選べる
        const Combat::AttackData& enemyAttack = Combat::EnemyAttackOf(m_enemyAttackKind);
        const float enemyWindup = enemyAttack.frames.anticipationSeconds;
        // 尾回転は「半回転、一拍、半回転」で、回数によって判定の長さが変わる
        // 敵AIと同じ計算で求め、判定の時刻を敵AIのモーションと一致させる
        // 叩き付けの2連も同じく、右の判定・間・左の判定を足した長さを敵AIと同じ関数で求める
        const bool slamCombo = m_enemySlamCombo && m_enemyAttackKind == Combat::EnemyAttackKind::Slam;
        const float enemyActive =
            m_enemyAttackKind == Combat::EnemyAttackKind::TailSpin
                ? Combat::EnemySpinActiveSeconds(m_enemySpinHalfTurns)
                : slamCombo ? Combat::EnemySlamComboActiveSeconds()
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
            // ダメージを与えるのは最初の一撃だけにする
            // その後の踏み込みは移動とアニメーションのためのもので、二重に当てない
            const float firstHitTime = Combat::EnemyFirstHitTimeOf(m_enemyAttackKind);
            // 尾回転だけは当たり判定の基準が敵の正面ではなく尾の向き(正面の反対)で、
            // 体の回転につれて危険な向きが動く
            // そのため当たる瞬間を1回だけ見る方式では判定できず、
            // 判定の時間の間ずっと、尾がプレイヤーの方を通ったかを見る
            const bool tailArc = Combat::EnemyAttackUsesTailArc(m_enemyAttackKind);
            // 突進も体ごと走り、危険な場所そのものが動くため、判定の時間の間ずっと見る
            const bool continuous = Combat::EnemyAttackHitsContinuously(m_enemyAttackKind);
            // 尾回転は半回転ごとに1回まで当たる。半回転の間の一拍では判定を出さない
            // 尾が止まっているため、そこへ歩いて当たるのは見た目と合わない
            const int maxHits = Combat::EnemyMaxHitsOf(m_enemyAttackKind, m_enemySpinHalfTurns, slamCombo);
            const Combat::EnemySpinPhase spinPhase =
                Combat::EnemySpinPhaseAt(m_enemyAttack.elapsed, m_enemySpinHalfTurns);
            // 叩き付けの2連も、右の判定が消えてから左の判定が出るまでの間は当てない
            // 前脚を振り上げている間に爪の形がプレイヤーに重なっても、振り下ろしではないため
            const Combat::EnemySlamComboPhase comboPhase =
                Combat::EnemySlamComboPhaseAt(m_enemyAttack.elapsed);
            const bool strikePausing = (tailArc && spinPhase.pausing) || (slamCombo && comboPhase.pausing);
            // 部位の形(攻撃する形とプレイヤーの受ける形)がそろっていれば、形の重なりで当たりを見る
            // 距離と角度(扇形)の判定では、前脚を振り下ろす攻撃で爪の内側(懐)に入っていても、
            // 扇形の中にいるだけで当たる
            const bool useShapes = !m_enemyAttackShapes.empty() && !m_playerHurtShapes.empty();
            m_collisionDebug.enemyAttackUsesShapes = useShapes;

            //---- 部位の形による判定 ----
            if (useShapes &&
                m_enemyAttack.hitCount < maxHits &&
                !strikePausing &&
                // 尾回転は回り始めの時刻から、ほかは判定が出ている間ずっと見る
                // 判定の時間(Active)そのものが振り下ろしの前後だけに絞ってあるので、
                // その間に爪、頭、尾が実際にプレイヤーの体へ触れたときだけ当てる
                m_enemyAttack.elapsed >= (tailArc ? firstHitTime : 0.0f))
            {
                // 尾回転は、同じ半回転の中で重なり続けても1回だけ当てる
                // 叩き付けの2連は、右と左の振り下ろしごとに1回だけ当てる
                const int segment = tailArc ? spinPhase.segmentIndex
                    : slamCombo ? comboPhase.segmentIndex
                    : 0;
                if (segment != m_enemyAttack.lastHitSegment)
                {
                    m_collisionDebug.enemyAttackLive = true;
                    const Combat::HitShapeContact contact =
                        Combat::FindFirstOverlap(m_enemyAttackShapes, m_playerHurtShapes);
                    // 尾回転の懐(尾が頭上を通る距離)では、形が重なっても当てない
                    // 踏み込んで避けるという答えを残すための決まりで、形の判定より優先する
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
                        else
                        {
                            // 当たるはずだった一撃を無敵でくぐり抜けた。ジャスト回避かの判定には回避を始めてからのフレーム数が要るため、ここでは判定しない
                            m_enemyAttackDodged = true;
                        }
                        // 当たったとき、または前転の無敵でくぐり抜けたときに判定の権利を使う
                        // 外れている間は使わず、振っている部位が届いたときだけ当てる
                        ++m_enemyAttack.hitCount;
                        m_enemyAttack.lastHitSegment = segment;
                    }
                }
            }
            //---- 骨が取れないモデルのための、距離と正面からの角度による判定 ----
            else if (!useShapes &&
                m_enemyAttack.hitCount < maxHits &&
                !strikePausing &&
                // 叩き付けの2連では、振り下ろしごとに当たる瞬間を1回だけ見る
                // 右の判定の間に2回目を見ると、左の振り下ろしを待たずに2回とも当たる
                (!slamCombo || m_enemyAttack.hitCount <= comboPhase.segmentIndex) &&
                m_enemyAttack.elapsed >= firstHitTime + (slamCombo ? comboPhase.segmentStartSeconds : 0.0f))
            {
                // 射程は攻撃の種類ごとに違う。噛みつきは近距離だけ、薙ぎ払いは広い
                const float hitRange = enemyAttack.broadPhaseFilter.maxDistance;
                // 尾回転には近すぎて当たらない距離(尾が頭上を通る懐)がある
                // 離れて避ける以外に、踏み込んで避けるという答えを残すため
                const float minHitRange = Combat::EnemyMinHitRangeOf(m_enemyAttackKind);
                // 左右の広さも攻撃ごとに変える。距離だけで判定すると真後ろにいても噛みつきが当たり、
                // 予兆の形を見て回り込むという選択が成立しない
                // 基準の向きは、尾回転なら尾の向き、ほかは敵の正面
                // 向きの取り方(-sin、-cos)は enemy.cpp の敵の向きと一致させる
                constexpr float HALF_TURN = 3.14159265f;
                const float referenceYaw =
                    tailArc ? m_enemyFacingYaw + HALF_TURN : m_enemyFacingYaw;
                const Vector3 hitDirection(
                    -std::sin(referenceYaw), 0.0f, -std::cos(referenceYaw));
                const float toPlayerX = playerPosition.x - enemyPosition.x;
                const float toPlayerZ = playerPosition.z - enemyPosition.z;
                const float toPlayerLength =
                    std::sqrt(toPlayerX * toPlayerX + toPlayerZ * toPlayerZ);
                // 真上から重なっているときは向きを決められないため、角度 0(当たる向き)として扱う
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
                    // 当たったことは調整用の無敵に関係なく記録する。吹き飛ばしと画面の揺れはこの記録で出す
                    // 調整用のプレイヤーの無敵では、体力だけ減らさない
                    m_enemyHitLanded = true;
                    if (!m_playerDebugInvincible)
                        DamagePlayer(static_cast<float>(enemyAttack.damage));
                }
                else if (wouldHit)
                {
                    // 当たるはずだった一撃を無敵でくぐり抜けた
                    m_enemyAttackDodged = true;
                }
                // 判定の権利を使い切る時刻の決まり
                // ほかの攻撃は当たる瞬間に1回だけ見るので、外れてもそこで使い切る
                // 尾回転は、尾がまだ来ていないうちに使い切ると当たらない攻撃になるため、
                // 尾がプレイヤーの方を通った(避けられた場合も含む)ときだけ使い切る
                // 権利は半回転ごとに1回(Combat::EnemyMaxHitsOf)。2回目も当たるようにしないと、
                // 1回目を避けたら残りは無視してよいことになり、待ちの読み合いが消える
                // 突進も同じで、走っている間に体がプレイヤーへ届いたときだけ使い切る
                // 前転の無敵で受けたときも使い切る(尾回転と同じく、合わせてくぐり抜けたら成功)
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

        // この更新の当たりで体力が 0 になった側は、次の更新を待たずに攻撃を止める
        if (IsEnemyDefeated())
            m_enemyAttack = { Phase::Defeated, 0.0f, false };
        if (IsPlayerDefeated())
            m_playerAttack = { Phase::Defeated, 0.0f, false };
    }
}

//----------------------------------------------------------------------------
//! 敵の火球がプレイヤーに当たったときのダメージを与える
//----------------------------------------------------------------------------
bool OneVsOneCombat::ApplyEnemyProjectileHit(float damage)
{
    if (IsPlayerDefeated() || IsEnemyDefeated())
        return false;
    // 調整用のプレイヤーの無敵では、体力だけ減らさない。命中の演出は呼び出し側で出す
    if (!m_playerDebugInvincible)
        DamagePlayer(damage);
    if (IsPlayerDefeated())
        m_playerAttack = { Phase::Defeated, 0.0f, false };
    return true;
}

//----------------------------------------------------------------------------
//! プレイヤーの体力を減らし、減った分の一部を回復できる体力(赤)にする
//----------------------------------------------------------------------------
void OneVsOneCombat::DamagePlayer(float damage)
{
    const float before = m_playerHp;
    m_playerHp = std::max(0.0f, m_playerHp - damage);
    if (m_playerHp <= 0.0f)
    {
        m_playerRecoverableHp = 0.0f;
        return;
    }
    // 減った分の一部を回復できる体力(赤)に足す。前の被弾の赤も残して足し合わせる
    // 赤と今の体力の合計は最大体力を超えない
    const float lost = before - m_playerHp;
    m_playerRecoverableHp = std::min(
        m_playerRecoverableHp + lost * std::clamp(PlayerRecoverableRatio, 0.0f, 1.0f),
        PLAYER_MAX_HP - m_playerHp);
    // 被弾のたびに回復の待ち時間をやり直し、連続で被弾している間は戻さない
    m_playerRecoveryWait = PlayerRecoveryDelaySeconds;
}

//----------------------------------------------------------------------------
//! 敵がいないとき(素振り)の更新。プレイヤーの攻撃の段、判定、硬直だけを進め、ダメージは出さない
//----------------------------------------------------------------------------
void OneVsOneCombat::UpdateWithoutEnemy(
    uint64_t deltaMicroseconds,
    bool playerAttackTriggered,
    bool playerHeavyAttackTriggered)
{
    // Update() と同じ理由で、経過時間を 0.1 秒で切り詰める
    const float deltaSeconds = std::min(
        static_cast<float>(deltaMicroseconds) / 1000000.0f,
        0.1f);
    // 当たる相手がいないので、境界での接触の保持も持ち越さない
    m_playerHitGrace = 0.0f;
    m_graceContactValid = false;
    m_playerHitContactValid = false;
    m_playerHitLanded = false;
    m_enemyHitLanded = false;
    m_enemyAttackDodged = false;
    if (IsPlayerDefeated())
        return;
    AdvancePlayerAttack(deltaSeconds, playerAttackTriggered, playerHeavyAttackTriggered, false);
}

//----------------------------------------------------------------------------
//! プレイヤーの攻撃の入力受付と段の進行。敵の有無に関係なく同じ処理を通す
//----------------------------------------------------------------------------
void OneVsOneCombat::AdvancePlayerAttack(
    float deltaSeconds,
    bool playerAttackTriggered,
    bool playerHeavyAttackTriggered,
    bool canHitEnemy)
{
        //--------------------------------------------------------------
        // 攻撃の開始と、次の段の入力の予約
        //--------------------------------------------------------------
        if ((playerAttackTriggered || playerHeavyAttackTriggered) && m_playerAttack.phase == Phase::Ready)
        {
            m_playerAttack = {};
            m_playerAttack.phase = Phase::Windup;
            m_playerAttack.kind = playerHeavyAttackTriggered ? AttackKind::Heavy : AttackKind::Normal;
            m_playerAttack.comboStep = 1;
            // 走りながらの弱攻撃はダッシュ攻撃(突進斬り)として出す
            m_playerAttack.dash = !playerHeavyAttackTriggered && m_playerSprinting;
        }
        else if ((playerAttackTriggered || playerHeavyAttackTriggered) &&
            m_playerAttack.phase != Phase::Ready &&
            m_playerAttack.phase != Phase::Defeated)
        {
            const AttackKind requestedKind = playerHeavyAttackTriggered ? AttackKind::Heavy : AttackKind::Normal;
            const bool sameKind = requestedKind == m_playerAttack.kind;
            // 攻撃の途中でも次の入力を受け付ける
            // 判定や硬直の境界の直前に押してもコンボが途切れないようにするため
            const bool canBuffer = m_playerAttack.phase == Phase::Windup ||
                m_playerAttack.phase == Phase::Active ||
                m_playerAttack.phase == Phase::Recovery;
            if (sameKind && canBuffer && m_playerAttack.comboStep < 3)
                m_playerAttack.comboQueued = std::min(2, m_playerAttack.comboQueued + 1);
        }

        //--------------------------------------------------------------
        // 段階の進行と、剣の命中の反映
        //--------------------------------------------------------------
        m_playerAttack.elapsed += deltaSeconds;
        m_playerAttack.totalElapsed += deltaSeconds;
        // 時間はコンボの段ごとに、再生するクリップの振りの位置から決めてある
        // アニメーター側も同じ表を参照するので、見た目の振りと判定がずれない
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
                // 当たったことは調整用の無敵に関係なく記録する。火花、ヒットストップ、怯みはこの記録で出す
                // 調整用の敵の無敵では、体力だけ減らさない(倒れず、弱り具合も変わらない)
                m_playerHitLanded = true;
                // 火花を出す位置。今のフレームで触れていればその点、境界の持ち越しなら持ち越した点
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
            // 次の段の入力が予約されていれば、硬直の終わりを待たずに振り終わりの直後から次の段へつなぐ
            // クリップ本来の長さで再生すると硬直(戻りの動き)が長く、
            // 硬直の終わりまで待つと片手剣らしい連撃の速さが出ないため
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

//----------------------------------------------------------------------------
//! デバッグ表示に出す、戦闘の状態の名前を返す
//----------------------------------------------------------------------------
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
