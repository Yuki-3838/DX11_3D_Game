//----------------------------------------------------------------------------
//! @file   DodgeInertia.h
//! @brief  攻撃を前転で切り上げた瞬間の胴体の回転の勢いを、前転の出だしへ短い時間だけ残す慣性化ブレンドの計算
//! @detail 補間の開始側を止まった姿勢にすると、つないだ最初のフレームで胴体の回転が急に止まるため、開始側を直前の角速度で回し続けながら減衰させます。
//!         参考資料は Daniel Holden「Dead Blending」(https://theorangeduck.com/page/dead-blending) です。
//----------------------------------------------------------------------------
#pragma once

#include <algorithm>
#include <cmath>

#include "commontypes.h"

namespace DodgeInertia
{

//--------------------------------------------------------------
//! 慣性化ブレンドの調整値
//--------------------------------------------------------------
struct Settings
{
    bool enabled = true;    //!< false の場合は、止まった姿勢から補間する

    //! 角速度が約37% (1/e) まで落ちる時間 (秒)。引き継ぐ角度の合計は、直前の角速度とこの値の積になる
    //! 上半身のつなぎ (0.10秒) が終わる前に勢いがほぼ消えるよう、つなぎの半分の長さにする
    float decaySeconds = 0.05f;

    //! 骨1本で引き継ぐ角度の合計の上限 (ラジアン)。約29度
    //! 弱攻撃の振り (3本の背骨の合成で毎秒12ラジアン前後) の勢いがほぼ削られない大きさにし、それより極端に速い動きだけを抑える
    float maxAngle = 0.5f;
};

//----------------------------------------------------------------------------
//! ローカル行列から、拡大率と平行移動を除いた回転を取り出す
//! @return 回転。行列を分解できない場合は単位回転
//----------------------------------------------------------------------------
inline Quaternion RotationOf(Matrix4x4 local)
{
    Vector3 scale;
    Quaternion rotation;
    Vector3 translation;
    return local.Decompose(scale, rotation, translation) ? rotation : Quaternion(0.0f, 0.0f, 0.0f, 1.0f);
}

//----------------------------------------------------------------------------
//! 続けて表示した2つのローカル姿勢から、骨の角速度を求める
//! @param  [in] older   古いほうのローカル行列
//! @param  [in] latest  新しいほうのローカル行列
//! @param  [in] seconds 2つの姿勢の間の時間 (秒)
//! @return 骨のローカル空間での回転軸に、速さ (ラジアン/秒) を掛けたベクトル。時間が 0 以下の場合は零ベクトル
//----------------------------------------------------------------------------
inline Vector3 AngularVelocity(const Matrix4x4& older, const Matrix4x4& latest, float seconds)
{
    if (seconds <= 0.0001f)
        return Vector3(0.0f, 0.0f, 0.0f);
    // 行ベクトル規約で latest = 差 × older となる差を求める。Advance で同じ側から掛けるため、掛ける順を変えない
    Quaternion olderInverse;
    RotationOf(older).Conjugate(olderInverse);
    Quaternion delta = RotationOf(latest) * olderInverse;
    // q と -q は同じ回転を表す。w が負のままだと、遠回りの大きな角度を勢いとして扱ってしまう
    if (delta.w < 0.0f)
        delta = -delta;
    Vector3 axis(delta.x, delta.y, delta.z);
    const float sine = axis.Length();
    if (sine <= 0.00001f)
        return Vector3(0.0f, 0.0f, 0.0f);
    axis /= sine;
    return axis * (2.0f * std::atan2(sine, delta.w) / seconds);
}

//----------------------------------------------------------------------------
//! つなぎを始めた瞬間の姿勢を、減衰する角速度で回し続けた姿勢にする
//! @param  [in] from            つなぎを始めた瞬間のローカル行列
//! @param  [in] angularVelocity AngularVelocity で求めた角速度
//! @param  [in] elapsed         つなぎを始めてからの時間 (秒)
//! @param  [in] settings        減衰の時間と角度の上限
//! @return 回し続けたローカル行列。拡大率と平行移動は from と同じ
//! @detail 角速度 ω を exp(-t/τ) で減衰させると、時刻 t までに回る角度は ωτ(1 - exp(-t/τ)) になります。
//!         経過時間から直接求めるため、フレームの間隔が変わっても同じ時刻の姿勢は同じになります。
//----------------------------------------------------------------------------
inline Matrix4x4 Advance(
    const Matrix4x4& from,
    const Vector3& angularVelocity,
    float elapsed,
    const Settings& settings)
{
    const float speed = angularVelocity.Length();
    if (speed <= 0.0001f || settings.decaySeconds <= 0.0001f || elapsed <= 0.0f)
        return from;
    // 上限は角度の合計へ掛ける。途中の角度を切ると、上限に達したフレームで回転が急に止まる
    const float totalAngle = std::min(speed * settings.decaySeconds, settings.maxAngle);
    const float angle = totalAngle * (1.0f - std::exp(-elapsed / settings.decaySeconds));
    return Matrix4x4::CreateFromAxisAngle(angularVelocity / speed, angle) * from;
}

}    // namespace DodgeInertia
