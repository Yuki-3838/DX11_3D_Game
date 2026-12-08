//----------------------------------------------------------------------------
//! @file  CombatDesign.cpp
//! @brief 動作確認用の攻撃データの生成と、攻撃の時間区間の文字列変換
//----------------------------------------------------------------------------
#include "CombatDesign.h"

namespace Combat
{

//----------------------------------------------------------------------------
//! 動作確認に使う重い斬撃の攻撃データを作る
//----------------------------------------------------------------------------
AttackData CreatePrototypeHeavySlash()
{
    AttackData attack;
    attack.attackId = "enemy_heavy_slash";                    // 敵の重い斬撃
    attack.animationName = "Enemy_HeavySlash_A";              // 再生するアニメーションの名前
    attack.frames.anticipationSeconds = 0.70f;                // 前兆（秒）。既定の 0.35 秒の2倍
    attack.frames.activeSeconds = 0.18f;                      // 攻撃判定が出る長さ（秒）
    attack.frames.recoverySeconds = 0.90f;                    // 反撃を受ける硬直（秒）
    attack.frames.cooldownSeconds = 0.35f;                    // 次の行動までの待ち（秒）
    attack.frames.commitSeconds = 0.55f;                      // 始めたら中断できない長さ（秒）
    attack.broadPhaseFilter.maxDistance = 3.4f;               // 候補に含める最大距離
    attack.broadPhaseFilter.maxAngleDegrees = 65.0f;          // 正面から許す角度（度）
    attack.hitboxes.push_back({"weapon_blade", NarrowPhaseType::Capsule, 0.22f, 1.4f});    // 刃に沿った半径 0.22、長さ 1.4 のカプセル
    attack.damage = 28;                                       // 体力へのダメージ
    attack.staminaDamage = 30;                                // スタミナへのダメージ
    attack.postureDamage = 20;                                // 体勢へのダメージ
    attack.trackingAngleDegrees = 35.0f;                      // 相手を追う角度（度）
    attack.trackingSpeed = 2.2f;                              // 相手を追う速さ
    attack.moveDistance = 1.2f;                               // 攻撃中に前へ出る距離
    attack.turnLimitDegrees = 40.0f;                          // 攻撃中の回転の上限（度）
    attack.vfx = "vfx_heavy_slash_arc";                       // 斬撃の軌跡のエフェクト
    attack.sfx = "sfx_heavy_slash";                           // 斬撃の効果音
    attack.nextActionCandidates = {"enemy_recover_step", "enemy_guard", "enemy_short_slash"};    // 斬撃の後に続けて選べる行動
    attack.fatigueCost = 12.0f;                               // 攻撃した側に溜まる疲労
    return attack;
}

//----------------------------------------------------------------------------
//! 攻撃の時間区間をデバッグ表示用の文字列へ変換する
//----------------------------------------------------------------------------
const char* ToString(AttackPhase phase)
{
    switch (phase)
    {
    case AttackPhase::Idle:
        return "Idle";
    case AttackPhase::Anticipation:
        return "Anticipation";
    case AttackPhase::Active:
        return "Active";
    case AttackPhase::Recovery:
        return "Recovery";
    case AttackPhase::Cooldown:
        return "Cooldown";
    default:
        return "Unknown";
    }
}
}    // namespace Combat
