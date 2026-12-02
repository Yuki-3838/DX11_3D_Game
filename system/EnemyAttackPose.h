//----------------------------------------------------------------------------
//! @file   EnemyAttackPose.h
//! @brief  敵の攻撃の予兆を体の動きで見せるため、描画の姿勢へ加える傾きとひねりを求める関数群
//! @detail クリップの再生へ、攻撃の種類ごとに体全体の水平のひねり (Yaw) と前後の傾き (Pitch) を足し、遠目にもシルエットで区別できる構えにします。
//!         ずらし量は描画用の SRT だけに加え、物理の SRT・壁との衝突・敵 AI の判断には影響させません。見た目とゲーム内の位置を混ぜると、壁抜けや接地のずれが起きるためです。
//!         見た目と当たり判定を一致させるため、当たり判定の左右の広さは Combat::EnemyHitHalfAngleOf で攻撃ごとに変えています。
//----------------------------------------------------------------------------
#pragma once

#include <algorithm>
#include <cmath>
#include "CombatAttackTable.h"

namespace Combat
{

//--------------------------------------------------------------
//! 攻撃のどの段階にいるか。enemy::MotionState から変換して渡す
//--------------------------------------------------------------
enum class EnemyAttackPhase
{
    None,     //!< 攻撃していない (移動・待機)
    Windup,   //!< 予兆。プレイヤーはここで何が来るかを読む
    Active,   //!< 攻撃判定が出ている
    Recovery, //!< 隙。プレイヤーの反撃の機会
};

//--------------------------------------------------------------
//! 描画用の SRT へ加える姿勢のずらし量 (ラジアン)
//! @detail 高さは持ちません。敵の接地はスキニング後の最下点から毎更新で求め直すため、高さを直接足すと接地の補正と食い違い、敵が地面へ埋まります。
//!         傾ければ最下点も動くため、接地の補正で傾きを含めて扱うと、沈み込みも伸び上がりも表せます (CAnimationMesh::GetAnimatedLowestLocalHeight)。
//--------------------------------------------------------------
struct EnemyPoseOffset
{
    float pitch = 0.0f; //!< 前後の傾き。正で前のめり、負で後ろへ反る
    float yaw = 0.0f;   //!< 体の水平のひねり。高さには影響しない
};

namespace PoseTuning
{
//============================================================================
//! @name 叩き付けの構え
//============================================================================
//!@{

//! 叩き付けで後ろへ反る量 (ラジアン)
//! 溜めの大きさは、遠目のシルエットで区別できる最小限にする。大きくしすぎると、クリップとの食い違い (足が付いていかない) が目立つ
inline constexpr float SLAM_REAR_PITCH = -0.34f;

//! 叩き付けで振り下ろす量 (ラジアン)
inline constexpr float SLAM_STRIKE_PITCH = 0.26f;

//!@}
//============================================================================
//! @name 噛みつきの構え
//============================================================================
//!@{

//! 噛みつきで頭を下げる量 (ラジアン)
//! 構えが叩き付けと似ていると読み分けられないため、低く沈んで鼻先を落とす向きへはっきり傾ける。前傾0.20では叩き付けとの差が小さい
inline constexpr float BITE_CROUCH_PITCH = 0.34f;

//! 噛みつきで突っ込むときの前傾 (ラジアン)
inline constexpr float BITE_LUNGE_PITCH = 0.30f;

//!@}
//============================================================================
//! @name 薙ぎ払いの構え
//============================================================================
//!@{

//! 薙ぎ払いの溜めでひねる角度 (ラジアン)
inline constexpr float SWEEP_WIND_YAW = 0.62f;

//! 薙ぎ払いで振り抜く角度 (ラジアン)
inline constexpr float SWEEP_SWING_YAW = -0.86f;

//!@}
//============================================================================
//! @name 尾回転の構え
//============================================================================
//!@{

//! 尾回転で腰を落として踏ん張る量 (ラジアン)
//! 体の回転そのものは敵 AI で物理の向き (rot.y) を回して作るため、ここで足すのは回る前に反対側へひねって溜める分と腰を落とす分だけにする
//! 見た目だけを回すと、当たり判定の基準の向き (物理の向き) と食い違い、予兆と実際の攻撃が一致しなくなる
inline constexpr float SPIN_BRACE_PITCH = 0.14f;

//! 尾回転で、回る向きと逆へひねって溜める量 (ラジアン)
inline constexpr float SPIN_WIND_YAW = 0.40f;

//! 尾回転で、回り切って体が流れる量 (ラジアン)。隙を表す
inline constexpr float SPIN_OVERRUN_YAW = 0.18f;

//! 尾回転で、半回転の終わりのどこから体が流れ始めるか (0〜1)
//! 回っている勢いのまま行き過ぎ、踏ん張って戻る形にして重い体の慣性を表す。隙へ入った瞬間に流れた分を一度に足すと、回り終わりで体が1フレームで跳ぶ
inline constexpr float SPIN_OVERRUN_START = 0.72f;

//! 尾回転で回っている間、後ろ足に体重を乗せて前半身を起こす量 (ラジアン。後ろへ反る)。前脚の振り上げと組で使う
//! 前足のつま先 (体の中心から約29前) が約6浮き、浮いた前脚は踏み替えのクリップで宙を掻く
inline constexpr float SPIN_REAR_UP_PITCH = 0.22f;

//!@}
//============================================================================
//! @name 火球の構え
//============================================================================
//!@{

//! 火球で息を吸って反る量 (ラジアン)
//! 上体を反らして首を持ち上げ、吐く瞬間に前へ突き出す。叩き付けも上体を反らすため、あごを大きく開けて口の火の演出を見せて区別する
inline constexpr float FIREBALL_REAR_PITCH = -0.20f;

//! 火球を吐くときの前のめり (ラジアン)
inline constexpr float FIREBALL_SPIT_PITCH = 0.12f;

//!@}
//============================================================================
//! @name 突進の構え
//============================================================================
//!@{

//! 突進の予兆で頭を下げて構える量 (ラジアン)
//! 頭を低く下げて前へ構え (地面を掻く)、走っている間は前のめり、止まるときは後ろへ反って踏ん張る
inline constexpr float CHARGE_CROUCH_PITCH = 0.16f;

//! 突進で走っている間の前のめり (ラジアン)
inline constexpr float CHARGE_RUN_PITCH = 0.12f;

//! 突進の走りで体が左右に揺れる量 (ラジアン)
inline constexpr float CHARGE_RUN_SWAY_YAW = 0.06f;

//! 突進で滑って止まるときの後ろ反り (ラジアン)
inline constexpr float CHARGE_BRAKE_PITCH = -0.14f;

//!@}
//============================================================================
//! @name 隙の戻り
//============================================================================
//!@{

//! 隙 (Recovery) で姿勢が戻りきるまでの秒数。長いほど、まだ動けないことが伝わる
inline constexpr float RECOVERY_SETTLE_SECONDS = 0.45f;

//!@}

}    // namespace PoseTuning

//--------------------------------------------------------------
//! 尾回転の状態。構えを求めるときに渡す。ほかの攻撃では使わない
//! @detail 回る向きで構えが左右反転し、半回転の回数で判定の長さと一拍の位置が変わるため、敵 AI で持っている値をそのまま渡します。
//--------------------------------------------------------------
struct EnemySpinState
{
    float sign = 1.0f;          //!< 回る向き (+1 / -1)
    int halfTurns = 1;          //!< 半回転の回数
    float activeSeconds = 0.0f; //!< 判定の秒数。0 なら攻撃データの値を使う
};

namespace Detail
{

//  0 から 1 へ滑らかに立ち上がる曲線 (smoothstep)。等速の線形補間だと溜めの終わりが唐突に見える
//! @param [in] t 進み具合。0〜1 に切り詰める
inline float SmoothStep01(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3.0f - 2.0f * t);
}

//  0 から 1 へ上がって 0 へ戻る曲線。振り抜いてから戻る動きに使う
//! @param [in] t 進み具合。0〜1 に切り詰める
inline float Pulse01(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return std::sin(t * 3.14159265f);
}

//  前半で速く、後半でゆっくり進む曲線。踏み込みのように出だしが鋭い動きに使う
//! @param [in] t 進み具合。0〜1 に切り詰める
inline float FastOut(float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    return 1.0f - (1.0f - t) * (1.0f - t);
}

}    // namespace Detail

//  攻撃の種類と段階から、描画の姿勢のずらし量を求める
//! @param [in] kind      今敵が選んでいる攻撃
//! @param [in] phase     攻撃のどの段階か
//! @param [in] phaseTime その段階に入ってからの経過秒数
//! @param [in] spin      尾回転の状態 (回る向き・半回転の回数・判定の秒数)。ほかの攻撃では使わない
inline EnemyPoseOffset EnemyAttackPose(
    EnemyAttackKind kind, EnemyAttackPhase phase, float phaseTime,
    const EnemySpinState& spin = {})
{
    EnemyPoseOffset offset{};
    if (phase == EnemyAttackPhase::None)
        return offset;

    const AttackData& attack = EnemyAttackOf(kind);
    const float windupSeconds = std::max(0.01f, attack.frames.anticipationSeconds);
    const float activeSeconds = std::max(
        0.01f,
        spin.activeSeconds > 0.0f ? spin.activeSeconds : attack.frames.activeSeconds);

    // 予兆の進み具合 (0〜1)。1 に近いほど攻撃の直前
    const float windupT = Detail::SmoothStep01(phaseTime / windupSeconds);
    // 攻撃判定が出ている間の進み具合 (0〜1)
    const float activeT = std::clamp(phaseTime / activeSeconds, 0.0f, 1.0f);

    switch (kind)
    {
    case EnemyAttackKind::Slam:
        if (phase == EnemyAttackPhase::Windup)
        {
            // 後ろへ反りながら伸び上がる。予兆が長いので、じわじわ溜まって見える
            offset.pitch = PoseTuning::SLAM_REAR_PITCH * windupT;
        }
        else if (phase == EnemyAttackPhase::Active)
        {
            // 溜めた姿勢から一気に振り下ろす。出だしを速くして打点を分かりやすくする
            const float strike = Detail::FastOut(activeT / 0.35f);
            offset.pitch =
                PoseTuning::SLAM_REAR_PITCH * (1.0f - strike) +
                PoseTuning::SLAM_STRIKE_PITCH * strike;
        }
        else // Recovery
        {
            // 振り下ろした前のめりのまま、ゆっくり戻る。これが反撃の合図になる
            const float settle =
                1.0f - Detail::SmoothStep01(phaseTime / PoseTuning::RECOVERY_SETTLE_SECONDS);
            offset.pitch = PoseTuning::SLAM_STRIKE_PITCH * settle;
        }
        break;

    case EnemyAttackKind::Bite:
        if (phase == EnemyAttackPhase::Windup)
        {
            // 予兆が短いため、溜めではなく狙いを定めて沈む動きにする
            const float aim = Detail::FastOut(windupT);
            offset.pitch = PoseTuning::BITE_CROUCH_PITCH * aim;
        }
        else if (phase == EnemyAttackPhase::Active)
        {
            // 沈んだ姿勢から前へ突っ込む。前進そのものは敵 AI で行う
            const float lunge = Detail::Pulse01(activeT);
            offset.pitch =
                PoseTuning::BITE_CROUCH_PITCH + PoseTuning::BITE_LUNGE_PITCH * lunge;
        }
        else // Recovery
        {
            // 隙が小さいため、素早く元へ戻る。欲張って反撃すると次の攻撃を受ける
            const float settle =
                1.0f - Detail::SmoothStep01(phaseTime / (PoseTuning::RECOVERY_SETTLE_SECONDS * 0.6f));
            offset.pitch = PoseTuning::BITE_CROUCH_PITCH * settle;
        }
        break;

    case EnemyAttackKind::TailSpin:
        if (phase == EnemyAttackPhase::Windup)
        {
            // 腰を落として踏ん張り、回る向きと逆へ体をひねる
            // その場で回る準備をしていると分かる形にする。ひねる向きは、回る向きの手がかりになる
            offset.pitch = PoseTuning::SPIN_BRACE_PITCH * windupT;
            offset.yaw = -spin.sign * PoseTuning::SPIN_WIND_YAW * windupT;
        }
        else if (phase == EnemyAttackPhase::Active)
        {
            const EnemySpinPhase spinPhase = EnemySpinPhaseAt(phaseTime, spin.halfTurns);
            offset.pitch = PoseTuning::SPIN_BRACE_PITCH * 0.7f;
            if (spinPhase.pausing)
            {
                // 一拍。止まって腰を落とし、次の半回転へ向けてもう一度ひねり直す。ここが2回目の予備動作になる
                // 尾の溜め直しと同じ進み方にして、体をひねって構え直していると一目で分かる形にする
                // まだ攻撃が終わっていないことをここで見せるのが、この攻撃の読み合いの中心になる
                const float wind = Detail::SmoothStep01(
                    std::clamp((spinPhase.segmentT - 0.20f) / 0.55f, 0.0f, 1.0f));
                // 前半で行き過ぎた分を踏ん張って戻し、後半でひねり直す
                const float settleOut =
                    1.0f - Detail::SmoothStep01(std::min(1.0f, spinPhase.segmentT / 0.25f));
                // 止まった直後は、伏せて見えないよう体を起こし、溜め直しで腰を落とす
                offset.pitch = PoseTuning::SPIN_BRACE_PITCH * (0.3f + 0.9f * wind);
                offset.yaw = spin.sign * PoseTuning::SPIN_OVERRUN_YAW * settleOut -
                    spin.sign * PoseTuning::SPIN_WIND_YAW * wind;
            }
            else
            {
                // 溜めたひねりを一気に戻す。回転そのものは物理の向きで表すため、ここでは出だしの勢いを足すだけにする
                // 足しすぎると、当たり判定の向きとずれる
                const float release = Detail::FastOut(std::min(1.0f, spinPhase.segmentT * 2.5f));
                // 回り終わりは勢いで少し行き過ぎる。一拍と隙の始まりの値 SPIN_OVERRUN_YAW へ途切れずにつなぐ
                const float overrun = Detail::SmoothStep01(
                    (spinPhase.segmentT - PoseTuning::SPIN_OVERRUN_START) /
                    (1.0f - PoseTuning::SPIN_OVERRUN_START));
                offset.yaw = -spin.sign * PoseTuning::SPIN_WIND_YAW * (1.0f - release) +
                    spin.sign * PoseTuning::SPIN_OVERRUN_YAW * overrun;
                // 回っている間は後ろ足に体重を乗せて前半身を起こし、回り終わりで前へ踏み下ろす
                offset.pitch = PoseTuning::SPIN_BRACE_PITCH * 0.7f -
                    PoseTuning::SPIN_REAR_UP_PITCH * std::sin(3.14159265f * spinPhase.segmentT);
            }
        }
        else // Recovery
        {
            // 回り切って体が流れたまま止まる。隙が長いため、ここが反撃の主な機会になる
            const float settle =
                1.0f - Detail::SmoothStep01(phaseTime / PoseTuning::RECOVERY_SETTLE_SECONDS);
            offset.pitch = PoseTuning::SPIN_BRACE_PITCH * 0.7f * settle;
            offset.yaw = spin.sign * PoseTuning::SPIN_OVERRUN_YAW * settle;
        }
        break;

    case EnemyAttackKind::Fireball:
        if (phase == EnemyAttackPhase::Windup)
        {
            // 息を吸い込むように上体を反らす。じわじわ溜めて、吐く直前が最も反っている
            offset.pitch = PoseTuning::FIREBALL_REAR_PITCH * windupT;
        }
        else if (phase == EnemyAttackPhase::Active)
        {
            // 反った姿勢から前へ突き出して吐く
            const float spit = Detail::FastOut(activeT);
            offset.pitch =
                PoseTuning::FIREBALL_REAR_PITCH * (1.0f - spit) +
                PoseTuning::FIREBALL_SPIT_PITCH * spit;
        }
        else // Recovery
        {
            const float settle =
                1.0f - Detail::SmoothStep01(phaseTime / PoseTuning::RECOVERY_SETTLE_SECONDS);
            offset.pitch = PoseTuning::FIREBALL_SPIT_PITCH * settle;
        }
        break;

    case EnemyAttackKind::Charge:
        if (phase == EnemyAttackPhase::Windup)
        {
            // 頭を下げて構える。地面を掻く前脚の動きは部位の構え EnemyAttackTellPose で表す
            // 低く構える形は主に胸を落とす構え (chestHeave) で作るため、全身の前傾は控えめにする
            // 全身を1枚の板のまま傾けると、地面に着いた足ごと傾いて見える
            offset.pitch = PoseTuning::CHARGE_CROUCH_PITCH * 0.45f * Detail::FastOut(windupT);
        }
        else if (phase == EnemyAttackPhase::Active)
        {
            // 前のめりで走る。歩幅に合わせて体を左右へ揺らし、勢いを見せる
            offset.pitch = PoseTuning::CHARGE_RUN_PITCH +
                (PoseTuning::CHARGE_CROUCH_PITCH - PoseTuning::CHARGE_RUN_PITCH) *
                    (1.0f - Detail::SmoothStep01(phaseTime / 0.2f));
            offset.yaw = PoseTuning::CHARGE_RUN_SWAY_YAW * std::sin(phaseTime * 14.0f);
        }
        else // Recovery
        {
            // 滑って止まる間は後ろへ反って踏ん張り、止まったらゆっくり戻る
            const float skid = Detail::Pulse01(
                std::clamp(phaseTime / (Tuning::ENEMY_CHARGE_SKID_SECONDS * 1.6f), 0.0f, 1.0f));
            offset.pitch = PoseTuning::CHARGE_BRAKE_PITCH * skid;
        }
        break;

    case EnemyAttackKind::Sweep:
    default:
        if (phase == EnemyAttackPhase::Windup)
        {
            // 体を大きく横へひねる。攻撃の中で最も分かりやすい溜めにする
            // 予兆が長いため、見てから回避が間に合う
            offset.yaw = PoseTuning::SWEEP_WIND_YAW * windupT;
        }
        else if (phase == EnemyAttackPhase::Active)
        {
            // ひねった側から反対側へ振り抜く。横へ動いても当たる範囲が広い
            const float swing = Detail::SmoothStep01(activeT);
            offset.yaw =
                PoseTuning::SWEEP_WIND_YAW * (1.0f - swing) +
                PoseTuning::SWEEP_SWING_YAW * swing;
        }
        else // Recovery
        {
            // 振り抜いた体勢のまま大きく体が流れる。隙が最も長いため、反撃の主な機会になる
            const float settle =
                1.0f - Detail::SmoothStep01(phaseTime / PoseTuning::RECOVERY_SETTLE_SECONDS);
            offset.yaw = PoseTuning::SWEEP_SWING_YAW * settle;
        }
        break;
    }

    return offset;
}

namespace PoseTuning
{
//============================================================================
//! @name 怯みの姿勢
//============================================================================
//!@{

//! のけぞる量 (ラジアン。負で後ろへ反る)
//! 怯みの大きさは攻撃の構えより大きく、一瞬では戻り切らない程度にする
inline constexpr float FLINCH_PITCH = -0.30f;

//! 打たれた側から顔を背ける量 (ラジアン)
inline constexpr float FLINCH_YAW = 0.38f;

//! のけぞりが最大になるまでの秒数
inline constexpr float FLINCH_PEAK_SECONDS = 0.07f;

//!@}

}    // namespace PoseTuning

//  怯みの姿勢のずらし量を求める
//! @param  [in] flinchTime    怯み始めてからの経過秒数
//! @param  [in] flinchSeconds 怯みの秒数
//! @param  [in] yawSign       顔を背ける向き (+1 / -1)。打たれた側と反対へ向ける
//! @detail 打たれた瞬間に一気にのけぞり、残りの時間でゆっくり戻します。
//!         立ち上がりを遅くすると、攻撃が当たった結果に見えず、別の動作に見えるためです。
inline EnemyPoseOffset EnemyFlinchPose(float flinchTime, float flinchSeconds, float yawSign)
{
    EnemyPoseOffset offset{};
    const float peak = PoseTuning::FLINCH_PEAK_SECONDS;
    float envelope = 0.0f;
    if (flinchTime < peak)
    {
        envelope = Detail::FastOut(flinchTime / peak);
    }
    else
    {
        const float settleSeconds = std::max(0.01f, flinchSeconds - peak);
        envelope = 1.0f - Detail::SmoothStep01((flinchTime - peak) / settleSeconds);
    }
    offset.pitch = PoseTuning::FLINCH_PITCH * envelope;
    offset.yaw = PoseTuning::FLINCH_YAW * yawSign * envelope;
    return offset;
}

namespace PoseTuning
{
//============================================================================
//! @name 咆哮の姿勢
//============================================================================
//!@{

//! 咆哮で上体を反らす量 (ラジアン)。攻撃の構えより大きく、一目で別の動作と分かる量にする
inline constexpr float ROAR_REAR_PITCH = -0.46f;

inline constexpr float ROAR_NECK_REAR = 1.10f;    //!< 首を反らす量 (ラジアン)
inline constexpr float ROAR_JAW_OPEN = 0.95f;     //!< あごを開く量 (ラジアン)

//!@}

}    // namespace PoseTuning

//  咆哮 (怒りに入る合図) の姿勢のずらし量を求める
//! @param  [in] roarTime 咆哮を始めてからの経過秒数
//! @param  [in] duration 咆哮の秒数
//! @detail 立ち上がりを速く、後半をゆっくり戻します。前半で一気に反り返ると、吠えた瞬間が分かります。
//!         攻撃ではないので当たり判定は出ず、プレイヤーが距離を取り直す時間になります。
inline EnemyPoseOffset EnemyRoarPose(float roarTime, float duration)
{
    EnemyPoseOffset offset{};
    const float total = std::max(0.01f, duration);
    const float t = std::clamp(roarTime / total, 0.0f, 1.0f);
    // 0 から 1 へ上がって 0 へ戻る。最初の25%でほぼ立ち上げ、残りでゆっくり戻す
    const float envelope = t < 0.25f
        ? Detail::FastOut(t / 0.25f)
        : 1.0f - Detail::SmoothStep01((t - 0.25f) / 0.75f);
    offset.pitch = PoseTuning::ROAR_REAR_PITCH * envelope;
    return offset;
}

//--------------------------------------------------------------
//! 敵の弱り具合
//! @detail 体力ゲージを出さない代わりに、体の動きで伝えます。
//--------------------------------------------------------------
enum class EnemyCondition
{
    Healthy, //!< 通常
    Tired,   //!< 疲れ (体力50%以下)
    Dying,   //!< 瀕死 (体力20%以下)
};

namespace PoseTuning
{
//============================================================================
//! @name 弱った姿勢
//============================================================================
//!@{

//! 疲れ: 頭の下がり
inline constexpr float TIRED_HEAD_DROOP = 0.05f;
//! 疲れ: 息で上下する量
inline constexpr float TIRED_BREATH_PITCH = 0.04f;
//! 疲れ: 呼吸の速さ(ラジアン/秒)
inline constexpr float TIRED_BREATH_SPEED = 2.4f;
//! 瀕死: 頭の下がり
inline constexpr float DYING_HEAD_DROOP = 0.12f;
//! 瀕死: 肩で息をする量
inline constexpr float DYING_BREATH_PITCH = 0.07f;
//! 瀕死: 呼吸の速さ(遅く深い)
inline constexpr float DYING_BREATH_SPEED = 1.7f;
//! 瀕死: 足を引きずって前へつんのめる量
inline constexpr float DYING_LIMP_PITCH = 0.14f;
//! 瀕死: 引きずる足の側へ体がぶれる量
inline constexpr float DYING_LIMP_YAW = 0.07f;
//! 瀕死: 一歩の速さ(ラジアン/秒)
inline constexpr float DYING_STEP_SPEED = 4.2f;

//!@}
}    // namespace PoseTuning

//  弱り具合による姿勢のずらし量を求める
//! @param  [in] condition 弱り具合
//! @param  [in] moving    歩いているか。瀕死のときだけ足を引きずる動きを足す
//! @param  [in] time      途切れずに進み続ける経過秒数 (状態が変わっても 0 へ戻さない)
//! @detail 高さは足しません。接地計算がピッチを見て最下点を決めているため、高さを直接足すと埋まります。
//!         横倒し (ロール) も使いません。接地計算がロールを扱っておらず、片側の足が地面へ沈むためです。
//!         足を引きずる様子は、一歩ごとの前のめり (ピッチ) と体のぶれ (ヨー) で表します。
inline EnemyPoseOffset EnemyConditionPose(EnemyCondition condition, bool moving, float time)
{
    EnemyPoseOffset offset{};
    switch (condition)
    {
    case EnemyCondition::Tired:
        offset.pitch = PoseTuning::TIRED_HEAD_DROOP +
            PoseTuning::TIRED_BREATH_PITCH * std::sin(time * PoseTuning::TIRED_BREATH_SPEED);
        break;
    case EnemyCondition::Dying:
        if (moving)
        {
            // 片足をかばうので、2歩に1回だけ大きくつんのめる
            // sinの正の側だけを使い、つんのめりを鋭く、戻りをゆっくりにする
            const float step = std::sin(time * PoseTuning::DYING_STEP_SPEED);
            const float lurch = std::max(0.0f, step);
            offset.pitch = PoseTuning::DYING_HEAD_DROOP +
                PoseTuning::DYING_LIMP_PITCH * lurch * lurch;
            offset.yaw = PoseTuning::DYING_LIMP_YAW * step;
        }
        else
        {
            offset.pitch = PoseTuning::DYING_HEAD_DROOP +
                PoseTuning::DYING_BREATH_PITCH * std::sin(time * PoseTuning::DYING_BREATH_SPEED);
        }
        break;
    case EnemyCondition::Healthy:
    default:
        break;
    }
    return offset;
}

//--------------------------------------------------------------
//! 攻撃ごとに体の部位を動かす量 (ラジアン)。全身の傾き (EnemyAttackPose) へ重ねる
//! @detail 全身を傾けるだけでは、3種類の攻撃のシルエットが「前のめり/後ろ反り」の差にしかなりません。
//!         首・あご・尾・前脚を攻撃ごとに動かして、遠目にも「何が来るか」が分かる形を作ります。
//!           叩き付け : 首を高く持ち上げ、前脚を浮かせて溜める → 首を一気に振り下ろす
//!           噛みつき : 首を引いて低く狙い、あごを開く → 首を前へ突き出す
//!           薙ぎ払い : 首と尾を逆向きに寄せて捻る → 反対側へ振り抜く
//!         動かすのは描画の姿勢だけで、当たり判定は攻撃ごとの距離と左右の広さ (EnemyAttackOf / EnemyHitHalfAngleOf) で決まります。
//!         見た目と判定が食い違うと予兆が嘘になるので、振り抜く向きは判定の広さと揃えてください。
//--------------------------------------------------------------
struct EnemyTellPose
{
    float neckPitch = 0.0f;    //!< 首を上下へ (正で持ち上げる)
    float neckYaw = 0.0f;      //!< 首を左右へ
    float jawOpen = 0.0f;      //!< あごを開く (正で開く)
    float tailYaw = 0.0f;      //!< 尾を左右へ (根元から先まで同じ割合で曲げる)
    //! 尾の先だけを余分に振る量。根元は少し、先は大きく曲がる
    //! これが無いと尾が1本の棒のまま体と一緒に回り、振り回している感じが出ない
    float tailWhip = 0.0f;
    float frontLegLift = 0.0f; //!< 前脚を持ち上げる
    //! 尾を持ち上げる (正で尾の先が上がる)。尾回転で尾が地面を突き抜けないようにする
    float tailLift = 0.0f;
    //! 胸を持ち上げる (正で胸・肩・首が上がる)。息づかいの上下。前足は足首からの IK で地面に残す
    float chestHeave = 0.0f;
    //! 胸から前 (肩・前脚・首) を左右へひねる (正でモデルの +X へ)。背骨を「C」の字にしならせる
    //! 体を1枚の板のまま回すと回転台に乗せたように見えるので、回るときは胸が先に回り、腰が後から付いてくる
    float chestYaw = 0.0f;
};

namespace TellTuning
{
//============================================================================
//! @name 叩き付けの部位の動き
//! 首を高く上げて溜め、振り下ろす。前脚も浮かせて「大きく来る」ことを見せる
//============================================================================
//!@{

//! 溜めで首を持ち上げる量
inline constexpr float SLAM_NECK_REAR = 0.95f;
//! 首を振り下ろす量
inline constexpr float SLAM_NECK_STRIKE = -1.10f;
//! 溜めで前脚を浮かせる量
inline constexpr float SLAM_LEG_LIFT = 0.55f;
//! 振り下ろしであごを開く量
inline constexpr float SLAM_JAW = 0.30f;

//!@}
//============================================================================
//! @name 噛みつきの部位の動き
//! 首を引いて狙い、あごを開く。予兆が短いので形の変化は小さめ
//============================================================================
//!@{

//! 首を引く量
inline constexpr float BITE_NECK_PULL = 0.40f;
//! 首を前へ突き出す量
inline constexpr float BITE_NECK_THRUST = -0.50f;
//! あごを開く量
inline constexpr float BITE_JAW = 0.75f;

//!@}
//============================================================================
//! @name 薙ぎ払いの部位の動き
//! 首と尾を逆向きに寄せて捻り、反対側へ振り抜く
//============================================================================
//!@{

//! 首を寄せて捻る量
inline constexpr float SWEEP_NECK_COIL = 1.15f;
//! 首を反対側へ振り抜く量
inline constexpr float SWEEP_NECK_SWING = -1.50f;
//! 尾を首と逆向きに寄せる量
inline constexpr float SWEEP_TAIL_COIL = 0.75f;

//!@}
//============================================================================
//! @name 尾回転の尾の動き
//! 尾は体と一緒に回るのではなく、遅れて引きずられ、振り終わりに追い越す (むちの動き)
//!   溜め      : 回る向きの逆へ大きく引き寄せる (根元 COIL + 先だけ WHIP_COIL)
//!   回転の前半: 体に遅れて引きずられる (LAG)
//!   回転の後半: 一気に追い越して振り抜く (OVERSHOOT)
//!   一拍      : 振り抜いた形から戻し、もう一度引き寄せて溜め直す (2回目の呼び動作)
//! 先ほど大きく振るため、WHIP の値は根元 (COIL/LAG/OVERSHOOT) と同じくらい大きくしている
//============================================================================
//!@{

//! 溜めで尾の根元を引き寄せる量
inline constexpr float SPIN_TAIL_COIL = 1.25f;
//! 溜めで尾の先を引き寄せる量
inline constexpr float SPIN_TAIL_WHIP_COIL = 0.85f;
//! 回転の前半で根元が遅れる量
inline constexpr float SPIN_TAIL_LAG = 0.80f;
//! 回転の前半で先が遅れる量
inline constexpr float SPIN_TAIL_WHIP_LAG = 0.70f;
//! 回転の後半で根元が追い越す量
inline constexpr float SPIN_TAIL_OVERSHOOT = 0.55f;
//! 回転の後半で先が追い越す量
inline constexpr float SPIN_TAIL_WHIP_OVERSHOOT = 0.75f;

//! 振り抜き (追い越し) が始まる位置。半回転の何割を過ぎてから尾が追い越すか
inline constexpr float SPIN_TAIL_WHIP_START = 0.55f;

//!@}
//============================================================================
//! @name 尾回転の首・尾の高さ・体の動き
//============================================================================
//!@{

//! 首を低くたたむ量
inline constexpr float SPIN_NECK_TUCK = -0.35f;

//! 首が先に回る向きを向く量。生き物は頭から回り、胴が続き、尾が最後に遅れてついてくる
//! 体の溜め (反対へ捻る) の間も首は回る側へ向けておくので、溜めの間はハンターを見据えたまま、
//! 回り出すと頭が先導して体が「C」の字にしなる。首の向きは回る向きの手がかりにもなる
//! 正負は尾の遅れ (SPIN_TAIL_LAG) と同じ側 (回る内側)
inline constexpr float SPIN_NECK_LEAD = 0.60f;

//! 尾を持ち上げる量
//! 回るときの足踏み (Wyvern の left/right) は尾を地面すれすれへ下ろしていて、そこへ尾を振る構えが重なると尾の先が床を突き抜ける
//! 床を突き抜けた尾に合わせて体ごと持ち上げると、4本の足が浮いて見える。尾を浮かせて、ハンターの高さを薙ぐ形にする
inline constexpr float SPIN_TAIL_LIFT = 0.45f;

//! 前脚を振り上げる量。半回転は0.42秒と速く、4本の足で踏み替えて回る時間は無い
//! 重い四つ足の動物が素早く向きを変えるときは、後ろ足を軸に踏ん張り、前半身を浮かせて振り回す (馬のロールバックと同じ)
//! 4本の足を地面に着けたまま体ごと回すと、「軸で回っているだけ」に見える
//! 前脚に翼の膜が付いたモデル (Wyvern) は前脚を回すと膜が床を突き抜けるので、0 にして脚は回さず、体を起こして前足を浮かせる
inline constexpr float SPIN_FRONT_LEG_SWING = 0.0f;

//! 胸から前を、溜めで回る向きと逆へ巻く量
inline constexpr float SPIN_CHEST_COIL = 0.22f;
//! 胸から前を、出だしで回る側へ振り出す量
inline constexpr float SPIN_CHEST_LEAD = 0.42f;

//!@}
//============================================================================
//! @name 火球の部位の動き
//! 首を高く持ち上げてあごを大きく開け、口の中の火を見せる。吐く瞬間に首を前へ突き出す
//============================================================================
//!@{

//! 首を持ち上げる量
inline constexpr float FIREBALL_NECK_REAR = 0.85f;
//! 吐く瞬間に首を突き出す量
inline constexpr float FIREBALL_NECK_SPIT = -0.40f;
//! あごを開く量
inline constexpr float FIREBALL_JAW = 0.95f;

//!@}
//============================================================================
//! @name 突進の部位の動き
//! 首を低く前へ伸ばし、前脚で地面を掻く (牛が走り出す前の動き)。走っている間は尾が大きく揺れる
//! 溜めでは胸と頭を低く落とし、尾を上げて左右に打ち振り、体重を前後に揺すって後ろ足で地面を蹴る
//! 胸と尾の動きは、前脚で地面を掻けないモデルにも付ける
//! 揺すりは溜めの終わりへ向けて速くなり、最後に一気に走り出す (牛が角を構えて飛び出す前と同じ)
//============================================================================
//!@{

//! 首を低く構える量
inline constexpr float CHARGE_NECK_LOW = -0.55f;
//! 地面を掻く前脚の振り上げ
inline constexpr float CHARGE_PAW_LIFT = 0.40f;
//! 胸を落とす量 (前足は IK で地面に残る)
inline constexpr float CHARGE_CHEST_CROUCH = -0.11f;
//! 体重を前後に揺する量
inline constexpr float CHARGE_ROCK = 0.045f;
//! 揺する速さ (ラジアン/秒)。終わりへ向けて最大2倍
inline constexpr float CHARGE_ROCK_SPEED = 7.0f;
//! 尾を持ち上げる量
inline constexpr float CHARGE_TAIL_LIFT = 0.35f;
//! 尾を左右に打ち振る量
inline constexpr float CHARGE_TAIL_LASH = 0.32f;
//! 地面を掻く速さ (ラジアン/秒)
inline constexpr float CHARGE_PAW_SPEED = 9.0f;
//! 走っている間にあごを開く量
inline constexpr float CHARGE_JAW = 0.45f;
//! 走っている間に尾が揺れる量
inline constexpr float CHARGE_TAIL_SWAY = 0.35f;

//!@}
}    // namespace TellTuning

//  咆哮の部位の動きを求める。首を持ち上げ、あごを大きく開く
//! @param [in] roarTime 咆哮を始めてからの経過秒数
//! @param [in] duration 咆哮の秒数
inline EnemyTellPose EnemyRoarTellPose(float roarTime, float duration)
{
    EnemyTellPose tell{};
    const float total = std::max(0.01f, duration);
    const float t = std::clamp(roarTime / total, 0.0f, 1.0f);
    const float envelope = t < 0.25f
        ? Detail::FastOut(t / 0.25f)
        : 1.0f - Detail::SmoothStep01((t - 0.25f) / 0.75f);
    tell.neckPitch = PoseTuning::ROAR_NECK_REAR * envelope;
    tell.jawOpen = PoseTuning::ROAR_JAW_OPEN * envelope;
    return tell;
}

namespace PoseTuning
{
//============================================================================
//! @name 登場の咆哮
//! 咆哮の音 (dragon_roar、約2.8秒) の大きさに口の開きを合わせる
//! 音の大きさを0.1秒ごとに測ると、0.15秒で鳴り始め、0.5秒で最大、2.3秒まで大きいまま続き、2.7秒で消える
//! 怒りの咆哮 (EnemyRoarPose。1.3秒で閉じる) を使うと、まだ吠えている途中で口が閉じてしまう
//============================================================================
//!@{

//! 首を上げ口を開き始める秒数 (音の鳴り始め)
inline constexpr float INTRO_ROAR_RISE_START = 0.10f;
//! 開き切る秒数 (音が最大になる)
inline constexpr float INTRO_ROAR_RISE_END = 0.50f;
//! 開いたまま吠え続ける終わりの秒数
inline constexpr float INTRO_ROAR_HOLD_END = 2.30f;
//! 口を閉じて首を戻し終える秒数
inline constexpr float INTRO_ROAR_CLOSE_END = 2.90f;
//! 登場の咆哮の全体の秒数
inline constexpr float INTRO_ROAR_SECONDS = INTRO_ROAR_CLOSE_END;

//! 首の持ち上げ。怒りの咆哮 (1.10) と同じにすると、体の反りと合わせて頭がほぼ真上を向き、
//! 登場のカメラ (正面やや上) から開いた口が見えない。口がカメラへ向く程度に抑える
inline constexpr float INTRO_ROAR_NECK_REAR = 0.55f;

//! 吠えている間のあごの震えの量
//! あごを細かく、首をゆっくり左右へ振って、声を絞り出している感じを出す
inline constexpr float INTRO_ROAR_JAW_TREMBLE = 0.08f;
//! あごの震えの速さ (ラジアン/秒。約9回/秒)
inline constexpr float INTRO_ROAR_JAW_TREMBLE_SPEED = 55.0f;
//! 吠えている間に首を左右へ振る量
inline constexpr float INTRO_ROAR_NECK_SWAY = 0.10f;
//! 首を左右へ振る速さ (ラジアン/秒)
inline constexpr float INTRO_ROAR_NECK_SWAY_SPEED = 4.0f;

//!@}
}    // namespace PoseTuning

namespace Detail
{
//  登場の咆哮の強さ (0〜1) を求める。音に合わせて、上がる→吠え続ける→戻る
//! @param [in] roarTime 咆哮の音を鳴らしてからの経過秒数
inline float IntroRoarEnvelope(float roarTime)
{
    using namespace PoseTuning;
    if (roarTime <= INTRO_ROAR_RISE_START || roarTime >= INTRO_ROAR_CLOSE_END)
        return 0.0f;
    if (roarTime < INTRO_ROAR_RISE_END)
        return FastOut((roarTime - INTRO_ROAR_RISE_START) / (INTRO_ROAR_RISE_END - INTRO_ROAR_RISE_START));
    if (roarTime < INTRO_ROAR_HOLD_END)
        return 1.0f;
    return 1.0f - SmoothStep01((roarTime - INTRO_ROAR_HOLD_END) / (INTRO_ROAR_CLOSE_END - INTRO_ROAR_HOLD_END));
}
}    // namespace Detail

//  登場の咆哮の体の反りを求める
//! @param [in] roarTime 咆哮の音を鳴らしてからの経過秒数
inline EnemyPoseOffset EnemyIntroRoarPose(float roarTime)
{
    EnemyPoseOffset offset{};
    offset.pitch = PoseTuning::ROAR_REAR_PITCH * Detail::IntroRoarEnvelope(roarTime);
    return offset;
}

//  登場の咆哮の首とあごの動きを求める。首を高く上げ、口を大きく開けたまま震わせる
//! @param [in] roarTime 咆哮の音を鳴らしてからの経過秒数
inline EnemyTellPose EnemyIntroRoarTellPose(float roarTime)
{
    EnemyTellPose tell{};
    const float envelope = Detail::IntroRoarEnvelope(roarTime);
    // 震えは吠え続けている間だけ。開き始めと閉じ際は震わせず、動きの形を崩さない
    const float hold =
        roarTime >= PoseTuning::INTRO_ROAR_RISE_END && roarTime < PoseTuning::INTRO_ROAR_HOLD_END ? 1.0f : 0.0f;
    tell.neckPitch = PoseTuning::INTRO_ROAR_NECK_REAR * envelope;
    tell.neckYaw = PoseTuning::INTRO_ROAR_NECK_SWAY * hold *
        std::sin(roarTime * PoseTuning::INTRO_ROAR_NECK_SWAY_SPEED);
    tell.jawOpen = PoseTuning::ROAR_JAW_OPEN * envelope +
        PoseTuning::INTRO_ROAR_JAW_TREMBLE * hold *
        std::sin(roarTime * PoseTuning::INTRO_ROAR_JAW_TREMBLE_SPEED);
    return tell;
}

//  突進の溜めで体重を前後に揺する進み具合 (ラジアン) を求める
//! @param  [in] windupTime    溜めに入ってからの経過秒数
//! @param  [in] windupSeconds 溜めの秒数
//! @detail 揺する速さは溜めの終わりへ向けて2倍まで上がります。
//!         構え (胸の上下) と、後ろ足で土を蹴る演出 (GameScene) が同じ拍子で動くよう、ここで1つにまとめています。
inline float EnemyChargeRockPhase(float windupTime, float windupSeconds)
{
    const float w = std::max(0.01f, windupSeconds);
    const float t = std::clamp(windupTime, 0.0f, w);
    return TellTuning::CHARGE_ROCK_SPEED * (t + t * t / (2.0f * w));
}

//  攻撃の種類と段階から、部位ごとの動かし方を求める
//! @param [in] kind      今敵が選んでいる攻撃
//! @param [in] phase     攻撃のどの段階か
//! @param [in] phaseTime その段階に入ってからの経過秒数
//! @param [in] spin      尾回転の状態。ほかの攻撃では使わない
inline EnemyTellPose EnemyAttackTellPose(
    EnemyAttackKind kind, EnemyAttackPhase phase, float phaseTime,
    const EnemySpinState& spin = {})
{
    EnemyTellPose tell{};
    if (phase == EnemyAttackPhase::None)
        return tell;

    const AttackData& attack = EnemyAttackOf(kind);
    const float windupSeconds = std::max(0.01f, attack.frames.anticipationSeconds);
    const float activeSeconds = std::max(
        0.01f,
        spin.activeSeconds > 0.0f ? spin.activeSeconds : attack.frames.activeSeconds);
    const float windupT = Detail::SmoothStep01(phaseTime / windupSeconds);
    const float activeT = std::clamp(phaseTime / activeSeconds, 0.0f, 1.0f);
    // 隙では、振り抜いた形からゆっくり戻る。戻りきる前が反撃の機会になる
    const float settle =
        1.0f - Detail::SmoothStep01(phaseTime / PoseTuning::RECOVERY_SETTLE_SECONDS);

    switch (kind)
    {
    case EnemyAttackKind::Slam:
        if (phase == EnemyAttackPhase::Windup)
        {
            tell.neckPitch = TellTuning::SLAM_NECK_REAR * windupT;
            tell.frontLegLift = TellTuning::SLAM_LEG_LIFT * windupT;
        }
        else if (phase == EnemyAttackPhase::Active)
        {
            // 出だしを速くして、振り下ろしの打点を分かりやすくする
            const float strike = Detail::FastOut(activeT / 0.35f);
            tell.neckPitch =
                TellTuning::SLAM_NECK_REAR * (1.0f - strike) +
                TellTuning::SLAM_NECK_STRIKE * strike;
            tell.frontLegLift = TellTuning::SLAM_LEG_LIFT * (1.0f - strike);
            tell.jawOpen = TellTuning::SLAM_JAW * strike;
        }
        else
        {
            tell.neckPitch = TellTuning::SLAM_NECK_STRIKE * settle;
        }
        break;

    case EnemyAttackKind::Bite:
        if (phase == EnemyAttackPhase::Windup)
        {
            const float aim = Detail::FastOut(windupT);
            tell.neckPitch = TellTuning::BITE_NECK_PULL * aim;
            tell.jawOpen = TellTuning::BITE_JAW * aim;
        }
        else if (phase == EnemyAttackPhase::Active)
        {
            const float thrust = Detail::Pulse01(activeT);
            tell.neckPitch =
                TellTuning::BITE_NECK_PULL + TellTuning::BITE_NECK_THRUST * thrust;
            tell.jawOpen = TellTuning::BITE_JAW * (1.0f - thrust * 0.6f);
        }
        else
        {
            tell.neckPitch = TellTuning::BITE_NECK_PULL * settle;
            tell.jawOpen = TellTuning::BITE_JAW * settle * 0.5f;
        }
        break;

    case EnemyAttackKind::TailSpin:
        if (phase == EnemyAttackPhase::Windup)
        {
            // 尾を回る向きの逆へ大きく寄せて溜める。ここが「尾で来る」手がかりになるので、
            // 4種類の中で最も大きく動かす。首は低くたたんで巻き込む
            tell.tailYaw = -spin.sign * TellTuning::SPIN_TAIL_COIL * windupT;
            tell.tailWhip = -spin.sign * TellTuning::SPIN_TAIL_WHIP_COIL * windupT;
            tell.neckPitch = TellTuning::SPIN_NECK_TUCK * windupT;
            // 溜めの間に尾を持ち上げておく(持ち上がった尾も「尾で来る」手がかりになる)
            tell.tailLift = TellTuning::SPIN_TAIL_LIFT * windupT;
            // 首は回る側へ向けておく(体は反対へ捻っているので、頭はハンターを見据えたままになる)
            tell.neckYaw = -spin.sign * TellTuning::SPIN_NECK_LEAD * windupT;
            // 胸から前を、回る向きと逆へひねって溜める(背骨のばねを巻く)
            tell.chestYaw = spin.sign * TellTuning::SPIN_CHEST_COIL * windupT;
        }
        else if (phase == EnemyAttackPhase::Active)
        {
            const EnemySpinPhase spinPhase = EnemySpinPhaseAt(phaseTime, spin.halfTurns);
            tell.neckPitch = TellTuning::SPIN_NECK_TUCK;
            tell.tailLift = TellTuning::SPIN_TAIL_LIFT;
            if (spinPhase.pausing)
            {
                // 一拍の前半は頭を上げてハンターを見る(低くたたんだまま止まると、伏せて動かないように見える)
                // 後半で首をたたみ、胸を巻き直して次の半回転を溜める
                const float rewind = Detail::SmoothStep01(
                    std::clamp((spinPhase.segmentT - 0.20f) / 0.55f, 0.0f, 1.0f));
                tell.neckPitch = TellTuning::SPIN_NECK_TUCK * rewind;
                tell.chestYaw = spin.sign * TellTuning::SPIN_CHEST_COIL * rewind;
                // 首は、もう一度回る側へ向け直す(体の捻り直しと同じ進み方)
                const float neckWind = Detail::SmoothStep01(
                    std::clamp((spinPhase.segmentT - 0.20f) / 0.55f, 0.0f, 1.0f));
                tell.neckYaw = -spin.sign * TellTuning::SPIN_NECK_LEAD * neckWind;
                // 一拍。ここが2回目の呼び動作になる
                //   前半: 振り抜いて追い越した形から戻す
                //   後半: もう一度大きく引き寄せて溜め直し、溜めたまま待つ
                // 「止まった=終わった」ではないことを尾の形で見せる
                // ここを省くと、止まった次の瞬間に尾が来て避けられない
                const float settleOut =
                    1.0f - Detail::SmoothStep01(std::min(1.0f, spinPhase.segmentT / 0.25f));
                const float wind = Detail::SmoothStep01(
                    std::clamp((spinPhase.segmentT - 0.20f) / 0.55f, 0.0f, 1.0f));
                tell.tailYaw =
                    spin.sign * TellTuning::SPIN_TAIL_OVERSHOOT * settleOut -
                    spin.sign * TellTuning::SPIN_TAIL_COIL * wind;
                tell.tailWhip =
                    spin.sign * TellTuning::SPIN_TAIL_WHIP_OVERSHOOT * settleOut -
                    spin.sign * TellTuning::SPIN_TAIL_WHIP_COIL * wind;
            }
            else
            {
                // 前脚の振り上げ。Wyvern は翼の膜が前脚に付いていて、前脚を回すと膜の先が床を突き抜けるので、
                // 表の値を0にして体を起こす量(SPIN_REAR_UP_PITCH)だけで前半身を浮かせる
                tell.frontLegLift = TellTuning::SPIN_FRONT_LEG_SWING * std::sin(3.14159265f * spinPhase.segmentT);
                // 首は前半に回る側を向いて体を先導し、体が追いつく後半で正面へ戻る
                tell.neckYaw = -spin.sign * TellTuning::SPIN_NECK_LEAD *
                    (1.0f - Detail::SmoothStep01((spinPhase.segmentT - 0.40f) / 0.55f));
                // 背骨を「C」の字にしならせる。巻いていた胸が出だしで一気に回る側へ振り出し(体を先導し)、
                // 腰が追いつく後半でまっすぐに戻る。尾は最後に遅れて振り抜く(下の tailYaw)
                const float swingOut = Detail::SmoothStep01(spinPhase.segmentT / 0.30f);
                const float catchUp = Detail::SmoothStep01((spinPhase.segmentT - 0.30f) / 0.60f);
                tell.chestYaw =
                    (spin.sign * TellTuning::SPIN_CHEST_COIL * (1.0f - swingOut) -
                     spin.sign * TellTuning::SPIN_CHEST_LEAD * swingOut) * (1.0f - catchUp);
                // 回っている間、尾は体と一緒には回らない
                // 前半は体に引きずられて遅れ、後半で一気に追い越して振り抜く(むちの動き)
                // 先(tailWhip)ほど大きく遅れ、大きく追い越す
                const float whip = Detail::SmoothStep01(std::clamp(
                    (spinPhase.segmentT - TellTuning::SPIN_TAIL_WHIP_START) /
                        (1.0f - TellTuning::SPIN_TAIL_WHIP_START),
                    0.0f, 1.0f));
                tell.tailYaw =
                    -spin.sign * TellTuning::SPIN_TAIL_LAG * (1.0f - whip) +
                    spin.sign * TellTuning::SPIN_TAIL_OVERSHOOT * whip;
                tell.tailWhip =
                    -spin.sign * TellTuning::SPIN_TAIL_WHIP_LAG * (1.0f - whip) +
                    spin.sign * TellTuning::SPIN_TAIL_WHIP_OVERSHOOT * whip;
            }
        }
        else
        {
            // 隙。振り抜いた形からゆっくり戻る
            tell.tailYaw = spin.sign * TellTuning::SPIN_TAIL_OVERSHOOT * settle;
            tell.tailWhip = spin.sign * TellTuning::SPIN_TAIL_WHIP_OVERSHOOT * settle;
            tell.neckPitch = TellTuning::SPIN_NECK_TUCK * settle;
            tell.tailLift = TellTuning::SPIN_TAIL_LIFT * settle;
        }
        break;

    case EnemyAttackKind::Fireball:
        if (phase == EnemyAttackPhase::Windup)
        {
            // 首を持ち上げ、あごは後半で大きく開く(開いた口の火が「もう吐く」の合図)
            tell.neckPitch = TellTuning::FIREBALL_NECK_REAR * windupT;
            tell.jawOpen = TellTuning::FIREBALL_JAW *
                Detail::SmoothStep01((phaseTime / windupSeconds - 0.35f) / 0.5f);
        }
        else if (phase == EnemyAttackPhase::Active)
        {
            const float spit = Detail::FastOut(activeT);
            tell.neckPitch =
                TellTuning::FIREBALL_NECK_REAR * (1.0f - spit) +
                TellTuning::FIREBALL_NECK_SPIT * spit;
            tell.jawOpen = TellTuning::FIREBALL_JAW;
        }
        else
        {
            tell.neckPitch = TellTuning::FIREBALL_NECK_SPIT * settle;
            tell.jawOpen = TellTuning::FIREBALL_JAW * settle;
        }
        break;

    case EnemyAttackKind::Charge:
        if (phase == EnemyAttackPhase::Windup)
        {
            // 首を低く構え、前脚で地面を2〜3回掻く。掻く動きは予兆の終わりへ向けて速くなる
            // (前脚が翼になっているモデルは、GameScene が前脚の振り上げを0にする。翼ごとばたついて見えるため)
            const float crouch = Detail::FastOut(windupT);
            tell.neckPitch = TellTuning::CHARGE_NECK_LOW * crouch;
            const float paw = std::max(0.0f, std::sin(
                phaseTime * TellTuning::CHARGE_PAW_SPEED * (1.0f + 0.6f * windupT)));
            tell.frontLegLift = TellTuning::CHARGE_PAW_LIFT * paw * crouch;
            // 胸を落として前後に体重を揺すり、尾を上げて打ち振る。揺すりは終わりへ向けて速く大きく
            const float rock = std::sin(EnemyChargeRockPhase(phaseTime, windupSeconds));
            tell.chestHeave = (TellTuning::CHARGE_CHEST_CROUCH + TellTuning::CHARGE_ROCK * rock * (0.5f + windupT)) * crouch;
            tell.tailLift = TellTuning::CHARGE_TAIL_LIFT * crouch;
            tell.tailYaw = TellTuning::CHARGE_TAIL_LASH * crouch *
                std::sin(EnemyChargeRockPhase(phaseTime, windupSeconds) * 0.5f + 0.8f);
            tell.tailWhip = tell.tailYaw * 0.8f;
            // 鼻息で口が少し開く(揺するたびに)
            tell.jawOpen = 0.08f * crouch * std::max(0.0f, rock);
        }
        else if (phase == EnemyAttackPhase::Active)
        {
            // 走っている間。首は低いまま、あごを開いて吠え、尾は歩幅に合わせて大きく揺れる
            tell.neckPitch = TellTuning::CHARGE_NECK_LOW;
            tell.jawOpen = TellTuning::CHARGE_JAW;
            tell.tailYaw = TellTuning::CHARGE_TAIL_SWAY * std::sin(phaseTime * 14.0f + 1.2f);
            tell.tailWhip = TellTuning::CHARGE_TAIL_SWAY * std::sin(phaseTime * 14.0f);
        }
        else
        {
            tell.neckPitch = TellTuning::CHARGE_NECK_LOW * settle;
            tell.jawOpen = TellTuning::CHARGE_JAW * settle;
        }
        break;

    case EnemyAttackKind::Sweep:
        if (phase == EnemyAttackPhase::Windup)
        {
            tell.neckYaw = TellTuning::SWEEP_NECK_COIL * windupT;
            tell.tailYaw = -TellTuning::SWEEP_TAIL_COIL * windupT;
        }
        else if (phase == EnemyAttackPhase::Active)
        {
            // 溜めた側から反対側へ一気に振り抜く。尾は首と逆向きに振れて体の回転を見せる
            const float swing = Detail::FastOut(activeT);
            tell.neckYaw =
                TellTuning::SWEEP_NECK_COIL * (1.0f - swing) +
                TellTuning::SWEEP_NECK_SWING * swing;
            tell.tailYaw =
                -TellTuning::SWEEP_TAIL_COIL * (1.0f - swing) +
                TellTuning::SWEEP_TAIL_COIL * swing;
            tell.jawOpen = TellTuning::SLAM_JAW * swing;
        }
        else
        {
            tell.neckYaw = TellTuning::SWEEP_NECK_SWING * settle;
            tell.tailYaw = TellTuning::SWEEP_TAIL_COIL * settle;
        }
        break;
    }
    return tell;
}

}    // namespace Combat
