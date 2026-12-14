//----------------------------------------------------------------------------
//! @file   droolPS.hlsl
//! @brief  よだれの糸としずくのピクセルステージ。濡れて透けた細い管と玉に見えるよう光を当てる
//! @detail 板は平らですが、ピクセルごとに円柱 (糸) や球 (しずく) の面の向きを求めて光を当てるため、立体に見えます。
//!         よだれは透明に近い液体なので、真ん中は透かし、次の3つではっきり見せます。
//!         - 縁: 面がカメラから外れるほど濃くする (フレネル)。細い糸の輪郭が浮いて見える
//!         - 照り返し: 平行光源の鋭い照り返しと、周りの景色の映り込み。映り込みは光の向きによらず、
//!           糸には縦に1本の光の筋、しずくには左上に光の点として乗る。濡れた物はどこから見てもどこかが光るため
//!         - 色: 透けた体は明るくせず、後ろの景色を少し暗くする程度にする。白く明るい体は濁った鼻水に見えるため
//!         合成は乗算済みアルファ (ONE / INV_SRC_ALPHA) で、照り返しは背景を隠さずに足します。
//----------------------------------------------------------------------------
#include "common.hlsl"

//--------------------------------------------------------------
//! よだれの、頂点ステージからピクセルステージへ渡す頂点データ
//! @detail 宣言の本体は droolVS.hlsl と完全に一致させてください。
//--------------------------------------------------------------
struct DROOL_PS_IN
{
    float4 Position : SV_POSITION;    //!< ラスタライズ後のピクセル座標
    float4 Diffuse  : COLOR0;         //!< よだれの色。a は濃さ
    float2 TexCoord : TEXCOORD0;      //!< 帯または玉の中の位置
    float3 WorldPos : TEXCOORD1;      //!< ワールドの位置
    float3 Axis     : TEXCOORD2;      //!< 帯の横向き、または玉ではカメラの右向き
    float4 Camera   : TEXCOORD3;      //!< [xyz_] カメラの位置   [___w] 0 で帯、1 で玉
};

//--------------------------------------------------------------
//! よだれのピクセルステージの出力
//--------------------------------------------------------------
struct DROOL_PS_OUT
{
    float4 Color : SV_Target0;    //!< 乗算済みアルファの色
    float4 Glow  : SV_Target1;    //!< にじむ光。よだれは光らないため書き込まない (合成の設定で書き込みを止める)
};

//----------------------------------------------------------------------------
//! よだれの面の向きを求めて光を当て、乗算済みアルファの色を出力する
//! @param  [in] In ラスタライザで補間された頂点データ
//! @return 乗算済みアルファの色
//----------------------------------------------------------------------------
DROOL_PS_OUT main(in DROOL_PS_IN In)
{
    const float3 toCamera = normalize(In.Camera.xyz - In.WorldPos);
    const float3 axis = normalize(In.Axis);
    float3 normal;
    float edge;          // 輪郭までの残り (0 で輪郭)。輪郭をなめらかにするのに使う
    float reflection;    // 周りの景色の映り込み
    // 画面での細さ。帯の幅が 2 ピクセル以下で 1、6 ピクセル以上で 0
    // 細い糸に細い光の筋を通すと、ピクセルに乗る所と乗らない所ができて点線に見えるため、筋を幅いっぱいに広げて薄くする
    const float widthPixels = 2.0f / max(fwidth(In.TexCoord.x), 1e-4f);
    const float thin = (In.Camera.w < 0.5f) ? saturate((6.0f - widthPixels) / 4.0f) : 0.0f;
    if (In.Camera.w < 0.5f)
    {
        // 糸。帯の横の位置 u から、円柱の断面の向きを求める
        const float u = clamp(In.TexCoord.x, -1.0f, 1.0f);
        const float3 front = normalize(toCamera - axis * dot(toCamera, axis));
        normal = axis * u + front * sqrt(saturate(1.0f - u * u));
        edge = 1.0f - abs(u);
        // 映り込み。真ん中より少し片側に、糸に沿った細い光の筋を通す
        // 太い筋を通すと白い紐に見えるため、糸の幅の1割ほどに絞る
        const float d = (u - 0.35f) / 0.16f;
        reflection = lerp(exp(-d * d) * 0.9f, 0.4f, thin);
    }
    else
    {
        // しずく。板の中の位置から、球の面の向きを求める。円の外は捨てる
        const float2 p = In.TexCoord;
        const float r2 = dot(p, p);
        if (r2 >= 1.0f)
            discard;
        const float3 up = normalize(cross(axis, toCamera));
        normal = axis * p.x + up * p.y + toCamera * sqrt(1.0f - r2);
        edge = 1.0f - sqrt(r2);
        // 映り込み。左上に小さな光の点を置く
        const float2 q = (p - float2(-0.35f, 0.4f)) / 0.22f;
        reflection = exp(-dot(q, q)) * 0.9f;
    }
    normal = normalize(normal);
    // 輪郭を1ピクセルほどでなめらかにする。細い糸がちらつかないようにする
    const float aa = saturate(edge / max(fwidth(edge) * 1.5f, 1e-4f));

    const float3 toLight = normalize(-Light.Direction.xyz);
    const float facing = saturate(dot(normal, toCamera));
    const float fresnel = pow(1.0f - facing, 3.0f);

    // 透けた体の色。透明な液体は後ろの景色を曲げて暗く映すため、明るい色を乗せず、縁が少し暗く見える程度にする
    // (白く明るい体は、濁った鼻水のように見える)
    const float wrap = saturate(dot(normal, toLight) * 0.5f + 0.5f);
    const float3 body = In.Diffuse.rgb * (0.22f + Light.Ambient.rgb * 0.6f + Light.Diffuse.rgb * wrap * 0.25f);

    // 照り返し。平行光源の鋭い点と、景色の映り込み
    const float3 halfLight = normalize(toLight + toCamera);
    const float specular = pow(saturate(dot(normal, halfLight)), 160.0f) * 1.4f * (1.0f - thin) + reflection;

    const float opacity = In.Diffuse.a * aa;
    // 真ん中はほとんど透かし、縁ほど濃くする。細い糸は縁と真ん中を分けて描けないため、平らな濃さにする
    const float alpha = opacity * lerp(0.2f + 0.6f * fresnel, 0.4f, thin);
    const float3 shine = float3(1.0f, 1.0f, 0.97f) * specular * opacity;

    DROOL_PS_OUT Out;
    Out.Color = float4(body * alpha + shine, alpha);
    Out.Glow = float4(0.0f, 0.0f, 0.0f, 0.0f);
    return Out;
}
