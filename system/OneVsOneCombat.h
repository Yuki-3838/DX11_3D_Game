//----------------------------------------------------------------------------
//! @file   OneVsOneCombat.h
//! @brief  プレイヤーと敵の1対1の戦闘で、攻撃の段階、当たり判定、体力を管理するクラス
//! @detail 攻撃の時間と威力は CombatAttackTable.h の表から読み出します。
//!         敵AIも同じ表を参照するため、予兆のモーションと実際の攻撃判定の時刻が一致します。
//----------------------------------------------------------------------------
#pragma once

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <utility>

#include <SimpleMath.h>

#include "collision.h"
#include "CombatAttackTable.h"
#include "CombatHitShapes.h"

//============================================================================
//! プレイヤーと敵の1対1の戦闘の状態を進めるクラス
//! @detail 予兆、判定、硬直の段階を攻撃ごとに進め、剣と敵、敵の攻撃とプレイヤーの当たりを判定します。
//!         骨から部位の形が作れる場合は部位の形で、作れない場合は箱と扇形で当たりを判定します。
//============================================================================
class OneVsOneCombat
{
public:
    //--------------------------------------------------------------
    //! 当たり判定の途中結果をまとめた構造体
    //! @detail 当たり判定のデバッグ表示と、タイムラインエディターのプレビューで読み出されます。
    //--------------------------------------------------------------
    struct CollisionDebugState
    {
        //--------------------------------------------------------------
        //! @name 箱による剣の判定
        //--------------------------------------------------------------
        //!@{

        bool swordTransformValid = false;    //!< 剣の柄と剣先の位置が取れたか
        bool broadPhaseOverlap = false;      //!< 粗い判定の箱が重なったか
        bool narrowPhaseTested = false;      //!< 細かい判定まで進んだか
        bool narrowPhaseHit = false;         //!< 細かい判定で当たったか

        //! 剣の粗い判定の箱。柄、剣先、前の剣先を包む
        GM31::GE::Collision::BoundingBoxAABB attackBroadPhase{};

        //! プレイヤーの OBB を包む粗い判定の箱
        GM31::GE::Collision::BoundingBoxAABB playerBroadPhase{};

        //! 敵の粗い判定の箱。部位の形がある場合は部位の形を包む箱
        GM31::GE::Collision::BoundingBoxAABB enemyBroadPhase{};

        //! 刃の OBB。柄から剣先までの線分に太さ 1.4 を持たせた箱
        GM31::GE::Collision::BoundingBoxOBB bladeObb{};

        //! 剣先の通り道の OBB。前の剣先から今の剣先までの線分に太さ 2.2 を持たせた箱
        GM31::GE::Collision::BoundingBoxOBB tipSweepObb{};

        GM31::GE::Collision::BoundingBoxOBB playerObb{};
        GM31::GE::Collision::BoundingBoxOBB enemyObb{};

        //!@}
        //--------------------------------------------------------------
        //! @name 部位の形による剣の判定
        //--------------------------------------------------------------
        //!@{

        bool partShapesUsed = false;    //!< 敵の箱ではなく部位の形で判定したか

        //! 敵の受ける形。部位ごとのカプセルの並び
        Combat::HitShapeList enemyHurtShapes;

        int enemyHurtHitIndex = -1;    //!< 当たった受ける形の番号。-1 は外れ

        //! 剣が敵の部位に触れた位置。火花を出す位置に使う
        DirectX::SimpleMath::Vector3 swordContactPoint{};

        //! 剣の攻撃する形。刃、剣先の通り道、柄から前の剣先までの3本のカプセル
        Combat::HitShapeList swordShapes;

        int swordHitIndex = -1;    //!< 当たった剣の形の番号。-1 は外れ

        //!@}
        //--------------------------------------------------------------
        //! @name 敵の攻撃の判定
        //--------------------------------------------------------------
        //!@{

        Combat::HitShapeList playerHurtShapes;
        Combat::HitShapeList enemyAttackShapes;

        //! この更新で、敵の攻撃する形をプレイヤーへ当てる判定をしたか
        bool enemyAttackLive = false;

        //! 距離と扇形ではなく部位の形で敵の攻撃を判定したか
        bool enemyAttackUsesShapes = false;

        int enemyAttackHitIndex = -1;    //!< 当たった形の番号。-1 は外れ
        int playerHurtHitIndex = -1;     //!< 当たった形の番号。-1 は外れ

        //!@}
    };

    //--------------------------------------------------------------
    //! 1回の攻撃の段階
    //--------------------------------------------------------------
    enum class Phase
    {
        Ready,       //!< 攻撃していない
        Windup,      //!< 予兆。まだ判定は出ていない
        Active,      //!< 判定が出ている間
        Recovery,    //!< 振り終わりの硬直
        Defeated,    //!< 体力が0になり、攻撃を進めない
    };

    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

    //  体力と攻撃の状態を戦闘の開始時へ戻す
    //! @detail 調整用の無敵の設定は戻さずに残します。
    void Reset();

    //!@}
    //--------------------------------------------------------------
    //! @name 更新の前に渡す入力
    //--------------------------------------------------------------
    //!@{

    //  敵が今から出す攻撃の種類を設定する
    //! @param  [in] kind 敵AIが選んだ攻撃の種類
    //! @detail 敵AIが選んだ種類をそのまま渡すことで、予兆として見えているモーションと、
    //!         実際のダメージ、射程、タイミングが一致します。
    void SetEnemyAttackKind(Combat::EnemyAttackKind kind) { m_enemyAttackKind = kind; }

    //  敵が出している攻撃の種類を返す
    Combat::EnemyAttackKind GetEnemyAttackKind() const { return m_enemyAttackKind; }

    //  敵の向きを設定する。攻撃判定を正面からの角度で絞るために使う
    //! @param  [in] yawRadians 敵のヨー角(ラジアン)
    //! @detail Update() の引数がすでに多いため、攻撃の種類と同じくセッターで渡します。
    void SetEnemyFacingYaw(float yawRadians) { m_enemyFacingYaw = yawRadians; }

    //  尾回転の半回転の回数を設定する
    //! @param  [in] halfTurns 敵AIが決めた半回転の回数(1 か 2)
    //! @detail 判定の長さ(半回転と一拍の合計)も、尾が止まっている時刻も、この値から同じ計算で求めます。
    //!         別々に持つと、見た目は止まっているのに当たるといったずれが生じます。
    void SetEnemySpinHalfTurns(int halfTurns) { m_enemySpinHalfTurns = halfTurns; }

    //  敵の叩き付けを、右と左の2連として判定するかを設定する。敵AIで攻撃を選んだときの値を毎フレーム渡す
    //! @param  [in] slamCombo true なら判定時間を Combat::EnemySlamComboActiveSeconds にし、振り下ろしごとに1回ずつ当てる
    void SetEnemySlamCombo(bool slamCombo) { m_enemySlamCombo = slamCombo; }

    //  プレイヤーが走っているかを設定する。Update() の前に設定する
    //! @param [in] sprinting 走りながら弱攻撃を押すとダッシュ攻撃になる
    void SetPlayerSprinting(bool sprinting) { m_playerSprinting = sprinting; }

    //  敵の受ける形を設定する。骨の位置から作り、Update() の前に毎フレーム設定する
    //! @param  [in] shapes 剣が当たるかを、敵の全体を包む箱ではなくこの形で判定する
    //! @detail 空の場合(骨が取れないモデル)は箱による判定を使います。
    void SetEnemyHurtShapes(Combat::HitShapeList shapes) { m_enemyHurtShapes = std::move(shapes); }

    //  プレイヤーの受ける形を設定する。骨の位置から作り、Update() の前に毎フレーム設定する
    //! @param  [in] shapes 敵の攻撃が当たるかを、距離と角度(扇形)ではなくこの形で判定する
    //! @detail 空の場合(骨が取れないモデル)は距離と扇形による判定を使います。
    void SetPlayerHurtShapes(Combat::HitShapeList shapes) { m_playerHurtShapes = std::move(shapes); }

    //  敵の攻撃する形を設定する。骨の位置から作り、Update() の前に毎フレーム設定する
    //! @param  [in] shapes 敵の攻撃が当たるかを、距離と角度(扇形)ではなくこの形で判定する
    //! @detail 空の場合(骨が取れないモデル)は距離と扇形による判定を使います。
    void SetEnemyAttackShapes(Combat::HitShapeList shapes) { m_enemyAttackShapes = std::move(shapes); }

    //!@}

    //  プレイヤーの攻撃がダッシュ攻撃か
    //! @retval true  走りから出した1段目の弱攻撃
    //! @retval false それ以外
    bool IsPlayerDashAttack() const { return m_playerAttack.dash && m_playerAttack.comboStep == 1; }

    //--------------------------------------------------------------
    //! @name 当たり判定のデバッグ表示
    //--------------------------------------------------------------
    //!@{

    //  当たり判定のデバッグ表示と、境界での接触の持ち越しを消す
    void ClearCollisionDebug()
    {
        m_collisionDebug = {};
        m_playerHitGrace = 0.0f;
    }

    //  デバッグ表示のうち、敵に関わる判定の結果だけを消す
    void ClearEnemyCollisionDebug();

    //  剣と敵の当たり判定を、戦闘の状態を変えずに計算する
    //! @param  [in] swordBase        剣の柄の位置
    //! @param  [in] swordTip         剣先の位置
    //! @param  [in] previousSwordTip 前の更新での剣先の位置
    //! @param  [in] playerObb        プレイヤーの OBB
    //! @param  [in] enemyObb         敵の OBB
    //! @param  [in] enemyHurtShapes  敵の受ける形。nullptr か空の場合は箱で判定する
    //! @return 判定の途中結果
    //! @detail タイムラインエディターのプレビューで使います。判定の作り方は Update() と同じです。
    static CollisionDebugState EvaluateSwordCollisionPreview(
        const DirectX::SimpleMath::Vector3& swordBase,
        const DirectX::SimpleMath::Vector3& swordTip,
        const DirectX::SimpleMath::Vector3& previousSwordTip,
        const GM31::GE::Collision::BoundingBoxOBB& playerObb,
        const GM31::GE::Collision::BoundingBoxOBB& enemyObb,
        const Combat::HitShapeList* enemyHurtShapes = nullptr);

    //  敵がいない間に、剣とプレイヤーの判定の箱だけをデバッグ表示へ設定する
    //! @param [in] swordBase           剣の柄の位置
    //! @param [in] swordTip            剣先の位置
    //! @param [in] previousSwordTip    前の更新での剣先の位置
    //! @param [in] swordTransformValid 剣の柄と剣先の位置が取れたか。false の場合は剣の箱を作らない
    //! @param [in] playerObb           プレイヤーの OBB
    void UpdatePlayerCollisionDebug(
        const DirectX::SimpleMath::Vector3& swordBase,
        const DirectX::SimpleMath::Vector3& swordTip,
        const DirectX::SimpleMath::Vector3& previousSwordTip,
        bool swordTransformValid,
        const GM31::GE::Collision::BoundingBoxOBB& playerObb);

    //!@}
    //--------------------------------------------------------------
    //! @name 更新
    //--------------------------------------------------------------
    //!@{

    //  プレイヤーと敵の攻撃を1回の更新ぶん進め、当たりを判定する
    //! @param [in] deltaMicroseconds          前の更新からの経過時間(マイクロ秒)。0.1 秒を上限に切り詰める
    //! @param [in] playerPosition             プレイヤーの位置
    //! @param [in] enemyPosition              敵の中心の位置
    //! @param [in] playerAttackTriggered      この更新で弱攻撃が押されたか
    //! @param [in] playerHeavyAttackTriggered この更新で強攻撃が押されたか
    //! @param [in] enemyAttackTriggered       敵AIがこの更新で攻撃を始めたか
    //! @param [in] playerInvincible           前転や吹き飛ばしの無敵の間か
    //! @param [in] swordBase                  剣の柄の位置
    //! @param [in] swordTip                   剣先の位置
    //! @param [in] previousSwordTip           前の更新での剣先の位置
    //! @param [in] swordTransformValid        剣の柄と剣先の位置が取れたか
    //! @param [in] playerObb                  プレイヤーの OBB
    //! @param [in] enemyObb                   敵の OBB。部位の形が無い場合の判定に使う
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

    //  敵がいないとき(素振り)の更新。プレイヤーの攻撃の段、判定、硬直だけを進め、ダメージは出さない
    //! @param  [in] deltaMicroseconds          前の更新からの経過時間(マイクロ秒)。0.1 秒を上限に切り詰める
    //! @param  [in] playerAttackTriggered      この更新で弱攻撃が押されたか
    //! @param  [in] playerHeavyAttackTriggered この更新で強攻撃が押されたか
    //! @detail 敵がいない間は Update() を呼べないため、この関数がないと攻撃が1段目のまま進まず、コンボも出ません。
    void UpdateWithoutEnemy(
        uint64_t deltaMicroseconds,
        bool playerAttackTriggered,
        bool playerHeavyAttackTriggered);

    //!@}
    //--------------------------------------------------------------
    //! @name 体力と回復
    //--------------------------------------------------------------
    //!@{

    //  プレイヤーの今の体力を返す
    float GetPlayerHp() const { return m_playerHp; }

    //  回復できる体力(体力バーの赤い部分)を返す。今の体力の上に、この量だけ時間で戻る
    float GetPlayerRecoverableHp() const { return m_playerRecoverableHp; }

    //  回復できる体力を時間で戻す
    //! @param  [in] deltaSeconds 経過時間(秒)。負の値は 0 として扱う
    //! @detail 戦闘中だけ呼びます。一時停止と演出の間は呼びません。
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

    //! 被弾してから回復できる体力が戻り始めるまでの時間(秒)。デバッグ表示で調整する
    float PlayerRecoveryDelaySeconds = Combat::Tuning::PLAYER_RECOVERY_DELAY_SECONDS;

    //! 回復できる体力が1秒あたりに戻る量。デバッグ表示で調整する
    float PlayerRecoveryPerSecond = Combat::Tuning::PLAYER_RECOVERY_PER_SECOND;

    //! 被弾で減った体力のうち、回復できる体力にする割合。0〜1 に制限して使う
    float PlayerRecoverableRatio = Combat::Tuning::PLAYER_RECOVERABLE_RATIO;

    //  敵の今の体力を返す
    float GetEnemyHp() const { return m_enemyHp; }

    //  プレイヤーの最大体力を返す
    float GetPlayerMaxHp() const { return PLAYER_MAX_HP; }

    //  敵の最大体力を返す
    float GetEnemyMaxHp() const { return ENEMY_MAX_HP; }

    //!@}
    //--------------------------------------------------------------
    //! @name 調整と撮影のための操作
    //--------------------------------------------------------------
    //!@{

    //  敵の体力を直接設定する。弱り具合の見た目をデバッグ表示から確かめるために使う
    //! @param [in] hp 敵の体力。1 から最大体力までに制限する
    void SetEnemyHpForDebug(float hp) { m_enemyHp = std::clamp(hp, 1.0f, ENEMY_MAX_HP); }

    //  決着の演出を、戦い切らずに確かめるために体力を 0 にする
    //! @param [in] enemyDefeated true は敵、false はプレイヤーの体力を 0 にする
    void ForceDefeatForDebug(bool enemyDefeated) { (enemyDefeated ? m_enemyHp : m_playerHp) = 0.0f; }

    //  敵の無敵を設定する。攻撃は当たり、火花、怯み、吹き飛ばしの演出も出るが、体力だけ減らない
    //! @param  [in] invincible true で無敵
    //! @detail Reset() で戦闘を仕切り直しても設定は残ります。
    void SetEnemyDebugInvincible(bool invincible) { m_enemyDebugInvincible = invincible; }

    //  敵の無敵が設定されているか
    bool IsEnemyDebugInvincible() const { return m_enemyDebugInvincible; }

    //  プレイヤーの無敵を設定する。攻撃は当たり演出も出るが、体力だけ減らない
    //! @param  [in] invincible true で無敵
    //! @detail Reset() で戦闘を仕切り直しても設定は残ります。
    void SetPlayerDebugInvincible(bool invincible) { m_playerDebugInvincible = invincible; }

    //  プレイヤーの無敵が設定されているか
    bool IsPlayerDebugInvincible() const { return m_playerDebugInvincible; }

    //!@}
    //--------------------------------------------------------------
    //! @name 命中の結果
    //--------------------------------------------------------------
    //!@{

    //  この更新でプレイヤーの攻撃が敵に当たったか
    //! @detail 命中の演出は体力の増減ではなくこの値で出します。調整用の無敵でも演出を出すためです。
    bool DidPlayerHitLand() const { return m_playerHitLanded; }

    //  この更新で敵の攻撃がプレイヤーに当たったか
    //! @detail 命中の演出は体力の増減ではなくこの値で出します。調整用の無敵でも演出を出すためです。
    bool DidEnemyHitLand() const { return m_enemyHitLanded; }

    //  この更新で、当たるはずだった敵の攻撃をプレイヤーが無敵でくぐり抜けたか
    //! @detail 前転の無敵と吹き飛ばしの無敵を区別しません。区別は呼び出し側で行います。
    //!         射程の外へ出て外れた場合と、火球の爆発は含みません。
    bool DidEnemyAttackGetDodged() const { return m_enemyAttackDodged; }

    //  この更新で剣が当たった位置を取得する
    //! @param  [out] out 部位の形で判定したときの接触点
    //! @retval true  接触点を out へ書き込んだ
    //! @retval false 当たっていないか、箱で判定したため接触点がない
    bool GetPlayerHitContact(DirectX::SimpleMath::Vector3& out) const
    {
        if (!m_playerHitLanded || !m_playerHitContactValid)
            return false;
        out = m_playerHitContact;
        return true;
    }

    //--------------------------------------------------------------
    //! この更新で使った敵の攻撃判定の中身
    //! @detail 戦闘記録で、当たったか、無敵で受けたか、射程外か、角度外かを後から数えるために残します。
    //!         通常の近接攻撃は判定の瞬間に1回、尾回転と突進はプレイヤーの方を通ったときだけ記録されます。
    //--------------------------------------------------------------
    struct EnemyHitCheck
    {
        bool checked = false;             //!< この更新で判定を使ったか
        float distance = 0.0f;            //!< 敵中心からプレイヤーまでの水平距離
        float angleDegrees = 0.0f;        //!< 判定の基準の向きからの角度(度)
        float minRange = 0.0f;            //!< 当たる最短の距離
        float maxRange = 0.0f;            //!< 当たる最長の距離
        float halfAngleDegrees = 0.0f;    //!< 当たる扇形の半角(度)
        bool inRange = false;             //!< 距離の範囲に入っていたか
        bool inArc = false;               //!< 扇形の角度に入っていたか

        //! 前転と吹き飛ばしの無敵の間か。調整用の無敵は含まない
        bool playerInvincible = false;

        bool playerDebugInvincible = false;    //!< 調整用の無敵の間か
    };

    //  この更新で使った敵の攻撃判定の中身を返す
    const EnemyHitCheck& GetEnemyHitCheck() const { return m_enemyHitCheck; }

    //!@}
    //--------------------------------------------------------------
    //! @name 勝敗と攻撃の可否
    //--------------------------------------------------------------
    //!@{

    //  プレイヤーの体力が 0 になったか
    bool IsPlayerDefeated() const { return m_playerHp <= 0.0f; }

    //  敵の体力が 0 になったか
    bool IsEnemyDefeated() const { return m_enemyHp <= 0.0f; }

    //  プレイヤーが新しい攻撃を始められるか
    bool CanStartPlayerAttack() const { return m_playerAttack.phase == Phase::Ready && !IsPlayerDefeated() && !IsEnemyDefeated(); }

    //  プレイヤーが予兆、判定、硬直のいずれかの段階にいるか
    bool IsPlayerAttacking() const { return m_playerAttack.phase == Phase::Windup || m_playerAttack.phase == Phase::Active || m_playerAttack.phase == Phase::Recovery; }

    //!@}
    //--------------------------------------------------------------
    //! @name 攻撃の取り消しと割り込み
    //--------------------------------------------------------------
    //!@{

    //  プレイヤーの攻撃を回避で取り消せるか
    //! @param  [in] cancelEndFrame 強攻撃の振りかぶりで、取り消しを受け付ける最後のフレーム(60 fps 基準)
    //! @retval true  取り消せる
    //! @retval false 取り消せない
    //! @detail 弱攻撃は、判定が出てから当たるまでの間を除いて、いつでも取り消せます。
    //!         強攻撃は、振りかぶりの cancelEndFrame までと、硬直の始めの PLAYER_HEAVY_RECOVERY_CANCEL_DELAY 秒より後だけ取り消せます。
    bool CanCancelPlayerAttack(int cancelEndFrame) const;

    //  進行中のプレイヤーの攻撃を取り消す
    void CancelPlayerAttack();

    //  敵が怯んだときに、進行中の敵の攻撃を取り消す
    //! @detail 敵AIだけ怯ませて戦闘側の攻撃を残すと、のけぞっている敵からダメージが入ります。
    void CancelEnemyAttack();

    //  敵の火球がプレイヤーに当たったときのダメージを与える
    //! @param  [in] damage 与えるダメージ
    //! @retval true  当たりとして扱った(どちらも倒れていない)
    //! @retval false どちらかが倒れているため当たりとして扱わない
    //! @detail 火球は吐いた後も飛び続けるので、敵の攻撃の段階(予兆、判定、隙)とは関係なく当たります。
    //!         そのため Update() の判定では扱わず、着弾したときにシーン側から呼びます。
    bool ApplyEnemyProjectileHit(float damage);

    //!@}
    //--------------------------------------------------------------
    //! @name 攻撃の進行状態の取得
    //--------------------------------------------------------------
    //!@{

    //  プレイヤーの攻撃を始めてからの経過フレーム(60 fps 基準)を返す
    int GetPlayerAttackFrame() const;

    //  プレイヤーの攻撃の判定が出ている間か
    bool IsPlayerAttackActive() const { return m_playerAttack.phase == Phase::Active; }

    //  プレイヤーのコンボの段(1〜3)を返す
    int GetPlayerComboStep() const { return m_playerAttack.comboStep; }

    //  プレイヤーの攻撃が強攻撃か
    bool IsPlayerHeavyAttack() const { return m_playerAttack.kind == AttackKind::Heavy; }

    //  次の段の入力が予約されているか
    bool IsPlayerComboQueued() const { return m_playerAttack.comboQueued > 0; }

    //  当たり判定の途中結果を返す
    const CollisionDebugState& GetCollisionDebugState() const { return m_collisionDebug; }

    //  敵が予兆、判定、硬直のいずれかの段階にいるか
    bool IsEnemyAttacking() const { return m_enemyAttack.phase == Phase::Windup || m_enemyAttack.phase == Phase::Active || m_enemyAttack.phase == Phase::Recovery; }

    //  敵の攻撃の判定が出ている間か
    bool IsEnemyAttackActive() const { return m_enemyAttack.phase == Phase::Active; }

    //  デバッグ表示に出す、戦闘の状態の名前を返す
    std::string_view GetStateName() const;

    //!@}

private:
    //  プレイヤーの攻撃の入力受付と段の進行。敵の有無に関係なく同じ処理を通す
    //! @param [in] deltaSeconds               経過時間(秒)
    //! @param [in] playerAttackTriggered      この更新で弱攻撃が押されたか
    //! @param [in] playerHeavyAttackTriggered この更新で強攻撃が押されたか
    //! @param [in] canHitEnemy                false の場合は判定中でもダメージを与えない
    void AdvancePlayerAttack(
        float deltaSeconds,
        bool playerAttackTriggered,
        bool playerHeavyAttackTriggered,
        bool canHitEnemy);

    //--------------------------------------------------------------
    //! プレイヤーの攻撃の種類
    //--------------------------------------------------------------
    enum class AttackKind { Normal, Heavy };

    //--------------------------------------------------------------
    //! プレイヤーまたは敵の、1回の攻撃の進行状態
    //--------------------------------------------------------------
    struct AttackState
    {
        Phase phase = Phase::Ready;
        float elapsed = 0.0f;    //!< 今の段階に入ってからの時間(秒)
        bool hit = false;        //!< この攻撃が既に当たったか
        int hitCount = 0;        //!< この攻撃で判定を使った回数
        AttackKind kind = AttackKind::Normal;
        float totalElapsed = 0.0f;    //!< 攻撃を始めてからの時間(秒)
        int comboStep = 1;            //!< コンボの段(1〜3)
        int comboQueued = 0;          //!< 予約された次の段の入力の数(0〜2)

        //! 走りから出したダッシュ攻撃か。1段目だけダッシュ攻撃のクリップと時間を使う
        bool dash = false;

        //! 敵の尾回転で、最後に当てた(またはくぐり抜けられた)半回転の番号。半回転ごとに1回だけ当てる
        int lastHitSegment = -1;
    };

    //--------------------------------------------------------------
    //! @name 攻撃の時間と威力の定数
    //--------------------------------------------------------------
    //!@{

    static constexpr float PLAYER_MAX_HP = Combat::Tuning::PLAYER_MAX_HP;
    static constexpr float ENEMY_MAX_HP = Combat::Tuning::ENEMY_MAX_HP;
    static constexpr float PLAYER_DAMAGE =
        static_cast<float>(Combat::Tuning::PLAYER_WEAK_DAMAGE);

    //! 敵の叩き付けのダメージ。敵の攻撃の値は Combat::EnemyAttackOf() から攻撃の種類ごとに読み出すため、このクラスの中では参照しない
    static constexpr float ENEMY_DAMAGE =
        static_cast<float>(Combat::Tuning::ENEMY_DAMAGE);

    static constexpr float ENEMY_ATTACK_RANGE = Combat::Tuning::ENEMY_HIT_RANGE;

    //! 強攻撃のダメージ。プレイヤーの攻撃の時間はコンボの段ごとに違うため定数にせず、Combat::PlayerComboStepOf() から都度読み出す
    static constexpr float HEAVY_DAMAGE =
        static_cast<float>(Combat::Tuning::PLAYER_HEAVY_DAMAGE);

    //! 敵の叩き付けの予兆の時間(秒)。ENEMY_DAMAGE と同じ理由で、ENEMY_COOLDOWN までの時間の定数はこのクラスの中では参照しない
    static constexpr float ENEMY_WINDUP = Combat::Tuning::ENEMY_ANTICIPATION;

    static constexpr float ENEMY_ACTIVE = Combat::Tuning::ENEMY_ACTIVE;
    static constexpr float ENEMY_RECOVERY = Combat::Tuning::ENEMY_RECOVERY;
    static constexpr float ENEMY_COOLDOWN = Combat::Tuning::ENEMY_COOLDOWN;

    //!@}
    //--------------------------------------------------------------
    //! @name プレイヤーの体力
    //--------------------------------------------------------------
    //!@{

    float m_playerHp = PLAYER_MAX_HP;
    float m_playerRecoverableHp = 0.0f;    //!< 体力バーの赤い部分
    float m_playerRecoveryWait = 0.0f;     //!< 回復が始まるまでの残り(秒)

    //  プレイヤーの体力を減らし、減った分の一部を回復できる体力(赤)にする
    //! @param [in] damage 与えるダメージ
    void DamagePlayer(float damage);

    //!@}
    //--------------------------------------------------------------
    //! @name 敵の体力と攻撃の待ち時間
    //--------------------------------------------------------------
    //!@{

    float m_enemyHp = ENEMY_MAX_HP;

    //! 敵の攻撃の後の待ち時間の残り(秒)。このクラスの中では値を参照しない
    float m_enemyCooldown = 0.7f;

    //!@}
    //--------------------------------------------------------------
    //! @name セッターで受け取った入力
    //--------------------------------------------------------------
    //!@{

    //! 敵が出している攻撃の種類。時間、威力、射程はこの種類から読み出す
    Combat::EnemyAttackKind m_enemyAttackKind = Combat::EnemyAttackKind::Slam;

    float m_enemyFacingYaw = 0.0f;    //!< 敵のヨー角(ラジアン)
    int m_enemySpinHalfTurns = 1;     //!< 尾回転の半回転の回数
    bool m_enemySlamCombo = false;    //!< 叩き付けの2連。叩き付け以外の攻撃では参照しない
    bool m_playerSprinting = false;

    //!@}
    //--------------------------------------------------------------
    //! @name 攻撃の進行と判定の結果
    //--------------------------------------------------------------
    //!@{

    AttackState m_playerAttack{};
    AttackState m_enemyAttack{};
    CollisionDebugState m_collisionDebug{};

    //! 判定の段階の境界で剣が触れたことを持ち越す残り時間(秒)
    float m_playerHitGrace = 0.0f;

    bool m_enemyDebugInvincible = false;
    bool m_playerDebugInvincible = false;
    bool m_playerHitLanded = false;
    bool m_enemyHitLanded = false;
    bool m_enemyAttackDodged = false;
    bool m_playerHitContactValid = false;
    DirectX::SimpleMath::Vector3 m_playerHitContact{};

    //! 判定の境界で剣が触れた位置が有効か。m_playerHitGrace の間だけ持ち越す
    bool m_graceContactValid = false;

    DirectX::SimpleMath::Vector3 m_graceContact{};
    Combat::HitShapeList m_enemyHurtShapes;
    Combat::HitShapeList m_playerHurtShapes;
    Combat::HitShapeList m_enemyAttackShapes;
    EnemyHitCheck m_enemyHitCheck{};

    //!@}
};
