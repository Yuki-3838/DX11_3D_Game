//----------------------------------------------------------------------------
//! @file   GuildOutdoor.cpp
//! @brief  ギルドの扉の外に広がる、町の通りと草原と山の景色
//----------------------------------------------------------------------------
#include "GuildOutdoor.h"

#include "QuestPaper.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace
{
    //============================================================================
    //! @name 光と霞み
    //============================================================================
    //!@{

    const Vector3 SUN_TOWARD(0.55f, 0.8f, 0.25f);         //!< 日の光が来る向き。扉の側の上から差し、扉へ向いた面が明るい
    constexpr float SHADE_AMBIENT = 0.58f;                //!< 日の当たらない面の明るさ
    constexpr float SHADE_SUN = 0.55f;                    //!< 日の当たる面に足す明るさ
    constexpr float EXPOSURE = 1.2f;                      //!< 薄暗い部屋から見た外の、明るく見える度合い
    const Color HAZE_COLOR(1.06f, 1.05f, 1.00f, 1.0f);    //!< 遠くの物が霞んで近づく色
    constexpr float HAZE_DISTANCE = 2600.0f;              //!< 霞みが強まる距離の目安
    constexpr float MAX_HAZE = 0.82f;                     //!< 霞みの上限

    //!@}
    //============================================================================
    //! @name 配置。1 の長さがおよそ 10 センチメートル
    //============================================================================
    //!@{

    constexpr float ROAD_HALF_WIDTH = 17.0f;    //!< 土の道の幅の半分
    constexpr float ROAD_EDGE = 7.0f;           //!< 道の縁の、草へなじませて透かす幅
    constexpr float ROAD_LENGTH = 1600.0f;      //!< 扉から道の消える所までの距離
    constexpr float TOWN_END = 560.0f;          //!< 家が並ぶ所の終わりの、扉からの距離
    constexpr float GROUND_REACH = 5200.0f;     //!< 草の地面の広さ
    constexpr float HILL_RADIUS = 2700.0f;      //!< 丘の稜線の、扉からの距離
    constexpr float MOUNTAIN_RADIUS = 5400.0f;  //!< 山の稜線の、扉からの距離
    constexpr float SKY_RADIUS = 7500.0f;       //!< 空の球の半径。カメラの遠くの描画の限界より内側
    constexpr float CLOUD_RADIUS = 6600.0f;     //!< 雲を置く距離

    //!@}
    //============================================================================
    //! @name 色
    //============================================================================
    //!@{

    const Color GRASS_COLOR(0.82f, 0.88f, 0.70f, 1.0f);       //!< 草の画像に掛ける色
    const Color ROAD_COLOR(0.98f, 0.90f, 0.78f, 1.0f);        //!< 土の道の画像に掛ける色
    const Color TIMBER_COLOR(0.26f, 0.17f, 0.10f, 1.0f);      //!< 柱と梁の色
    const Color GLASS_COLOR(0.10f, 0.11f, 0.13f, 1.0f);       //!< 窓の奥の暗い色
    const Color STONE_COLOR(0.52f, 0.49f, 0.46f, 1.0f);       //!< 煙突の石の色
    const Color TRUNK_COLOR(0.30f, 0.22f, 0.15f, 1.0f);       //!< 木の幹の色
    const Color LEAF_COLOR(0.30f, 0.44f, 0.20f, 1.0f);        //!< 木の葉の色
    const Color FENCE_COLOR(0.48f, 0.38f, 0.28f, 1.0f);       //!< 柵の色

    //! 漆喰の壁の色。家ごとに選ぶ
    const std::array<Color, 4> PLASTER_COLORS = {
        Color(1.00f, 0.97f, 0.90f, 1.0f), Color(1.00f, 0.90f, 0.74f, 1.0f),
        Color(0.98f, 0.92f, 0.86f, 1.0f), Color(0.92f, 0.90f, 0.84f, 1.0f) };

    //! 屋根の色。家ごとに選ぶ
    const std::array<Color, 3> ROOF_COLORS = {
        Color(0.78f, 0.40f, 0.28f, 1.0f), Color(0.55f, 0.52f, 0.54f, 1.0f), Color(0.68f, 0.48f, 0.32f, 1.0f) };

    //! 鎧戸の色。家ごとに選ぶ
    const std::array<Color, 3> SHUTTER_COLORS = {
        Color(0.55f, 0.75f, 0.62f, 1.0f), Color(0.55f, 0.66f, 0.86f, 1.0f), Color(0.95f, 0.80f, 0.62f, 1.0f) };

    //!@}

    //  0〜1 の値を、両端で傾きが 0 になる曲線へ変える
    float SmoothStep01(float value)
    {
        const float t = std::clamp(value, 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }
}    // namespace

//----------------------------------------------------------------------------
//! 景色の形を作り、画像を読み込む
//----------------------------------------------------------------------------
void GuildOutdoor::Init(const Vector3& doorway)
{
    Dispose();
    m_doorway = doorway;
    m_random = 0x9E3779B9u;
    for (auto& batch : m_batches)
        batch = std::make_unique<Batch>();

    // 漆喰の写真は暗い灰色のため、明るくしてから読む。草の画像は絵の具のような緑のため、鮮やかさを落として黄色へ寄せる
    const std::string photos = "assets/texture/PolyHaven/";
    const auto load = [this](Surface surface, const std::string& path, const Color& tint, float saturation = 1.0f) {
        QuestPaper::LoadPhotoTexture(path, tint, m_batches[static_cast<size_t>(surface)]->texture, saturation);
    };
    load(Surface::Grass, "assets/texture/Grass01.jpg", Color(1.05f, 1.0f, 0.78f, 1.0f), 0.5f);
    load(Surface::Road, "assets/texture/sand_01_diff_2k.jpg", Color(1.0f, 1.0f, 1.0f, 1.0f));
    load(Surface::Plaster, photos + "plastered_stone_wall_diff_2k.jpg", Color(2.5f, 2.45f, 2.3f, 1.0f));
    load(Surface::Logs, photos + "beam_wall_01_diff_2k.jpg", Color(1.0f, 0.92f, 0.82f, 1.0f));
    load(Surface::Roof, photos + "brown_planks_05_diff_2k.jpg", Color(1.3f, 1.3f, 1.3f, 1.0f));
    load(Surface::Wood, photos + "medieval_wood_diff_2k.jpg", Color(1.2f, 1.2f, 1.2f, 1.0f));

    BuildSky();
    BuildClouds();
    BuildRidges();
    BuildGround();
    BuildTown();
    BuildCountryside();

    for (auto& batch : m_batches)
    {
        if (batch->indices.empty())
            continue;
        batch->vertexBuffer.Create(batch->vertices);
        batch->indexBuffer.Create(batch->indices);
        batch->indexCount = static_cast<unsigned int>(batch->indices.size());
        batch->vertices.clear();
        batch->vertices.shrink_to_fit();
        batch->indices.clear();
        batch->indices.shrink_to_fit();
    }

    m_shader.Create("shader/unlitTextureVS.hlsl", "shader/unlitTexturePS.hlsl");
    MATERIAL material{};
    material.Diffuse = Color(1.0f, 1.0f, 1.0f, 1.0f);
    m_material.Create(material);
    m_initialized = true;
}

//----------------------------------------------------------------------------
//! 頂点バッファーと画像を解放する
//----------------------------------------------------------------------------
void GuildOutdoor::Dispose()
{
    for (auto& batch : m_batches)
        batch.reset();
    m_initialized = false;
}

//----------------------------------------------------------------------------
//! 景色を描く
//----------------------------------------------------------------------------
void GuildOutdoor::Draw()
{
    if (!m_initialized)
        return;
    Matrix4x4 world = Matrix4x4::Identity;
    Renderer::SetWorldMatrix(&world);
    ID3D11DeviceContext* context = Renderer::GetDeviceContext();
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_shader.SetGPU();
    // 板や柵は表と裏の両方から見えるため、面を消さずに描く
    Renderer::DisableCulling(false);
    Renderer::SetBlendState(BS_ALPHABLEND);

    // 空と雲を先に描き、道は草の後に描いて縁を草へ重ねる
    for (auto& batch : m_batches)
    {
        if (!batch || batch->indexCount == 0)
            continue;
        MATERIAL material{};
        material.Diffuse = Color(1.0f, 1.0f, 1.0f, 1.0f);
        material.TextureEnable = batch->texture ? TRUE : FALSE;
        m_material.SetMaterial(material);
        if (batch->texture)
        {
            ID3D11ShaderResourceView* texture = batch->texture.Get();
            context->PSSetShaderResources(0, 1, &texture);
        }
        batch->vertexBuffer.SetGPU();
        batch->indexBuffer.SetGPU();
        context->DrawIndexed(batch->indexCount, 0, 0);
    }
    Renderer::DisableCulling(true);
}

//----------------------------------------------------------------------------
//! 扉から外へ向かう距離と横の位置と高さから、ワールド座標を返す
//----------------------------------------------------------------------------
Vector3 GuildOutdoor::Place(float out, float y, float side) const
{
    return Vector3(m_doorway.x - out, y, m_doorway.z + side);
}

//----------------------------------------------------------------------------
//! 日の光の向きと遠くの霞みを焼き込んだ頂点の色を返す
//----------------------------------------------------------------------------
Color GuildOutdoor::Shade(const Color& base, const Vector3& normal, const Vector3& position, float alpha) const
{
    Vector3 sun = SUN_TOWARD;
    sun.Normalize();
    Vector3 facing = normal;
    if (facing.LengthSquared() > 0.0f)
        facing.Normalize();
    const float light = (SHADE_AMBIENT + SHADE_SUN * std::max(0.0f, facing.Dot(sun))) * EXPOSURE;
    const float dx = position.x - m_doorway.x;
    const float dz = position.z - m_doorway.z;
    const float distance = std::sqrt(dx * dx + dz * dz);
    const float haze = MAX_HAZE * (1.0f - std::exp(-distance / HAZE_DISTANCE));
    Color color(base.x * light, base.y * light, base.z * light, 1.0f);
    color = Color::Lerp(color, HAZE_COLOR, haze);
    color.w = alpha;
    return color;
}

//----------------------------------------------------------------------------
//! 頂点を1つ加える
//----------------------------------------------------------------------------
unsigned int GuildOutdoor::AddVertex(Surface surface, const Vector3& position, const Color& color, const Vector2& uv)
{
    Batch& batch = *m_batches[static_cast<size_t>(surface)];
    VERTEX_3D vertex{};
    vertex.Position = position;
    vertex.Normal = Vector3(0.0f, 1.0f, 0.0f);
    vertex.Diffuse = color;
    vertex.TexCoord = uv;
    batch.vertices.push_back(vertex);
    return static_cast<unsigned int>(batch.vertices.size() - 1);
}

//----------------------------------------------------------------------------
//! 三角形を1枚加える
//----------------------------------------------------------------------------
void GuildOutdoor::AddTriangle(Surface surface, unsigned int a, unsigned int b, unsigned int c)
{
    Batch& batch = *m_batches[static_cast<size_t>(surface)];
    batch.indices.insert(batch.indices.end(), { a, b, c });
}

//----------------------------------------------------------------------------
//! 4つの角で囲んだ面を加える
//----------------------------------------------------------------------------
void GuildOutdoor::AddFace(Surface surface, const std::array<Vector3, 4>& corners, const Vector3& normal,
    const Color& base, const std::array<Vector2, 4>& uvs)
{
    std::array<unsigned int, 4> index{};
    for (size_t i = 0; i < 4; ++i)
        index[i] = AddVertex(surface, corners[i], Shade(base, normal, corners[i]), uvs[i]);
    AddTriangle(surface, index[0], index[1], index[2]);
    AddTriangle(surface, index[0], index[2], index[3]);
}

//----------------------------------------------------------------------------
//! 軸に沿った箱を加える
//----------------------------------------------------------------------------
void GuildOutdoor::AddBox(Surface surface, const Vector3& minimum, const Vector3& maximum, const Color& base, float tile)
{
    const Vector3& a = minimum;
    const Vector3& b = maximum;
    // 側面は上の辺を v = 0 とし、横の位置をそのまま u にして、隣の面と模様をつなげる
    const auto uv = [tile](float u, float v) { return Vector2(u / tile, v / tile); };
    const float h = b.y - a.y;
    AddFace(surface, { Vector3(b.x, b.y, a.z), Vector3(b.x, b.y, b.z), Vector3(b.x, a.y, b.z), Vector3(b.x, a.y, a.z) },
        Vector3(1.0f, 0.0f, 0.0f), base, { uv(a.z, 0.0f), uv(b.z, 0.0f), uv(b.z, h), uv(a.z, h) });
    AddFace(surface, { Vector3(a.x, b.y, b.z), Vector3(a.x, b.y, a.z), Vector3(a.x, a.y, a.z), Vector3(a.x, a.y, b.z) },
        Vector3(-1.0f, 0.0f, 0.0f), base, { uv(b.z, 0.0f), uv(a.z, 0.0f), uv(a.z, h), uv(b.z, h) });
    AddFace(surface, { Vector3(a.x, b.y, b.z), Vector3(b.x, b.y, b.z), Vector3(b.x, a.y, b.z), Vector3(a.x, a.y, b.z) },
        Vector3(0.0f, 0.0f, 1.0f), base, { uv(a.x, 0.0f), uv(b.x, 0.0f), uv(b.x, h), uv(a.x, h) });
    AddFace(surface, { Vector3(b.x, b.y, a.z), Vector3(a.x, b.y, a.z), Vector3(a.x, a.y, a.z), Vector3(b.x, a.y, a.z) },
        Vector3(0.0f, 0.0f, -1.0f), base, { uv(b.x, 0.0f), uv(a.x, 0.0f), uv(a.x, h), uv(b.x, h) });
    AddFace(surface, { Vector3(a.x, b.y, a.z), Vector3(b.x, b.y, a.z), Vector3(b.x, b.y, b.z), Vector3(a.x, b.y, b.z) },
        Vector3(0.0f, 1.0f, 0.0f), base, { uv(a.x, a.z), uv(b.x, a.z), uv(b.x, b.z), uv(a.x, b.z) });
}

//----------------------------------------------------------------------------
//! 丸い塊を加える
//----------------------------------------------------------------------------
void GuildOutdoor::AddBlob(const Vector3& center, float radius, const Color& base)
{
    constexpr int SLICES = 12;
    constexpr int STACKS = 7;
    constexpr float PI_F = 3.14159265f;
    // 縁が真円にならないように、頂点ごとに半径を少しずつ変える。一周の最後は最初の頂点を使い、継ぎ目を閉じる
    const unsigned int top = AddVertex(Surface::Plain, center + Vector3(0.0f, radius * 0.82f, 0.0f),
        Shade(base, Vector3(0.0f, 1.0f, 0.0f), center), Vector2(0.0f, 0.0f));
    std::vector<unsigned int> previous;
    for (int stack = 1; stack < STACKS; ++stack)
    {
        const float polar = PI_F * static_cast<float>(stack) / static_cast<float>(STACKS);
        std::vector<unsigned int> current;
        for (int slice = 0; slice < SLICES; ++slice)
        {
            const float azimuth = 2.0f * PI_F * static_cast<float>(slice) / static_cast<float>(SLICES);
            const Vector3 direction(std::sin(polar) * std::cos(azimuth), std::cos(polar), std::sin(polar) * std::sin(azimuth));
            const float lump = RandomRange(0.86f, 1.08f);
            const Vector3 position = center + Vector3(direction.x, direction.y * 0.82f, direction.z) * (radius * lump);
            // 下の側ほど葉の陰になるため暗くする
            const float under = 0.72f + 0.28f * (direction.y * 0.5f + 0.5f);
            current.push_back(AddVertex(Surface::Plain, position, Shade(base * under, direction, position), Vector2(0.0f, 0.0f)));
        }
        for (int slice = 0; slice < SLICES; ++slice)
        {
            const int next = (slice + 1) % SLICES;
            if (previous.empty())
                AddTriangle(Surface::Plain, top, current[slice], current[next]);
            else
            {
                AddTriangle(Surface::Plain, previous[slice], current[slice], current[next]);
                AddTriangle(Surface::Plain, previous[slice], current[next], previous[next]);
            }
        }
        previous = current;
    }
    const unsigned int bottom = AddVertex(Surface::Plain, center - Vector3(0.0f, radius * 0.82f, 0.0f),
        Shade(base * 0.7f, Vector3(0.0f, -1.0f, 0.0f), center), Vector2(0.0f, 0.0f));
    for (int slice = 0; slice < SLICES; ++slice)
        AddTriangle(Surface::Plain, previous[slice], bottom, previous[(slice + 1) % SLICES]);
}

//----------------------------------------------------------------------------
//! 空を加える
//----------------------------------------------------------------------------
void GuildOutdoor::BuildSky()
{
    constexpr int SEGMENTS = 48;
    constexpr int RINGS = 14;
    constexpr float PI_F = 3.14159265f;
    const Color horizon(1.08f, 1.08f, 1.04f, 1.0f);
    const Color low(0.74f, 0.86f, 1.00f, 1.0f);
    const Color zenith(0.40f, 0.60f, 0.94f, 1.0f);
    const Vector3 center = m_doorway;
    std::vector<unsigned int> previous;
    for (int ring = 0; ring <= RINGS; ++ring)
    {
        // 地平線より少し下から始め、遠くの山の下で空が途切れないようにする
        const float elevation = -0.08f + (PI_F * 0.5f + 0.08f) * static_cast<float>(ring) / static_cast<float>(RINGS);
        const float height = std::max(0.0f, std::sin(elevation));
        const Color color = height < 0.22f ? Color::Lerp(horizon, low, height / 0.22f)
                                           : Color::Lerp(low, zenith, std::min(1.0f, (height - 0.22f) / 0.6f));
        std::vector<unsigned int> current;
        for (int segment = 0; segment < SEGMENTS; ++segment)
        {
            const float azimuth = 2.0f * PI_F * static_cast<float>(segment) / static_cast<float>(SEGMENTS);
            const Vector3 position = center + Vector3(std::cos(elevation) * std::cos(azimuth), std::sin(elevation),
                std::cos(elevation) * std::sin(azimuth)) * SKY_RADIUS;
            current.push_back(AddVertex(Surface::Plain, position, color, Vector2(0.0f, 0.0f)));
        }
        if (!previous.empty())
        {
            for (int segment = 0; segment < SEGMENTS; ++segment)
            {
                const int next = (segment + 1) % SEGMENTS;
                AddTriangle(Surface::Plain, previous[segment], current[segment], current[next]);
                AddTriangle(Surface::Plain, previous[segment], current[next], previous[next]);
            }
        }
        previous = current;
    }
}

//----------------------------------------------------------------------------
//! 空に浮かぶ雲を加える
//----------------------------------------------------------------------------
void GuildOutdoor::BuildClouds()
{
    constexpr int CLOUDS = 16;
    constexpr int PUFFS = 5;
    constexpr int EDGE = 18;
    constexpr float PI_F = 3.14159265f;
    for (int cloud = 0; cloud < CLOUDS; ++cloud)
    {
        // 扉の外の向き (-X) を中心に左右へ散らす
        const float azimuth = PI_F + RandomRange(-1.3f, 1.3f);
        const float elevation = RandomRange(0.05f, 0.30f);
        const Vector3 direction(std::cos(elevation) * std::cos(azimuth), std::sin(elevation), std::cos(elevation) * std::sin(azimuth));
        const Vector3 cloudCenter = m_doorway + direction * CLOUD_RADIUS;
        // 雲の面は扉の方へ向ける
        Vector3 across = Vector3(0.0f, 1.0f, 0.0f).Cross(direction);
        across.Normalize();
        const float size = RandomRange(0.7f, 1.4f);
        for (int puff = 0; puff < PUFFS; ++puff)
        {
            const float spread = (static_cast<float>(puff) - (PUFFS - 1) * 0.5f) / static_cast<float>(PUFFS);
            const Vector3 puffCenter = cloudCenter + across * (spread * 1400.0f * size) +
                Vector3(0.0f, RandomRange(-40.0f, 90.0f) * size * (1.0f - std::abs(spread)), 0.0f);
            const float radiusX = RandomRange(320.0f, 560.0f) * size;
            const float radiusY = RandomRange(110.0f, 200.0f) * size * (1.2f - std::abs(spread));
            const unsigned int middle = AddVertex(Surface::Plain, puffCenter, Color(1.12f, 1.12f, 1.12f, 0.55f), Vector2(0.0f, 0.0f));
            std::vector<unsigned int> edge;
            for (int i = 0; i < EDGE; ++i)
            {
                const float angle = 2.0f * PI_F * static_cast<float>(i) / static_cast<float>(EDGE);
                const float below = std::sin(angle) < 0.0f ? 0.6f : 1.0f;    // 雲の底は平らにする
                const Vector3 position = puffCenter + across * (std::cos(angle) * radiusX) +
                    Vector3(0.0f, std::sin(angle) * radiusY * below, 0.0f);
                edge.push_back(AddVertex(Surface::Plain, position, Color(1.0f, 1.02f, 1.06f, 0.0f), Vector2(0.0f, 0.0f)));
            }
            for (int i = 0; i < EDGE; ++i)
                AddTriangle(Surface::Plain, middle, edge[i], edge[(i + 1) % EDGE]);
        }
    }
}

//----------------------------------------------------------------------------
//! 遠くの山と、その手前の丘の稜線を加える
//----------------------------------------------------------------------------
void GuildOutdoor::BuildRidges()
{
    constexpr int SEGMENTS = 220;
    constexpr float PI_F = 3.14159265f;
    struct Ridge
    {
        float radius;     // 扉からの距離
        float base;       // 稜線の低い所の高さ
        float rise;       // 稜線の高さの振れ幅
        Color color;      // 日なたでの色
    };
    const std::array<Ridge, 2> ridges = { {
        { MOUNTAIN_RADIUS, 220.0f, 620.0f, Color(0.46f, 0.54f, 0.66f, 1.0f) },
        { HILL_RADIUS, 40.0f, 190.0f, Color(0.38f, 0.52f, 0.30f, 1.0f) } } };
    for (const Ridge& ridge : ridges)
    {
        // 振動数の違う波を重ねて、なだらかな峰と細かい起伏を作る
        std::array<float, 6> phase{};
        for (float& value : phase)
            value = RandomRange(0.0f, 2.0f * PI_F);
        const std::array<float, 6> frequency = { 2.0f, 3.0f, 7.0f, 13.0f, 29.0f, 53.0f };
        const std::array<float, 6> amplitude = { 0.34f, 0.26f, 0.18f, 0.12f, 0.06f, 0.04f };
        std::vector<unsigned int> top;
        std::vector<unsigned int> bottom;
        for (int segment = 0; segment < SEGMENTS; ++segment)
        {
            const float azimuth = 2.0f * PI_F * static_cast<float>(segment) / static_cast<float>(SEGMENTS);
            float wave = 0.0f;
            for (size_t k = 0; k < frequency.size(); ++k)
                wave += amplitude[k] * (0.5f + 0.5f * std::sin(frequency[k] * azimuth + phase[k]));
            const Vector3 outward(std::cos(azimuth), 0.0f, std::sin(azimuth));
            const Vector3 foot = m_doorway + outward * ridge.radius + Vector3(0.0f, -80.0f, 0.0f);
            const Vector3 peak = m_doorway + outward * ridge.radius + Vector3(0.0f, ridge.base + ridge.rise * wave, 0.0f);
            // 稜線は扉の方へ向いた斜面として明るさを付け、裾は霞ませる
            const Vector3 slope = -outward + Vector3(0.0f, 0.8f, 0.0f);
            top.push_back(AddVertex(Surface::Plain, peak, Shade(ridge.color, slope, peak), Vector2(0.0f, 0.0f)));
            bottom.push_back(AddVertex(Surface::Plain, foot,
                Color::Lerp(Shade(ridge.color, slope, foot), HAZE_COLOR, 0.35f), Vector2(0.0f, 0.0f)));
        }
        for (int segment = 0; segment < SEGMENTS; ++segment)
        {
            const int next = (segment + 1) % SEGMENTS;
            AddTriangle(Surface::Plain, top[segment], top[next], bottom[next]);
            AddTriangle(Surface::Plain, top[segment], bottom[next], bottom[segment]);
        }
    }
}

//----------------------------------------------------------------------------
//! 草の地面と土の道を加える
//----------------------------------------------------------------------------
void GuildOutdoor::BuildGround()
{
    // 草の地面。扉の近くほど細かく分け、頂点の色で草の濃い所と薄い所のむらを付ける
    constexpr int ROWS = 56;
    constexpr int COLUMNS = 64;
    constexpr float GRASS_TILE = 30.0f;
    const auto spacing = [](int index, int count) {
        const float t = static_cast<float>(index) / static_cast<float>(count);
        return t * t;
    };
    std::vector<unsigned int> previous;
    for (int row = 0; row <= ROWS; ++row)
    {
        const float out = GROUND_REACH * spacing(row, ROWS);
        std::vector<unsigned int> current;
        for (int column = 0; column <= COLUMNS; ++column)
        {
            const float signedT = static_cast<float>(column) / static_cast<float>(COLUMNS) * 2.0f - 1.0f;
            const float side = GROUND_REACH * signedT * std::abs(signedT);
            const Vector3 position = Place(out, 0.0f, side);
            const float patch = 0.86f + 0.10f * std::sin(out * 0.011f + side * 0.007f) +
                0.08f * std::sin(out * 0.004f - side * 0.013f + 1.7f);
            current.push_back(AddVertex(Surface::Grass, position,
                Shade(GRASS_COLOR * patch, Vector3(0.0f, 1.0f, 0.0f), position),
                Vector2(side / GRASS_TILE, out / GRASS_TILE)));
        }
        if (!previous.empty())
        {
            for (int column = 0; column < COLUMNS; ++column)
            {
                AddTriangle(Surface::Grass, previous[column], previous[column + 1], current[column + 1]);
                AddTriangle(Surface::Grass, previous[column], current[column + 1], current[column]);
            }
        }
        previous = current;
    }

    // 土の道。縁は透かして草へなじませ、遠くでは道ごと薄れて消える
    constexpr float ROAD_STEP = 16.0f;
    constexpr float ROAD_TILE = 44.0f;
    constexpr float ROAD_FADE = 450.0f;
    previous.clear();
    for (float out = 0.0f; out <= ROAD_LENGTH; out += ROAD_STEP)
    {
        const float center = RoadCenter(out);
        const float halfWidth = ROAD_HALF_WIDTH * (1.0f + 0.12f * std::sin(out * 0.017f)) * (out > TOWN_END ? 0.85f : 1.0f);
        const float fade = std::clamp((ROAD_LENGTH - out) / ROAD_FADE, 0.0f, 1.0f);
        const std::array<float, 4> offsets = {
            -halfWidth - ROAD_EDGE + RandomRange(-1.5f, 1.5f), -halfWidth + ROAD_EDGE * 0.4f,
            halfWidth - ROAD_EDGE * 0.4f, halfWidth + ROAD_EDGE + RandomRange(-1.5f, 1.5f) };
        const std::array<float, 4> alphas = { 0.0f, 1.0f, 1.0f, 0.0f };
        std::vector<unsigned int> current;
        for (size_t i = 0; i < offsets.size(); ++i)
        {
            const float side = center + offsets[i];
            const Vector3 position = Place(out, 0.35f, side);
            current.push_back(AddVertex(Surface::Road, position,
                Shade(ROAD_COLOR, Vector3(0.0f, 1.0f, 0.0f), position, alphas[i] * fade),
                Vector2(side / ROAD_TILE, out / ROAD_TILE)));
        }
        if (!previous.empty())
        {
            for (size_t i = 0; i + 1 < current.size(); ++i)
            {
                AddTriangle(Surface::Road, previous[i], previous[i + 1], current[i + 1]);
                AddTriangle(Surface::Road, previous[i], current[i + 1], current[i]);
            }
        }
        previous = current;
    }
}

//----------------------------------------------------------------------------
//! 道の両側に並ぶ家を加える
//----------------------------------------------------------------------------
void GuildOutdoor::BuildTown()
{
    for (float sideSign : { -1.0f, 1.0f })
    {
        // 扉から見て右 (+Z) の側は、扉の前を草原のまま空け、遠くにだけ家を建てる。左 (-Z) の側は扉の近くから家を並べる
        float out = sideSign > 0.0f ? RandomRange(320.0f, 360.0f) : RandomRange(16.0f, 30.0f);
        while (out < TOWN_END)
        {
            const float width = RandomRange(62.0f, 88.0f);
            const float front = ROAD_HALF_WIDTH + RandomRange(10.0f, 18.0f);
            const float depth = RandomRange(55.0f, 75.0f);
            const float height = RandomRange(40.0f, 58.0f);
            const bool logs = Random01() < 0.3f;
            const bool ridgeAlongStreet = Random01() < 0.5f;
            BuildHouse(out, width, sideSign, front, depth, height, logs, ridgeAlongStreet);
            // 家と家の間には路地を空け、奥の草原と丘が見えるようにする
            out += width + RandomRange(12.0f, 28.0f);
        }
    }
}

//----------------------------------------------------------------------------
//! 家を1軒加える
//----------------------------------------------------------------------------
void GuildOutdoor::BuildHouse(float out, float width, float sideSign, float front, float depth, float height,
    bool logs, bool ridgeAlongStreet)
{
    const Surface wallSurface = logs ? Surface::Logs : Surface::Plaster;
    const Color wallColor = logs ? Color(1.0f, 1.0f, 1.0f, 1.0f) : PLASTER_COLORS[static_cast<size_t>(Random01() * PLASTER_COLORS.size()) % PLASTER_COLORS.size()];
    const float wallTile = logs ? 16.0f : 48.0f;
    const Color roofColor = ROOF_COLORS[static_cast<size_t>(Random01() * ROOF_COLORS.size()) % ROOF_COLORS.size()];
    const Color shutterColor = SHUTTER_COLORS[static_cast<size_t>(Random01() * SHUTTER_COLORS.size()) % SHUTTER_COLORS.size()];

    // 壁の箱。ワールドの X は扉から外へ向かうほど小さくなる
    const Vector3 nearFront = Place(out, 0.0f, sideSign * front);
    const Vector3 farBack = Place(out + width, height, sideSign * (front + depth));
    const Vector3 minimum = Vector3::Min(nearFront, farBack);
    const Vector3 maximum = Vector3::Max(nearFront, farBack);
    AddBox(wallSurface, minimum, maximum, wallColor, wallTile);

    // 漆喰の家は、角の柱と、床の高さの梁と、軒の梁を壁から少し出して付ける
    if (!logs)
    {
        constexpr float POST = 2.6f;
        constexpr float OUTSET = 0.5f;
        const Vector3 grow(OUTSET, 0.0f, OUTSET);
        for (float x : { minimum.x, maximum.x - POST })
            for (float z : { minimum.z, maximum.z - POST })
                AddBox(Surface::Plain, Vector3(x, 0.0f, z) - grow, Vector3(x + POST, height, z + POST) + grow, TIMBER_COLOR, 1.0f);
        for (float y : { height * 0.5f - 1.2f, height - 2.4f })
            AddBox(Surface::Plain, Vector3(minimum.x, y, minimum.z) - grow, Vector3(maximum.x, y + 2.4f, maximum.z) + grow,
                TIMBER_COLOR, 1.0f);
    }

    // 屋根。軒を壁より外へ出し、棟の向きに合わせて2枚の斜面と、両端の三角の壁を作る
    constexpr float OVERHANG = 4.0f;
    const float spanAlongStreet = maximum.x - minimum.x;
    const float spanAcross = maximum.z - minimum.z;
    const float span = ridgeAlongStreet ? spanAcross : spanAlongStreet;
    const float ridgeHeight = height + span * RandomRange(0.32f, 0.45f);
    const float eave = height - 1.0f;
    const auto roofUv = [](float u, float v) { return Vector2(u / 22.0f, v / 22.0f); };
    if (ridgeAlongStreet)
    {
        const float midZ = (minimum.z + maximum.z) * 0.5f;
        const float x0 = minimum.x - OVERHANG;
        const float x1 = maximum.x + OVERHANG;
        const float slopeLength = std::sqrt((span * 0.5f + OVERHANG) * (span * 0.5f + OVERHANG) + (ridgeHeight - eave) * (ridgeHeight - eave));
        for (float sign : { -1.0f, 1.0f })
        {
            const float edgeZ = midZ + sign * (span * 0.5f + OVERHANG);
            Vector3 normal(0.0f, span * 0.5f + OVERHANG, sign * (ridgeHeight - eave));
            AddFace(Surface::Roof, { Vector3(x0, ridgeHeight, midZ), Vector3(x1, ridgeHeight, midZ), Vector3(x1, eave, edgeZ), Vector3(x0, eave, edgeZ) },
                normal, roofColor, { roofUv(x0, 0.0f), roofUv(x1, 0.0f), roofUv(x1, slopeLength), roofUv(x0, slopeLength) });
        }
        for (float x : { minimum.x, maximum.x })
        {
            const Vector3 normal(x == minimum.x ? -1.0f : 1.0f, 0.0f, 0.0f);
            const unsigned int a = AddVertex(wallSurface, Vector3(x, height, minimum.z), Shade(wallColor, normal, Vector3(x, height, minimum.z)), Vector2(minimum.z / wallTile, 0.0f));
            const unsigned int b = AddVertex(wallSurface, Vector3(x, height, maximum.z), Shade(wallColor, normal, Vector3(x, height, maximum.z)), Vector2(maximum.z / wallTile, 0.0f));
            const unsigned int c = AddVertex(wallSurface, Vector3(x, ridgeHeight, midZ), Shade(wallColor, normal, Vector3(x, ridgeHeight, midZ)), Vector2(midZ / wallTile, -(ridgeHeight - height) / wallTile));
            AddTriangle(wallSurface, a, b, c);
        }
    }
    else
    {
        const float midX = (minimum.x + maximum.x) * 0.5f;
        const float z0 = minimum.z - OVERHANG;
        const float z1 = maximum.z + OVERHANG;
        const float slopeLength = std::sqrt((span * 0.5f + OVERHANG) * (span * 0.5f + OVERHANG) + (ridgeHeight - eave) * (ridgeHeight - eave));
        for (float sign : { -1.0f, 1.0f })
        {
            const float edgeX = midX + sign * (span * 0.5f + OVERHANG);
            Vector3 normal(sign * (ridgeHeight - eave), span * 0.5f + OVERHANG, 0.0f);
            AddFace(Surface::Roof, { Vector3(midX, ridgeHeight, z0), Vector3(midX, ridgeHeight, z1), Vector3(edgeX, eave, z1), Vector3(edgeX, eave, z0) },
                normal, roofColor, { roofUv(z0, 0.0f), roofUv(z1, 0.0f), roofUv(z1, slopeLength), roofUv(z0, slopeLength) });
        }
        for (float z : { minimum.z, maximum.z })
        {
            const Vector3 normal(0.0f, 0.0f, z == minimum.z ? -1.0f : 1.0f);
            const unsigned int a = AddVertex(wallSurface, Vector3(minimum.x, height, z), Shade(wallColor, normal, Vector3(minimum.x, height, z)), Vector2(minimum.x / wallTile, 0.0f));
            const unsigned int b = AddVertex(wallSurface, Vector3(maximum.x, height, z), Shade(wallColor, normal, Vector3(maximum.x, height, z)), Vector2(maximum.x / wallTile, 0.0f));
            const unsigned int c = AddVertex(wallSurface, Vector3(midX, ridgeHeight, z), Shade(wallColor, normal, Vector3(midX, ridgeHeight, z)), Vector2(midX / wallTile, -(ridgeHeight - height) / wallTile));
            AddTriangle(wallSurface, a, b, c);
        }
    }

    // 煙突。棟の近くに石を積む
    {
        const float cx = ridgeAlongStreet ? minimum.x + spanAlongStreet * RandomRange(0.2f, 0.8f) : (minimum.x + maximum.x) * 0.5f + RandomRange(4.0f, 9.0f);
        const float cz = ridgeAlongStreet ? (minimum.z + maximum.z) * 0.5f + RandomRange(4.0f, 9.0f) : minimum.z + spanAcross * RandomRange(0.25f, 0.75f);
        AddBox(Surface::Plain, Vector3(cx - 3.2f, height, cz - 3.2f), Vector3(cx + 3.2f, ridgeHeight + 9.0f, cz + 3.2f), STONE_COLOR, 1.0f);
    }

    // 窓と扉。通りに面した壁と、ギルドの扉の側を向いた壁に付ける
    // start は壁の左下の角、along は壁に沿った向き、normal は壁の外向き
    const auto openings = [&](const Vector3& start, const Vector3& along, float length, const Vector3& normal, bool withDoor) {
        const int slots = std::max(1, static_cast<int>(length / 24.0f));
        const float step = length / static_cast<float>(slots);
        const Vector3 up(0.0f, 1.0f, 0.0f);
        const auto quad = [&](Surface surface, const Vector3& center, float w, float h, float outset, const Color& color, float tile) {
            const Vector3 c = center + normal * outset;
            const Vector3 halfW = along * (w * 0.5f);
            const Vector3 halfH = up * (h * 0.5f);
            AddFace(surface, { c - halfW + halfH, c + halfW + halfH, c + halfW - halfH, c - halfW - halfH }, normal, color,
                { Vector2(0.0f, 0.0f), Vector2(w / tile, 0.0f), Vector2(w / tile, h / tile), Vector2(0.0f, h / tile) });
        };
        const int doorSlot = withDoor ? slots / 2 : -1;
        for (int slot = 0; slot < slots; ++slot)
        {
            const Vector3 base = start + along * (step * (static_cast<float>(slot) + 0.5f));
            for (int floor = 0; floor < 2; ++floor)
            {
                if (floor == 0 && slot == doorSlot)
                {
                    quad(Surface::Plain, base + up * 10.0f, 13.0f, 21.0f, 0.3f, TIMBER_COLOR, 1.0f);
                    quad(Surface::Wood, base + up * 9.5f, 10.5f, 19.0f, 0.45f, Color(0.85f, 0.75f, 0.65f, 1.0f), 30.0f);
                    continue;
                }
                const float y = floor == 0 ? height * 0.26f : height * 0.72f;
                quad(Surface::Plain, base + up * y, 10.5f, 13.0f, 0.3f, TIMBER_COLOR, 1.0f);
                quad(Surface::Plain, base + up * y, 8.0f, 10.5f, 0.45f, GLASS_COLOR, 1.0f);
                // 鎧戸を窓の両脇に開いて付ける
                for (float sideOfWindow : { -1.0f, 1.0f })
                    quad(Surface::Wood, base + up * y + along * (sideOfWindow * 7.6f), 4.6f, 11.5f, 0.4f, shutterColor, 26.0f);
            }
        }
    };
    const float streetZ = sideSign > 0.0f ? minimum.z : maximum.z;
    const Vector3 streetNormal(0.0f, 0.0f, -sideSign);
    openings(Vector3(maximum.x, 0.0f, streetZ), Vector3(-1.0f, 0.0f, 0.0f), spanAlongStreet, streetNormal, true);
    const Vector3 guildNormal(1.0f, 0.0f, 0.0f);
    openings(Vector3(maximum.x, 0.0f, sideSign > 0.0f ? minimum.z : maximum.z), Vector3(0.0f, 0.0f, sideSign), spanAcross, guildNormal, false);
}

//----------------------------------------------------------------------------
//! 町の外の草原に、木と道沿いの柵を加える
//----------------------------------------------------------------------------
void GuildOutdoor::BuildCountryside()
{
    // 道沿いの柵。杭を並べ、杭の間に2本の横木を渡す
    constexpr float FENCE_START = TOWN_END + 40.0f;
    constexpr float FENCE_END = 1250.0f;
    constexpr float POST_STEP = 26.0f;
    for (float sideSign : { -1.0f, 1.0f })
    {
        Vector3 previousPost{};
        bool hasPrevious = false;
        for (float out = FENCE_START; out <= FENCE_END; out += POST_STEP)
        {
            const Vector3 post = Place(out, 0.0f, RoadCenter(out) + sideSign * (ROAD_HALF_WIDTH + 16.0f));
            AddBox(Surface::Plain, post - Vector3(0.8f, 0.0f, 0.8f), post + Vector3(0.8f, 9.5f, 0.8f), FENCE_COLOR, 1.0f);
            if (hasPrevious)
            {
                for (float y : { 4.0f, 7.6f })
                {
                    const Vector3 up(0.0f, 0.6f, 0.0f);
                    const Vector3 a = previousPost + Vector3(0.0f, y, 0.0f);
                    const Vector3 b = post + Vector3(0.0f, y, 0.0f);
                    AddFace(Surface::Plain, { a + up, b + up, b - up, a - up }, Vector3(1.0f, 0.3f, 0.0f), FENCE_COLOR,
                        { Vector2(0.0f, 0.0f), Vector2(1.0f, 0.0f), Vector2(1.0f, 1.0f), Vector2(0.0f, 1.0f) });
                }
            }
            previousPost = post;
            hasPrevious = true;
        }
    }

    // 木。町の外の草原に散らし、家の裏にも少し置く。道と家には重ねない
    const auto addTree = [this](const Vector3& foot, float scale) {
        const float trunkHeight = RandomRange(14.0f, 20.0f) * scale;
        const float trunkHalf = 1.8f * scale;
        AddBox(Surface::Plain, foot - Vector3(trunkHalf, 0.0f, trunkHalf), foot + Vector3(trunkHalf, trunkHeight + 6.0f * scale, trunkHalf),
            TRUNK_COLOR, 1.0f);
        // 葉の茂みは、中の暗い大きな塊の周りに、明るさと黄みの違う小さな塊を重ねる。1つの丸に見えないようにする
        const Color leaves = LEAF_COLOR * RandomRange(0.85f, 1.15f);
        const Vector3 crown = foot + Vector3(0.0f, trunkHeight + 10.0f * scale, 0.0f);
        AddBlob(crown, 13.0f * scale, leaves * 0.8f);
        constexpr int CLUMPS = 9;
        for (int i = 0; i < CLUMPS; ++i)
        {
            const float angle = 6.2832f * (static_cast<float>(i) + RandomRange(0.0f, 0.6f)) / static_cast<float>(CLUMPS);
            const float reach = RandomRange(8.0f, 12.0f) * scale;
            const Vector3 offset(std::cos(angle) * reach, RandomRange(-5.0f, 9.0f) * scale, std::sin(angle) * reach);
            const Color tint(RandomRange(0.9f, 1.15f), RandomRange(0.9f, 1.1f), RandomRange(0.75f, 1.0f), 1.0f);
            AddBlob(crown + offset, RandomRange(6.5f, 9.5f) * scale, leaves * tint);
        }
        AddBlob(crown + Vector3(RandomRange(-3.0f, 3.0f), 11.0f, RandomRange(-3.0f, 3.0f)) * scale, 8.0f * scale, leaves * 1.12f);
    };
    int placed = 0;
    for (int attempt = 0; attempt < 600 && placed < 110; ++attempt)
    {
        const float out = RandomRange(220.0f, 3600.0f);
        const float side = RandomRange(-2800.0f, 2800.0f) * SmoothStep01(out / 1200.0f + 0.2f);
        if (std::abs(side - RoadCenter(out)) < ROAD_HALF_WIDTH + 40.0f)
            continue;
        // 家の並ぶ所は避ける。左の側は扉の近くから、右の側は遠くにだけ家がある
        const bool besideHouses = side < 0.0f ? out < TOWN_END + 30.0f : (out > 300.0f && out < TOWN_END + 30.0f);
        if (besideHouses && std::abs(side) < 140.0f)
            continue;
        addTree(Place(out, 0.0f, side), RandomRange(0.8f, 1.5f));
        ++placed;
    }
    // 扉の前の右の草原に、目印になる木を少し置く
    addTree(Place(235.0f, 0.0f, 95.0f), 1.5f);
    addTree(Place(270.0f, 0.0f, 150.0f), 1.3f);
    addTree(Place(205.0f, 0.0f, 200.0f), 1.2f);
}

//----------------------------------------------------------------------------
//! 道の中心の横の位置を返す
//----------------------------------------------------------------------------
float GuildOutdoor::RoadCenter(float out)
{
    const float beyond = std::max(0.0f, out - TOWN_END);
    return 120.0f * (1.0f - std::cos(beyond / 520.0f));
}

//----------------------------------------------------------------------------
//! 0 以上 1 未満の乱数を返す
//----------------------------------------------------------------------------
float GuildOutdoor::Random01()
{
    m_random ^= m_random << 13;
    m_random ^= m_random >> 17;
    m_random ^= m_random << 5;
    return static_cast<float>(m_random & 0xFFFFFF) / static_cast<float>(0x1000000);
}
