//----------------------------------------------------------------------------
//! @file   motionBlurVelocitySkinVS.hlsl
//! @brief  キャラクターの本体を今のフレームと前のフレームの姿勢で変換し、速度バッファーへ書き込む位置を求める頂点ステージ
//! @detail 本描画と同じスキニングを使わないと、速度の輪郭が見た目の輪郭からずれます。
//----------------------------------------------------------------------------
#include "common.hlsl"
#include "skinTransform.hlsli"
#include "motionBlurCommon.hlsli"

//----------------------------------------------------------------------------
//! スキンメッシュの頂点を、今のフレームと前のフレームのボーンとワールド行列でクリップ空間へ変換する
//! @param  [in] In スキンメッシュの頂点
//! @return 今のフレームと前のフレームのクリップ空間の位置
//! @detail 前のフレームのボーンは MotionBlurPreviousBones (b9)、前のフレームのワールド行列は MotionBlurParams (b10) から読み出します。
//!         C++ 側の対応は system/renderer.h の CBBoneCombMatrix と system/MotionBlur.cpp の MotionBlurParams です。
//----------------------------------------------------------------------------
VELOCITY_PS_IN main(in VSONESKIN_IN In)
{
    const float4 currentPosition = SkinPositionHybrid(In);

    // 前のフレームのボーンで SkinVertexHybrid と同じ計算をする。
    // コンパイル時間を短くするため、SkinVertexHybrid と同じく、ボーンの行列は配列から直接読み出し、[loop] でループを展開しない
    SkinBlend previousBlend = BeginSkinBlend();
    [loop]
    for (int i = 0; i < 4; ++i)
    {
        if (IsSkinBoneUsed(In, i))
            AddSkinBone(previousBlend, PreviousBoneMatrix[In.BoneIndex[i]], In.BoneWeight[i]);
    }
    // 位置だけを使うため、法線には仮の値を渡す
    const float4 previousPosition =
        FinishSkinBlend(previousBlend, In, float3(0.0f, 1.0f, 0.0f)).position;

    // 深度を本描画と揃えるため、行列を掛ける順番も本描画と同じにする
    matrix wvp = mul(mul(World, View), Projection);
    matrix viewProjection = mul(View, Projection);

    VELOCITY_PS_IN Out;
    Out.Position = mul(currentPosition, wvp);
    Out.CurrentClip = Out.Position;
    Out.PreviousClip = mul(mul(previousPosition, PreviousWorld), viewProjection);
    return Out;
}
