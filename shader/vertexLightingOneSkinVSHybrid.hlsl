//----------------------------------------------------------------------------
//! @file   vertexLightingOneSkinVSHybrid.hlsl
//! @brief  キャラクター (スキンメッシュ) の本描画の頂点ステージで、LBS と DQS のハイブリッドのスキニングと頂点の照明を求める
//! @detail スキニングは影生成パスと同じ skinTransform.hlsli の関数で計算します。本体と影で異なる方式を使うと、特に脚の輪郭と接地した影がずれるためです。
//!         技術的背景と方式の選定理由は docs/スキニング技術解説.md に書いてあります。
//----------------------------------------------------------------------------
#include "common.hlsl"
#include "skinTransform.hlsli"

//----------------------------------------------------------------------------
//! スキニングした頂点をクリップ空間へ変換し、影が無いときの色と影で失われる色を求める
//! @param  [in] In スキンメッシュの頂点
//! @return クリップ空間の位置、テクスチャ座標、表と裏それぞれの照明の色とライト空間の座標
//! @detail 行列は WorldBuffer (b0)、ViewBuffer (b1)、ProjectionBuffer (b2)、ボーンは BoneMatrixBuffer (b5)、マテリアルは MaterialBuffer (b3)、光源は LightBuffer (b4) から読み出します。
//!         C++ 側の対応は system/renderer.cpp で書き込まれる Matrix4x4 と、system/renderer.h の CBBoneCombMatrix、MATERIAL、LIGHT です。
//----------------------------------------------------------------------------
SKIN_PS_IN main(in VSONESKIN_IN In)
{
    SKIN_PS_IN Out;
    // 位置と法線を同じスキニングから求め、ボーンを動かしたときに陰影が追従するようにする
    SkinnedVertex skinned = SkinVertexHybrid(In, In.Normal.xyz);
    float4 skinnedPosition = skinned.position;
    matrix wvp = mul(mul(World, View), Projection);

    float4 worldNormal = mul(float4(skinned.normal, 0.0f), World);
    worldNormal = normalize(worldNormal);
    // [x_]: 影が無いときの明るさ   [_y]: 影に入ったときに失われる明るさ (CalcCharacterLight を参照)
    const float2 lightParts = CalcCharacterLight(worldNormal.xyz);

    Out.Diffuse = In.Diffuse * Material.Diffuse * lightParts.x * Light.Diffuse;
    Out.ShadowLoss = In.Diffuse * Material.Diffuse * lightParts.y * Light.Diffuse;
    Out.ShadowLoss.a = 0.0f;
    Out.Diffuse += In.Diffuse * Material.Ambient * Light.Ambient;
    // 鎧のキャラクターは黒に近い面が広いため、逆光でも輪郭と装甲の細部が見えるように、拡散反射の色の 0.16 倍の明るさを残す
    Out.Diffuse += In.Diffuse * Material.Diffuse * 0.16f;
    Out.Diffuse += Material.Emission;
    Out.Diffuse.a = In.Diffuse.a * Material.Diffuse.a;

    Out.Position = mul(skinnedPosition, wvp);
    Out.TexCoord = In.TexCoord;

    const float4 worldPosition = mul(skinnedPosition, World);
    Out.ShadowCoord = CalcShadowCoordOffset(worldPosition, worldNormal.xyz);
    // 頂点ステージでは表と裏のどちらが見えるか決まらないため、両方の照明を求めておく
    CalcBackFaceLight(
        Out.Diffuse.rgb, In.Diffuse.rgb * Material.Diffuse.rgb, lightParts.x, worldNormal.xyz, worldPosition,
        Out.BackDiffuse, Out.BackShadowLoss, Out.BackShadowCoord);
    return Out;
}
