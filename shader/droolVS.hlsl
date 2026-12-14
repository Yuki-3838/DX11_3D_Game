//----------------------------------------------------------------------------
//! @file   droolVS.hlsl
//! @brief  よだれの糸としずくの頂点ステージ。ワールドの位置と、面の向きを求めるための値をピクセルステージへ渡す
//! @detail 頂点の NORMAL と BONEWEIGHT は本来の意味では使わず、system/EnemyDrool.h が次の値を入れます。
//!         - NORMAL: 糸の帯なら帯を広げた横向き、玉ならカメラの右向き (ワールド)
//!         - BONEWEIGHT: [xyz_] カメラの位置 (ワールド)   [___w] 0 で糸の帯、1 で玉
//----------------------------------------------------------------------------
#include "common.hlsl"

//--------------------------------------------------------------
//! よだれの頂点の入力
//--------------------------------------------------------------
struct DROOL_VS_IN
{
    float4 Position   : POSITION0;    //!< 位置 (ワールド)。xyz だけを使う
    float4 Normal     : NORMAL0;      //!< 帯の横向き、または玉ではカメラの右向き
    float4 Diffuse    : COLOR0;       //!< よだれの色。a は濃さ
    float2 TexCoord   : TEXCOORD0;    //!< 帯なら x が横の位置 (-1〜1)、玉なら xy が板の中の位置 (-1〜1)
    int4   BoneIndex  : BONEINDEX;    //!< (未使用) 頂点の形式を揃える宣言
    float4 BoneWeight : BONEWEIGHT;   //!< [xyz_] カメラの位置   [___w] 0 で帯、1 で玉
};

//--------------------------------------------------------------
//! よだれの、頂点ステージからピクセルステージへ渡す頂点データ
//! @detail 宣言の本体は droolPS.hlsl と完全に一致させてください。
//--------------------------------------------------------------
struct DROOL_PS_IN
{
    float4 Position : SV_POSITION;    //!< クリップ空間の位置
    float4 Diffuse  : COLOR0;         //!< よだれの色。a は濃さ
    float2 TexCoord : TEXCOORD0;      //!< 帯または玉の中の位置
    float3 WorldPos : TEXCOORD1;      //!< ワールドの位置
    float3 Axis     : TEXCOORD2;      //!< 帯の横向き、または玉ではカメラの右向き
    float4 Camera   : TEXCOORD3;      //!< [xyz_] カメラの位置   [___w] 0 で帯、1 で玉
};

//----------------------------------------------------------------------------
//! よだれの頂点をクリップ空間へ変換する
//! @param  [in] In よだれの頂点
//! @return クリップ空間の位置と、面の向きを求めるための値
//----------------------------------------------------------------------------
DROOL_PS_IN main(in DROOL_VS_IN In)
{
    DROOL_PS_IN Out;
    const float4 world = mul(float4(In.Position.xyz, 1.0f), World);
    Out.Position = mul(mul(world, View), Projection);
    Out.Diffuse = In.Diffuse;
    Out.TexCoord = In.TexCoord;
    Out.WorldPos = world.xyz;
    Out.Axis = In.Normal.xyz;
    Out.Camera = In.BoneWeight;
    return Out;
}
