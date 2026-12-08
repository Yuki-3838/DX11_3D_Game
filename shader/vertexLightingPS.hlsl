//----------------------------------------------------------------------------
//! @file   vertexLightingPS.hlsl
//! @brief  頂点単位の照明の描画のピクセルステージで、テクスチャの色に頂点の照明の色と影を掛ける
//----------------------------------------------------------------------------
#include "common.hlsl"

//============================================================================
//! @name テクスチャリソース
//============================================================================
//!@{

//! [t0]: マテリアルのテクスチャ
Texture2D g_Texture : register(t0);

//!@}
//============================================================================
//! @name サンプラー
//============================================================================
//!@{

//! [s0]: 異方性フィルタ
SamplerState g_SamplerState : register(s0);

//!@}

//----------------------------------------------------------------------------
//! テクスチャの色に頂点の照明の色を掛け、キャラクターが落とす影を掛ける
//! @param  [in] In ラスタライザで補間された頂点データ
//! @return 表示する色。a は不透明度
//! @detail テクスチャは Sample でミップマップを補間して読み出します。
//!         TextureEnable は MaterialBuffer (b3)、影の設定は ShadowBuffer (b7) から読み出します。C++ 側の対応は system/renderer.h の MATERIAL と system/renderer.cpp の SHADOWPARAM です。
//----------------------------------------------------------------------------
float4 main(in PS_IN In)  : SV_Target
{   
    float4 outDiffuse;

    if (Material.TextureEnable)
    {
        outDiffuse = g_Texture.Sample(g_SamplerState, In.TexCoord);
        outDiffuse *= In.Diffuse;
   }
    else
    {
        outDiffuse.xyz = In.Diffuse.xyz;
        outDiffuse = In.Diffuse;
        outDiffuse.a = In.Diffuse.a;
    }

    // 闘技場の床もこの描画で描くため、キャラクターの形の影をここで掛ける
    outDiffuse.rgb *= CalcShadowFactor(In.ShadowCoord);

    return outDiffuse;
}