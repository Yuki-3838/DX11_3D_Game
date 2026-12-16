//----------------------------------------------------------------------------
//! @file   vertexLightingOneSkinVS.hlsl
//! @brief  キャラクター (スキンメッシュ) の描画の頂点ステージで、ボーンの行列の線形混合 (LBS) によるスキニングと頂点の照明を求める
//! @detail ボーンの番号の範囲を確かめないため、全ての頂点が有効なボーンの番号と重みを持つモデルにだけ使えます。
//----------------------------------------------------------------------------
#include "common.hlsl"

//----------------------------------------------------------------------------
//! LBS でスキニングした頂点をクリップ空間へ変換し、影が無いときの色と影で失われる色を求める
//! @param  [in] In スキンメッシュの頂点
//! @return クリップ空間の位置、テクスチャ座標、表と裏それぞれの照明の色とライト空間の座標
//! @detail 行列は WorldBuffer (b0)、ViewBuffer (b1)、ProjectionBuffer (b2)、ボーンは BoneMatrixBuffer (b5)、マテリアルは MaterialBuffer (b3)、光源は LightBuffer (b4) から読み出します。
//!         C++ 側の対応は system/renderer.cpp で書き込まれる Matrix4x4 と、system/renderer.h の CBBoneCombMatrix、MATERIAL、LIGHT です。
//----------------------------------------------------------------------------
SKIN_PS_IN main(in VSONESKIN_IN In)
{
    SKIN_PS_IN Out;

    // 4本のボーンの行列を重みで混ぜる
    float4x4 comb = (float4x4) 0;
    for (int i = 0; i < 4; i++)
    {
        comb += BoneMatrix[In.BoneIndex[i]] * In.BoneWeight[i];
    }

    float4 Pos;

    Pos = mul(In.Position,comb);
    In.Position = Pos;

    matrix wvp;
    wvp = mul(World, View);
    wvp = mul(wvp, Projection);

    // 法線はボーンで変形させず、ワールド行列だけで変換する
    float4 worldNormal, normal;
    normal = float4(In.Normal.xyz, 0.0);
    worldNormal = mul(normal, World);
    worldNormal = normalize(worldNormal);


    // [x_]: 影が無いときの明るさ   [_y]: 影に入ったときに失われる明るさ (CalcCharacterLight を参照)
    const float2 lightParts = CalcCharacterLight(worldNormal.xyz);
    Out.Diffuse = In.Diffuse * Material.Diffuse * lightParts.x * Light.Diffuse;
    Out.ShadowLoss = In.Diffuse * Material.Diffuse * lightParts.y * Light.Diffuse;
    Out.ShadowLoss.a = 0.0f;
    Out.Diffuse += In.Diffuse * Material.Ambient * Light.Ambient;
    Out.Diffuse += Material.Emission;
    Out.Diffuse.a = In.Diffuse.a * Material.Diffuse.a;

    Out.Position = mul(In.Position, wvp);
    Out.TexCoord = In.TexCoord;

    const float4 worldPosition = mul(In.Position, World);
    Out.ShadowCoord = CalcShadowCoordOffset(worldPosition, worldNormal.xyz);
    // 頂点ステージでは表と裏のどちらが見えるか決まらないため、両方の照明を求めておく
    CalcBackFaceLight(
        Out.Diffuse.rgb, In.Diffuse.rgb * Material.Diffuse.rgb, lightParts.x, worldNormal.xyz, worldPosition,
        Out.BackDiffuse, Out.BackShadowLoss, Out.BackShadowCoord);

    return Out;
}
