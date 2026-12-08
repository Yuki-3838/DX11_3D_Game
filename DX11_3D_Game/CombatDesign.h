//----------------------------------------------------------------------------
//! @file   CombatDesign.h
//! @brief  1対1のアクションの攻撃の時間区間、当たり判定の形状、命中結果を表すデータ型
//! @detail 攻撃を前兆・判定・硬直・待ちの時間区間へ分け、相手の攻撃を読んで回避や反撃を選ぶ戦闘を
//!         データで表します。
//----------------------------------------------------------------------------
#pragma once

#include <string>
#include <vector>

namespace Combat
{

//--------------------------------------------------------------
//! 攻撃を「読む時間」「当たる時間」「反撃できる時間」に分けた区間
//--------------------------------------------------------------
enum class AttackPhase
{
    Idle,          //!< 攻撃していない
    Anticipation,  //!< 前兆。相手が回避や間合いの調整を判断する時間
    Active,        //!< 攻撃判定が有効な時間
    Recovery,      //!< 攻撃後の硬直。相手が反撃する主な隙
    Cooldown,      //!< 次の行動を始められるまでの待ち時間
};

//--------------------------------------------------------------
//! 精密な当たり判定に使う形状
//--------------------------------------------------------------
enum class NarrowPhaseType
{
    Sphere,  //!< 計算の軽い球
    Capsule, //!< 武器、腕、尾のような細長い部位に合うカプセル
    Obb,     //!< 向きを持つ箱。武器の刃や範囲攻撃に合う
};

//--------------------------------------------------------------
//! 1つの攻撃に含まれる時間区間（秒）
//! @detail 時間を秒で持つため、フレームレートに依存せず同じデータを扱えます。
//--------------------------------------------------------------
struct AttackFrameDefinition
{
    float anticipationSeconds = 0.35f; //!< 前兆の長さ
    float activeSeconds = 0.12f;       //!< 攻撃判定が出る長さ
    float recoverySeconds = 0.45f;     //!< 反撃を受ける硬直の長さ
    float cooldownSeconds = 0.20f;     //!< 次の行動までの待ち時間
    float commitSeconds = 0.20f;       //!< 始めたら中断できない長さ
};

//--------------------------------------------------------------
//! 精密な当たり判定の前に、距離と角度で対象の候補を絞る条件
//--------------------------------------------------------------
struct BroadPhaseFilter
{
    float maxDistance = 3.0f;           //!< 攻撃者から対象までの最大距離
    float maxAngleDegrees = 70.0f;      //!< 攻撃者の正面から許す角度（度）
    bool acceptsDownedTarget = false;   //!< 倒れた対象も候補に含めるか
};

//--------------------------------------------------------------
//! 攻撃する側の当たり判定の名前と形状
//--------------------------------------------------------------
struct HitboxDefinition
{
    std::string name;    //!< 例: claw_left、sword_tip

    //! 精密な当たり判定に使う形状
    NarrowPhaseType narrowPhase = NarrowPhaseType::Capsule;

    float radius = 0.25f;    //!< 球とカプセルの半径
    float length = 0.8f;     //!< カプセルの長さ
};

//--------------------------------------------------------------
//! 攻撃を受ける側の単純な当たり判定
//--------------------------------------------------------------
struct HurtboxDefinition
{
    //! 精密な当たり判定に使う形状
    NarrowPhaseType narrowPhase = NarrowPhaseType::Capsule;

    float radius = 0.35f;    //!< 球とカプセルの半径
    float height = 1.8f;     //!< カプセルの高さ
};

//--------------------------------------------------------------
//! 敵とプレイヤーが使う1つの攻撃のデータ
//! @detail アニメーション名、エフェクト名、効果音名、次の行動の候補を文字列で持ち、
//!         外部のデータファイルへ書き出せる形にしています。
//--------------------------------------------------------------
struct AttackData
{
    std::string attackId;                    //!< 攻撃を識別する名前
    std::string animationName;               //!< 再生するアニメーションの名前
    AttackFrameDefinition frames;            //!< 前兆・判定・硬直・待ちの長さ
    BroadPhaseFilter broadPhaseFilter;       //!< 対象の候補を絞る条件
    std::vector<HitboxDefinition> hitboxes;  //!< 攻撃する側の当たり判定
    int damage = 10;                         //!< 体力へ与えるダメージ
    int staminaDamage = 8;                   //!< スタミナへ与えるダメージ
    int postureDamage = 5;                   //!< 体勢へ与えるダメージ
    float trackingAngleDegrees = 25.0f;      //!< 相手を追う角度（度）
    float trackingSpeed = 3.0f;              //!< 相手を追う速さ
    float moveDistance = 0.0f;               //!< 攻撃中に前へ出る距離
    float turnLimitDegrees = 35.0f;          //!< 攻撃中の回転の上限（度）
    std::string vfx;                         //!< 再生するエフェクトの名前
    std::string sfx;                         //!< 再生する効果音の名前

    //! 攻撃の後に続けて選べる行動の attackId の一覧
    std::vector<std::string> nextActionCandidates;

    float fatigueCost = 0.0f;                //!< 攻撃した側に溜まる疲労
};

//--------------------------------------------------------------
//! 精密な当たり判定の後に確定した命中結果
//--------------------------------------------------------------
struct CollisionPair
{
    std::string attackerId;    //!< 攻撃した側の名前
    std::string targetId;      //!< 攻撃を受けた側の名前
    std::string attackId;      //!< 命中した攻撃の AttackData::attackId
    std::string hitboxName;    //!< 命中した HitboxDefinition::name
};

//--------------------------------------------------------------
//! デバッグ表示に出す戦闘状態の値
//--------------------------------------------------------------
struct CombatDebugState
{
    std::string currentAttackId = "none";  //!< 攻撃していない間は "none"

    //! 現在の攻撃の時間区間
    AttackPhase currentPhase = AttackPhase::Idle;

    int broadPhaseCandidateCount = 0;      //!< 距離と角度で絞った候補の数
    int confirmedCollisionCount = 0;       //!< 命中が確定した数
    int playerHp = 100;                    //!< プレイヤーの体力
    int playerStamina = 100;               //!< プレイヤーのスタミナ
    int enemyHp = 160;                     //!< 敵の体力
    float distanceMeters = 3.0f;           //!< 敵とプレイヤーの距離（m）
    bool enemyInRecovery = false;          //!< 敵が攻撃後の硬直中か
    bool debugDrawCollision = true;        //!< 当たり判定を描画するか
    bool attackHitboxActive = false;       //!< 攻撃判定が有効か
    bool narrowPhaseHit = false;           //!< 精密な判定で当たったか
    float broadPhaseRadius = 0.0f;         //!< 候補を絞る距離
    float attackHitboxLength = 0.0f;       //!< 攻撃判定の長さ
};

//  動作確認に使う重い斬撃の攻撃データを作る
//! @return 前兆と硬直を長く取った重い斬撃の AttackData
AttackData CreatePrototypeHeavySlash();

//  攻撃の時間区間をデバッグ表示用の文字列へ変換する
//! @param  [in] phase 変換する時間区間
//! @return 列挙子と同じ綴りの文字列。範囲外の値は "Unknown"
const char* ToString(AttackPhase phase);
}    // namespace Combat
