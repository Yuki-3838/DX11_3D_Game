//----------------------------------------------------------------------------
//! @file   ArenaOutskirts.h
//! @brief  闘技場の外に広がる、遠くほど夕焼けの空の色へ近づく模様の無い大きな円盤の地面
//----------------------------------------------------------------------------
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "CIndexBuffer.h"
#include "CMaterial.h"
#include "CShader.h"
#include "CVertexBuffer.h"
#include "CommonTypes.h"
#include "renderer.h"

//============================================================================
//! 闘技場の外に広がる、遠くほど夕焼けの空の色へ近づく模様の無い大きな円盤の地面
//! @detail 画像を使わず、頂点の色だけで近くは土の色、遠くは空の地平線の色へ変えます。
//!         端の色を FlightBackdrop の空の地平線の色と揃えるため、敵が飛んでくる場面でカメラが壁（高さ120）より上へ出ても、地面の終わりが見えません。
//!         高さは闘技場の床（-0.29）より十分低い OUTSKIRTS_Y に置き、闘技場の内側では床に隠れます。
//============================================================================
class ArenaOutskirts
{
public:
    //  同心円の輪を扇形に分けた頂点とインデックスを作り、マテリアルとシェーダーを用意する
    void Initialize()
    {
        // 輪の半径。色の変わり方は近くの方が大きいため、近くは細かく、遠くは粗く分ける
        static const float ringRadii[] = {
            0.0f, 380.0f, 520.0f, 700.0f, 950.0f, 1300.0f, 1800.0f, 2500.0f, 3400.0f, 4500.0f, OUTER_RADIUS };
        constexpr std::size_t RING_COUNT = sizeof(ringRadii) / sizeof(ringRadii[0]);

        std::vector<VERTEX_3D> vertices;
        vertices.reserve(RING_COUNT * SEGMENTS);
        for (std::size_t ring = 0; ring < RING_COUNT; ++ring)
        {
            const float radius = ringRadii[ring];
            for (std::size_t s = 0; s < SEGMENTS; ++s)
            {
                const float angle = TWO_PI * static_cast<float>(s) / static_cast<float>(SEGMENTS);
                VERTEX_3D v{};
                v.Position = Vector3(std::sin(angle) * radius, OUTSKIRTS_Y, std::cos(angle) * radius);
                v.Normal = Vector3(0.0f, 1.0f, 0.0f);
                v.TexCoord = Vector2(0.0f, 0.0f);
                v.Diffuse = GroundColor(radius, ring, s);
                vertices.push_back(v);
            }
        }
        m_vertexBuffer.Create(vertices);

        // このプロジェクトでは上から見て時計回りの面を表面とする。角度は +Z から +X へ増えるため、
        // 内側の輪の s → s+1 → 外側の輪の s の順が時計回りになる
        std::vector<unsigned int> indices;
        indices.reserve((RING_COUNT - 1) * SEGMENTS * 6);
        for (std::size_t ring = 0; ring + 1 < RING_COUNT; ++ring)
        {
            for (std::size_t s = 0; s < SEGMENTS; ++s)
            {
                const std::size_t next = (s + 1) % SEGMENTS;
                const unsigned int in0 = static_cast<unsigned int>(ring * SEGMENTS + s);
                const unsigned int in1 = static_cast<unsigned int>(ring * SEGMENTS + next);
                const unsigned int out0 = static_cast<unsigned int>((ring + 1) * SEGMENTS + s);
                const unsigned int out1 = static_cast<unsigned int>((ring + 1) * SEGMENTS + next);
                indices.push_back(in0);
                indices.push_back(in1);
                indices.push_back(out0);
                indices.push_back(out0);
                indices.push_back(in1);
                indices.push_back(out1);
            }
        }
        m_indexCount = static_cast<unsigned int>(indices.size());
        m_indexBuffer.Create(indices);

        MATERIAL material{};
        material.Ambient = Color(0.0f, 0.0f, 0.0f, 0.0f);     // 環境光の反射なし
        material.Diffuse = Color(1.0f, 1.0f, 1.0f, 1.0f);     // 白。色は頂点色だけで決める
        material.Emission = Color(0.0f, 0.0f, 0.0f, 0.0f);    // 自己発光なし
        material.Specular = Color(0.0f, 0.0f, 0.0f, 0.0f);    // 鏡面反射なし
        material.Shiness = 0.0f;                              // 鏡面反射を使わないため 0
        material.TextureEnable = FALSE;                       // 画像を貼らない
        m_material.Create(material);

        // 空と同じく夕焼けの色をそのまま見せるため、照明の掛からないシェーダーを使う。影はこのシェーダーでも受ける
        m_shader.Create("shader/unlitTextureVS.hlsl", "shader/unlitTexturePS.hlsl");
        m_initialized = true;
    }

    //  地面を描画する。Initialize の前に呼んだ場合は何もしない
    void Draw()
    {
        if (!m_initialized)
            return;
        Matrix4x4 world = Matrix4x4::Identity;
        Renderer::SetWorldMatrix(&world);
        ID3D11DeviceContext* context = Renderer::GetDeviceContext();
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        m_shader.SetGPU();
        m_material.SetGPU();
        m_vertexBuffer.SetGPU();
        m_indexBuffer.SetGPU();
        context->DrawIndexed(m_indexCount, 0, 0);
    }

    //! 地面の高さ。闘技場の床（-0.29）との差が小さいと、遠くで深度の精度が足りずに地面が床を突き抜けてちらつくため、十分低くする
    static constexpr float OUTSKIRTS_Y = -4.0f;

private:
    //  頂点の色。近くの土の色から、遠くの空の地平線の色へ変える
    //! @param  [in] radius  頂点の中心からの距離
    //! @param  [in] ring    輪の番号。明るさの揺らぎの種に使う
    //! @param  [in] segment 輪の中の番号。明るさの揺らぎの種に使う
    //! @return 頂点の色。不透明度は 1
    static Color GroundColor(float radius, std::size_t ring, std::size_t segment)
    {
        // 壁の色（0.38, 0.27, 0.19）より少し暗く落ち着いた土の色
        const Color nearColor(0.30f, 0.23f, 0.18f, 1.0f);
        // FlightBackdrop の空の地平線のすぐ下の色。カメラが壁の上へ出ても、地面の端が空の色と区別できなくなる
        const Color horizonColor(0.97f, 0.76f, 0.52f, 1.0f);
        // 遠くの空気の厚みで色が空へ近づく霞。半径 350 より外側で、距離 1500 ごとに残りの差が 1/e になる。外周では空の色と一致させる
        float haze = 1.0f - std::exp(-std::max(radius - 350.0f, 0.0f) / 1500.0f);
        if (radius >= OUTER_RADIUS)
            haze = 1.0f;

        // 一色だと板に見えるため、頂点ごとのハッシュ値で明るさを ±0.05 の範囲で揺らす。霞が濃い遠くほど揺らぎを小さくする
        uint32_t h = static_cast<uint32_t>(ring * 73856093u) ^ static_cast<uint32_t>(segment * 19349663u);
        h ^= h >> 13;
        h *= 0x5bd1e995u;
        h ^= h >> 15;
        const float noise = (static_cast<float>(h & 0xFFFF) / 65535.0f - 0.5f) * 0.10f * (1.0f - haze);

        const auto mix = [&](float a, float b) { return std::clamp(a + (b - a) * haze + noise, 0.0f, 1.0f); };
        return Color(
            mix(nearColor.x, horizonColor.x),
            mix(nearColor.y, horizonColor.y),
            mix(nearColor.z, horizonColor.z),
            1.0f);
    }

    //--------------------------------------------------------------
    //! @name 円盤の形
    //--------------------------------------------------------------
    //!@{

    static constexpr float TWO_PI = 6.2831853f;    //!< 1周の角度（ラジアン）

    //! 外周の半径。空の球（半径6000）より少し内側。カメラは闘技場の近くにしか来ないため、端は常に地平線の近くに見える
    static constexpr float OUTER_RADIUS = 5600.0f;

    static constexpr std::size_t SEGMENTS = 64;    //!< 1つの輪の分割数

    //!@}
    //--------------------------------------------------------------
    //! @name 描画リソース
    //--------------------------------------------------------------
    //!@{

    CVertexBuffer<VERTEX_3D> m_vertexBuffer;
    CIndexBuffer m_indexBuffer;
    CMaterial m_material;
    CShader m_shader;
    unsigned int m_indexCount = 0;    //!< 描画するインデックスの数
    bool m_initialized = false;       //!< Initialize が済んだか

    //!@}
};
