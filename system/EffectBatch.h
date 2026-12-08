//----------------------------------------------------------------------------
//! @file   EffectBatch.h
//! @brief  火花・炎・煙・衝撃の輪・剣の軌跡などのエフェクトを、テクスチャ付きの板でまとめて描画する
//! @detail 白黒の画像（Kenney Particle Pack、CC0、assets/texture/effect/）を1つのテクスチャ配列にまとめ、各板はその中の1枚を選んで貼ります。
//!         1つのテクスチャ配列なので、火花・煙・炎を混ぜても描画は1回で済みます。
//!         光るもの（火花・炎）と光らないもの（煙・土煙）を同じ描画で混ぜるため、色は乗算済みアルファで出力します。
//----------------------------------------------------------------------------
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

namespace Fx
{

    //--------------------------------------------------------------
    //! エフェクトのテクスチャ配列の何枚目か
    //! @detail 並びは EffectTextures::FILES と一致させてください。
    //--------------------------------------------------------------
    enum Tex : int
    {
        None = -1,     //!< テクスチャなし。全面が濃さ1
        Glow = 0,      //!< ぼんやり丸い光
        Flare,         //!< 小さく鋭い光の芯と横の光芒
        BurstStar,     //!< 細い光条が放射状に出る星
        Glint,         //!< 十字のきらめき
        Burst,         //!< とげ状に弾ける光
        RingThin,      //!< 細い輪
        RingSoft,      //!< ぼやけた輪
        Slash,         //!< 三日月形の斬撃
        Streak,        //!< 縦に細長い光の筋
        SmokeSoft,     //!< 柔らかい煙
        SmokePuffy,    //!< 丸い塊が重なった煙
        SmokeWisp,     //!< 細かいむらのある煙
        Fire,          //!< 弾ける火の粉の塊
        Flame1,        //!< 揺らめく炎 1
        Flame2,        //!< 揺らめく炎 2
        Flame3,        //!< 揺らめく炎 3
        Debris,        //!< 飛び散る土くれ
        Swirl,         //!< 渦
        Scorch,        //!< 焦げ跡に使う放射状の模様
        SmokeRing,     //!< 輪になった煙
        Count          //!< 画像の枚数
    };

    //--------------------------------------------------------------
    //! 種が固定で、毎回同じ並びになる乱数（xorshift32）
    //! @detail 撮影したときの見た目を再現できるよう、時刻を種にしません。
    //--------------------------------------------------------------
    struct Random
    {
        uint32_t state = 0x9E3779B9u;    //!< 乱数の内部状態

        //  0 以上 1 未満の乱数を返す。下位 24 ビットを使う
        float Next01()
        {
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            return static_cast<float>(state & 0xFFFFFF) / static_cast<float>(0x1000000);
        }
        //  a 以上 b 未満の乱数を返す
        float Range(float a, float b) { return a + (b - a) * Next01(); }

        //  単位球面上で一様に分布する向きを返す
        Vector3 Direction()
        {
            const float z = Range(-1.0f, 1.0f);
            const float a = Range(0.0f, 6.2831853f);
            const float r = std::sqrt(std::max(0.0f, 1.0f - z * z));
            return Vector3(r * std::cos(a), z, r * std::sin(a));
        }
    };

    //  2つの色を補間する
    //! @param  [in] a 補間の始まりの色
    //! @param  [in] b 補間の終わりの色
    //! @param  [in] t 補間の割合。0〜1 の範囲に収めてから使う
    inline Color Lerp(const Color& a, const Color& b, float t)
    {
        t = std::clamp(t, 0.0f, 1.0f);
        return Color(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t,
            a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t);
    }

    //  色の不透明度だけを置き換える。a は 0〜1 の範囲に収める
    inline Color WithAlpha(Color c, float a)
    {
        c.w = std::clamp(a, 0.0f, 1.0f);
        return c;
    }

    //  0〜1 の値を、出だしが速く終わりがゆっくりの曲線へ変換する
    //! @param  [in] t     0〜1 の値。範囲外は 0〜1 に収める
    //! @param  [in] power 曲線の強さ。大きいほど出だしが速い
    inline float EaseOut(float t, float power = 3.0f)
    {
        t = std::clamp(t, 0.0f, 1.0f);
        return 1.0f - std::pow(1.0f - t, power);
    }
}    // namespace Fx

//============================================================================
//! エフェクト用の白黒画像を、ミップマップ付きのテクスチャ配列として1度だけ読み込む
//! @detail 画像は 512×512 ですが、画面では数十ピクセルで描くことが多く、ミップマップが無いと縮小したときにちらつきます。
//!         CTexture はミップマップを作らないため、このクラスで作ります。
//!         色は使わず「明るさ×アルファ」だけを1チャンネルに入れ、色は頂点色で付けます。
//============================================================================
class EffectTextures
{
public:
    //  テクスチャ配列のシェーダーリソースビューを返す。最初の呼び出しで読み込む
    //! @return 読み込みに失敗した場合は nullptr
    static ID3D11ShaderResourceView* Get()
    {
        static EffectTextures instance;
        if (!instance.m_tried)
            instance.Load();
        return instance.m_srv.Get();
    }

    //  テクスチャ配列をピクセルステージのスロット 0 へ設定する
    static void SetGPU()
    {
        ID3D11ShaderResourceView* srv = Get();
        Renderer::GetDeviceContext()->PSSetShaderResources(0, 1, &srv);
    }

private:
    static constexpr int SIZE = 512;    //!< 1枚の幅と高さ（ピクセル）。素材の画像の大きさ

    //! 画像のファイル名（拡張子なし）。並びは Fx::Tex と一致させる
    static constexpr std::array<const char*, Fx::Count> FILES = {
        "circle_05", "flare_01", "star_08", "star_06", "scorch_01",
        "circle_02", "circle_04", "slash_01", "trace_01", "smoke_04",
        "smoke_07", "smoke_02", "fire_01", "flame_01", "flame_02",
        "flame_04", "dirt_01", "twirl_01", "scorch_02", "smoke_10",
    };

    //  全ての画像を読み込んでテクスチャ配列を作り、ミップマップを生成する
    //! @detail 失敗しても再試行しないよう、最初に m_tried を立てます。
    void Load()
    {
        m_tried = true;
        ID3D11Device* device = Renderer::GetDevice();
        ID3D11DeviceContext* context = Renderer::GetDeviceContext();

        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = SIZE;                                                        // 素材の画像の幅
        desc.Height = SIZE;                                                       // 素材の画像の高さ
        desc.MipLevels = 0;                                                       // 1×1 までの全てのミップマップ
        desc.ArraySize = Fx::Count;                                               // Fx::Tex の画像1枚につき1層
        desc.Format = DXGI_FORMAT_R8_UNORM;                                       // 明るさ×アルファの1チャンネル
        desc.SampleDesc.Count = 1;                                                // マルチサンプリングなし
        desc.Usage = D3D11_USAGE_DEFAULT;                                         // UpdateSubresource で書き込む
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;   // GenerateMips には描画先の指定も必要
        desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;                       // GenerateMips で縮小版を作る
        Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
        if (FAILED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf())))
        {
            std::printf("[EffectTextures] CreateTexture2D failed\n");
            return;
        }
        // MipLevels は作成時に実際の段数へ置き換わるため、層ごとの添え字の計算の前に取り直す
        texture->GetDesc(&desc);

        std::vector<unsigned char> mask(SIZE * SIZE);
        for (int layer = 0; layer < Fx::Count; ++layer)
        {
            const std::string path = std::string("assets/texture/effect/") + FILES[layer] + ".png";
            if (!LoadMask(path, mask))
            {
                // 画像が無い場合は、中心が明るい丸で代わりにする。エフェクトが消えて、画像の欠落に気付けなくなることを避けるため
                std::printf("[EffectTextures] missing %s, using a soft dot\n", path.c_str());
                MakeSoftDot(mask);
            }
            const UINT subresource = D3D11CalcSubresource(0, layer, desc.MipLevels);
            context->UpdateSubresource(texture.Get(), subresource, nullptr, mask.data(), SIZE, 0);
        }

        D3D11_SHADER_RESOURCE_VIEW_DESC srvDesc{};
        srvDesc.Format = desc.Format;                                   // テクスチャと同じ1チャンネル
        srvDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DARRAY;     // シェーダーでは Texture2DArray として読む
        srvDesc.Texture2DArray.MostDetailedMip = 0;                     // 元の大きさから
        srvDesc.Texture2DArray.MipLevels = static_cast<UINT>(-1);       // 最も小さいミップマップまで全て
        srvDesc.Texture2DArray.FirstArraySlice = 0;                     // 最初の層から
        srvDesc.Texture2DArray.ArraySize = Fx::Count;                   // 全ての層
        if (FAILED(device->CreateShaderResourceView(texture.Get(), &srvDesc, m_srv.GetAddressOf())))
        {
            std::printf("[EffectTextures] CreateShaderResourceView failed\n");
            return;
        }
        context->GenerateMips(m_srv.Get());
    }

    //  画像ファイルを読み込み、512×512 の「明るさ×アルファ」の1チャンネルの値へ変換する
    //! @param  [in]  path 画像ファイルのパス
    //! @param  [out] mask 変換結果。SIZE × SIZE バイト
    //! @retval true       変換に成功
    //! @retval false      ファイルが無いか、画像の展開に失敗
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
        // 大きさが違う画像は最近傍で 512×512 に合わせる。素材は全て 512×512 だが、違う大きさの画像でも配列の層へ書き込めるようにするため
        for (int y = 0; y < SIZE; ++y)
        {
            for (int x = 0; x < SIZE; ++x)
            {
                const int sx = x * w / SIZE;
                const int sy = y * h / SIZE;
                const unsigned char* p = pixels + (static_cast<size_t>(sy) * w + sx) * 4;
                // 黒背景の画像でも透明背景の画像でも同じに扱えるよう、RGB の最大値とアルファの積にする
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

    //  画像が無い場合の代わりに、中心が明るく縁へ向かって暗くなる丸を作る
    //! @param  [out] mask 作った値の書き込み先。SIZE × SIZE バイト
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

    //! テクスチャ配列のシェーダーリソースビュー
    Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> m_srv;

    bool m_tried = false;    //!< Load を1度呼んだか。失敗した場合も true
};

//============================================================================
//! テクスチャ付きの板を1フレーム分ためて、まとめて描画する
//! @detail Initialize を初期化時に1度呼び、描画のたびに Begin、板を積む関数（Sprite、Stretched、Flat、Quad）、Flush の順に呼びます。
//============================================================================
class EffectBatch
{
public:
    //--------------------------------------------------------------
    //! 1枚の板の描き方
    //--------------------------------------------------------------
    struct Style
    {
        int tex = Fx::Glow;      //!< 使う画像（Fx::Tex）
        float additive = 1.0f;   //!< 1 は加算（光る）、0 は半透明（光らない）
        float heat = 0.0f;       //!< 濃いところを白へ近づける量。炎や火花の芯に使う
        float glow = -1.0f;      //!< にじむ光の強さ。負なら additive と同じ値にし、光るものだけをにじませる
        float erode = 0.0f;      //!< ちぎれ具合。寿命に合わせて 0 から 1 へ上げると、まだらに欠けて消える
        float distort = 0.0f;    //!< 画像をゆがめる量。炎は 0.05〜0.1 程度
        float phase = 0.0f;      //!< 模様をずらす値。粒ごとに変え、時間で進めると模様が流れる
    };

    //  頂点バッファー・インデックスバッファー・シェーダー・合成の設定を作り、テクスチャ配列を読み込む
    //! @param  [in] maxQuads 1回の Flush で描画できる板の最大数。1 未満は 1 として扱う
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
        material.Diffuse = Color(1.0f, 1.0f, 1.0f, 1.0f);    // 白。色は頂点色で付ける
        material.TextureEnable = TRUE;                       // テクスチャ配列の画像を使う
        m_material.Create(material);
        m_shader.Create("shader/effectVS.hlsl", "shader/effectPS.hlsl");

        ID3D11Device* device = Renderer::GetDevice();
        D3D11_DEPTH_STENCIL_DESC depthDesc{};
        depthDesc.DepthEnable = TRUE;                              // 体や壁の向こう側の板を隠す
        depthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;    // 半透明の板同士が隠し合わないよう、深度は書き込まない
        depthDesc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;         // 床と同じ深度の板も描画する
        m_depthTestNoWrite.Reset();
        device->CreateDepthStencilState(&depthDesc, m_depthTestNoWrite.GetAddressOf());

        // 乗算済みアルファの合成。アルファ 0 で出力した色は加算になり、アルファが 0 より大きければ半透明として背景を隠す
        D3D11_BLEND_DESC blendDesc{};
        blendDesc.RenderTarget[0].BlendEnable = TRUE;                                       // 合成する
        blendDesc.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;                               // 色はアルファを掛けた後の値
        blendDesc.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;                    // アルファの分だけ背景を隠す
        blendDesc.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;                             // 出力と背景を足す
        blendDesc.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;                         // 描画先のアルファは変えない
        blendDesc.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;                         // 描画先のアルファは変えない
        blendDesc.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;                        // 描画先のアルファは変えない
        blendDesc.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;     // 全ての成分へ書き込む
        // 2枚目の描画先はにじむ光で、EffectGlow で描画先が追加されている場合だけある。光の量をそのまま足し合わせる
        blendDesc.IndependentBlendEnable = TRUE;                                            // 描画先ごとに別の合成にする
        blendDesc.RenderTarget[1].BlendEnable = TRUE;                                       // 合成する
        blendDesc.RenderTarget[1].SrcBlend = D3D11_BLEND_ONE;                               // 出力をそのまま
        blendDesc.RenderTarget[1].DestBlend = D3D11_BLEND_ONE;                              // 背景もそのまま
        blendDesc.RenderTarget[1].BlendOp = D3D11_BLEND_OP_ADD;                             // 足し合わせる
        blendDesc.RenderTarget[1].SrcBlendAlpha = D3D11_BLEND_ZERO;                         // 描画先のアルファは変えない
        blendDesc.RenderTarget[1].DestBlendAlpha = D3D11_BLEND_ONE;                         // 描画先のアルファは変えない
        blendDesc.RenderTarget[1].BlendOpAlpha = D3D11_BLEND_OP_ADD;                        // 描画先のアルファは変えない
        blendDesc.RenderTarget[1].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;     // 全ての成分へ書き込む
        m_blendPremultiplied.Reset();
        device->CreateBlendState(&blendDesc, m_blendPremultiplied.GetAddressOf());

        EffectTextures::Get(); // 最初の描画で読み込みの待ちが出ないよう、ここで読み込む
        m_initialized = true;
    }

    //  Initialize が済んだかを返す
    bool IsInitialized() const { return m_initialized; }

    //  1回分の描画を始める。積んだ板を空にし、カメラの向きを記録する
    //! @param  [in] viewMatrix ビュー行列。カメラへ向ける板の向きの計算に使う
    void Begin(const Matrix4x4& viewMatrix)
    {
        m_quads.clear();
        // ビュー行列は行ベクトルの規約なので、列がカメラの基底になる
        m_right = Vector3(viewMatrix._11, viewMatrix._21, viewMatrix._31);
        m_up = Vector3(viewMatrix._12, viewMatrix._22, viewMatrix._32);
        m_forward = Vector3(viewMatrix._13, viewMatrix._23, viewMatrix._33);
    }

    //  Begin で記録したカメラの右方向（ワールド座標）を返す
    const Vector3& CameraRight() const { return m_right; }

    //  Begin で記録したカメラの上方向（ワールド座標）を返す
    const Vector3& CameraUp() const { return m_up; }

    //  Begin で記録したカメラの前方向（ワールド座標）を返す
    const Vector3& CameraForward() const { return m_forward; }

    //  カメラへ向いた長方形の板を積む
    //! @param  [in] center     板の中心（ワールド座標）
    //! @param  [in] halfWidth  幅の半分
    //! @param  [in] halfHeight 高さの半分
    //! @param  [in] rotation   画面内での回転（ラジアン）
    //! @param  [in] color      頂点色。アルファは不透明度
    //! @param  [in] style      描き方
    void Sprite(const Vector3& center, float halfWidth, float halfHeight, float rotation,
        const Color& color, const Style& style)
    {
        const float c = std::cos(rotation), s = std::sin(rotation);
        const Vector3 ax = (m_right * c + m_up * s) * halfWidth;
        const Vector3 ay = (m_up * c - m_right * s) * halfHeight;
        Flat(center, ax, ay, color, style);
    }

    //  カメラへ向いた正方形の板を積む。halfSize は一辺の半分
    void Sprite(const Vector3& center, float halfSize, float rotation, const Color& color, const Style& style)
    {
        Sprite(center, halfSize, halfSize, rotation, color, style);
    }

    //  from から to へ引き伸ばした板を積む。軸の周りでカメラへ向ける（火花の筋・飛ぶ破片）
    //! @param  [in] from       始点（ワールド座標）
    //! @param  [in] to         終点（ワールド座標）。画像の縦（V）が from から to に沿う
    //! @param  [in] halfWidth  幅の半分
    //! @param  [in] color      頂点色。アルファは不透明度
    //! @param  [in] style      描き方。Streak のような縦長の画像を使う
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

    //  2本の軸で張る板を積む（地面に寝かせた輪・焦げ跡など）
    //! @param  [in] center     板の中心（ワールド座標）
    //! @param  [in] axisX      横の軸。長さは幅の半分
    //! @param  [in] axisY      縦の軸。長さは高さの半分
    //! @param  [in] color      頂点色。アルファは不透明度
    //! @param  [in] style      描き方
    void Flat(const Vector3& center, const Vector3& axisX, const Vector3& axisY,
        const Color& color, const Style& style)
    {
        Quad(center - axisX + axisY, center + axisX + axisY,
            center - axisX - axisY, center + axisX - axisY,
            Vector2(0, 0), Vector2(1, 0), Vector2(0, 1), Vector2(1, 1),
            color, color, color, color, style);
    }

    //  4頂点を個別に指定した四角形を積む。頂点の並びは左上・右上・左下・右下
    //! @param  [in] p0～p3     頂点の位置（ワールド座標）
    //! @param  [in] t0～t3     頂点のテクスチャ座標
    //! @param  [in] c0～c3     頂点色。アルファは不透明度
    //! @param  [in] style      描き方
    //! @detail 板の数が上限に達している場合と、4頂点とも透明な場合は積みません。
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
        // 模様の位置は値が大きいと計算の精度が落ちて模様が崩れるため、512 で割った余りにする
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

    //  積んだ板が1枚も無いかどうかを返す
    bool Empty() const { return m_quads.empty(); }

    //  積んだ板を描いて空にする
    //! @param  [in] depthTest          true なら体や壁の向こう側は隠れる（深度は書き込まない）
    //! @param  [in] sortBackToFront    true なら遠い順に並べて描く。半透明の煙を混ぜる場合に使い、加算だけなら不要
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
        // 前のフレームの板が残らないよう、このフレームで使わない頂点は位置を原点、色を透明にする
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

        // 以降の描画へ影響しないよう、深度・ブレンド・カリングの設定を戻す
        Renderer::SetDepthEnable(true);
        Renderer::SetBlendState(BS_ALPHABLEND);
        Renderer::DisableCulling(true);
        m_quads.clear();
    }

private:
    //--------------------------------------------------------------
    //! 積んだ板1枚分の頂点と並べ替え用の奥行き
    //--------------------------------------------------------------
    struct QuadData
    {
        VERTEX_3D v[4];         //!< 左上・右上・左下・右下の頂点
        float depth = 0.0f;     //!< カメラの前方向に沿った中心の距離。遠い順に並べるときに使う
    };

    //--------------------------------------------------------------
    //! @name 積んだ板と頂点
    //--------------------------------------------------------------
    //!@{

    std::vector<QuadData> m_quads;          //!< このフレームに積んだ板
    std::vector<VERTEX_3D> m_vertices;      //!< 頂点バッファーへ送る頂点

    //!@}
    //--------------------------------------------------------------
    //! @name 描画リソース
    //--------------------------------------------------------------
    //!@{

    CVertexBuffer<VERTEX_3D> m_vertexBuffer;    //!< 板の頂点バッファー
    CIndexBuffer m_indexBuffer;                 //!< 板の頂点の並び
    CMaterial m_material;                       //!< 板のマテリアル
    CShader m_shader;                           //!< 板を描くシェーダー

    //! 深度を比べるが書き込まない設定
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> m_depthTestNoWrite;

    //! 乗算済みアルファの合成の設定。加算と半透明を1つの設定で描き分ける
    Microsoft::WRL::ComPtr<ID3D11BlendState> m_blendPremultiplied;

    //!@}
    //--------------------------------------------------------------
    //! @name Begin で記録したカメラの向き（ワールド座標）
    //--------------------------------------------------------------
    //!@{

    Vector3 m_right{ 1, 0, 0 };     //!< 右方向
    Vector3 m_up{ 0, 1, 0 };        //!< 上方向
    Vector3 m_forward{ 0, 0, 1 };   //!< 前方向

    //!@}
    //--------------------------------------------------------------
    //! @name 状態
    //--------------------------------------------------------------
    //!@{

    std::size_t m_maxQuads = 0;         //!< 1回の Flush で描画できる板の最大数
    std::size_t m_drawnVertices = 0;    //!< 前回の Flush で描画した頂点の数
    bool m_initialized = false;         //!< Initialize を終えたかどうか

    //!@}
};
