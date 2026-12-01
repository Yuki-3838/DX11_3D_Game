//----------------------------------------------------------------------------
//! @file   effectGlow.hlsl
//! @brief  エフェクトの光の画像を縮小と拡大でぼかし、画面へ足す全画面パスの頂点ステージとピクセルステージ
//! @detail ぼかし方は Dual Kawase で、縮小では5点、拡大では8点を読み出し、少ない読み出しで広く滑らかにぼかします。
//!         縮小した画像ほど広くぼけるため、小さい画像から順に拡大して重ねると、中心は強く周囲は広く光って見えます。
//----------------------------------------------------------------------------

//============================================================================
//! @name テクスチャリソース
//============================================================================
//!@{

//! [t5]: ぼかす光の画像。Fetch で SampleLevel を使い、ミップレベル 0 を線形補間で読み出す
Texture2D<float4> g_Source : register(t5);

//!@}
//============================================================================
//! @name サンプラー
//============================================================================
//!@{

SamplerState g_LinearClamp : register(s3);    //!< [s3]: 線形補間、クランプ

//!@}
//============================================================================
//! @name 定数バッファー
//============================================================================
//!@{

//! [b11]: system/EffectGlow.h の EffectGlow::Params の値が書き込まれる定数バッファー
cbuffer EffectGlowParams : register(b11)
{
    float2 SourceTexel;    //!< 読み出す画像の1ピクセルの UV の大きさ
    float2 TargetSize;     //!< 書き込み先の大きさ (ピクセル)
    float Intensity;       //!< 書き込む値に掛ける倍率
    float3 Padding;        //!< [x__]: 1 で画面へ足す最後の段   [_yz]: 未使用
};

//!@}

//--------------------------------------------------------------
//! 全画面の三角形の、頂点ステージからピクセルステージへ渡す頂点データ
//--------------------------------------------------------------
struct FULLSCREEN_OUT
{
    float4 Position : SV_POSITION;    //!< ピクセルステージではピクセル座標
};

//----------------------------------------------------------------------------
//! 頂点番号から、画面全体を覆う大きな三角形の頂点を作る
//! @param  [in] vertexId SV_VertexID (0〜2)
//! @return クリップ空間の位置
//! @detail 頂点バッファーを使わず、3頂点だけで画面全体を覆います。
//----------------------------------------------------------------------------
FULLSCREEN_OUT VSFullscreen(uint vertexId : SV_VertexID)
{
    // 頂点番号 0、1、2 を (0, 0)、(2, 0)、(0, 2) に対応させる
    const float2 corner = float2((vertexId << 1) & 2, vertexId & 2);
    FULLSCREEN_OUT Out;
    Out.Position = float4(corner * float2(2.0f, -2.0f) + float2(-1.0f, 1.0f), 0.0f, 1.0f);
    return Out;
}

//----------------------------------------------------------------------------
//! 光の画像の色を読み出す
//! @param  [in] uv テクスチャ座標
//! @return 光の色
//! @detail SampleLevel でミップレベル 0 に固定し、線形補間で読み出します。
//----------------------------------------------------------------------------
float3 Fetch(float2 uv)
{
    return g_Source.SampleLevel(g_LinearClamp, uv, 0.0f).rgb;
}

//----------------------------------------------------------------------------
//! 光の画像を縮小しながら、中心と斜めの4点の計5点でぼかす
//! @param  [in] In 全画面の三角形のピクセル
//! @return [xyz_]: ぼかした光の色   [___w]: 未使用
//! @detail 中心に重み 4、斜めの1ピクセル先の4点に重み 1 を付けて平均し、Intensity を掛けます。
//----------------------------------------------------------------------------
float4 PSDownsample(FULLSCREEN_OUT In) : SV_Target
{
    const float2 uv = In.Position.xy / TargetSize;
    const float2 o = SourceTexel;    // 読み出す画像の1ピクセル分のずらし量
    float3 sum = Fetch(uv) * 4.0f;
    sum += Fetch(uv + float2(-o.x, -o.y));
    sum += Fetch(uv + float2( o.x, -o.y));
    sum += Fetch(uv + float2(-o.x,  o.y));
    sum += Fetch(uv + float2( o.x,  o.y));
    return float4(sum * (Intensity / 8.0f), 0.0f);
}

//----------------------------------------------------------------------------
//! 光の画像を拡大しながら、周囲の8点でぼかす
//! @param  [in] In 全画面の三角形のピクセル
//! @return [xyz_]: ぼかした光の色   [___w]: 未使用
//! @detail 上下左右の2ピクセル先に重み 1、斜めの1ピクセル先に重み 2 を付けて平均し、Intensity を掛けます。
//----------------------------------------------------------------------------
float4 PSUpsample(FULLSCREEN_OUT In) : SV_Target
{
    const float2 uv = In.Position.xy / TargetSize;
    const float2 o = SourceTexel;    // 読み出す画像の1ピクセル分のずらし量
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
    // 画面へ足す最後の段だけ、1 - exp(-x) で強い光を 1 未満に収める。そのまま足すと、広い範囲が白く飽和する
    if (Padding.x > 0.5f)
        color = 1.0f - exp(-color);
    return float4(color, 0.0f);
}
