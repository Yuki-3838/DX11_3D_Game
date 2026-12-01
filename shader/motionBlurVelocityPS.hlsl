//----------------------------------------------------------------------------
//! @file   motionBlurVelocityPS.hlsl
//! @brief  キャラクターのモーションブラーの速度バッファーへ、ブラーの片側の長さと深度を書き込むピクセルステージ
//----------------------------------------------------------------------------
#include "motionBlurCommon.hlsli"

//----------------------------------------------------------------------------
//! 今のフレームと前のフレームの画面上の位置の差から、ブラーの片側の長さを求める
//! @param  [in] In ラスタライザで補間された、今のフレームと前のフレームのクリップ空間の位置
//! @return [xy__]: ブラーの片側の長さ (ピクセル)   [__z_]: カメラからの深度 (ワールド単位)   [___w]: 未使用
//! @detail ViewportSize、BlurStrength、MaxBlurRadius は MotionBlurParams (b10) から読み出します。C++ 側の対応は system/MotionBlur.cpp の MotionBlurParams です。
//----------------------------------------------------------------------------
float4 main(VELOCITY_PS_IN In) : SV_Target
{
    const float depth = In.CurrentClip.w;    // 前後関係の判定に使う深度
    // 前のフレームの位置がカメラの後ろにある場合は、画面上の移動量を求められないため速度を 0 にする
    if (In.PreviousClip.w <= 0.01f)
        return float4(0.0f, 0.0f, depth, 1.0f);

    const float2 current = In.CurrentClip.xy / In.CurrentClip.w;
    const float2 previous = In.PreviousClip.xy / In.PreviousClip.w;
    // クリップ空間は Y が上向き、ピクセル座標は Y が下向きのため、Y の符号を反転する
    float2 velocity = (current - previous) * float2(0.5f, -0.5f) * ViewportSize * BlurStrength;

    // ブラーの片側の長さを、向きを保ったまま MaxBlurRadius 以下に縮める
    const float speed = length(velocity);
    if (speed > MaxBlurRadius)
        velocity *= MaxBlurRadius / speed;
    return float4(velocity, depth, 1.0f);
}
