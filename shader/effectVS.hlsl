//----------------------------------------------------------------------------
//! @file   effectVS.hlsl
//! @brief  エフェクト (火花・炎・煙・剣の軌跡) の頂点ステージで、頂点に入れた描画設定をピクセルステージへ渡す
//! @detail 頂点の NORMAL と BONEWEIGHT は本来の意味では使わず、エフェクトの描画設定を入れて渡します。
//----------------------------------------------------------------------------
#include "common.hlsl"

//--------------------------------------------------------------
//! エフェクトの頂点の入力
//--------------------------------------------------------------
struct EFFECT_VS_IN
{
    float4 Position   : POSITION0;    //!< 位置。xyz だけを使う

    //! [x___]: テクスチャ配列の番号。負ならテクスチャなし   [_y__]: 加算の度合い。1 で加算、0 で半透明   [__z_]: 濃いところを白に近づける量   [___w]: 未使用
    float4 Normal     : NORMAL0;

    float4 Diffuse    : COLOR0;       //!< エフェクトの色。a は濃さ
    float2 TexCoord   : TEXCOORD0;    //!< テクスチャ座標
    int4   BoneIndex  : BONEINDEX;    //!< (未使用) 頂点の形式を揃える宣言

    //! [x___]: にじむ光の強さ   [_y__]: ちぎれ具合。0 でそのまま、1 に近いほど薄い所から欠ける   [__z_]: 揺らぎの量   [___w]: 模様をずらす値。粒ごとに変え、時間で進める
    float4 BoneWeight : BONEWEIGHT;
};

//--------------------------------------------------------------
//! エフェクトの、頂点ステージからピクセルステージへ渡す頂点データ
//! @detail effectVS.hlsl の頂点ステージで生成された頂点データが、ラスタライザで補間されて effectPS.hlsl で読み出されます。
//!         宣言の本体は両ファイルで完全に一致させてください。
//--------------------------------------------------------------
struct EFFECT_PS_IN
{
    float4 Position : SV_POSITION;    //!< クリップ空間の位置
    float4 Diffuse  : COLOR0;         //!< エフェクトの色。a は濃さ
    float2 TexCoord : TEXCOORD0;      //!< テクスチャ座標
    float3 Params   : TEXCOORD1;      //!< EFFECT_VS_IN の Normal の xyz
    float4 Params2  : TEXCOORD2;      //!< EFFECT_VS_IN の BoneWeight
};

//----------------------------------------------------------------------------
//! エフェクトの頂点をクリップ空間へ変換し、描画設定をそのままピクセルステージへ渡す
//! @param  [in] In エフェクトの頂点
//! @return クリップ空間の位置と、テクスチャ座標・色・描画設定
//! @detail 行列は WorldBuffer (b0)、ViewBuffer (b1)、ProjectionBuffer (b2) から読み出します。C++ 側の対応は system/renderer.cpp で書き込まれる Matrix4x4 です。
//----------------------------------------------------------------------------
EFFECT_PS_IN main(in EFFECT_VS_IN In)
{
    EFFECT_PS_IN Out;
    matrix wvp = mul(World, View);
    wvp = mul(wvp, Projection);
    Out.Position = mul(float4(In.Position.xyz, 1.0f), wvp);
    Out.Diffuse = In.Diffuse;
    Out.TexCoord = In.TexCoord;
    Out.Params = In.Normal.xyz;
    Out.Params2 = In.BoneWeight;
    return Out;
}
