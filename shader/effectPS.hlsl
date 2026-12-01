// エフェクト用のピクセルシェーダー。
//
// 出力は「乗算済みアルファ」にしている(合成は ONE / INV_SRC_ALPHA)。
//   rgb = 色 × 濃さ、a = 濃さ × (1 - 加算の度合い)
// a を 0 にすれば加算合成(背景を消さずに光を足す)、そのままなら半透明合成(背景を隠す)になる。
// こうすると「光る火花」と「光らない煙」を同じ描画1回で、混ぜて描ける。
//
// 2枚目の出力(SV_Target1)は「にじむ光」用。EffectGlow がこれをぼかして画面へ足す。
// 光るものだけをここへ書くので、明るい床や空はにじまない。
//
// テクスチャは白黒の濃さだけを持つ(EffectTextures が読み込み時に 明るさ×アルファ へ変換している)。
// 色は頂点色で付ける。同じ煙の画像を、土煙(茶)にも爆煙(黒)にも使えるようにするため。
#include "common.hlsl"

struct EFFECT_PS_IN
{
    float4 Position : SV_POSITION;
    float4 Diffuse  : COLOR0;
    float2 TexCoord : TEXCOORD0;
    float3 Params   : TEXCOORD1;
    float4 Params2  : TEXCOORD2;
};

struct EFFECT_PS_OUT
{
    float4 Color : SV_Target0;
    float4 Glow  : SV_Target1;
};

Texture2DArray g_EffectTextures : register(t0);
SamplerState   g_SamplerState   : register(s0);

// --- 模様(値ノイズ) ---
// 揺らぎとちぎれに使う、なめらかなまだら模様。画像を増やさずに済むよう計算で作る。
float Hash(float2 p)
{
    p = frac(p * float2(123.34f, 456.21f));
    p += dot(p, p + 45.32f);
    return frac(p.x * p.y);
}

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

// 大きなまだらに細かいまだらを重ねる(0〜1)。
float Fbm(float2 p)
{
    return ValueNoise(p) * 0.55f +
        ValueNoise(p * 2.03f + 7.1f) * 0.30f +
        ValueNoise(p * 4.07f + 3.7f) * 0.15f;
}

EFFECT_PS_OUT main(in EFFECT_PS_IN In)
{
    const float glowAmount = In.Params2.x;
    const float erode = saturate(In.Params2.y);
    const float distort = In.Params2.z;
    const float phase = In.Params2.w;

    // 揺らぎ: 画像を読む位置を、流れるまだら模様でずらす。炎が揺らめき、煙がうねって見える。
    float2 uv = In.TexCoord;
    if (distort > 0.0f)
    {
        const float2 q = In.TexCoord * 2.6f + float2(phase * 0.37f, -phase * 1.15f);
        const float2 offset = float2(Fbm(q), Fbm(q + 19.7f)) - 0.5f;
        uv += offset * (distort * 2.0f);
    }

    float mask = 1.0f;
    if (In.Params.x >= -0.5f)
        mask = g_EffectTextures.Sample(g_SamplerState, float3(uv, floor(In.Params.x + 0.5f))).r;

    // ちぎれ: 一様に薄くするのではなく、まだら模様に沿って薄い所から欠けていく。
    // 残った所の濃さは保つので、煙や炎が「ちぎれて散る」ように消える。
    if (erode > 0.0f)
    {
        const float n = Fbm(In.TexCoord * 3.3f + float2(phase * 0.21f + 31.0f, phase * 0.13f));
        const float threshold = erode * (0.35f + 0.95f * n);
        mask = saturate((mask - threshold) / max(0.18f, 1.0f - threshold));
    }

    const float additive = saturate(In.Params.y);
    // 白熱: 濃いところほど白へ寄せる。炎や火花の芯が白く、縁が色付きに見える。
    const float heat = saturate(In.Params.z * mask * mask);
    const float3 rgb = lerp(In.Diffuse.rgb, float3(1.0f, 1.0f, 1.0f), heat);

    const float alpha = saturate(In.Diffuse.a * mask);

    EFFECT_PS_OUT Out;
    Out.Color = float4(rgb * alpha, alpha * (1.0f - additive));
    // 白熱した芯ほど強くにじませる。色は白へ寄せる前の色を使い、にじみは橙・金色に保つ
    // (白へ寄せた色でにじませると、明るい床の上では白い塊になった)。
    Out.Glow = float4(In.Diffuse.rgb * alpha * glowAmount * (1.0f + heat), 0.0f);
    return Out;
}
