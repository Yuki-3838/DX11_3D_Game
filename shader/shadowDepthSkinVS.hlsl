//----------------------------------------------------------------------------
//! @file   shadowDepthSkinVS.hlsl
//! @brief  影生成パスの頂点ステージ (スキニングあり) で、ライトから見たクリップ空間の位置を求める
//! @detail 本描画と同じ LBS と DQS のハイブリッドで頂点の位置を求めます。
//!         影だけ LBS にすると、DQS で変形した脚などの輪郭と影が一致しません。
//----------------------------------------------------------------------------
#include "common.hlsl"
#include "skinTransform.hlsli"

//--------------------------------------------------------------
//! 影生成パスの、頂点ステージからピクセルステージへ渡す頂点データ
//! @detail スキニングを行う頂点ステージで生成された頂点データとして、ラスタライザで補間されて shadowDepthPS.hlsl で読み出されます。
//!         宣言の本体は shadowDepthVS.hlsl、shadowDepthPS.hlsl と完全に一致させてください。
//--------------------------------------------------------------
struct SHADOW_PS_IN
{
    float4 Position : SV_POSITION;    //!< ライトから見たクリップ空間の位置
};

//----------------------------------------------------------------------------
//! スキンメッシュの頂点をスキニングしてから、ライトから見たクリップ空間へ変換する
//! @param  [in] In スキンメッシュの頂点
//! @return ライトから見たクリップ空間の位置
//! @detail LightViewProjection は ShadowBuffer (b7) から読み出します。C++ 側の対応は system/renderer.cpp の SHADOWPARAM です。
//----------------------------------------------------------------------------
SHADOW_PS_IN main(in VSONESKIN_IN In)
{
    SHADOW_PS_IN Out;
    float4 skinnedPosition = SkinPositionHybrid(In);
    float4 worldPosition = mul(skinnedPosition, World);
    Out.Position = mul(worldPosition, LightViewProjection);
    return Out;
}
