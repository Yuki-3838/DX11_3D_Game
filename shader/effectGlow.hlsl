// エフェクトの光をにじませる全画面パス(EffectGlow から使う)。
//
// エフェクトは描くときに「にじむ光」を別の画像へも書き出している(effectPS.hlsl の SV_Target1)。
// それを半分・4分の1…と縮めながらぼかし(PSDownsample)、小さい方から順に拡大して重ね(PSUpsample)、
// 最後に画面へ足す。縮めた画像ほど広くにじむので、重ねると「芯は強く、裾は広く」光って見える。
//
// ぼかし方は Dual Kawase(縮小5点・拡大8点)。少ない読み込みで広く滑らかにぼける。

Texture2D<float4> g_Source : register(t5);
SamplerState g_LinearClamp : register(s3);

cbuffer EffectGlowParams : register(b11)
{
    float2 SourceTexel;  // 読む画像の1ピクセルの大きさ(UV)
    float2 TargetSize;   // 書く先の大きさ(ピクセル)
    float Intensity;     // 書くときに掛ける倍率
    float3 Padding;
};

struct FULLSCREEN_OUT
{
    float4 Position : SV_POSITION;
};

// 頂点バッファを使わない、画面を覆う大きな三角形。
FULLSCREEN_OUT VSFullscreen(uint vertexId : SV_VertexID)
{
    const float2 corner = float2((vertexId << 1) & 2, vertexId & 2);
    FULLSCREEN_OUT Out;
    Out.Position = float4(corner * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    return Out;
}

float3 Fetch(float2 uv)
{
    return g_Source.SampleLevel(g_LinearClamp, uv, 0.0f).rgb;
}

float4 PSDownsample(FULLSCREEN_OUT In) : SV_Target
{
    const float2 uv = In.Position.xy / TargetSize;
    const float2 o = SourceTexel;
    float3 sum = Fetch(uv) * 4.0f;
    sum += Fetch(uv + float2(-o.x, -o.y));
    sum += Fetch(uv + float2( o.x, -o.y));
    sum += Fetch(uv + float2(-o.x,  o.y));
    sum += Fetch(uv + float2( o.x,  o.y));
    return float4(sum * (Intensity / 8.0f), 0.0f);
}

float4 PSUpsample(FULLSCREEN_OUT In) : SV_Target
{
    const float2 uv = In.Position.xy / TargetSize;
    const float2 o = SourceTexel;
    float3 sum = 0.0f;
    sum += Fetch(uv + float2(-2.0f * o.x, 0.0f));
    sum += Fetch(uv + float2( 2.0f * o.x, 0.0f));
    sum += Fetch(uv + float2(0.0f, -2.0f * o.y));
    sum += Fetch(uv + float2(0.0f,  2.0f * o.y));
    sum += Fetch(uv + float2(-o.x, -o.y)) * 2.0f;
    sum += Fetch(uv + float2( o.x, -o.y)) * 2.0f;
    sum += Fetch(uv + float2(-o.x,  o.y)) * 2.0f;
    sum += Fetch(uv + float2( o.x,  o.y)) * 2.0f;
    float3 color = sum * (Intensity / 12.0f);
    // 画面へ足す最後の段だけ: 強い光は飽和させる。そのまま足すと広い範囲が真っ白に飛ぶ。
    if (Padding.x > 0.5f)
        color = 1.0f - exp(-color);
    return float4(color, 0.0f);
}
