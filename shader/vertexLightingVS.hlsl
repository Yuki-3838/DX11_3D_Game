//----------------------------------------------------------------------------
//! @file   vertexLightingVS.hlsl
//! @brief  頂点単位の照明の描画の頂点ステージで、平行光源のランバート反射と環境光から頂点の色を求める
//----------------------------------------------------------------------------
#include "common.hlsl"

//----------------------------------------------------------------------------
//! 頂点をクリップ空間へ変換し、平行光源と環境光から頂点の色を求める
//! @param  [in] In スキニングを行わないメッシュの頂点
//! @return クリップ空間の位置、照明を掛けた色、テクスチャ座標、ライト空間の座標
//! @detail 行列は WorldBuffer (b0)、ViewBuffer (b1)、ProjectionBuffer (b2)、マテリアルは MaterialBuffer (b3)、光源は LightBuffer (b4) から読み出します。
//!         C++ 側の対応は system/renderer.cpp で書き込まれる Matrix4x4 と、system/renderer.h の MATERIAL、LIGHT です。
//----------------------------------------------------------------------------
PS_IN main(in VS_IN In)
{
    PS_IN Out;

    matrix wvp;
    wvp = mul(World, View);
    wvp = mul(wvp, Projection);
    
    // 法線の変換には、ワールド行列の左上 3x3 の逆行列の転置を使う。非一様な拡大を含むワールド行列をそのまま掛けると、法線が面に垂直でなくなるため
    float3x3 normalMatrix = Inverse3x3(float3x3(World._11, World._12, World._13,
                                             World._21, World._22, World._23,
                                             World._31, World._32, World._33));
    normalMatrix = transpose(normalMatrix);

    float3 worldNormal, normal;
    normal = In.Normal.xyz;
    
    worldNormal = mul(normal, normalMatrix);
    worldNormal = normalize(worldNormal);

    // ランバート反射の明るさ。光の裏側の面は saturate で 0 にする
    float d = -dot(Light.Direction.xyz, worldNormal.xyz);
    d = saturate(d);

    // 拡散反射、環境光、光の向きに関係なく残す明るさ (拡散反射の色の 0.15 倍)、自己発光を足す
    Out.Diffuse.xyz = In.Diffuse.xyz * Material.Diffuse.xyz * d * Light.Diffuse.xyz;
    Out.Diffuse.xyz += In.Diffuse.xyz * Material.Ambient.xyz * Light.Ambient.xyz;
    Out.Diffuse.xyz += In.Diffuse.xyz * Material.Diffuse.xyz * 0.15f;
    Out.Diffuse.xyz += Material.Emission.xyz;
    Out.Diffuse.a = In.Diffuse.a* Material.Diffuse.a;
    
    Out.Position = mul( In.Position, wvp );
    Out.TexCoord = In.TexCoord;
    // 影の判定はピクセル単位で行うため、ライト空間の座標を渡す
    Out.ShadowCoord = CalcShadowCoord(mul(In.Position, World));

    return Out;
}

