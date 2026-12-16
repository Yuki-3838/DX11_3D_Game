//----------------------------------------------------------------------------
//! @file   vertexLightingOneSkinVSSafe.hlsl
//! @brief  キャラクター (スキンメッシュ) の本描画の頂点ステージで、ボーンの番号の範囲を確かめる LBS のスキニングと頂点の照明を求める
//! @detail LBS だけのスキニングを、LBS と DQS のハイブリッドと比べるために使います。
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

    // FBX には、鎧の一部や小物など、ボーンの重みを持たない頂点が混ざることがある
    // BoneIndex が -1 のまま配列を読み出すと範囲外の参照になり、モデルが画面外へ飛ぶため、番号の範囲を必ず確かめる
    float4x4 comb = (float4x4)0;
    float4x4 identity = (float4x4)0;
    identity[0][0] = 1.0f;
    identity[1][1] = 1.0f;
    identity[2][2] = 1.0f;
    identity[3][3] = 1.0f;
    float weightSum = 0.0f;

    for (int i = 0; i < 4; ++i)
    {
        if (In.BoneIndex[i] >= 0 &&
            In.BoneIndex[i] < MAX_BONE &&
            In.BoneWeight[i] > 0.0f)
        {
            comb += BoneMatrix[In.BoneIndex[i]] * In.BoneWeight[i];
            weightSum += In.BoneWeight[i];
        }
    }

    if (weightSum > 0.0001f)
    {
        // 重みを4本に切り捨てて合計が 1 未満になった場合は、残りを恒等行列で補い、頂点が縮まないようにする
        if (weightSum < 0.9999f)
            comb += identity * (1.0f - weightSum);
    }
    else
    {
        // 重みを1つも持たない頂点は、元のローカル座標を使う
        comb = identity;
    }

    In.Position = mul(In.Position, comb);

    matrix wvp = mul(mul(World, View), Projection);

    float4 worldNormal = mul(float4(In.Normal.xyz, 0.0f), World);
    worldNormal = normalize(worldNormal);
    // [x_]: 影が無いときの明るさ   [_y]: 影に入ったときに失われる明るさ (CalcCharacterLight を参照)
    const float2 lightParts = CalcCharacterLight(worldNormal.xyz);

    Out.Diffuse = In.Diffuse * Material.Diffuse * lightParts.x * Light.Diffuse;
    Out.ShadowLoss = In.Diffuse * Material.Diffuse * lightParts.y * Light.Diffuse;
    Out.ShadowLoss.a = 0.0f;
    Out.Diffuse += In.Diffuse * Material.Ambient * Light.Ambient;
    // 鎧のキャラクターは黒に近い面が広いため、平行光源が背後にあっても輪郭と装甲の細部が見えるように、拡散反射の色の 0.16 倍の明るさを残す
    Out.Diffuse += In.Diffuse * Material.Diffuse * 0.16f;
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
