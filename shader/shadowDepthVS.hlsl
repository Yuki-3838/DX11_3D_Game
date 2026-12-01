//----------------------------------------------------------------------------
//! @file   shadowDepthVS.hlsl
//! @brief  影生成パスの頂点ステージ (スキニングなし) で、ライトから見たクリップ空間の位置を求める
//! @detail ライトから見た深度だけを書き込むため、色や法線は計算しません。
//----------------------------------------------------------------------------
#include "common.hlsl"

//--------------------------------------------------------------
//! 影生成パスの、頂点ステージからピクセルステージへ渡す頂点データ
//! @detail この頂点ステージで生成された頂点データが、ラスタライザで補間されて shadowDepthPS.hlsl で読み出されます。
//!         宣言の本体は shadowDepthSkinVS.hlsl、shadowDepthPS.hlsl と完全に一致させてください。
//--------------------------------------------------------------
struct SHADOW_PS_IN
{
    float4 Position : SV_POSITION;    //!< ライトから見たクリップ空間の位置
};

//----------------------------------------------------------------------------
//! 頂点をライトから見たクリップ空間へ変換する
//! @param  [in] In スキニングを行わないメッシュの頂点
//! @return ライトから見たクリップ空間の位置
//! @detail LightViewProjection は ShadowBuffer (b7) から読み出します。C++ 側の対応は system/renderer.cpp の SHADOWPARAM です。
//----------------------------------------------------------------------------
SHADOW_PS_IN main(in VS_IN In)
{
    SHADOW_PS_IN Out;
    float4 worldPosition = mul(In.Position, World);
    Out.Position = mul(worldPosition, LightViewProjection);
    return Out;
}
