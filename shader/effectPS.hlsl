//----------------------------------------------------------------------------
//! @file   effectPS.hlsl
//! @brief  エフェクトのピクセルステージで、乗算済みアルファの色と、にじませる光の色を出力する
//! @detail 色は乗算済みアルファ (rgb = 色 × 濃さ、a = 濃さ × (1 - 加算の度合い)) で、合成は ONE / INV_SRC_ALPHA です。
//!         a を 0 にすると背景を残して光を足す加算合成、a を残すと背景を隠す半透明合成になり、光る火花と光らない煙を同じ描画1回で描けます。
//!         テクスチャは白黒の濃さだけを持ち、色は頂点色で付けるため、同じ煙の画像を土煙 (茶) にも爆煙 (黒) にも使えます。
//----------------------------------------------------------------------------
#include "common.hlsl"

//--------------------------------------------------------------
//! エフェクトの、頂点ステージからピクセルステージへ渡す頂点データ
//! @detail この宣言は effectVS.hlsl の EFFECT_PS_IN の複製で、各メンバーはラスタライザで補間された値です。
//!         宣言の本体は effectVS.hlsl と完全に一致させてください。
//--------------------------------------------------------------
struct EFFECT_PS_IN
{
    float4 Position : SV_POSITION;    //!< ラスタライズ後のピクセル座標
    float4 Diffuse  : COLOR0;         //!< 補間された色。a は濃さ
    float2 TexCoord : TEXCOORD0;      //!< 補間されたテクスチャ座標

    //! [x__]: テクスチャ配列の番号。負ならテクスチャなし   [_y_]: 加算の度合い。1 で加算、0 で半透明   [__z]: 濃いところを白に近づける量
    float3 Params   : TEXCOORD1;

    //! [x___]: にじむ光の強さ   [_y__]: ちぎれ具合   [__z_]: 揺らぎの量   [___w]: 模様をずらす値
    float4 Params2  : TEXCOORD2;
};

//--------------------------------------------------------------
//! エフェクトのピクセルステージの出力
//--------------------------------------------------------------
struct EFFECT_PS_OUT
{
    float4 Color : SV_Target0;    //!< 乗算済みアルファの色
    float4 Glow  : SV_Target1;    //!< [xyz_]: にじませる光の色   [___w]: 未使用
};

//============================================================================
//! @name テクスチャリソース
//============================================================================
//!@{

//! [t0]: エフェクトの濃さを r に持つ白黒のテクスチャ配列。main で Sample を使い、ミップマップを線形補間で読み出す
Texture2DArray g_EffectTextures : register(t0);

//!@}
//============================================================================
//! @name サンプラー
//============================================================================
//!@{

SamplerState   g_SamplerState   : register(s0);    //!< [s0]: 異方性フィルタ、繰り返し

//!@}

//----------------------------------------------------------------------------
//! 2次元の座標から擬似乱数を作る
//! @param  [in] p 格子点の座標
//! @return 擬似乱数 (0〜1)
//----------------------------------------------------------------------------
float Hash(float2 p)
{
    p = frac(p * float2(123.34f, 456.21f));
    p += dot(p, p + 45.32f);
    return frac(p.x * p.y);
}

//----------------------------------------------------------------------------
//! 周囲4つの格子点の擬似乱数を滑らかに補間した値ノイズを求める
//! @param  [in] p 模様の座標。格子の間隔は 1
//! @return ノイズの値 (0〜1)
//! @detail 補間の重みには 3f^2 - 2f^3 (smoothstep と同じ曲線) を使い、格子の境目で模様の傾きが急に変わらないようにします。
//----------------------------------------------------------------------------
float ValueNoise(float2 p)
{
    const float2 i = floor(p);
    const float2 f = frac(p);
    const float2 u = f * f * (3.0f - 2.0f * f);
    const float a = Hash(i);
    const float b = Hash(i + float2(1.0f, 0.0f));
    const float c = Hash(i + float2(0.0f, 1.0f));
    const float d = Hash(i + float2(1.0f, 1.0f));
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

//----------------------------------------------------------------------------
//! 大きなまだら模様に細かいまだら模様を重ねた、揺らぎとちぎれ用の模様を求める
//! @param  [in] p 模様の座標
//! @return 模様の値 (0〜1)
//! @detail 周波数を約2倍、約4倍にした値ノイズを、重み 0.55、0.30、0.15 で足します。画像を増やさずに済むよう、模様は計算で作ります。
//----------------------------------------------------------------------------
float Fbm(float2 p)
{
    return ValueNoise(p) * 0.55f +
        ValueNoise(p * 2.03f + 7.1f) * 0.30f +
        ValueNoise(p * 4.07f + 3.7f) * 0.15f;
}

//----------------------------------------------------------------------------
//! エフェクトの濃さに揺らぎ・ちぎれ・白熱を加え、乗算済みアルファの色とにじませる光の色を出力する
//! @param  [in] In ラスタライザで補間されたエフェクトの頂点データ
//! @return Color は乗算済みアルファの色、Glow はにじませる光の色
//----------------------------------------------------------------------------
EFFECT_PS_OUT main(in EFFECT_PS_IN In)
{
    const float glowAmount = In.Params2.x;
    const float erode = saturate(In.Params2.y);
    const float distort = In.Params2.z;
    const float phase = In.Params2.w;

    // 揺らぎ。画像を読み出す位置を時間で流れるまだら模様でずらし、炎の揺らめきや煙のうねりを表す
    float2 uv = In.TexCoord;
    if (distort > 0.0f)
    {
        const float2 q = In.TexCoord * 2.6f + float2(phase * 0.37f, -phase * 1.15f);
        const float2 offset = float2(Fbm(q), Fbm(q + 19.7f)) - 0.5f;
        uv += offset * (distort * 2.0f);
    }

    // テクスチャ配列の番号が負のときはテクスチャを使わず、全面を濃さ 1 にする。番号は補間の誤差を除くため四捨五入する
    float mask = 1.0f;
    if (In.Params.x >= -0.5f)
        mask = g_EffectTextures.Sample(g_SamplerState, float3(uv, floor(In.Params.x + 0.5f))).r;

    // ちぎれ。一様に薄くするのではなく、まだら模様に沿って薄い所から欠けさせる
    // 残った所の濃さは保つため、煙や炎がちぎれて散るように消える
    if (erode > 0.0f)
    {
        const float n = Fbm(In.TexCoord * 3.3f + float2(phase * 0.21f + 31.0f, phase * 0.13f));
        const float threshold = erode * (0.35f + 0.95f * n);
        mask = saturate((mask - threshold) / max(0.18f, 1.0f - threshold));
    }

    const float additive = saturate(In.Params.y);
    // 白熱。濃いところほど白に近づけ、炎や火花の芯を白く、縁を色付きに見せる
    const float heat = saturate(In.Params.z * mask * mask);
    const float3 rgb = lerp(In.Diffuse.rgb, float3(1.0f, 1.0f, 1.0f), heat);

    const float alpha = saturate(In.Diffuse.a * mask);

    EFFECT_PS_OUT Out;
    Out.Color = float4(rgb * alpha, alpha * (1.0f - additive));
    // 白熱した芯ほど強くにじませる。にじみの色は白に近づける前の色を使い、橙や金色に保つ
    // 白に近づけた色でにじませると、明るい床の上では白い塊に見える
    Out.Glow = float4(In.Diffuse.rgb * alpha * glowAmount * (1.0f + heat), 0.0f);
    return Out;
}
