//----------------------------------------------------------------------------
//! @file   FlightBackdrop.h
//! @brief  竜が闘技場へ飛んでくる場面の背景（夕焼けの空と、後ろへ流れる雲）
//! @detail 雲は画像を使わず、中心が濃く縁が透明な円盤を重ねて作ります。空はカメラを中心にした球で、頂点の色だけでグラデーションを付けます。
//!         竜は動かさず、雲を後ろへ流します。遠くまで飛ばすと座標の値が大きくなるためで、雲を置き直すだけで飛び続けているように見せられます。
//----------------------------------------------------------------------------
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <vector>
#include <wrl/client.h>

#include "CIndexBuffer.h"
#include "CMaterial.h"
#include "CShader.h"
#include "CVertexBuffer.h"
#include "CommonTypes.h"
#include "renderer.h"

//============================================================================
//! 竜が闘技場へ飛んでくる場面の背景（夕焼けの空と、後ろへ流れる雲）
//! @detail 呼び出しの順番は次のとおりです。
//!         Initialize はシーンの初期化で1回呼びます。
//!         DrawSky は描画の最初に呼びます。闘技場の場面でも空として使います。
//!         Update は飛んでいる間、毎フレーム呼びます。
//!         PrepareClouds は飛んでいる間、雲を描く前に呼び、雲の頂点を作ります。
//!         DrawClouds は竜を描いた後に呼びます。
//============================================================================
class FlightBackdrop
{
public:
    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

    //  頂点とインデックスのバッファ、マテリアル、シェーダー、深度の状態を作り、空と太陽の頂点と雲の配置を作る
    void Initialize()
    {
        // 使わない四角形が描かれても見えないように、全頂点の不透明度を0で始める
        m_vertices.assign(MAX_QUADS * 4, VERTEX_3D{});
        for (auto& v : m_vertices)
        {
            v.Normal = Vector3(0.0f, 1.0f, 0.0f);
            v.TexCoord = Vector2(0.0f, 0.0f);
            v.Diffuse = Color(1.0f, 1.0f, 1.0f, 0.0f);
        }
        m_vertexBuffer.Create(m_vertices);

        // 四角形ごとに頂点 0、1、2 と 2、1、3 の2枚の三角形を作る
        std::vector<uint32_t> indices;
        indices.reserve(MAX_QUADS * 6);
        for (std::size_t i = 0; i < MAX_QUADS; ++i)
        {
            const uint32_t base = static_cast<uint32_t>(i * 4);
            indices.push_back(base + 0);
            indices.push_back(base + 1);
            indices.push_back(base + 2);
            indices.push_back(base + 2);
            indices.push_back(base + 1);
            indices.push_back(base + 3);
        }
        m_indexBuffer.Create(indices);

        // 頂点の色をそのまま出すため、拡散色を白にし、テクスチャを使わない
        MATERIAL material{};
        material.Ambient = Color(0.0f, 0.0f, 0.0f, 0.0f);
        material.Diffuse = Color(1.0f, 1.0f, 1.0f, 1.0f);
        material.Emission = Color(0.0f, 0.0f, 0.0f, 0.0f);
        material.Specular = Color(0.0f, 0.0f, 0.0f, 0.0f);
        material.Shiness = 0.0f;
        material.TextureEnable = FALSE;
        m_material.Create(material);

        m_shader.Create("shader/unlitTextureVS.hlsl", "shader/unlitTexturePS.hlsl");

        // 雲は深度を比べるが書き込まない。竜の向こう側の雲は体に隠れ、手前の雲は体に重なって見える
        D3D11_DEPTH_STENCIL_DESC depthDesc{};
        depthDesc.DepthEnable = TRUE;
        depthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        depthDesc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
        depthDesc.StencilEnable = FALSE;
        m_depthTestNoWrite.Reset();
        Renderer::GetDevice()->CreateDepthStencilState(&depthDesc, m_depthTestNoWrite.GetAddressOf());

        // 空と太陽は形が変わらないため最初に1回だけ作り、描くときにカメラの位置へ移す
        m_skyQuads = PushSun(PushSky(0));
        m_vertexBuffer.Modify(m_vertices);

        SpawnClouds();
        m_initialized = true;
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 更新
    //--------------------------------------------------------------
    //!@{

    //  雲を流した距離を進める
    //! @param [in] deltaSeconds 前のフレームからの経過時間（秒）。負の値は0として扱う
    //! @param [in] speed        竜が飛ぶ速さ（ワールドの単位/秒）。雲はこの速さで後ろ（-Z）へ流れる
    void Update(float deltaSeconds, float speed)
    {
        m_scroll += speed * std::max(deltaSeconds, 0.0f);
    }

    //  雲の頂点を作って頂点バッファへ書き込む
    //! @param  [in] viewMatrix     カメラへ向ける雲の向きを求めるためのビュー行列
    //! @param  [in] cameraPosition カメラの位置（ワールド座標）。雲を遠い順に並べるために使う
    //! @param  [in] rise           雲を持ち上げる量。下へ突っ込む場面で、雲海が下から迫ってくる様子に使う
    //! @detail Initialize の前に呼んだ場合は何もしません。
    void PrepareClouds(const Matrix4x4& viewMatrix, const Vector3& cameraPosition, float rise)
    {
        if (!m_initialized)
            return;
        const std::size_t quad = PushClouds(m_skyQuads, viewMatrix, cameraPosition, rise);
        m_cloudQuads = quad - m_skyQuads;

        // 薄すぎる雲は作らないため、雲の四角形の数はフレームごとに変わる。前のフレームより減った分の四角形を消す
        for (std::size_t i = quad; i < m_preparedQuads; ++i)
        {
            for (int k = 0; k < 4; ++k)
            {
                m_vertices[i * 4 + k].Position = Vector3(0.0f, 0.0f, 0.0f);
                m_vertices[i * 4 + k].Diffuse = Color(0.0f, 0.0f, 0.0f, 0.0f);
            }
        }
        m_preparedQuads = quad;
        m_vertexBuffer.Modify(m_vertices);
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 描画
    //--------------------------------------------------------------
    //!@{

    //  カメラを中心にした空の球と太陽を描画する
    //! @param  [in] cameraPosition カメラの位置（ワールド座標）
    //! @detail 深度を使わずに描くため、他の物より先に呼びます。
    void DrawSky(const Vector3& cameraPosition)
    {
        if (!m_initialized || m_skyQuads == 0)
            return;
        BeginDraw(Matrix4x4::CreateTranslation(cameraPosition));
        Renderer::SetDepthEnable(false);
        Renderer::GetDeviceContext()->DrawIndexed(static_cast<unsigned int>(m_skyQuads * 6), 0, 0);
        Renderer::SetDepthEnable(true);

        // Renderer::DisableCulling は引数が true で裏面カリングを有効にする。他の描画のために裏面カリングへ戻す
        Renderer::DisableCulling(true);
    }

    //  PrepareClouds で作った雲を描画する
    //! @detail 雲は深度を比べるだけなので、竜を描いた後に呼びます。
    void DrawClouds()
    {
        if (!m_initialized || m_cloudQuads == 0)
            return;
        BeginDraw(Matrix4x4::Identity);
        ID3D11DeviceContext* context = Renderer::GetDeviceContext();

        // 深度の状態を作れなかった場合は、深度を使わずに描く
        if (m_depthTestNoWrite)
            context->OMSetDepthStencilState(m_depthTestNoWrite.Get(), 0);
        else
            Renderer::SetDepthEnable(false);

        // 頂点バッファの先頭には空と太陽の四角形が並ぶため、その後ろから描く
        context->DrawIndexed(
            static_cast<unsigned int>(m_cloudQuads * 6),
            static_cast<unsigned int>(m_skyQuads * 6), 0);
        Renderer::SetDepthEnable(true);
        Renderer::DisableCulling(true);
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 雲の型
    //--------------------------------------------------------------
    //!@{

private:
    //--------------------------------------------------------------
    //! 雲を作る円盤1枚の配置と見た目
    //--------------------------------------------------------------
    struct Cloud
    {
        Vector3 position{};    //!< 流す前の位置（ワールド座標）。z は 0〜CLOUD_LOOP_LENGTH
        float radius = 100.0f; //!< 円盤の半径（ワールドの単位）
        float alpha = 0.5f;    //!< 円盤の中心の不透明度（0〜1）
        float light = 1.0f;    //!< 1で日の当たる明るい色、0で影の暗い色

        //! true は地面と平行に寝かせる（雲海）、false はカメラへ向ける（盛り上がった雲）
        bool flat = false;
    };

    //!@}
    //--------------------------------------------------------------
    //! @name 描画の準備
    //--------------------------------------------------------------
    //!@{

    //  空と雲で共通の描画の状態を設定する
    //! @param [in] world ワールド行列
    //! @detail 空の球は内側から見るため、裏面カリングを切ります。描いた後で呼び出し側が裏面カリングへ戻します。
    void BeginDraw(Matrix4x4 world)
    {
        m_material.SetDiffuse(Color(1.0f, 1.0f, 1.0f, 1.0f));
        m_material.Update();
        m_shader.SetGPU();
        m_material.SetGPU();
        m_vertexBuffer.SetGPU();
        m_indexBuffer.SetGPU();
        Renderer::SetWorldMatrix(&world);
        Renderer::GetDeviceContext()->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        Renderer::DisableCulling(false);
        Renderer::SetBlendState(BS_ALPHABLEND);
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 乱数
    //--------------------------------------------------------------
    //!@{

    //  0 以上 1 未満の乱数を返す
    //! @return 0 以上 1 未満の値
    //! @detail 起動のたびに同じ並びになる xorshift の乱数です。撮影で同じ描画結果を再現するために使います。
    float Random01()
    {
        m_random ^= m_random << 13;
        m_random ^= m_random >> 17;
        m_random ^= m_random << 5;
        return static_cast<float>(m_random & 0xFFFFFF) / static_cast<float>(0x1000000);
    }

    //  low 以上 high 未満の乱数を返す
    //! @param  [in] low  下限
    //! @param  [in] high 上限
    //! @return low 以上 high 未満の値
    float RandomRange(float low, float high) { return low + (high - low) * Random01(); }

    //!@}
    //--------------------------------------------------------------
    //! @name 雲の配置
    //--------------------------------------------------------------
    //!@{

    //  雲海、雲海から盛り上がる雲、竜の近くを流れる薄い雲を配置する
    void SpawnClouds()
    {
        m_clouds.clear();
        m_clouds.reserve(MAX_CLOUDS);

        // 低い位置に敷き詰める雲海。飛んでいる高さと速さの印象はこの雲の高さと流れで決まる
        for (int i = 0; i < 90; ++i)
        {
            Cloud cloud;
            cloud.position = Vector3(RandomRange(-1700.0f, 1700.0f), RandomRange(-320.0f, -280.0f), RandomRange(0.0f, CLOUD_LOOP_LENGTH));
            cloud.radius = RandomRange(170.0f, 360.0f);
            cloud.alpha = RandomRange(0.55f, 0.85f);
            cloud.light = RandomRange(0.55f, 0.95f);
            cloud.flat = true;
            m_clouds.push_back(cloud);
        }

        // 雲海から盛り上がる雲。1つの雲を5枚の円盤で縦に重ね、下を暗く上を明るくして立体に見せる
        for (int i = 0; i < 28; ++i)
        {
            const Vector3 base(RandomRange(-1300.0f, 1300.0f), -270.0f, RandomRange(0.0f, CLOUD_LOOP_LENGTH));
            for (int k = 0; k < 5; ++k)
            {
                const float height = static_cast<float>(k) / 4.0f;    // 雲の中の高さ（0 が下、1 が上）
                Cloud cloud;
                cloud.position = base + Vector3(
                    RandomRange(-90.0f, 90.0f),
                    height * RandomRange(80.0f, 170.0f),
                    RandomRange(-70.0f, 70.0f));
                cloud.radius = RandomRange(70.0f, 150.0f) * (1.0f - 0.35f * height);
                cloud.alpha = RandomRange(0.65f, 0.9f);
                cloud.light = 0.35f + 0.65f * height;
                m_clouds.push_back(cloud);
            }
        }

        // 竜のすぐ近くを流れる薄い雲。近くの物が速く流れて見えることで、飛ぶ速さが伝わる
        for (int i = 0; i < 22; ++i)
        {
            Cloud cloud;
            float x = RandomRange(-360.0f, 360.0f);

            // 竜の体に重なって隠さないように、竜のすぐ横には置かない
            x += x >= 0.0f ? 70.0f : -70.0f;
            cloud.position = Vector3(x, RandomRange(-110.0f, 90.0f), RandomRange(0.0f, CLOUD_LOOP_LENGTH));
            cloud.radius = RandomRange(35.0f, 80.0f);
            cloud.alpha = RandomRange(0.22f, 0.42f);
            cloud.light = RandomRange(0.75f, 1.0f);
            m_clouds.push_back(cloud);
        }
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 頂点の作成
    //--------------------------------------------------------------
    //!@{

    //  仰角ごとに色を決めた空の球の頂点を作る。球は内側から見る
    //! @param  [in] quad 書き込みを始める四角形の番号
    //! @return 書き込んだ次の四角形の番号
    std::size_t PushSky(std::size_t quad)
    {
        struct Band { float elevation; Color color; };

        // 地平線を一番明るくし、下は雲海の色へ、上は夜に近い青へつなぐ。仰角の単位はラジアン
        // 闘技場の壁が茶色のため、青空より夕焼けの方が次の場面となじむ
        static const Band bands[] = {
            { -1.57f, Color(0.42f, 0.34f, 0.40f, 1.0f) },
            { -0.35f, Color(0.70f, 0.54f, 0.50f, 1.0f) },
            { -0.03f, Color(1.00f, 0.78f, 0.52f, 1.0f) },
            {  0.14f, Color(0.98f, 0.66f, 0.46f, 1.0f) },
            {  0.40f, Color(0.66f, 0.48f, 0.56f, 1.0f) },
            {  0.85f, Color(0.27f, 0.28f, 0.48f, 1.0f) },
            {  1.57f, Color(0.11f, 0.14f, 0.32f, 1.0f) },
        };
        constexpr std::size_t BAND_COUNT = sizeof(bands) / sizeof(bands[0]);
        const auto pointOnSky = [&](float azimuth, float elevation)
        {
            const float flat = std::cos(elevation);
            return Vector3(
                std::cos(azimuth) * flat, std::sin(elevation), std::sin(azimuth) * flat) * SKY_RADIUS;
        };

        // 隣り合う2つの仰角の間を、方位角の方向に SKY_SEGMENTS 個の四角形で1周させる
        for (std::size_t band = 0; band + 1 < BAND_COUNT; ++band)
        {
            for (std::size_t s = 0; s < SKY_SEGMENTS; ++s)
            {
                const float a0 = TWO_PI * static_cast<float>(s) / static_cast<float>(SKY_SEGMENTS);
                const float a1 = TWO_PI * static_cast<float>(s + 1) / static_cast<float>(SKY_SEGMENTS);
                const std::size_t v = quad * 4;
                m_vertices[v + 0].Position = pointOnSky(a0, bands[band].elevation);
                m_vertices[v + 0].Diffuse = bands[band].color;
                m_vertices[v + 1].Position = pointOnSky(a1, bands[band].elevation);
                m_vertices[v + 1].Diffuse = bands[band].color;
                m_vertices[v + 2].Position = pointOnSky(a0, bands[band + 1].elevation);
                m_vertices[v + 2].Diffuse = bands[band + 1].color;
                m_vertices[v + 3].Position = pointOnSky(a1, bands[band + 1].elevation);
                m_vertices[v + 3].Diffuse = bands[band + 1].color;
                ++quad;
            }
        }
        return quad;
    }

    //  夕日の頂点を、光のにじみと太陽の本体の2枚の円盤で作る
    //! @param  [in] quad 書き込みを始める四角形の番号
    //! @return 書き込んだ次の四角形の番号
    std::size_t PushSun(std::size_t quad)
    {
        // 竜は +Z へ飛び、カメラはその進む先から -Z 側を見ている。
        // カメラが見る方向の地平線の少し上に日を置き、夕日を背に飛んでくる描画結果にする。
        // 闘技場の登場演出のカメラも同じ -Z 側を見るため、次の場面でも空の向きが揃う
        Vector3 direction(0.16f, 0.05f, -0.98f);
        direction.Normalize();
        Vector3 right = Vector3(0.0f, 1.0f, 0.0f).Cross(direction);
        right.Normalize();
        const Vector3 up = direction.Cross(right);
        const Vector3 center = direction * (SKY_RADIUS * 0.95f);
        quad = PushDisc(quad, center, 2600.0f, Color(1.0f, 0.72f, 0.42f, 0.55f), right, up);
        quad = PushDisc(quad, center, 420.0f, Color(1.0f, 0.95f, 0.78f, 0.95f), right, up);
        return quad;
    }

    //  流した位置の雲の頂点を、遠い順に作る
    //! @param  [in] quad           書き込みを始める四角形の番号
    //! @param  [in] viewMatrix     カメラへ向ける雲の向きを求めるためのビュー行列
    //! @param  [in] cameraPosition カメラの位置（ワールド座標）
    //! @param  [in] rise           雲を持ち上げる量
    //! @return 書き込んだ次の四角形の番号
    std::size_t PushClouds(
        std::size_t quad, const Matrix4x4& viewMatrix, const Vector3& cameraPosition, float rise)
    {
        // ビュー行列の1列目と2列目は、ワールド座標でのカメラの右と上の向き
        const Vector3 right(viewMatrix._11, viewMatrix._21, viewMatrix._31);
        const Vector3 up(viewMatrix._12, viewMatrix._22, viewMatrix._32);

        // 雲は半透明のため、遠いものから順に描く
        m_frameClouds.clear();
        for (const Cloud& cloud : m_clouds)
        {
            // 流した距離を CLOUD_LOOP_LENGTH で折り返し、範囲の後ろの端から出た雲を前の端へ置き直す
            float z = std::fmod(cloud.position.z - m_scroll, CLOUD_LOOP_LENGTH);
            if (z < 0.0f)
                z += CLOUD_LOOP_LENGTH;
            z += CLOUD_LOOP_START;
            const Vector3 position(cloud.position.x, cloud.position.y + rise, z);
            FrameCloud frame;
            frame.cloud = &cloud;
            frame.position = position;
            frame.distanceSquared = (position - cameraPosition).LengthSquared();

            // 範囲の端で置き直す瞬間が見えないように、両端で薄くする。遠い側は 900、カメラ側は 200 の距離で消える
            const float fromStart = (z - CLOUD_LOOP_START) / 900.0f;
            const float fromEnd = (CLOUD_LOOP_START + CLOUD_LOOP_LENGTH - z) / 200.0f;
            frame.fade = std::clamp(std::min(fromStart, fromEnd), 0.0f, 1.0f);
            m_frameClouds.push_back(frame);
        }
        std::sort(m_frameClouds.begin(), m_frameClouds.end(),
            [](const FrameCloud& a, const FrameCloud& b) { return a.distanceSquared > b.distanceSquared; });

        const Vector3 groundAxisA(1.0f, 0.0f, 0.0f);
        const Vector3 groundAxisB(0.0f, 0.0f, 1.0f);
        for (const FrameCloud& frame : m_frameClouds)
        {
            const Cloud& cloud = *frame.cloud;
            const float distance = std::sqrt(frame.distanceSquared);

            // カメラのすぐ前で大きな円盤が突然現れたり切れたりしないように、近づいたら薄くする
            const float nearFade = std::clamp((distance - cloud.radius * 0.6f) / 90.0f, 0.0f, 1.0f);
            const float alpha = cloud.alpha * frame.fade * nearFade;
            const float light = cloud.light;

            // 影の色 (0.56, 0.42, 0.48) と日の当たる色 (1.00, 0.86, 0.72) の間を light で補間する
            const Color color(
                0.56f + (1.00f - 0.56f) * light,
                0.42f + (0.86f - 0.42f) * light,
                0.48f + (0.72f - 0.48f) * light,
                alpha);
            quad = PushDisc(quad, frame.position, cloud.radius, color,
                cloud.flat ? groundAxisA : right, cloud.flat ? groundAxisB : up);
        }
        return quad;
    }

    //  中心が centerColor で、縁へ向かって透明になる円盤の頂点を作る
    //! @param  [in] quad        書き込みを始める四角形の番号
    //! @param  [in] center      円盤の中心（ワールド座標、または空の球の中心からの位置）
    //! @param  [in] radius      円盤の半径
    //! @param  [in] centerColor 中心の色。a は中心の不透明度
    //! @param  [in] axisA       円盤の面を張る1本目の軸（単位ベクトル）
    //! @param  [in] axisB       円盤の面を張る2本目の軸（単位ベクトル）
    //! @return 書き込んだ次の四角形の番号。四角形が足りない場合と、ほぼ透明な場合は quad のまま
    //! @detail 四角形の頂点0と1を中心に重ねると、頂点 0、1、2 の三角形は面積が0になり、残りの三角形が扇形の1片になります。
    //!         空と同じ四角形単位のインデックスのまま、円盤を描けます。
    std::size_t PushDisc(
        std::size_t quad,
        const Vector3& center,
        float radius,
        const Color& centerColor,
        const Vector3& axisA,
        const Vector3& axisB)
    {
        if (quad + DISC_SEGMENTS > MAX_QUADS || centerColor.w <= 0.002f)
            return quad;
        Color edgeColor = centerColor;
        edgeColor.w = 0.0f;
        for (std::size_t s = 0; s < DISC_SEGMENTS; ++s)
        {
            const float a0 = TWO_PI * static_cast<float>(s) / static_cast<float>(DISC_SEGMENTS);
            const float a1 = TWO_PI * static_cast<float>(s + 1) / static_cast<float>(DISC_SEGMENTS);
            const std::size_t v = quad * 4;
            m_vertices[v + 0].Position = center;
            m_vertices[v + 0].Diffuse = centerColor;
            m_vertices[v + 1].Position = center;
            m_vertices[v + 1].Diffuse = centerColor;
            m_vertices[v + 2].Position = center + (axisA * std::cos(a0) + axisB * std::sin(a0)) * radius;
            m_vertices[v + 2].Diffuse = edgeColor;
            m_vertices[v + 3].Position = center + (axisA * std::cos(a1) + axisB * std::sin(a1)) * radius;
            m_vertices[v + 3].Diffuse = edgeColor;
            ++quad;
        }
        return quad;
    }

    //!@}
    //--------------------------------------------------------------
    //! @name フレームごとの雲の描画情報
    //--------------------------------------------------------------
    //!@{

    //--------------------------------------------------------------
    //! 1フレームぶんの、流した後の雲の位置と薄くする量
    //--------------------------------------------------------------
    struct FrameCloud
    {
        const Cloud* cloud = nullptr;    //!< 元の雲。m_clouds の要素を指す
        Vector3 position{};              //!< 流した後の位置（ワールド座標）
        float distanceSquared = 0.0f;    //!< カメラからの距離の2乗。遠い順に並べるために使う
        float fade = 1.0f;               //!< 範囲の端で薄くする係数（0〜1）
    };

    //!@}
    //--------------------------------------------------------------
    //! @name 定数
    //--------------------------------------------------------------
    //!@{

    static constexpr float TWO_PI = 6.2831853f;         //!< 1周の角度（ラジアン）
    static constexpr float SKY_RADIUS = 6000.0f;        //!< 空の球の半径（ワールドの単位）
    static constexpr std::size_t SKY_SEGMENTS = 24;     //!< 空の球の方位角の分割数
    static constexpr std::size_t DISC_SEGMENTS = 10;    //!< 円盤1枚の扇形の数

    //! SpawnClouds で置く円盤の数。雲海90枚、盛り上がる雲28個×5枚、近くの薄い雲22枚
    static constexpr std::size_t MAX_CLOUDS = 90 + 28 * 5 + 22;

    //! 頂点バッファに用意する四角形の数。空の6本の帯と、雲と太陽2枚の円盤の数
    static constexpr std::size_t MAX_QUADS =
        SKY_SEGMENTS * 6 + DISC_SEGMENTS * (MAX_CLOUDS + 2);

    //! 雲を流す範囲の始まり (Z)。カメラの少し後ろ (+Z 側) で現れた雲が、竜の向こうの遠くへ流れる
    static constexpr float CLOUD_LOOP_START = -3000.0f;

    static constexpr float CLOUD_LOOP_LENGTH = 4200.0f;    //!< 雲を流す範囲の長さ (Z)

    //!@}
    //--------------------------------------------------------------
    //! @name 雲の状態
    //--------------------------------------------------------------
    //!@{

    std::vector<Cloud> m_clouds;              //!< 配置した全ての雲
    std::vector<FrameCloud> m_frameClouds;    //!< 遠い順に並べた今のフレームの雲

    //!@}
    //--------------------------------------------------------------
    //! @name 描画のリソース
    //--------------------------------------------------------------
    //!@{

    std::vector<VERTEX_3D> m_vertices;          //!< 頂点バッファへ書き込む頂点
    CVertexBuffer<VERTEX_3D> m_vertexBuffer;    //!< 空、太陽、雲の頂点
    CIndexBuffer m_indexBuffer;                 //!< 四角形ごとに2枚の三角形
    CMaterial m_material;                       //!< 頂点の色をそのまま出す白
    CShader m_shader;                           //!< ライティングなしのシェーダー

    //! 雲の描画で使う、深度を比べるが書き込まない状態
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> m_depthTestNoWrite;

    //!@}
    //--------------------------------------------------------------
    //! @name 四角形の数
    //--------------------------------------------------------------
    //!@{

    std::size_t m_skyQuads = 0;        //!< 空と太陽の四角形の数
    std::size_t m_cloudQuads = 0;      //!< 今のフレームの雲の四角形の数
    std::size_t m_preparedQuads = 0;   //!< 前の PrepareClouds で書き込んだ四角形の終わり

    //!@}
    //--------------------------------------------------------------
    //! @name 進行の状態
    //--------------------------------------------------------------
    //!@{

    float m_scroll = 0.0f;             //!< 雲を流した距離（ワールドの単位）
    uint32_t m_random = 0x51ED27F3u;   //!< 乱数の状態。0 以外の固定値で始める
    bool m_initialized = false;        //!< Initialize を呼んだか

    //!@}
};
