//----------------------------------------------------------------------------
//! @file   unlitTextureVS.hlsl
//! @brief  面の向きによる明暗を付けない描画の頂点ステージで、位置と影の判定用の座標を求める
//----------------------------------------------------------------------------
#include "common.hlsl"

//----------------------------------------------------------------------------
//! 頂点をクリップ空間へ変換し、頂点色にマテリアルの色を掛けて渡す
//! @param  [in] In スキニングを行わないメッシュの頂点
//! @return クリップ空間の位置、色、テクスチャ座標、ライト空間の座標
//! @detail 行列は WorldBuffer (b0)、ViewBuffer (b1)、ProjectionBuffer (b2)、マテリアルは MaterialBuffer (b3) から読み出します。
//!         C++ 側の対応は system/renderer.cpp で書き込まれる Matrix4x4 と、system/renderer.h の MATERIAL です。
//----------------------------------------------------------------------------
PS_IN main(in VS_IN In)
{
    PS_IN Out;
    
    matrix wvp;
    wvp = mul(World, View);
    wvp = mul(wvp, Projection);

    Out.Position = mul(In.Position, wvp);
    Out.TexCoord = In.TexCoord;
    Out.Diffuse = In.Diffuse * Material.Diffuse;
    // 面の向きによる明暗は付けないが、ピクセルステージでキャラクターの影を掛けるため、ライト空間の座標を渡す
    Out.ShadowCoord = CalcShadowCoord(mul(In.Position, World));

    return Out;
}

