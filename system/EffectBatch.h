#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <numeric>
#include <string>
#include <vector>
#include <wrl/client.h>

#include "CIndexBuffer.h"
#include "CMaterial.h"
#include "CShader.h"
#include "CVertexBuffer.h"
#include "CommonTypes.h"
#include "renderer.h"
#include "stb_image.h"

/**
 * @file EffectBatch.h
 * @brief エフェクト(火花・炎・煙・衝撃の輪・剣の軌跡)を、テクスチャ付きの板でまとめて描く仕組み。
 *
 * @details
 * 以前のエフェクトはテクスチャを使わず、頂点色のグラデーションだけで円盤や帯を作っていた。
 * 形がきれいな円・きれいな帯になり、炎や煙の「ちぎれた輪郭」「中のムラ」が出ないため簡素に見えた。
 *
 * ここでは Kenney の Particle Pack(CC0, assets/texture/effect/)の白黒画像を
 * 1枚の「テクスチャ配列」にまとめて読み込み、どの板もその中の1枚を選んで貼る。
 * 1枚のテクスチャ配列なので、火花・煙・炎を混ぜても描画は1回で済む。
 *
 * 光る物(火花・炎)と光らない物(煙・土煙)を同じ描画で混ぜるため、
 * 色は「乗算済みアルファ」で出す(shader/effectPS.hlsl の説明を参照)。
 */
namespace Fx
{
    /// テクスチャ配列の何枚目か。並びは EffectTextures::FILES と同じ。
    enum Tex : int
    {
        None = -1,     ///< テクスチャなし(全面が濃さ1)
        Glow = 0,      ///< ぼんやり丸い光
        Flare,         ///< 小さく鋭い光の芯と横の光芒
        BurstStar,     ///< 細い光条が放射状に出る星
        Glint,         ///< 十字のきらめき
        Burst,         ///< トゲトゲに弾ける光
        RingThin,      ///< 細い輪
        RingSoft,      ///< ぼやけた輪
        Slash,         ///< 三日月形の斬撃
        Streak,        ///< 縦に細長い光の筋
        SmokeSoft,     ///< 柔らかい煙
        SmokePuffy,    ///< もこもこした煙
        SmokeWisp,     ///< 細かいムラのある煙
        Fire,          ///< 弾ける火の粉の塊
        Flame1,        ///< ゆらめく炎 1
        Flame2,        ///< ゆらめく炎 2
        Flame3,        ///< ゆらめく炎 3
        Debris,        ///< 飛び散る土くれ
        Swirl,         ///< 渦
        Scorch,        ///< 焦げ跡に使う放射状の模様
        SmokeRing,     ///< 輪になった煙
        Count
    };

    /// 何も考えずに使える、毎回同じ並びになる乱数(撮影の再現性のため時刻を種にしない)。
    struct Random
    {
        uint32_t state = 0x9E3779B9u;
        float Next01()
        {
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            return static_cast<float>(state & 0xFFFFFF) / static_cast<float>(0x1000000);
        }
        float Range(float a, float b) { return a + (b - a) * Next01(); }
        /// 一様な向き(単位球面)。
        Vector3 Direction()
        {
            const float z = Range(-1.0f, 1.0f);
            const float a = Range(0.0f, 6.2831853f);
            const float r = std::sqrt(std::max(0.0f, 1.0f - z * z));
            return Vector3(r * std::cos(a), z, r * std::sin(a));
        }
    };

    inline Color Lerp(const Color& a, const Color& b, float t)
    {
        t = std::clamp(t, 0.0f, 1.0f);
        return Color(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t,
            a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
    }

    inline Color WithAlpha(Color c, float a)
    {
        c.w = std::clamp(a, 0.0f, 1.0f);
        return c;
    }

    /// 0→1 を、出だしが速く終わりがゆっくりの曲線へ。
    inline float EaseOut(float t, float power = 3.0f)
    {
        t = std::clamp(t, 0.0f, 1.0f);
        return 1.0f - std::pow(1.0f - t, power);
    }
}

/**
 * @class EffectTextures
 * @brief エフェクト用の白黒画像を、ミップマップ付きのテクスチャ配列として1度だけ読み込む。
 *
 * @details
 * 画像は 512×512 だが、画面では数十ピクセルで描くことが多い。ミップマップが無いと
 * 縮小したときにちらつく(既存の CTexture はミップマップを作らない)ので、ここで作る。
 * 色は使わず「明るさ×アルファ」だけを1チャンネルに詰める(色は頂点色で付ける)。
 */
class EffectTextures
{
public:
    static ID3D11ShaderResourceView* Get()
    {
        static EffectTextures instance;
        if (!instance.m_tried)
            instance.Load();
        return instance.m_srv.Get();
    }

    static void SetGPU()
    {
        ID3D11ShaderResourceView* srv = Get();
        Renderer::GetDeviceContext()->PSSetShaderResources(0, 1, &srv);
    }

private:
    static constexpr int SIZE = 512;
    static constexpr std::array<const char*, Fx::Count> FILES = {
        "circle_05", "flare_01", "star_08", "star_06", "scorch_01",
        "circle_02", "circle_04", "slash_01", "trace_01", "smoke_04",
        "smoke_07", "smoke_02", "fire_01", "flame_01", "flame_02",
        "flame_04", "dirt_01", "twirl_01", "scorch_02", "smoke_10",
    };

    void Load()
    {
        m_tried = true;
        ID3D11Device* device = Renderer::GetDevice();
        ID3D11DeviceContext* context = Renderer::GetDeviceContext();

        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = SIZE;
        desc.Height = SIZE;
        desc.MipLevels = 0; // 最後の1×1まで全部
        desc.ArraySize = Fx::Count;
        desc.Format = DXGI_FORMAT_R8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
        desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        if (FAILED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf())))
        {
            std::printf("[EffectTextures] CreateTexture2D failed\n");
            return;
        }
        texture->GetDesc(&desc);

        std::vector<unsigned char> mask(SIZE * SIZE);
        for (int layer = 0; layer < Fx::Count; ++layer)
        {
            const std::string path = std::string("assets/texture/effect/") + FILES[layer] + ".png";
            if (!LoadMask(path, mask))
            {
                // 画像が無いときは中心が明るい丸で代わりにする(エフェクトが消えて気付けないより良い)。
                std::printf("[EffectTextures] missing %s, using a soft dot\n", path.c_str());
                MakeSoftDot(mask);
            }
            const UINT subresource = D3D11CalcSubresource(0, layer, desc.MipLevels);
            context->UpdateSubresource(texture.Get(), subresource, nullptr, mask.data(), SIZE, 0);
        }

        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Format = desc.Format;
        srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
        srvDesc.Texture2DArray.MostDetailedMip = 0;
        srvDesc.Texture2DArray.MipLevels = static_cast<UINT>(-1);
        srvDesc.Texture2DArray.FirstArraySlice = 0;
        srvDesc.Texture2DArray.ArraySize = Fx::Count;
        if (FAILED(device->CreateShaderResourceView(texture.Get(), &srvDesc, m_srv.GetAddressOf())))
        {
            std::printf("[EffectTextures] CreateShaderResourceView failed\n");
            return;
        }
        context->GenerateMips(m_srv.Get());
    }

    static bool LoadMask(const std::string& path, std::vector<unsigned char>& mask)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
            return false;
        std::vector<unsigned char> bytes((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
        int w = 0, h = 0, channels = 0;
        unsigned char* pixels = stbi_load_from_memory(
            bytes.data(), static_cast<int>(bytes.size()), &w, &h, &channels, 4);
        if (!pixels)
            return false;
        // 大きさが違う画像は最近傍で 512×512 に合わせる(素材はすべて 512 だが念のため)。
        for (int y = 0; y < SIZE; ++y)
        {
            for (int x = 0; x < SIZE; ++x)
            {
                const int sx = x * w / SIZE;
                const int sy = y * h / SIZE;
                const unsigned char* p = pixels + (static_cast<size_t>(sy) * w + sx) * 4;
                // 黒背景の画像でも、透明背景の画像でも同じに扱えるよう「明るさ×アルファ」にする。
                int luminance = p[0];
                if (p[1] > luminance) luminance = p[1];
                if (p[2] > luminance) luminance = p[2];
                mask[static_cast<size_t>(y) * SIZE + x] =
                    static_cast<unsigned char>(luminance * p[3] / 255);
            }
        }
        stbi_image_free(pixels);
        return true;
    }

    static void MakeSoftDot(std::vector<unsigned char>& mask)
    {
        for (int y = 0; y < SIZE; ++y)
        {
            for (int x = 0; x < SIZE; ++x)
            {
                const float dx = (x + 0.5f) / SIZE * 2.0f - 1.0f;
                const float dy = (y + 0.5f) / SIZE * 2.0f - 1.0f;
                const float v = std::clamp(1.0f - std::sqrt(dx * dx + dy * dy), 0.0f, 1.0f);
                mask[static_cast<size_t>(y) * SIZE + x] = static_cast<unsigned char>(v * v * 255.0f);
            }
        }
    }

    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_srv;
    bool m_tried = false;
};

/**
 * @class EffectBatch
 * @brief テクスチャ付きの板を1フレーム分ためて、まとめて描く。
 *
 * 使い方:
 *   Initialize(maxQuads)  … 初期化時に1度
 *   Begin(viewMatrix)     … 描画の最初に
 *   Sprite()/Stretched()/Flat()/Quad() … 板を積む
 *   Flush(depthTest)      … 積んだ板を描く
 */
class EffectBatch
{
public:
    /// 1枚の板の描き方。
    struct Style
    {
        int tex = Fx::Glow;      ///< 使う画像(Fx::Tex)
        float additive = 1.0f;   ///< 1=加算(光る)、0=半透明(光らない)
        float heat = 0.0f;       ///< 濃いところを白へ寄せる量(炎や火花の芯)
        float glow = -1.0f;      ///< にじむ光の強さ。負なら加算の度合いと同じにする(光るものだけにじむ)
        float erode = 0.0f;      ///< ちぎれ具合。寿命に合わせて0→1へ上げると、まだらに欠けて消える
        float distort = 0.0f;    ///< 揺らぎ(画像をゆがめる量)。炎は0.05〜0.1くらい
        float phase = 0.0f;      ///< 模様をずらす値。粒ごとに変え、時間で進めると模様が流れる
    };

    void Initialize(std::size_t maxQuads)
    {
        m_maxQuads = std::max<std::size_t>(maxQuads, 1);
        m_quads.clear();
        m_quads.reserve(m_maxQuads);
        m_vertices.assign(m_maxQuads * 4, VERTEX_3D{});
        m_vertexBuffer.Create(m_vertices);

        std::vector<uint32_t> indices;
        indices.reserve(m_maxQuads * 6);
        for (std::size_t i = 0; i < m_maxQuads; ++i)
        {
            const uint32_t base = static_cast<uint32_t>(i * 4);
            indices.insert(indices.end(), { base + 0, base + 1, base + 2, base + 2, base + 1, base + 3 });
        }
        m_indexBuffer.Create(indices);

        MATERIAL material{};
        material.Diffuse = Color(1.0f, 1.0f, 1.0f, 1.0f);
        material.TextureEnable = TRUE;
        m_material.Create(material);
        m_shader.Create("shader/effectVS.hlsl", "shader/effectPS.hlsl");

        ID3D11Device* device = Renderer::GetDevice();
        D3D11_DEPTH_STENCIL_DESC depthDesc{};
        depthDesc.DepthEnable = TRUE;
        depthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        depthDesc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
        m_depthTestNoWrite.Reset();
        device->CreateDepthStencilState(&depthDesc, m_depthTestNoWrite.GetAddressOf());

        // 乗算済みアルファの合成。a=0 で出した色は加算、a>0 なら半透明として背景を隠す。
        D3D11_BLEND_DESC blendDesc{};
        blendDesc.RenderTarget[0].BlendEnable = TRUE;
        blendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
        blendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        blendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
        blendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
        blendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
        blendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        // 2枚目の描画先(にじむ光。EffectGlow が描画先に足しているときだけある)は、ただ足し合わせる。
        blendDesc.IndependentBlendEnable = TRUE;
        blendDesc.RenderTarget[1].BlendEnable = TRUE;
        blendDesc.RenderTarget[1].SrcBlend = D3D11_BLEND_ONE;
        blendDesc.RenderTarget[1].DestBlend = D3D11_BLEND_ONE;
        blendDesc.RenderTarget[1].BlendOp = D3D11_BLEND_OP_ADD;
        blendDesc.RenderTarget[1].SrcBlendAlpha = D3D11_BLEND_ZERO;
        blendDesc.RenderTarget[1].DestBlendAlpha = D3D11_BLEND_ONE;
        blendDesc.RenderTarget[1].BlendOpAlpha = D3D11_BLEND_OP_ADD;
        blendDesc.RenderTarget[1].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
        m_blendPremultiplied.Reset();
        device->CreateBlendState(&blendDesc, m_blendPremultiplied.GetAddressOf());

        EffectTextures::Get(); // 最初の描画で読み込み待ちが出ないよう、ここで読んでおく
        m_initialized = true;
    }

    bool IsInitialized() const { return m_initialized; }

    void Begin(const Matrix4x4& viewMatrix)
    {
        m_quads.clear();
        // ビュー行列は行ベクトル規約なので、列がカメラの基底になる。
        m_right = Vector3(viewMatrix._11, viewMatrix._21, viewMatrix._31);
        m_up = Vector3(viewMatrix._12, viewMatrix._22, viewMatrix._32);
        m_forward = Vector3(viewMatrix._13, viewMatrix._23, viewMatrix._33);
    }

    const Vector3& CameraRight() const { return m_right; }
    const Vector3& CameraUp() const { return m_up; }
    const Vector3& CameraForward() const { return m_forward; }

    /// カメラへ向いた板。rotation は画面内での回転(ラジアン)。
    void Sprite(const Vector3& center, float halfWidth, float halfHeight, float rotation,
        const Color& color, const Style& style)
    {
        const float c = std::cos(rotation), s = std::sin(rotation);
        const Vector3 ax = (m_right * c + m_up * s) * halfWidth;
        const Vector3 ay = (m_up * c - m_right * s) * halfHeight;
        Flat(center, ax, ay, color, style);
    }

    void Sprite(const Vector3& center, float halfSize, float rotation, const Color& color, const Style& style)
    {
        Sprite(center, halfSize, halfSize, rotation, color, style);
    }

    /**
     * @brief from→to へ引き伸ばした板。向きは軸の周りでカメラへ向ける(火花の筋・飛ぶ破片)。
     * 画像の縦(V)が from→to に沿う。Streak のような縦長の画像を使う。
     */
    void Stretched(const Vector3& from, const Vector3& to, float halfWidth,
        const Color& color, const Style& style)
    {
        Vector3 axis = to - from;
        const float length = axis.Length();
        if (length < 0.0001f)
            return;
        axis /= length;
        Vector3 side = axis.Cross(m_forward);
        if (side.LengthSquared() < 0.0001f)
            side = m_right;
        side.Normalize();
        side *= halfWidth;
        const Vector3 center = (from + to) * 0.5f;
        Flat(center, side, (to - from) * 0.5f, color, style);
    }

    /// 2本の軸で張る板(地面に寝かせた輪・焦げ跡など)。axisX/axisY は半分の長さ。
    void Flat(const Vector3& center, const Vector3& axisX, const Vector3& axisY,
        const Color& color, const Style& style)
    {
        Quad(center - axisX + axisY, center + axisX + axisY,
            center - axisX - axisY, center + axisX - axisY,
            Vector2(0, 0), Vector2(1, 0), Vector2(0, 1), Vector2(1, 1),
            color, color, color, color, style);
    }

    /// 何にでも使える四角形。頂点の並びは 左上・右上・左下・右下。
    void Quad(const Vector3& p0, const Vector3& p1, const Vector3& p2, const Vector3& p3,
        const Vector2& t0, const Vector2& t1, const Vector2& t2, const Vector2& t3,
        const Color& c0, const Color& c1, const Color& c2, const Color& c3,
        const Style& style)
    {
        if (m_quads.size() >= m_maxQuads)
            return;
        if (c0.w <= 0.002f && c1.w <= 0.002f && c2.w <= 0.002f && c3.w <= 0.002f)
            return;
        QuadData q;
        const Vector3 params(static_cast<float>(style.tex), style.additive, style.heat);
        const float glow = style.glow < 0.0f ? style.additive : style.glow;
        // 模様の位置は大きな値だと計算の精度が落ちて崩れるので、繰り返しても目立たない範囲へ畳む。
        const float phase = std::fmod(style.phase, 512.0f);
        const float params2[4] = { glow, style.erode, style.distort, phase };
        const Vector3 positions[4] = { p0, p1, p2, p3 };
        const Vector2 uvs[4] = { t0, t1, t2, t3 };
        const Color colors[4] = { c0, c1, c2, c3 };
        for (int k = 0; k < 4; ++k)
        {
            q.v[k] = VERTEX_3D{};
            q.v[k].Position = positions[k];
            q.v[k].Normal = params;
            q.v[k].Diffuse = colors[k];
            q.v[k].TexCoord = uvs[k];
            for (int j = 0; j < 4; ++j)
                q.v[k].BoneWeight[j] = params2[j];
        }
        q.depth = m_forward.Dot((p0 + p1 + p2 + p3) * 0.25f);
        m_quads.push_back(q);
    }

    bool Empty() const { return m_quads.empty(); }

    /**
     * @brief ためた板を描いて空にする。
     * @param depthTest true なら体や壁の向こう側は隠れる(深度は書き込まない)。
     * @param sortBackToFront 半透明の煙を混ぜるときは遠い順に並べる(加算だけなら不要)。
     */
    void Flush(bool depthTest, bool sortBackToFront = true)
    {
        if (!m_initialized || m_quads.empty())
        {
            m_quads.clear();
            return;
        }
        if (sortBackToFront)
        {
            std::stable_sort(m_quads.begin(), m_quads.end(),
                [](const QuadData& a, const QuadData& b) { return a.depth > b.depth; });
        }
        const std::size_t count = m_quads.size();
        for (std::size_t i = 0; i < count; ++i)
            std::copy(std::begin(m_quads[i].v), std::end(m_quads[i].v), m_vertices.begin() + i * 4);
        // 使わない残りは潰す(前のフレームの板が残らないように)。
        for (std::size_t i = count * 4; i < m_drawnVertices; ++i)
        {
            m_vertices[i].Position = Vector3(0.0f, 0.0f, 0.0f);
            m_vertices[i].Diffuse = Color(0.0f, 0.0f, 0.0f, 0.0f);
        }
        m_drawnVertices = count * 4;
        m_vertexBuffer.Modify(m_vertices);

        m_material.Update();
        m_shader.SetGPU();
        m_material.SetGPU();
        m_vertexBuffer.SetGPU();
        m_indexBuffer.SetGPU();
        EffectTextures::SetGPU();

        Matrix4x4 world = Matrix4x4::Identity;
        Renderer::SetWorldMatrix(&world);

        ID3D11DeviceContext* context = Renderer::GetDeviceContext();
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        Renderer::DisableCulling(false);
        const float blendFactor[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        context->OMSetBlendState(m_blendPremultiplied.Get(), blendFactor, 0xffffffff);
        if (depthTest && m_depthTestNoWrite)
            context->OMSetDepthStencilState(m_depthTestNoWrite.Get(), 0);
        else
            Renderer::SetDepthEnable(false);

        context->DrawIndexed(static_cast<unsigned int>(count * 6), 0, 0);

        // 以降の描画へ影響しないよう戻す。
        Renderer::SetDepthEnable(true);
        Renderer::SetBlendState(BS_ALPHABLEND);
        Renderer::DisableCulling(true);
        m_quads.clear();
    }

private:
    struct QuadData
    {
        VERTEX_3D v[4];
        float depth = 0.0f;
    };

    std::vector<QuadData> m_quads;
    std::vector<VERTEX_3D> m_vertices;
    CVertexBuffer<VERTEX_3D> m_vertexBuffer;
    CIndexBuffer m_indexBuffer;
    CMaterial m_material;
    CShader m_shader;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> m_depthTestNoWrite;
    Microsoft::WRL::ComPtr<ID3D11BlendState> m_blendPremultiplied;
    Vector3 m_right{ 1, 0, 0 };
    Vector3 m_up{ 0, 1, 0 };
    Vector3 m_forward{ 0, 0, 1 };
    std::size_t m_maxQuads = 0;
    std::size_t m_drawnVertices = 0;
    bool m_initialized = false;
};
