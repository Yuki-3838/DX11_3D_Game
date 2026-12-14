//----------------------------------------------------------------------------
//! @file   roarDistortion.hlsl
//! @brief  竜の咆哮の間、画面を歪ませて声の圧を見せる全画面パスの頂点ステージとピクセルステージ
//! @detail 次の6つを1回の描画で重ねます。
//!           1. 衝撃波: 口の画面上の位置から広がる輪の帯で、背景を外へ押し出して屈折させる。輪の縁は色ごとにずらす
//!           2. 空気の震え: 画面全体を細かく揺らし、空気が震えている様子を出す
//!           3. 色収差と放射状のぶれ: 口から離れるほど、赤と青を外と内へずらし、口へ向かう向きにぼかす。外周ほど強い
//!           4. 白い風切り: 衝撃波の輪と同じ半径に、押し縮められた空気の白い輪をかすれた輪郭で重ねる (ベイパーコーンと同じ見え方)
//!           5. 集中線: 吠えている間、画面の外周に口から放射する白い線を入れ続け、風圧が吹き続けているように見せる
//!           6. 周辺の暗さ: 画面の縁を暗くし、視界が狭まって押される感じを出す
//!         吠えた瞬間に背景を白く飛ばしてキャラクターを黒い影にする演出 (インパクトフレーム) も試したが、白黒が反転して見えるのは要らないと判断して外した。
//!         C++ 側は system/RoarScreenDistortion.h です。
//----------------------------------------------------------------------------

//============================================================================
//! @name テクスチャリソース
//============================================================================
//!@{

//! [t6]: 歪ませる前の画面の色
Texture2D<float4> g_Scene : register(t6);

//!@}
//============================================================================
//! @name サンプラー
//============================================================================
//!@{

SamplerState g_LinearClamp : register(s4);    //!< [s4]: 線形、クランプ。画面の外は端の色を使う

//!@}
//============================================================================
//! @name 定数バッファー
//============================================================================
//!@{

//! 同時に描く衝撃波の輪の数。system/RoarScreenDistortion.h の MAX_WAVES と合わせる
#define MAX_WAVES 4

//! [b12]: system/RoarScreenDistortion.h の RoarScreenDistortion::Params の値が書き込まれる定数バッファー
cbuffer RoarDistortionParams : register(b12)
{
    float2 Center;       //!< 口の画面上の位置 (UV)
    float2 Texel;        //!< 画面の1ピクセルの UV の大きさ
    float Aspect;        //!< 画面の幅 ÷ 高さ
    float Intensity;     //!< 声の圧の強さ (0〜1)。色収差・放射状のぶれ・空気の震え・周辺の暗さに掛ける
    float Time;          //!< 吠え始めてからの秒数。空気の震えと集中線の模様を動かす
    float Lines;         //!< 集中線の強さ (0〜1)

    //! 衝撃波の輪。[x___]: 半径 (画面の高さを1とする)   [_y__]: 帯の幅   [__z_]: 押し出す量 (画面の高さを1とする)   [___w]: 白い風切りの濃さ
    float4 Waves[MAX_WAVES];
};

//!@}

//============================================================================
//! @name 見た目の調整値
//============================================================================
//!@{

//! 色収差の最大のずれ (口から画面の高さ1つ分離れた所で、中心からの距離に掛ける割合)
static const float CHROMA_SCALE = 0.022f;

//! 放射状のぶれの最大の長さ (口からの距離に掛ける割合)
static const float RADIAL_BLUR_SCALE = 0.018f;

//! 集中線が出ている間、外周の放射状のぶれを何倍まで強めるか
static const float LINES_BLUR_BOOST = 1.6f;

//! 空気の震えの最大のずれ (画面の高さを1とする)
static const float TREMOR_AMOUNT = 0.0014f;

//! 周辺を暗くする量の最大
static const float VIGNETTE_AMOUNT = 0.38f;

//! 放射状のぶれで読み出す数
static const int BLUR_TAPS = 8;

//! 白い風切り・集中線・縁の光の色。わずかに青みのある白
static const float3 AIR_WHITE = float3(0.94f, 0.97f, 1.0f);

//! 集中線の不透明度の最大
static const float LINES_OPACITY = 0.55f;

//! 集中線を口のまわりの何本に分けるか (口から見た向き1周あたりの模様の細かさ)
static const float LINES_DENSITY = 95.0f;

//! 集中線を描き換える速さ (1秒の回数)。アニメの集中線のように、コマごとに線の位置を入れ替える
static const float LINES_FLICKER_HZ = 20.0f;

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
//! 縦横比を合わせた向き (画面の高さを1とする) を UV のずれへ直す
//! @param  [in] offset 縦横比を合わせた向きのずれ
//! @return UV のずれ
//----------------------------------------------------------------------------
float2 ToUv(float2 offset)
{
    return offset * float2(1.0f / Aspect, 1.0f);
}

//----------------------------------------------------------------------------
//! 2次元の位置から 0〜1 の乱数を作る
//! @param  [in] p 位置
//! @return 乱数 (0〜1)
//----------------------------------------------------------------------------
float Hash21(float2 p)
{
    p = frac(p * float2(123.34f, 456.21f));
    p += dot(p, p + 45.32f);
    return frac(p.x * p.y);
}

//----------------------------------------------------------------------------
//! 格子点の乱数をなめらかにつないだノイズ
//! @param  [in] p 位置
//! @return ノイズ (0〜1)
//----------------------------------------------------------------------------
float ValueNoise(float2 p)
{
    const float2 i = floor(p);
    const float2 f = frac(p);
    const float2 u = f * f * (3.0f - 2.0f * f);
    const float a = Hash21(i);
    const float b = Hash21(i + float2(1.0f, 0.0f));
    const float c = Hash21(i + float2(0.0f, 1.0f));
    const float d = Hash21(i + float2(1.0f, 1.0f));
    return lerp(lerp(a, b, u.x), lerp(c, d, u.x), u.y);
}

//----------------------------------------------------------------------------
//! 細かさの違うノイズを3段重ねたもの。かすれた輪郭に使う
//! @param  [in] p 位置
//! @return ノイズ (0〜1)
//----------------------------------------------------------------------------
float Fbm(float2 p)
{
    return ValueNoise(p) * 0.55f +
        ValueNoise(p * 2.03f + 17.1f) * 0.30f +
        ValueNoise(p * 4.01f + 31.7f) * 0.15f;
}

//----------------------------------------------------------------------------
//! 咆哮の歪みを掛けた画面の色を求める
//! @param  [in] In 描画先の1ピクセル
//! @return 歪ませた色
//----------------------------------------------------------------------------
float4 PSRoar(FULLSCREEN_OUT In) : SV_Target
{
    const float2 uv = In.Position.xy * Texel;
    // 口からの向きと距離。縦横比を合わせ、画面の高さを1とする
    const float2 fromCenter = (uv - Center) * float2(Aspect, 1.0f);
    const float distance = length(fromCenter);
    const float2 outward = distance > 1e-4f ? fromCenter / distance : float2(0.0f, 0.0f);
    // 画面の中心からの距離。外周ほど 1 に近い
    const float2 fromScreenCenter = (uv - 0.5f) * float2(Aspect, 1.0f);
    const float screenEdge = length(fromScreenCenter);
    // 集中線とぶれの強化を入れる外周
    const float periphery = smoothstep(0.42f, 0.95f, screenEdge);

    // 1. 衝撃波。帯の内側半分は外から、外側半分は内から色を読み、帯の中の景色を押し縮めて見せる
    //    色ごとに押し出す量を変え、輪の縁に赤と青の筋を出す
    float3 push = 0.0f;    // 赤・緑・青ごとの、外へ押し出す量
    float vapor = 0.0f;    // 白い風切りの濃さ
    [unroll]
    for (int i = 0; i < MAX_WAVES; ++i)
    {
        const float4 wave = Waves[i];
        if (wave.z <= 0.0f)
            continue;
        const float x = (distance - wave.x) / wave.y;    // 帯の中心で 0、縁で ±1
        const float band = exp(-x * x * 3.0f);
        const float shape = -x * band;                   // 内側で外向き、外側で内向き
        push += wave.z * float3(shape * 1.25f, shape, shape * 0.75f);

        // 4. 白い風切り。帯の外側寄り (押し縮められた空気の先頭) に白い輪を置く
        //    口から見た向きでノイズを引き、輪の半径をぎざぎざに揺らし、ところどころかすれさせる
        //    向きはノイズの空間の円の上の位置として渡す。角度で渡すと、角度が一周する所で模様が切れる
        const float seed = (float)i * 7.31f;
        const float ragged = ValueNoise(outward * 5.0f + seed) - 0.5f;
        const float front = x - 0.35f - ragged * 1.3f;
        const float ring = exp(-front * front * 5.0f);
        const float wisps = smoothstep(0.30f, 0.78f, Fbm(outward * 13.0f + seed + float2(distance * 4.0f, Time * 0.7f)));
        // 輪の内側へ、通り過ぎた空気の筋を短く引く
        const float streak = smoothstep(0.58f, 0.92f, ValueNoise(outward * 70.0f + seed * 3.0f)) *
            saturate(1.0f - abs(x + 0.6f) * 1.4f);
        vapor += wave.w * (ring * (0.35f + 0.65f * wisps) + streak * 0.45f);
    }

    // 2. 空気の震え。2方向の波を重ね、時間で流して細かく揺らす。口から離れるほど大きくする
    const float2 tremor = float2(
        sin(uv.y * 47.0f + Time * 53.0f) + sin(uv.y * 23.0f - Time * 31.0f) * 0.6f,
        cos(uv.x * 41.0f - Time * 47.0f) + cos(uv.x * 19.0f + Time * 29.0f) * 0.6f) *
        (TREMOR_AMOUNT * Intensity * saturate(0.35f + distance));

    // 3. 色収差と放射状のぶれ。口からの距離に比例して大きくし、口の周りは崩さない
    //    集中線が出ている間は、外周のぶれを強め、風が吹き抜け続けているように見せる
    const float chroma = CHROMA_SCALE * Intensity * distance;
    const float blur = RADIAL_BLUR_SCALE * Intensity * distance * (1.0f + LINES_BLUR_BOOST * Lines * periphery);

    float3 color = 0.0f;
    [unroll]
    for (int k = 0; k < BLUR_TAPS; ++k)
    {
        // 口へ向かってぼかす。手前の読み出しほど重くし、元の形を残す
        const float t = (float)k / (float)(BLUR_TAPS - 1);
        const float weight = 1.0f - 0.6f * t;
        const float pull = blur * t;
        const float2 baseOffset = tremor - outward * pull;
        // 赤は外、青は内からずらして読む。衝撃波の押し出しも色ごとに引く
        const float2 uvR = uv + ToUv(baseOffset - outward * (push.r - chroma));
        const float2 uvG = uv + ToUv(baseOffset - outward * push.g);
        const float2 uvB = uv + ToUv(baseOffset - outward * (push.b + chroma));
        color.r += g_Scene.SampleLevel(g_LinearClamp, uvR, 0.0f).r * weight;
        color.g += g_Scene.SampleLevel(g_LinearClamp, uvG, 0.0f).g * weight;
        color.b += g_Scene.SampleLevel(g_LinearClamp, uvB, 0.0f).b * weight;
    }
    // 重みの合計 (1 - 0.6t を t = 0〜1 の8点で足したもの)
    color /= (float)BLUR_TAPS - 0.6f * (float)BLUR_TAPS * 0.5f;

    // 白い風切りを重ねる
    color = lerp(color, AIR_WHITE, saturate(vapor) * 0.85f);

    // 5. 集中線。口から見た向きだけで決まる模様なので、口から放射する線になる。コマごとに線の位置を入れ替えてちらつかせる
    if (Lines > 0.0f)
    {
        const float frame = floor(Time * LINES_FLICKER_HZ);
        const float2 lineSeed = float2(frame * 3.7f, frame * 1.9f);
        const float pattern = ValueNoise(outward * LINES_DENSITY + lineSeed);
        // 線ごとに長さを変える。外周の内側の端が線ごとにばらつき、そろった枠に見えない
        const float reach = ValueNoise(outward * (LINES_DENSITY * 0.5f) + lineSeed + 11.0f);
        const float inner = smoothstep(0.30f + 0.45f * reach, 0.95f + 0.2f * reach, screenEdge);
        const float speedLine = smoothstep(0.70f, 0.93f, pattern) * inner;
        color = lerp(color, AIR_WHITE, saturate(speedLine * Lines * LINES_OPACITY));
    }

    // 6. 周辺の暗さ。画面の縁ほど暗くし、少し赤黒く寄せる
    const float edge = smoothstep(0.35f, 1.05f, screenEdge);
    const float darken = VIGNETTE_AMOUNT * Intensity * edge;
    color *= 1.0f - darken * float3(0.85f, 1.0f, 1.0f);

    // アルファは書き込み先の元の値を残す
    return float4(color, g_Scene.SampleLevel(g_LinearClamp, uv, 0.0f).a);
}
