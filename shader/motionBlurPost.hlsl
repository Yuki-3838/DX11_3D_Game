//----------------------------------------------------------------------------
//! @file   motionBlurPost.hlsl
//! @brief  速度バッファーをもとに、キャラクターのモーションブラーを画面へ掛ける全画面パスの頂点ステージとピクセルステージ
//! @detail 輪郭の外の背景にも色をにじませるには、自分まで届く速さのピクセルが近くにあるかを知る必要があります。全ピクセルで広い範囲を探すと負荷が大きいため、
//!         画面をタイルに分け、タイルごとの最大の速度 (PSTileMax) と周囲のタイルを含めた最大の速度 (PSNeighborMax) を先に求め、その方向に沿って色を集めます (PSReconstruct)。
//!         ブラーの上限はタイル2枚分のため、周囲2タイルまで調べれば、届くピクセルを見落としません。
//----------------------------------------------------------------------------
#include "motionBlurCommon.hlsli"

//============================================================================
//! @name テクスチャリソース
//============================================================================
//!@{

//! [t2]: 速度バッファー。Load で補間せずに読み出す
//! [xy__]: ブラーの片側の長さ (ピクセル)   [__z_]: カメラからの深度   [___w]: 未使用
Texture2D<float4> g_Velocity : register(t2);

//! [t3]: タイルごとの最大の速度 (ピクセル)。PSNeighborMax と PSReconstruct で、Load で補間せずに読み出す
Texture2D<float2> g_TileVelocity : register(t3);

//! [t4]: ブラーを掛ける前の画面の色。中心は Load、周りは SampleLevel のミップレベル 0 で線形補間して読み出す
Texture2D<float4> g_Scene : register(t4);

//!@}
//============================================================================
//! @name サンプラー
//============================================================================
//!@{

//! [s2]: 線形補間、クランプ。最も近いピクセルだけを読むと動きの方向に櫛の歯のような段差が出るため、ピクセルの間も補間する
SamplerState g_LinearClamp : register(s2);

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
//! タイルの中で最も速いピクセルの速度を求める
//! @param  [in] In 描画先の1ピクセル。描画先の1ピクセルがタイル1つに対応する
//! @return タイルの中で最も速い速度 (ピクセル)
//! @detail TileSize は MotionBlurParams (b10) から読み出します。C++ 側の対応は system/MotionBlur.cpp の MotionBlurParams です。
//----------------------------------------------------------------------------
float2 PSTileMax(FULLSCREEN_OUT In) : SV_Target
{
    const int2 origin = int2(In.Position.xy) * TileSize;
    float2 fastest = float2(0.0f, 0.0f);
    float fastestSpeed = 0.0f;    // fastest の長さの2乗
    [loop]
    for (int y = 0; y < TileSize; ++y)
    {
        [loop]
        for (int x = 0; x < TileSize; ++x)
        {
            // 範囲外の Load は 0 を返すため、端のタイルでも範囲を確かめない
            const float2 velocity = g_Velocity.Load(int3(origin + int2(x, y), 0)).xy;
            // 平方根を省くため、長さの2乗で比べる
            const float speed = dot(velocity, velocity);
            if (speed > fastestSpeed)
            {
                fastestSpeed = speed;
                fastest = velocity;
            }
        }
    }
    return fastest;
}

//----------------------------------------------------------------------------
//! 周囲 5x5 タイルの中で最も速い速度を求める
//! @param  [in] In 描画先の1ピクセル。描画先の1ピクセルがタイル1つに対応する
//! @return 周囲のタイルを含めて最も速い速度 (ピクセル)
//! @detail ブラーの片側の長さの上限はタイル2枚分のため、上下左右2タイルまで調べます。
//----------------------------------------------------------------------------
float2 PSNeighborMax(FULLSCREEN_OUT In) : SV_Target
{
    const int2 tile = int2(In.Position.xy);
    float2 fastest = float2(0.0f, 0.0f);
    float fastestSpeed = 0.0f;    // fastest の長さの2乗
    for (int y = -2; y <= 2; ++y)
    {
        for (int x = -2; x <= 2; ++x)
        {
            const float2 velocity = g_TileVelocity.Load(int3(tile + int2(x, y), 0));
            // 平方根を省くため、長さの2乗で比べる
            const float speed = dot(velocity, velocity);
            if (speed > fastestSpeed)
            {
                fastestSpeed = speed;
                fastest = velocity;
            }
        }
    }
    return fastest;
}

//============================================================================
//! @name 色を集める処理の定数
//============================================================================
//!@{

//! 色を集める点の数。少ないと細い剣の筋が点線に見える
static const int SAMPLE_COUNT = 25;

//! 前後関係を判定するときの深度の幅 (ワールド単位)。差がこれより小さい深度は同じ面として扱う
static const float SOFT_DEPTH = 3.0f;

//!@}

//----------------------------------------------------------------------------
//! 色を集める点の位置をピクセルごとにずらす乱数を求める
//! @param  [in] pixel ピクセル座標
//! @return 乱数 (0〜1)
//! @detail 全ピクセルで同じ位置に点を置くと、筋状の模様が見えます。
//!         係数は Interleaved Gradient Noise (Jorge Jimenez、SIGGRAPH 2014 "Next Generation Post Processing in Call of Duty: Advanced Warfare") の値です。
//----------------------------------------------------------------------------
float InterleavedGradientNoise(float2 pixel)
{
    return frac(52.9829189f * frac(dot(pixel, float2(0.06711056f, 0.00583715f))));
}

//----------------------------------------------------------------------------
//! 片側の長さが speed のブラーが、中心から distance 離れた場所を覆う割合を求める
//! @param  [in] distance 中心からの距離 (ピクセル)
//! @param  [in] speed    ブラーの片側の長さ (ピクセル)
//! @return 覆う割合。距離で積分すると 1
//! @detail speed で割り、動きの全時間のうちその場所を覆っている時間の割合にします。
//----------------------------------------------------------------------------
float BlurCoverage(float distance, float speed)
{
    // ほとんど動いていないピクセルは、中心の色の重みとして別に扱うため 0 を返す
    if (speed <= 1.0f)
        return 0.0f;
    return saturate(1.0f - distance / speed) / speed;
}

//----------------------------------------------------------------------------
//! タイルの最大の速度の方向に沿って周りの色を集め、ブラーを掛けた色を求める
//! @param  [in] In 画面の1ピクセル
//! @return [xyz_]: ブラーを掛けた色   [___w]: 元の色の a
//! @detail DebugView、MaxBlurRadius、TileSize、ViewportSize は MotionBlurParams (b10) から読み出します。C++ 側の対応は system/MotionBlur.cpp の MotionBlurParams です。
//----------------------------------------------------------------------------
float4 PSReconstruct(FULLSCREEN_OUT In) : SV_Target
{
    const int2 pixel = int2(In.Position.xy);
    const float4 center = g_Scene.Load(int3(pixel, 0));
    const float3 self = g_Velocity.Load(int3(pixel, 0)).xyz;

    if (DebugView != 0)
    {
        // 調整用の表示。速度を色で表示する (赤が横、緑が縦)
        const float2 shown = abs(self.xy) / MaxBlurRadius;
        return float4(lerp(center.rgb * 0.25f, float3(shown, 0.0f), saturate(length(shown) * 4.0f)), 1.0f);
    }

    const uint2 tile = uint2(pixel) / uint(TileSize);
    const float2 direction = g_TileVelocity.Load(int3(tile, 0));
    const float reach = length(direction);
    // 近くに動いているものが無いピクセルは元の色を返す。画面の大半はここで処理を終える
    if (reach < 0.5f)
        return center;

    // direction の前後 reach ピクセルの範囲に SAMPLE_COUNT 点を置いて色を集める
    const float selfSpeed = length(self.xy);
    const float noise = InterleavedGradientNoise(In.Position.xy);
    // 点の間隔 (ピクセル)
    const float spacing = 2.0f * reach / SAMPLE_COUNT;
    const int2 lastPixel = int2(ViewportSize) - 1;

    float3 collected = float3(0.0f, 0.0f, 0.0f);
    float collectedWeight = 0.0f;
    for (int i = 0; i < SAMPLE_COUNT; ++i)
    {
        // -1〜1。direction の向きの位置
        const float t = (i + noise) / SAMPLE_COUNT * 2.0f - 1.0f;
        const float2 samplePosition = In.Position.xy + direction * t;
        const int2 samplePixel = clamp(int2(samplePosition), int2(0, 0), lastPixel);
        const float3 other = g_Velocity.Load(int3(samplePixel, 0)).xyz;
        const float distance = abs(t) * reach;

        // other が手前にある場合、other のブラーがこのピクセルまで届いていれば other の色が重なる
        const float otherInFront = saturate(1.0f + (self.z - other.z) / SOFT_DEPTH);
        // other が奥にある場合、このピクセル自身がブラーで薄くなり、後ろの other の色が透けて見える
        const float otherBehind = saturate(1.0f + (other.z - self.z) / SOFT_DEPTH);
        // 同じ面では両方が 1 になる。足すと輪郭の内側だけ2倍に数えられ、輪郭の内外で濃さに段差が出るため、大きいほうを使う
        const float weight = spacing * max(
            otherInFront * BlurCoverage(distance, length(other.xy)),
            otherBehind * BlurCoverage(distance, selfSpeed));

        collected += g_Scene.SampleLevel(g_LinearClamp, samplePosition / ViewportSize, 0.0f).rgb * weight;
        collectedWeight += weight;
    }

    // 周りの色で覆われていない残りの割合には、元の色を使う
    const float centerWeight = max(1.0f - collectedWeight, 0.0f);
    const float3 result = (collected + center.rgb * centerWeight) /
        max(collectedWeight + centerWeight, 0.0001f);
    return float4(result, center.a);
}
