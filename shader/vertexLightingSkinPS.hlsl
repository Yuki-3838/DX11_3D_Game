//----------------------------------------------------------------------------
//! @file   vertexLightingSkinPS.hlsl
//! @brief  キャラクター (スキンメッシュ) の描画のピクセルステージで、テクスチャの色に照明と影と被弾フラッシュを加える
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
//! テクスチャの色に、影を反映した照明の色を掛け、暗部の持ち上げと被弾フラッシュを加える
//! @param  [in] In          ラスタライザで補間された頂点データ
//! @param  [in] isFrontFace SV_IsFrontFace。面を表から見ているときに true
//! @return 表示する色。a は不透明度
//! @detail テクスチャは Sample でミップマップを補間して読み出し、透明度が 0.5 未満の画素は描きません。
//!         TextureEnable は MaterialBuffer (b3)、影の設定は ShadowBuffer (b7)、被弾フラッシュの色は TintBuffer (b8) から読み出します。
//!         C++ 側の対応は system/renderer.h の MATERIAL、system/renderer.cpp の SHADOWPARAM と Renderer::SetCharacterTint で書き込まれる Vector4 です。
//----------------------------------------------------------------------------
float4 main(in SKIN_PS_IN In, in bool isFrontFace : SV_IsFrontFace) : SV_Target
{
    // 翼の膜のように1枚の面でできた部分は表と裏で光の当たり方が逆になるため、見えている側の照明を選ぶ
    const float3 litColor = isFrontFace ? In.Diffuse.rgb : In.BackDiffuse;
    const float3 shadowLoss = isFrontFace ? In.ShadowLoss.rgb : In.BackShadowLoss;
    const float4 shadowCoord = isFrontFace ? In.ShadowCoord : In.BackShadowCoord;

    // 影は光源から届く明るさにだけ掛け、環境光や底上げの明るさは残す。自分自身にも影が落ちるため、
    // 背中のとげが胴体へ落とす影や、腕が胴へ落とす影なども出る
    // 光の裏側の面は ShadowLoss が 0 で、陰影の計算だけで暗くなる。色全体に影を掛けると、裏側が二重に暗くなり、境目に縞が出る
    float4 lighting = float4(litColor, In.Diffuse.a);
    lighting.rgb -= shadowLoss * (1.0f - CalcShadowVisibility(shadowCoord));

    float4 outDiffuse;
    if (Material.TextureEnable)
    {
        outDiffuse = g_Texture.Sample(g_SamplerState, In.TexCoord);
        // マントの裾のように、破れた布の形をテクスチャの透明度で表した部分を描かない
        // 半透明にすると奥の物との描画順が必要になるため、0.5 を境に描くか描かないかのどちらかにする
        clip(outDiffuse.a - 0.5f);
        outDiffuse *= lighting;
    }
    else
    {
        outDiffuse = lighting;
    }

    // 騎士の鎧のテクスチャは非常に暗いため、テクスチャを掛けた後の色を少し持ち上げ、プレイ中も鎧の輪郭と材質の細部が見えるようにする
    // 頂点で求めた光の向きによる陰影は平らにしない程度の量にする
    outDiffuse.rgb = saturate(outDiffuse.rgb + float3(0.08f, 0.08f, 0.08f));

    // 被弾フラッシュ。影を掛けた後に足すことで、影の中でも光って見える
    // 命中した瞬間が分からないと手応えが出ないため、暗部でも見えるようにする
    outDiffuse.rgb = saturate(outDiffuse.rgb + CharacterTint.rgb * CharacterTint.a);

    outDiffuse.a = In.Diffuse.a;
    return outDiffuse;
}
