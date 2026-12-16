//----------------------------------------------------------------------------
//! @file   common.hlsl
//! @brief  各シェーダーで共有する定数バッファー、頂点の入出力の構造体、影と陰影の計算関数
//! @detail 行列は転置して書き込まれ、行ベクトル規約 (mul(位置, 行列)) で掛けます。
//!         影は、ライトから見た深度のシャドウマップを比較サンプラーで読み出し、3x3 の PCF でぼかして求めます。
//----------------------------------------------------------------------------

//============================================================================
//! @name 定数バッファー
//============================================================================
//!@{

//! [b0]: system/renderer.cpp の Renderer::SetWorldMatrix で、転置した Matrix4x4 が書き込まれる定数バッファー
cbuffer WorldBuffer : register(b0)
{
    matrix World;    //!< ローカル座標からワールド座標への変換行列
}

//! [b1]: system/renderer.cpp の Renderer::SetViewMatrix で、転置した Matrix4x4 が書き込まれる定数バッファー
cbuffer ViewBuffer : register(b1)
{
    matrix View;    //!< ワールド座標からビュー座標への変換行列
}

//! [b2]: system/renderer.cpp の Renderer::SetProjectionMatrix で、転置した Matrix4x4 が書き込まれる定数バッファー
cbuffer ProjectionBuffer : register(b2)
{
    matrix Projection;    //!< ビュー座標からクリップ空間への射影行列
}

//--------------------------------------------------------------
//! マテリアルの色と、テクスチャを読み出すかどうかの設定
//! @detail メンバーの型と並び順は system/renderer.h の MATERIAL と一致させてください。
//--------------------------------------------------------------
struct MATERIAL
{
    float4 Ambient;        //!< 環境光に掛ける色
    float4 Diffuse;        //!< 拡散反射の色。a は不透明度
    float4 Specular;       //!< (未使用) C++ 側と並びを揃える宣言
    float4 Emission;       //!< 光源に関係なく足す自己発光の色
    float Shininess;       //!< (未使用) C++ 側と並びを揃える宣言
    bool TextureEnable;    //!< true でテクスチャの色を掛ける
    float2 Dummy;          //!< (未使用) MATERIAL::Dummy に対応
};

//! [b3]: system/renderer.cpp の Renderer::SetMaterial と system/CMaterial.h で、MATERIAL の値が書き込まれる定数バッファー
cbuffer MaterialBuffer : register(b3)
{
    MATERIAL Material;
}

//--------------------------------------------------------------
//! 平行光源の向きと色
//! @detail メンバーの型と並び順は system/renderer.h の LIGHT と一致させてください。
//--------------------------------------------------------------
struct LIGHT
{
    bool Enable;          //!< (未使用) LIGHT::Enable に対応
    bool3 Dummy;          //!< (未使用) LIGHT::Dummy に対応
    float4 Direction;     //!< [xyz_]: 光の進む向き   [___w]: 未使用
    float4 Diffuse;       //!< 拡散反射に掛ける光の色と強さ
    float4 Ambient;       //!< 環境光の色と強さ
};

//! [b4]: system/renderer.cpp の Renderer::SetLight で、LIGHT の値が書き込まれる定数バッファー
cbuffer LightBuffer : register(b4)
{
    LIGHT Light;
};

#define MAX_BONE 800    //!< system/renderer.h の MAX_BONE と同じ値

//! [b5]: system/BoneCombMatrix.cpp で、system/renderer.h の CBBoneCombMatrix の値が書き込まれる定数バッファー
cbuffer BoneMatrixBuffer : register(b5)
{
    matrix BoneMatrix[MAX_BONE];    //!< ボーンごとの変換行列。転置済み
}

//! [b6]: system/LineDrawer.cpp の LINEWIDTHCBUFFER の値が書き込まれる定数バッファー。ジオメトリステージで読み出す
cbuffer LINEWIDTH : register(b6)
{
    float LineWidth;    //!< 線の太さ。0.1 以下は NDC の幅
    float3 PADDING;     //!< (未使用) width[1]〜width[3] に対応
};

//! [b7]: system/renderer.cpp の SHADOWPARAM の値が書き込まれる定数バッファー
cbuffer ShadowBuffer : register(b7)
{
    matrix LightViewProjection;    //!< ワールド座標からライトのクリップ空間への行列

    //! [x___]: シャドウマップ1テクセルの UV の大きさ (PCF の読み出し間隔)   [_y__]: 1 で影を有効、0 で無効   [__z_]: 影を調べる位置を法線の向きへずらす量 (ワールド単位。シャドウマップ1テクセルより少し大きい値)   [___w]: 未使用
    float4 ShadowParams;
};

//! [b8]: system/renderer.cpp の Renderer::SetCharacterTint で、Vector4 の値が書き込まれる定数バッファー
//! メッシュのマテリアルはサブセットごとに書き込まれ、描画前にマテリアルを差し替える方法では上書きされるため、キャラクターの一時的な色変化 (被弾フラッシュなど) はこの定数バッファーで設定する
cbuffer TintBuffer : register(b8)
{
    //! [xyz_]: 加算する色   [___w]: 加算の強さ。0 で無効
    float4 CharacterTint;
};

//!@}
//============================================================================
//! @name テクスチャリソース
//============================================================================
//!@{

//! [t1]: ライトから見た深度 (0〜1) のシャドウマップ。SampleCmpLevelZero で、ミップレベル 0 の深度と比較して読み出す
Texture2D g_ShadowMap : register(t1);

//!@}
//============================================================================
//! @name サンプラー
//============================================================================
//!@{

//! [s1]: 深度の比較サンプラー。隣り合う 4 テクセルの比較結果が線形補間されるため、影の輪郭の段差が目立たない
SamplerComparisonState g_ShadowSampler : register(s1);

//!@}

//--------------------------------------------------------------
//! スキニングを行わないメッシュの頂点の入力
//--------------------------------------------------------------
struct VS_IN
{
    float4 Position     : POSITION0;    //!< ローカル座標の位置
    float4 Normal       : NORMAL0;      //!< ローカル座標の法線
    float4 Diffuse      : COLOR0;       //!< 頂点色
    float2 TexCoord     : TEXCOORD0;    //!< テクスチャ座標
};

//--------------------------------------------------------------
//! スキニングを行うメッシュの頂点の入力
//--------------------------------------------------------------
struct VSONESKIN_IN
{
    float4 Position     : POSITION0;    //!< ローカル座標の位置
    float4 Normal       : NORMAL0;      //!< ローカル座標の法線
    float4 Diffuse      : COLOR0;       //!< 頂点色
    float2 TexCoord     : TEXCOORD0;    //!< テクスチャ座標
    int4   BoneIndex    : BONEINDEX;    //!< 影響するボーンの番号
    float4 BoneWeight   : BONEWEIGHT;   //!< BoneIndex と同じ順の重み
};

//--------------------------------------------------------------
//! スキニングを行わないメッシュの、頂点ステージからピクセルステージへ渡す頂点データ
//--------------------------------------------------------------
struct PS_IN
{
    float4 Position     : SV_POSITION;  //!< クリップ空間の位置
    float4 Diffuse      : COLOR0;       //!< テクスチャに掛ける色
    float2 TexCoord     : TEXCOORD0;    //!< テクスチャ座標

    //! ライト空間の同次座標 (除算前)。頂点単位で影を計算すると、床のような大きな三角形で影の形が乱れるため、影の判定はピクセル単位で行う
    float4 ShadowCoord  : TEXCOORD1;
};

//--------------------------------------------------------------
//! キャラクター (スキンメッシュ) の、頂点ステージからピクセルステージへ渡す頂点データ
//! @detail 光の当たり方を、影が無いときの明るさ (Diffuse) と、影に入ったときに失われる明るさ (ShadowLoss) に分けて渡します。
//!         光の裏側の面は ShadowLoss が 0 で、シャドウマップの結果が反映されません (CalcCharacterLight を参照)。
//!         名前が Back で始まる値は、翼の膜のように1枚の面でできた部分を裏から見たときに使います (CalcBackFaceLight を参照)。
//--------------------------------------------------------------
struct SKIN_PS_IN
{
    float4 Position        : SV_POSITION;  //!< クリップ空間の位置
    float4 Diffuse         : COLOR0;       //!< 影が無いときの色
    float4 ShadowLoss      : COLOR1;       //!< 影で失われる色。a は 0
    float2 TexCoord        : TEXCOORD0;    //!< テクスチャ座標
    float4 ShadowCoord     : TEXCOORD1;    //!< ライト空間の同次座標
    float3 BackDiffuse     : COLOR2;       //!< 裏から見たときの Diffuse
    float3 BackShadowLoss  : COLOR3;       //!< 裏から見たときの ShadowLoss
    float4 BackShadowCoord : TEXCOORD2;    //!< 裏から見たときの ShadowCoord
};

//----------------------------------------------------------------------------
//! ワールド座標をライト空間の同次座標へ変換する
//! @param  [in] worldPosition ワールド座標の位置。w は 1
//! @return 除算前のライト空間の座標
//----------------------------------------------------------------------------
float4 CalcShadowCoord(float4 worldPosition)
{
    return mul(worldPosition, LightViewProjection);
}

//----------------------------------------------------------------------------
//! 影を調べる位置を面の法線の向きへずらしてから、ライト空間の同次座標へ変換する (ノーマルオフセット)
//! @param  [in] worldPosition ワールド座標の位置。w は 1
//! @param  [in] worldNormal   正規化済みのワールド空間の法線
//! @return 除算前のライト空間の座標
//! @detail 自分自身へ落ちる影は、光に対して斜めの面ほど深度の比較が際どくなり、細かい縞 (シャドウアクネ) が出ます。
//!         面から ShadowParams.z だけ離した位置で調べると、この縞が出ません。
//----------------------------------------------------------------------------
float4 CalcShadowCoordOffset(float4 worldPosition, float3 worldNormal)
{
    return CalcShadowCoord(worldPosition + float4(worldNormal * ShadowParams.z, 0.0f));
}

//----------------------------------------------------------------------------
//! 光が届いている割合を求める
//! @param  [in] shadowCoord CalcShadowCoord で求めた、除算前のライト空間の座標
//! @return 光が届いている割合 (0〜1)。1 で影なし、0 で完全に影の中
//! @detail 3x3 の PCF (Percentage Closer Filtering) で、影の輪郭をぼかします。
//----------------------------------------------------------------------------
float CalcShadowVisibility(float4 shadowCoord)
{
    // 影を使わない場面では、シャドウマップの内容に関係なく影なしとして扱う
    if (ShadowParams.y < 0.5f)
        return 1.0f;

    // w が 0 以下の位置はライトの裏側にあり影を落とさないため、射影除算の前に除く
    if (shadowCoord.w <= 0.0f)
        return 1.0f;
    float3 projected = shadowCoord.xyz / shadowCoord.w;

    // クリップ空間 (-1〜1) をテクスチャ座標 (0〜1) へ変換する。テクスチャ座標は Y が下向きのため符号を反転する
    float2 shadowUv = float2(projected.x * 0.5f + 0.5f, -projected.y * 0.5f + 0.5f);

    // シャドウマップの範囲外には遮蔽の情報が無いため、影なしとして扱う
    if (shadowUv.x < 0.0f || shadowUv.x > 1.0f ||
        shadowUv.y < 0.0f || shadowUv.y > 1.0f ||
        projected.z > 1.0f)
    {
        return 1.0f;
    }

    // 周囲 3x3 テクセルの位置で SampleCmpLevelZero による比較を行い、結果を平均して影の輪郭をぼかす
    const float texelSize = ShadowParams.x;
    float lit = 0.0f;    // 9か所の比較結果の合計。1か所あたり 0〜1
    [unroll]
    for (int y = -1; y <= 1; ++y)
    {
        [unroll]
        for (int x = -1; x <= 1; ++x)
        {
            float2 offset = float2(x, y) * texelSize;
            lit += g_ShadowMap.SampleCmpLevelZero(
                g_ShadowSampler, shadowUv + offset, projected.z);
        }
    }
    return lit / 9.0f;
}

//----------------------------------------------------------------------------
//! 影による減光の係数を求める。床などの影を受ける面で色に掛ける
//! @param  [in] shadowCoord CalcShadowCoord で求めた、除算前のライト空間の座標
//! @return 減光の係数 (0.45〜1)。1 で影なし、小さいほど濃い影
//----------------------------------------------------------------------------
float CalcShadowFactor(float4 shadowCoord)
{
    // 完全な黒にすると影の中の形が見えなくなるため、完全な影の中でも明るさを 0.45 残す
    return lerp(0.45f, 1.0f, CalcShadowVisibility(shadowCoord));
}

//============================================================================
//! @name キャラクターの陰影の定数
//============================================================================
//!@{

//! 光が当たる面が影に入ったときの明るさ (半ランバートの値)。0.25 では、真上を向いた面は影の中で約 45% の明るさになり、床の影 (CalcShadowFactor) と濃さが揃う
//! 明暗の境目と同じ 0.5 にすると、光が強く明るい面が白く飽和して、背中のとげが胴体へ落とす影などが見分けられない
static const float CHARACTER_SHADOW_LEVEL = 0.25f;

//! 光の裏側の面を、影の中と同じ程度まで暗くする割合。0.5 で半分の明るさ
static const float CHARACTER_BACK_SIDE_SHADE = 0.5f;

//! 明暗の境目の両側で、影の濃さへ切り替える幅。光の向きと法線の内積で測る
static const float CHARACTER_TERMINATOR_BLEND = 0.25f;

//!@}

//----------------------------------------------------------------------------
//! キャラクターの面の明るさ (半ランバート) と、影に入ったときに失われる明るさを求める
//! @param  [in] worldNormal 正規化済みのワールド空間の法線
//! @return [x_]: 影が無いときの明るさ   [_y]: 影に入ったときに失われる明るさ
//! @detail 光の裏側の面は自分自身の影の中にあるのと同じなので、シャドウマップを使わず計算だけで暗くします。
//!         裏側をシャドウマップで判定すると、明暗の境目で判定が際どくなって縞が出ます。
//!         境目では両側とも半ランバートの 0.5 のままにし、境目から離れるほど影の濃さへ近づけます。
//!         これにより、光の当たる面が影に入ったときの暗さと裏側の面の暗さが同じ程度になり、影の中の面と裏側の面で明るさが逆転しません。
//----------------------------------------------------------------------------
float2 CalcCharacterLight(float3 worldNormal)
{
    // 正の値は光の当たる面、負の値は光の裏側の面
    const float cosLight = -dot(normalize(Light.Direction.xyz), worldNormal);
    const float halfLambert = saturate(cosLight * 0.5f + 0.5f);

    // 影を使わない場面 (タイトルなど) では、影で失われる明るさを 0 にして半ランバートの明るさだけを返す
    if (ShadowParams.y < 0.5f)
        return float2(halfLambert, 0.0f);

    // 光の裏側の面。境目から離れるほど、CHARACTER_BACK_SIDE_SHADE の割合まで暗くする
    if (cosLight <= 0.0f)
    {
        const float fade = smoothstep(0.0f, CHARACTER_TERMINATOR_BLEND, -cosLight);
        return float2(halfLambert * lerp(1.0f, CHARACTER_BACK_SIDE_SHADE, fade), 0.0f);
    }

    // 光の当たる面。境目の近くは深度の比較が際どく縞が出るため、境目に近いほど影で失われる明るさを小さくする
    const float weight = smoothstep(0.0f, CHARACTER_TERMINATOR_BLEND, cosLight);
    return float2(halfLambert, max(halfLambert - CHARACTER_SHADOW_LEVEL, 0.0f) * weight);
}

//----------------------------------------------------------------------------
//! キャラクターの面を裏から見たときの照明の色と、影を調べる位置を求める
//! @param  [in]  frontColor      表から見たときの、影が無いときの色。環境光などの光の向きによらない明るさも含む
//! @param  [in]  baseColor       平行光源の明るさに掛ける面の色
//! @param  [in]  frontLight      表の面の半ランバートの明るさ。CalcCharacterLight の x
//! @param  [in]  worldNormal     正規化済みのワールド空間の表の面の法線
//! @param  [in]  worldPosition   ワールド座標の位置。w は 1
//! @param  [out] backColor       裏から見たときの、影が無いときの色
//! @param  [out] backShadowLoss  裏から見たときの、影で失われる色
//! @param  [out] backShadowCoord 裏から見たときの、除算前のライト空間の座標
//! @detail 頂点の法線は表の面の向きしか持たないため、裏の面の明るさは法線を反転して求めます。
//!         表の面の色をそのまま使うと、日の当たる膜を下から見ても上面と同じ明るさになり、光の向きと合いません。
//----------------------------------------------------------------------------
void CalcBackFaceLight(
    float3 frontColor, float3 baseColor, float frontLight, float3 worldNormal, float4 worldPosition,
    out float3 backColor, out float3 backShadowLoss, out float4 backShadowCoord)
{
    const float2 backLight = CalcCharacterLight(-worldNormal);
    // 環境光などの明るさは表と裏で同じため、平行光源の明るさの差だけを足す
    backColor = frontColor + baseColor * Light.Diffuse.rgb * (backLight.x - frontLight);
    backShadowLoss = baseColor * Light.Diffuse.rgb * backLight.y;
    // 影を調べる位置は見えている側へずらす。表の側へずらすと、膜そのものの影が裏の面に落ちる
    backShadowCoord = CalcShadowCoordOffset(worldPosition, -worldNormal);
}

//----------------------------------------------------------------------------
//! 3x3 行列の逆行列を、余因子行列を行列式で割って求める
//! @param  [in] m 逆行列を求める行列
//! @return m の逆行列。行列式の絶対値が 1e-6 未満の場合は逆行列が無いものとしてゼロ行列
//----------------------------------------------------------------------------
float3x3 Inverse3x3(float3x3 m)
{
    float a = m[0].x, b = m[0].y, c = m[0].z;
    float d = m[1].x, e = m[1].y, f = m[1].z;
    float g = m[2].x, h = m[2].y, i = m[2].z;

    // 第1行の余因子。行列式の計算と、逆行列の第1列の両方に使う
    float A = e * i - f * h;
    float B = f * g - d * i;
    float C = d * h - e * g;

    float det = a * A + b * B + c * C;
    if (abs(det) < 1e-6)
    {
        float3x3 zeroMatrix = float3x3(0.0f, 0.0f, 0.0f,
                              0.0f, 0.0f, 0.0f,
                              0.0f, 0.0f, 0.0f);
        return zeroMatrix;
    }

    float invDet = 1.0 / det;

    return float3x3(
         A, c * h - b * i, b * f - c * e,
         B, a * i - c * g, c * d - a * f,
         C, b * g - a * h, a * e - b * d
    ) * invDet;
}