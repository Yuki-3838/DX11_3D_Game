//----------------------------------------------------------------------------
//! @file   motionBlurVelocityVS.hlsl
//! @brief  ボーンを持たないもの (手に持つ剣) を今のフレームと前のフレームのワールド行列で変換し、速度バッファーへ書き込む位置を求める頂点ステージ
//----------------------------------------------------------------------------
#include "common.hlsl"
#include "motionBlurCommon.hlsli"

//----------------------------------------------------------------------------
//! 頂点を、今のフレームと前のフレームのワールド行列でクリップ空間へ変換する
//! @param  [in] In スキニングを行わないメッシュの頂点
//! @return 今のフレームと前のフレームのクリップ空間の位置
//! @detail 前のフレームのワールド行列は MotionBlurParams (b10) から読み出します。C++ 側の対応は system/MotionBlur.cpp の MotionBlurParams です。
//----------------------------------------------------------------------------
VELOCITY_PS_IN main(in VS_IN In)
{
    matrix wvp = mul(mul(World, View), Projection);
    matrix viewProjection = mul(View, Projection);

    VELOCITY_PS_IN Out;
    Out.Position = mul(In.Position, wvp);
    Out.CurrentClip = Out.Position;
    Out.PreviousClip = mul(mul(In.Position, PreviousWorld), viewProjection);
    return Out;
}
