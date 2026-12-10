//----------------------------------------------------------------------------
//! @file   GuildQuestBoard.cpp
//! @brief  ギルドの壁の依頼掲示板と部屋の、画像とモデルの準備、松明の照明の計算、描画
//----------------------------------------------------------------------------
#include "GuildQuestBoard.h"

#include "imgui/imgui.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <iterator>

namespace
{
    //! KayKit の松明と旗のモデルを置いたフォルダー。テクスチャも同じフォルダーから読む
    constexpr const char* GUILD_ASSET_DIRECTORY = "assets/model/KayKitGuild/";

    //! Poly Haven のモデルを置いたフォルダー。アセットごとのフォルダーの中に FBX と textures フォルダーがある
    constexpr const char* POLY_HAVEN_MODEL_DIRECTORY = "assets/model/PolyHaven/";

    //! Poly Haven の壁と床の写真を置いたフォルダー
    constexpr const char* POLY_HAVEN_TEXTURE_DIRECTORY = "assets/texture/PolyHaven/";

    //! 壁と床の写真1枚が写している広さ（ワールドの単位）。写真はどれも約2m 四方で、1m がワールドの約8.2
    constexpr float PHOTO_TILE = 16.0f;

    //============================================================================
    //! @name 照明
    //============================================================================
    //!@{

    //! 松明と吊りランプの光が届かない場所の明るさ
    const Color BASE_LIGHT(0.26f, 0.22f, 0.21f, 1.0f);

    //! 松明の炎の光の色
    const Color TORCH_COLOR(1.0f, 0.66f, 0.36f, 1.0f);

    constexpr float TORCH_INTENSITY = 1.45f;    //!< 松明の炎のすぐ近くで足す明るさ
    constexpr float TORCH_RADIUS = 10.0f;       //!< 松明の光が半分の明るさになる距離（ワールドの単位）

    //! 掲示板の手前の上に吊るしたランプの位置。ランプは画面の外にあり、光だけを計算する
    const Vector3 LAMP_POSITION(0.0f, 31.0f, 14.0f);

    //! 吊りランプの光の色
    const Color LAMP_COLOR(1.0f, 0.82f, 0.58f, 1.0f);

    constexpr float LAMP_INTENSITY = 1.0f;      //!< 吊りランプのすぐ近くで足す明るさ
    constexpr float LAMP_RADIUS = 17.0f;        //!< 吊りランプの光が半分の明るさになる距離（ワールドの単位）

    //! 開いた扉から入る外の光の色
    const Color DOOR_LIGHT_COLOR(1.0f, 0.95f, 0.84f, 1.0f);

    constexpr float DOOR_LIGHT_INTENSITY = 2.4f;    //!< 扉を開ききったときに、扉のすぐ内側で足す明るさ
    constexpr float DOOR_LIGHT_RADIUS = 13.0f;      //!< 外の光が半分の明るさになる距離（ワールドの単位）

    //!@}
    //============================================================================
    //! @name 松明の炎
    //============================================================================
    //!@{

    //! 炎の画像を貼る四角形の幅と高さ（ワールドの単位）
    const Vector2 FLAME_SIZE(3.0f, 6.0f);

    constexpr float FLAME_BASE_DROP = 0.3f;     //!< 炎の根元の、光の中心の位置からの下がり幅。松明の受け皿の中から燃え上がるようにする
    constexpr float FLAME_STRENGTH = 1.9f;      //!< 炎の画像の色に掛ける明るさ
    constexpr int EMBER_TEXTURE_SIZE = 16;      //!< 火の粉の画像の幅と高さ（ピクセル）

    //! 火の粉の色。燃え尽きる前ほど暗い赤へ変える
    const Color EMBER_COLOR(1.0f, 0.62f, 0.22f, 1.0f);

    //!@}

    //----------------------------------------------------------------------------
    //! 中心から外側へ色が変わる楕円を描く
    //! @param [in] drawList 描画先
    //! @param [in] center   楕円の中心（画面の座標）
    //! @param [in] radius   横と縦の半径（ピクセル）
    //! @param [in] inner    中心の色
    //! @param [in] outer    外周の色
    //! @detail 中心の頂点と外周の頂点に別の色を付けた扇形の三角形で描き、頂点の色の補間で滑らかに変わる光にします。
    //----------------------------------------------------------------------------
    void AddRadialGlow(ImDrawList* drawList, const ImVec2& center, const ImVec2& radius, ImU32 inner, ImU32 outer)
    {
        constexpr int SEGMENTS = 40;    // 外周を分ける数
        const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
        drawList->PrimReserve(SEGMENTS * 3, SEGMENTS + 1);
        const ImDrawIdx first = static_cast<ImDrawIdx>(drawList->_VtxCurrentIdx);
        drawList->PrimWriteVtx(center, uv, inner);
        for (int i = 0; i < SEGMENTS; ++i)
        {
            const float angle = static_cast<float>(i) / static_cast<float>(SEGMENTS) * 6.2831853f;
            drawList->PrimWriteVtx(ImVec2(center.x + std::cos(angle) * radius.x, center.y + std::sin(angle) * radius.y), uv, outer);
        }
        for (int i = 0; i < SEGMENTS; ++i)
        {
            drawList->PrimWriteIdx(first);
            drawList->PrimWriteIdx(static_cast<ImDrawIdx>(first + 1 + i));
            drawList->PrimWriteIdx(static_cast<ImDrawIdx>(first + 1 + (i + 1) % SEGMENTS));
        }
    }

    //----------------------------------------------------------------------------
    //! 中心ほど明るく、縁で消える白い丸の画像を作る。火の粉の1粒に使う
    //! @param  [out] view 作った画像のシェーダーリソースビュー
    //! @retval true  作成に成功
    //! @retval false 作成に失敗
    //----------------------------------------------------------------------------
    bool CreateEmberTexture(ComPtr<ID3D11ShaderResourceView>& view)
    {
        std::vector<uint8_t> pixels(static_cast<size_t>(EMBER_TEXTURE_SIZE * EMBER_TEXTURE_SIZE) * 4);
        const float center = static_cast<float>(EMBER_TEXTURE_SIZE - 1) * 0.5f;
        for (int y = 0; y < EMBER_TEXTURE_SIZE; ++y)
        {
            for (int x = 0; x < EMBER_TEXTURE_SIZE; ++x)
            {
                const float dx = (static_cast<float>(x) - center) / center;
                const float dy = (static_cast<float>(y) - center) / center;
                const float falloff = std::max(0.0f, 1.0f - std::sqrt(dx * dx + dy * dy));
                uint8_t* pixel = &pixels[static_cast<size_t>(y * EMBER_TEXTURE_SIZE + x) * 4];
                pixel[0] = 255;
                pixel[1] = 255;
                pixel[2] = 255;
                pixel[3] = static_cast<uint8_t>(falloff * falloff * 255.0f);
            }
        }
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = static_cast<UINT>(EMBER_TEXTURE_SIZE);
        desc.Height = static_cast<UINT>(EMBER_TEXTURE_SIZE);
        desc.MipLevels = 1;
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_IMMUTABLE;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA initial{};
        initial.pSysMem = pixels.data();
        initial.SysMemPitch = static_cast<UINT>(EMBER_TEXTURE_SIZE * 4);
        ComPtr<ID3D11Texture2D> texture;
        ID3D11Device* device = Renderer::GetDevice();
        if (FAILED(device->CreateTexture2D(&desc, &initial, texture.GetAddressOf())))
            return false;
        return SUCCEEDED(device->CreateShaderResourceView(texture.Get(), nullptr, view.ReleaseAndGetAddressOf()));
    }

    //----------------------------------------------------------------------------
    //! 依頼書の文字の組を作る
    //! @param  [in] category 依頼の種類
    //! @param  [in] target   依頼の対象
    //! @param  [in] body     依頼の内容の行
    //! @param  [in] reward   報酬
    //! @param  [in] seed     紙の汚れを変えるための値
    //! @return 依頼書に書く文字
    //----------------------------------------------------------------------------
    QuestPaper::SheetText MakeSideSheet(const wchar_t* category, const wchar_t* target,
        std::vector<std::wstring> body, const wchar_t* reward, uint32_t seed)
    {
        QuestPaper::SheetText text;
        text.category = category;
        text.target = target;
        text.body = std::move(body);
        text.fields = { { L"報酬", reward } };
        text.seed = seed;
        return text;
    }
}    // namespace

//----------------------------------------------------------------------------
//! 板の形を作る
//----------------------------------------------------------------------------
void GuildQuestBoard::BuildPanel(LitPanel& panel, const Vector2& size, int divisionsX, int divisionsY,
    const Vector2& uvRepeat, const Matrix4x4& world)
{
    panel.world = world;
    panel.vertices.clear();
    panel.worldPositions.clear();
    for (int y = 0; y <= divisionsY; ++y)
    {
        const float v = static_cast<float>(y) / static_cast<float>(divisionsY);
        for (int x = 0; x <= divisionsX; ++x)
        {
            const float u = static_cast<float>(x) / static_cast<float>(divisionsX);
            VERTEX_3D vertex{};
            vertex.Position = Vector3((u - 0.5f) * size.x, (0.5f - v) * size.y, 0.0f);
            vertex.Normal = Vector3(0.0f, 0.0f, -1.0f);
            vertex.Diffuse = Color(1.0f, 1.0f, 1.0f, 1.0f);
            vertex.TexCoord = Vector2(u * uvRepeat.x, v * uvRepeat.y);
            panel.vertices.push_back(vertex);
            panel.worldPositions.push_back(Vector3::Transform(vertex.Position, world));
        }
    }
    // 画面の奥を向いて見たときに時計回りになる順に並べる。このプロジェクトでは時計回りの面を表とする
    std::vector<unsigned int> indices;
    const unsigned int stride = static_cast<unsigned int>(divisionsX + 1);
    for (int y = 0; y < divisionsY; ++y)
    {
        for (int x = 0; x < divisionsX; ++x)
        {
            const unsigned int topLeft = static_cast<unsigned int>(y) * stride + static_cast<unsigned int>(x);
            const unsigned int topRight = topLeft + 1;
            const unsigned int bottomLeft = topLeft + stride;
            const unsigned int bottomRight = bottomLeft + 1;
            indices.insert(indices.end(), { topLeft, topRight, bottomLeft, topRight, bottomRight, bottomLeft });
        }
    }
    panel.indexCount = static_cast<unsigned int>(indices.size());
    panel.litVertices = panel.vertices;
    panel.vertexBuffer.Create(panel.litVertices);
    panel.indexBuffer.Create(indices);
}

//----------------------------------------------------------------------------
//! 指定の位置での松明の光の明るさと色を返す
//----------------------------------------------------------------------------
Color GuildQuestBoard::LightAt(const Vector3& position) const
{
    Color light = BASE_LIGHT;
    for (size_t i = 0; i < TORCH_FLAMES.size(); ++i)
    {
        const float distanceSquared = (position - TORCH_FLAMES[i]).LengthSquared();
        const float falloff = 1.0f / (1.0f + distanceSquared / (TORCH_RADIUS * TORCH_RADIUS));
        light += TORCH_COLOR * (TORCH_INTENSITY * m_flicker[i] * falloff);
    }
    const float lampDistanceSquared = (position - LAMP_POSITION).LengthSquared();
    const float lampFalloff = 1.0f / (1.0f + lampDistanceSquared / (LAMP_RADIUS * LAMP_RADIUS));
    light += LAMP_COLOR * (LAMP_INTENSITY * lampFalloff);
    if (m_doorOpen > 0.0f)
    {
        // 外の光は扉の内側の床の少し上から広がるとみなす
        const Vector3 doorLight = GetDoorwayPosition() + Vector3(3.0f, DOOR_HEIGHT * 0.45f, 0.0f);
        const float doorDistanceSquared = (position - doorLight).LengthSquared();
        const float doorFalloff = 1.0f / (1.0f + doorDistanceSquared / (DOOR_LIGHT_RADIUS * DOOR_LIGHT_RADIUS));
        light += DOOR_LIGHT_COLOR * (DOOR_LIGHT_INTENSITY * std::clamp(m_doorOpen, 0.0f, 1.0f) * doorFalloff);
    }
    light.w = 1.0f;
    return light;
}

//----------------------------------------------------------------------------
//! 頂点ごとの明るさを計算し、頂点バッファーへ書き込む
//----------------------------------------------------------------------------
void GuildQuestBoard::RelightPanel(LitPanel& panel) const
{
    for (size_t i = 0; i < panel.vertices.size(); ++i)
        panel.litVertices[i].Diffuse = LightAt(panel.worldPositions[i]);
    panel.vertexBuffer.Modify(panel.litVertices);
}

//----------------------------------------------------------------------------
//! テクスチャを貼るマテリアルの値を書き込み、b3 へ設定する
//----------------------------------------------------------------------------
void GuildQuestBoard::SetTexturedMaterial(const Color& color)
{
    MATERIAL material{};
    material.Ambient = Color(1.0f, 1.0f, 1.0f, 1.0f);
    material.Diffuse = color;
    material.Emission = Color(0.0f, 0.0f, 0.0f, 0.0f);
    material.Specular = Color(0.0f, 0.0f, 0.0f, 0.0f);
    material.Shiness = 0.0f;
    material.TextureEnable = TRUE;
    // 箱と球の描画では別のマテリアルの定数バッファーが b3 へ設定されるため、
    // Renderer::SetMaterial ではなく、この部屋のマテリアルの定数バッファーを毎回設定し直す
    m_material.SetMaterial(material);
}

//----------------------------------------------------------------------------
//! 照明に関係なく、画像の色に指定の色を掛けただけの色で描くマテリアルを、b3 へ設定する
//----------------------------------------------------------------------------
void GuildQuestBoard::SetGlowingMaterial(const Color& color)
{
    // 頂点の照明の計算では、拡散反射と環境光を 0 にすると自己発光の色だけが残る。アルファは拡散反射のアルファから取られる
    MATERIAL material{};
    material.Ambient = Color(0.0f, 0.0f, 0.0f, 0.0f);
    material.Diffuse = Color(0.0f, 0.0f, 0.0f, std::clamp(color.w, 0.0f, 1.0f));
    material.Emission = Color(color.x, color.y, color.z, 0.0f);
    material.Specular = Color(0.0f, 0.0f, 0.0f, 0.0f);
    material.Shiness = 0.0f;
    material.TextureEnable = TRUE;
    m_material.SetMaterial(material);
}

//----------------------------------------------------------------------------
//! 板を描く
//----------------------------------------------------------------------------
void GuildQuestBoard::DrawPanel(LitPanel& panel)
{
    if (!panel.texture)
        return;
    Matrix4x4 world = panel.world;
    Renderer::SetWorldMatrix(&world);
    ID3D11DeviceContext* context = Renderer::GetDeviceContext();
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_shader.SetGPU();
    SetTexturedMaterial(Color(1.0f, 1.0f, 1.0f, 1.0f));
    panel.vertexBuffer.SetGPU();
    panel.indexBuffer.SetGPU();
    ID3D11ShaderResourceView* texture = panel.texture.Get();
    context->PSSetShaderResources(0, 1, &texture);
    context->DrawIndexed(panel.indexCount, 0, 0);
}

//----------------------------------------------------------------------------
//! 1×1 の四角形に画像を貼って描く
//----------------------------------------------------------------------------
void GuildQuestBoard::DrawQuad(ID3D11ShaderResourceView* texture, const Matrix4x4& world, const Color& color)
{
    if (texture == nullptr)
        return;
    Matrix4x4 matrix = world;
    Renderer::SetWorldMatrix(&matrix);
    ID3D11DeviceContext* context = Renderer::GetDeviceContext();
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_shader.SetGPU();
    // 明るさを掛けた色はアルファも 1 を超えることがあり、半透明合成の係数が負になるため 0〜1 に切り詰める
    Color clamped = color;
    clamped.w = std::clamp(clamped.w, 0.0f, 1.0f);
    SetTexturedMaterial(clamped);
    m_quadVertexBuffer.SetGPU();
    m_quadIndexBuffer.SetGPU();
    context->PSSetShaderResources(0, 1, &texture);
    context->DrawIndexed(6, 0, 0);
}

//----------------------------------------------------------------------------
//! KayKit のモデルを照明付きで描く
//----------------------------------------------------------------------------
void GuildQuestBoard::DrawProp(CStaticMeshRenderer& renderer, const Vector3& position, float scale, float yaw)
{
    SRT transform{};
    transform.pos = position;
    transform.scale = Vector3(scale, scale, scale);
    transform.rot.y = yaw;
    Matrix4x4 world = transform.GetMatrix();
    Renderer::SetWorldMatrix(&world);
    m_shader.SetGPU();
    renderer.Draw();
}

//----------------------------------------------------------------------------
//! Poly Haven のモデルを読み込み、頂点の範囲を測る
//----------------------------------------------------------------------------
void GuildQuestBoard::LoadFittedProp(FittedProp& prop, const std::string& id)
{
    const std::string directory = std::string(POLY_HAVEN_MODEL_DIRECTORY) + id + "/";
    const std::string path = directory + id + "_1k.fbx";
    std::error_code error;
    if (!std::filesystem::exists(path, error))
        return;
    // 部品ごとの配置を頂点へ焼き込み、1つの行列で描けるようにする
    prop.mesh.Load(path, directory + "textures", true);
    const std::vector<VERTEX_3D>& vertices = prop.mesh.GetVertices();
    if (vertices.empty())
        return;
    Vector3 minimum = vertices.front().Position;
    Vector3 maximum = minimum;
    for (const VERTEX_3D& vertex : vertices)
    {
        minimum = Vector3::Min(minimum, vertex.Position);
        maximum = Vector3::Max(maximum, vertex.Position);
    }
    prop.baseCenter = Vector3((minimum.x + maximum.x) * 0.5f, minimum.y, (minimum.z + maximum.z) * 0.5f);
    prop.height = std::max(0.0001f, maximum.y - minimum.y);
    prop.renderer.Init(prop.mesh);
    prop.loaded = true;
}

//----------------------------------------------------------------------------
//! Poly Haven のモデルを、底の面の中心を指定の位置に置き、指定の高さへ拡大して描く
//----------------------------------------------------------------------------
void GuildQuestBoard::DrawFittedProp(FittedProp& prop, const Vector3& position, float height, float yaw)
{
    if (!prop.loaded)
        return;
    const float scale = height / prop.height;
    Matrix4x4 world = Matrix4x4::CreateTranslation(-prop.baseCenter) * Matrix4x4::CreateScale(scale) *
        Matrix4x4::CreateRotationY(yaw) * Matrix4x4::CreateTranslation(position);
    Renderer::SetWorldMatrix(&world);
    m_shader.SetGPU();
    prop.renderer.Draw();
}

//----------------------------------------------------------------------------
//! 左の壁の扉と、扉の外の明るい景色を描く
//----------------------------------------------------------------------------
void GuildQuestBoard::DrawDoor()
{
    const Vector3 doorway = GetDoorwayPosition();
    const float halfWidth = DOOR_WIDTH * 0.5f;

    // 扉の外の町と草原。部屋の壁に隠れない扉の所だけが見える。閉じた扉の下の細い所からも外の地面が見えるため、閉じていても描く
    m_outdoor.Draw();

    // 扉の枠。左右の柱と上の梁
    const Color frameLight = LightAt(doorway + Vector3(2.0f, DOOR_HEIGHT * 0.5f, 0.0f));
    const Color frameColor(0.30f * frameLight.x, 0.20f * frameLight.y, 0.13f * frameLight.z, 1.0f);
    constexpr float POST = 1.6f;    // 柱の太さ
    m_frameBar.Draw(Matrix4x4::CreateScale(2.4f, DOOR_HEIGHT, POST) *
        Matrix4x4::CreateTranslation(doorway.x, DOOR_HEIGHT * 0.5f, doorway.z - halfWidth - POST * 0.5f), frameColor);
    m_frameBar.Draw(Matrix4x4::CreateScale(2.4f, DOOR_HEIGHT, POST) *
        Matrix4x4::CreateTranslation(doorway.x, DOOR_HEIGHT * 0.5f, doorway.z + halfWidth + POST * 0.5f), frameColor);
    m_frameBar.Draw(Matrix4x4::CreateScale(2.4f, POST * 1.4f, DOOR_WIDTH + POST * 2.0f) *
        Matrix4x4::CreateTranslation(doorway.x, DOOR_HEIGHT + POST * 0.7f, doorway.z), frameColor);

    // 扉の板は手前側の端を蝶番として外へ開く。両面を描くため裏の面も消さない
    // 騎士の左の後ろから写すカメラでは、手前側へ開いた板は出入り口の左の柱の陰へ寄り、外の光の中へ歩いていく騎士の前を塞がない
    // 1×1 の四角形を、蝶番の辺が原点に来るように動かしてから左の壁の向きへ回し、開き具合だけ外へ回す
    const float openAngle = DOOR_OPEN_ANGLE * std::clamp(m_doorOpen, 0.0f, 1.0f);
    const Matrix4x4 leaf = Matrix4x4::CreateScale(DOOR_WIDTH, DOOR_HEIGHT, 1.0f) *
        Matrix4x4::CreateTranslation(halfWidth, DOOR_HEIGHT * 0.5f, 0.0f) *
        Matrix4x4::CreateRotationY(-PI * 0.5f) * Matrix4x4::CreateRotationY(-openAngle) *
        Matrix4x4::CreateTranslation(doorway.x - 0.4f, 0.0f, doorway.z - halfWidth);
    Renderer::DisableCulling(false);
    DrawQuad(m_doorTexture.Get(), leaf, LightAt(doorway + Vector3(2.0f, DOOR_HEIGHT * 0.5f, 0.0f)));
    Renderer::DisableCulling(true);
}

//----------------------------------------------------------------------------
//! 今の開き具合の扉の板の、部屋の側の面の上の点を返す
//----------------------------------------------------------------------------
Vector3 GuildQuestBoard::GetDoorPushPoint(float height, float fromHinge) const
{
    // DrawDoor と同じく、蝶番の辺から閉じた扉の板は +Z へ延び、開くと外の -X の側へ回る
    const Vector3 doorway = GetDoorwayPosition();
    const float openAngle = DOOR_OPEN_ANGLE * std::clamp(m_doorOpen, 0.0f, 1.0f);
    const Vector3 hinge(doorway.x - 0.4f, height, doorway.z - DOOR_WIDTH * 0.5f);
    const Vector3 along(-std::sin(openAngle), 0.0f, std::cos(openAngle));
    const Vector3 inside(std::cos(openAngle), 0.0f, std::sin(openAngle));
    // 手が板に埋まらないように、部屋の側の面から少し離す
    return hinge + along * fromHinge + inside * 0.35f;
}

//----------------------------------------------------------------------------
//! 部屋のモデル、掲示板の画像、依頼書の画像を作る
//----------------------------------------------------------------------------
void GuildQuestBoard::Init(const QuestPaper::SheetText& mainSheet)
{
    // 部屋の照明。光の向きは手前の上から壁へ向け、明るさの大部分は頂点ごとに計算する松明の光で付ける
    m_savedLight = Renderer::GetLight();
    LIGHT light{};
    light.Enable = TRUE;
    light.Direction = Vector4(0.2f, -0.5f, 1.0f, 0.0f);
    light.Direction.Normalize();
    light.Diffuse = Color(0.36f, 0.30f, 0.25f, 1.0f);
    light.Ambient = Color(0.36f, 0.31f, 0.28f, 1.0f);
    Renderer::SetLight(light);
    // 戦闘の影を描く設定が残っていると、部屋の床と壁に戦闘の影の計算が掛かるため外す
    Renderer::SetLightViewProjection(Matrix4x4::Identity, false);

    m_shader.Create("shader/vertexLightingVS.hlsl", "shader/vertexLightingPS.hlsl");
    MATERIAL material{};
    material.Diffuse = Color(1.0f, 1.0f, 1.0f, 1.0f);
    material.TextureEnable = TRUE;
    m_material.Create(material);

    // 1×1 の四角形。表の面は -Z の向き
    std::vector<VERTEX_3D> quad(4);
    const Vector3 corners[4] = { Vector3(-0.5f, 0.5f, 0.0f), Vector3(0.5f, 0.5f, 0.0f),
        Vector3(-0.5f, -0.5f, 0.0f), Vector3(0.5f, -0.5f, 0.0f) };
    const Vector2 uvs[4] = { Vector2(0.0f, 0.0f), Vector2(1.0f, 0.0f), Vector2(0.0f, 1.0f), Vector2(1.0f, 1.0f) };
    for (int i = 0; i < 4; ++i)
    {
        quad[i].Position = corners[i];
        quad[i].Normal = Vector3(0.0f, 0.0f, -1.0f);
        quad[i].Diffuse = Color(1.0f, 1.0f, 1.0f, 1.0f);
        quad[i].TexCoord = uvs[i];
    }
    m_quadVertexBuffer.Create(quad);
    m_quadIndexBuffer.Create({ 0, 1, 2, 1, 3, 2 });

    // 壁と床は Poly Haven の写真を貼る。壁は丸太を横に積んだ壁、床は古い板張り
    // 写真が無い環境では、計算で描いた木目で代わりにする
    const std::string photos = POLY_HAVEN_TEXTURE_DIRECTORY;
    ComPtr<ID3D11ShaderResourceView> wallTexture;
    if (!QuestPaper::LoadPhotoTexture(photos + "beam_wall_01_diff_2k.jpg", Color(0.95f, 0.80f, 0.66f, 1.0f), wallTexture))
        QuestPaper::CreateWoodTexture(1024, 1024, 14, 0.72f, 3u, wallTexture);
    ComPtr<ID3D11ShaderResourceView> floorTexture;
    if (!QuestPaper::LoadPhotoTexture(photos + "old_wood_floor_diff_2k.jpg", Color(1.15f, 1.0f, 0.86f, 1.0f), floorTexture))
        QuestPaper::CreateWoodTexture(1024, 1024, 8, 0.75f, 8u, floorTexture);
    ComPtr<ID3D11ShaderResourceView> boardTexture;
    if (!QuestPaper::LoadPhotoTexture(photos + "brown_planks_05_diff_2k.jpg", Color(0.62f, 0.46f, 0.32f, 1.0f), boardTexture))
        QuestPaper::CreateWoodTexture(512, 512, 5, 0.78f, 21u, boardTexture);
    if (!QuestPaper::LoadPhotoTexture(photos + "wooden_gate_diff_2k.jpg", Color(1.0f, 1.0f, 1.0f, 1.0f), m_doorTexture))
        QuestPaper::CreateWoodTexture(512, 512, 6, 0.7f, 31u, m_doorTexture);

    // 板の分け方は約2.5ごとにし、松明の光の届き方が頂点の間で角張らないようにする
    const float roomWidth = ROOM_HALF_WIDTH * 2.0f;
    const float roomDepth = WALL_Z - FRONT_Z;
    const float roomCenterZ = (WALL_Z + FRONT_Z) * 0.5f;
    const auto divisions = [](float length) { return std::max(2, static_cast<int>(length / 2.5f)); };
    const auto build = [&](LitPanel& panel, float width, float height, const Matrix4x4& world,
        const ComPtr<ID3D11ShaderResourceView>& texture) {
        BuildPanel(panel, Vector2(width, height), divisions(width), divisions(height),
            Vector2(width / PHOTO_TILE, height / PHOTO_TILE), world);
        panel.texture = texture;
    };
    build(m_backWall, roomWidth, ROOM_HEIGHT,
        Matrix4x4::CreateTranslation(0.0f, ROOM_HEIGHT * 0.5f, WALL_Z), wallTexture);
    build(m_frontWall, roomWidth, ROOM_HEIGHT,
        Matrix4x4::CreateRotationY(PI) * Matrix4x4::CreateTranslation(0.0f, ROOM_HEIGHT * 0.5f, FRONT_Z), wallTexture);
    build(m_floor, roomWidth, roomDepth,
        Matrix4x4::CreateRotationX(PI * 0.5f) * Matrix4x4::CreateTranslation(0.0f, 0.0f, roomCenterZ), floorTexture);
    // 天井は床と同じ板を下へ向けて張る
    build(m_ceiling, roomWidth, roomDepth,
        Matrix4x4::CreateRotationX(-PI * 0.5f) * Matrix4x4::CreateTranslation(0.0f, ROOM_HEIGHT, roomCenterZ), floorTexture);
    build(m_rightWall, roomDepth, ROOM_HEIGHT,
        Matrix4x4::CreateRotationY(PI * 0.5f) * Matrix4x4::CreateTranslation(ROOM_HALF_WIDTH, ROOM_HEIGHT * 0.5f, roomCenterZ),
        wallTexture);

    // 左の壁は扉の部分を空けるため、扉の奥、扉の手前、扉の上の3枚に分ける
    // 左の壁の板はローカルの X が奥 (+Z) を向く
    const Matrix4x4 faceRight = Matrix4x4::CreateRotationY(-PI * 0.5f);
    const float doorBack = DOOR_Z + DOOR_WIDTH * 0.5f;
    const float doorFront = DOOR_Z - DOOR_WIDTH * 0.5f;
    build(m_leftWallBack, WALL_Z - doorBack, ROOM_HEIGHT,
        faceRight * Matrix4x4::CreateTranslation(-ROOM_HALF_WIDTH, ROOM_HEIGHT * 0.5f, (WALL_Z + doorBack) * 0.5f), wallTexture);
    build(m_leftWallFront, doorFront - FRONT_Z, ROOM_HEIGHT,
        faceRight * Matrix4x4::CreateTranslation(-ROOM_HALF_WIDTH, ROOM_HEIGHT * 0.5f, (doorFront + FRONT_Z) * 0.5f), wallTexture);
    build(m_leftWallAbove, DOOR_WIDTH, ROOM_HEIGHT - DOOR_HEIGHT,
        faceRight * Matrix4x4::CreateTranslation(-ROOM_HALF_WIDTH, (ROOM_HEIGHT + DOOR_HEIGHT) * 0.5f, DOOR_Z), wallTexture);

    BuildPanel(m_boardFace, BOARD_SIZE, 14, 8, Vector2(BOARD_SIZE.x / PHOTO_TILE, BOARD_SIZE.y / PHOTO_TILE),
        Matrix4x4::CreateTranslation(BOARD_CENTER.x, BOARD_CENTER.y, BOARD_CENTER.z - BOARD_DEPTH * 0.5f - 0.01f));
    m_boardFace.texture = boardTexture;

    // 依頼書の画像
    QuestPaper::CreateSheetTexture(mainSheet, 768, 1024, m_mainSheetTexture);
    QuestPaper::CreateBlankSheetTexture(mainSheet.seed, 768, 1024, m_mainSheetBackTexture);

    // 巻いた依頼書は、縦に分けた細い四角形を横に並べた形にする。縦には曲げないため、上と下の2列の頂点だけを置く
    m_rolledVertices.assign(static_cast<size_t>((ROLL_COLUMNS + 1) * 2), VERTEX_3D{});
    BuildRolledSheet(0.0f);
    m_rolledVertexBuffer.Create(m_rolledVertices);
    std::vector<unsigned int> rolledIndices;
    for (unsigned int i = 0; i < static_cast<unsigned int>(ROLL_COLUMNS); ++i)
    {
        const unsigned int topLeft = i;
        const unsigned int bottomLeft = i + static_cast<unsigned int>(ROLL_COLUMNS + 1);
        rolledIndices.insert(rolledIndices.end(), { topLeft, topLeft + 1, bottomLeft, topLeft + 1, bottomLeft + 1, bottomLeft });
    }
    m_rolledIndexCount = static_cast<unsigned int>(rolledIndices.size());
    m_rolledIndexBuffer.Create(rolledIndices);
    D3D11_RASTERIZER_DESC cullFront{};
    cullFront.FillMode = D3D11_FILL_SOLID;
    cullFront.CullMode = D3D11_CULL_FRONT;
    cullFront.FrontCounterClockwise = FALSE;
    cullFront.DepthClipEnable = TRUE;
    Renderer::GetDevice()->CreateRasterizerState(&cullFront, m_cullFrontState.ReleaseAndGetAddressOf());
    const QuestPaper::SheetText sideTexts[] = {
        MakeSideSheet(L"採取依頼", L"月光草", { L"北の湿原で", L"夜に咲く草を", L"十束ほど" }, L"銀貨 40枚", 101u),
        MakeSideSheet(L"護衛依頼", L"荷馬車", { L"東の街道を", L"港町まで", L"三日の道のり" }, L"銀貨 90枚", 202u),
        MakeSideSheet(L"討伐依頼", L"大狼", { L"西の森の", L"群れの主を", L"討ってほしい" }, L"金貨 20枚", 303u),
        MakeSideSheet(L"捜索依頼", L"迷い羊", { L"丘の牧場から", L"子羊が三頭", L"いなくなった" }, L"銅貨 80枚", 404u),
        MakeSideSheet(L"納品依頼", L"鉄鉱石", { L"鍛冶屋まで", L"荷車ひとつ分" }, L"銀貨 60枚", 505u),
    };
    const Vector3 sideCenters[] = {
        Vector3(-9.6f, 20.4f, 24.93f), Vector3(9.4f, 20.9f, 24.92f), Vector3(-10.2f, 12.8f, 24.91f),
        Vector3(8.8f, 13.4f, 24.90f), Vector3(4.4f, 23.2f, 24.94f) };
    const Vector2 sideSizes[] = {
        Vector2(3.7f, 5.0f), Vector2(3.6f, 4.8f), Vector2(3.8f, 5.1f), Vector2(3.7f, 4.8f), Vector2(2.9f, 3.8f) };
    const float sideRolls[] = { 0.07f, -0.09f, -0.04f, 0.05f, 0.12f };
    m_sideSheets.clear();
    for (size_t i = 0; i < std::size(sideTexts); ++i)
    {
        SideSheet sheet;
        sheet.center = sideCenters[i];
        sheet.size = sideSizes[i];
        sheet.roll = sideRolls[i];
        QuestPaper::CreateSheetTexture(sideTexts[i], 384, 512, sheet.texture);
        m_sideSheets.push_back(std::move(sheet));
    }

    QuestPaper::CreateSignTexture(L"DRAGON HUNT", 1024, 256, m_signTexture, photos + "medieval_wood_diff_2k.jpg");
    QuestPaper::CreateStampTexture(L"受注", Color(0.62f, 0.08f, 0.06f, 1.0f), 7u, 256,
        m_stampTextures[static_cast<size_t>(Stamp::Accepted)]);
    QuestPaper::CreateStampTexture(L"達成", Color(0.66f, 0.07f, 0.05f, 1.0f), 17u, 256,
        m_stampTextures[static_cast<size_t>(Stamp::Cleared)]);
    QuestPaper::CreateStampTexture(L"失敗", Color(0.12f, 0.13f, 0.20f, 1.0f), 27u, 256,
        m_stampTextures[static_cast<size_t>(Stamp::Failed)]);

    // 部屋の小物
    const std::string directory = GUILD_ASSET_DIRECTORY;
    m_torchMesh.Load(directory + "torch_mounted.gltf.glb", directory);
    m_torchRenderer.Init(m_torchMesh);
    for (size_t i = 0; i < m_fires.size(); ++i)
        m_fires[i].Init(11u + static_cast<uint32_t>(i) * 7919u);
    m_outdoor.Init(GetDoorwayPosition());
    CreateEmberTexture(m_emberTexture);
    D3D11_DEPTH_STENCIL_DESC depthDesc{};
    depthDesc.DepthEnable = TRUE;
    depthDesc.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    depthDesc.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    Renderer::GetDevice()->CreateDepthStencilState(&depthDesc, m_flameDepthState.ReleaseAndGetAddressOf());
    m_bannerMesh.Load(directory + "banner_red.gltf.glb", directory);
    m_bannerRenderer.Init(m_bannerMesh);
    LoadFittedProp(m_table, "WoodenTable_01");
    LoadFittedProp(m_chair, "WoodenChair_01");
    LoadFittedProp(m_barrel, "wine_barrel_01");
    LoadFittedProp(m_crate, "wooden_crate_01");
    LoadFittedProp(m_chandelier, "lantern_chandelier_01");
    LoadFittedProp(m_bucket, "wooden_bucket_01");

    m_timeSeconds = 0.0f;
    m_initialized = true;
    Update(0.0f);
}

//----------------------------------------------------------------------------
//! 画像とモデルを解放し、Init の前の Renderer のライトへ戻す
//----------------------------------------------------------------------------
void GuildQuestBoard::Dispose()
{
    if (!m_initialized)
        return;
    Renderer::SetLight(m_savedLight);
    m_sideSheets.clear();
    m_mainSheetTexture.Reset();
    m_mainSheetBackTexture.Reset();
    m_cullFrontState.Reset();
    m_signTexture.Reset();
    for (auto& texture : m_stampTextures)
        texture.Reset();
    for (LitPanel* panel : { &m_backWall, &m_frontWall, &m_floor, &m_ceiling, &m_leftWallBack, &m_leftWallFront,
        &m_leftWallAbove, &m_rightWall, &m_boardFace })
        panel->texture.Reset();
    m_doorTexture.Reset();
    for (TorchFire& fire : m_fires)
        fire.Dispose();
    m_outdoor.Dispose();
    m_emberTexture.Reset();
    m_flameDepthState.Reset();
    m_doorOpen = 0.0f;
    m_initialized = false;
}

//----------------------------------------------------------------------------
//! 松明の炎の揺れを進め、壁と床の頂点の明るさを計算し直す
//----------------------------------------------------------------------------
void GuildQuestBoard::Update(float deltaSeconds)
{
    if (!m_initialized)
        return;
    m_timeSeconds += deltaSeconds;
    for (int i = 0; i < 2; ++i)
    {
        // 周期の違う揺れを重ね、規則的に見えない炎の明るさの変化にする
        const float phase = static_cast<float>(i) * 2.1f;
        const float wave = 0.55f * std::sin(m_timeSeconds * 7.1f + phase) +
            0.30f * std::sin(m_timeSeconds * 12.7f + phase * 1.7f) +
            0.15f * std::sin(m_timeSeconds * 23.3f + phase * 0.6f);
        m_flicker[i] = 0.90f + 0.10f * wave;
    }
    for (TorchFire& fire : m_fires)
        fire.Update(deltaSeconds);
    for (LitPanel* panel : { &m_backWall, &m_frontWall, &m_floor, &m_ceiling, &m_leftWallBack, &m_leftWallFront,
        &m_leftWallAbove, &m_rightWall, &m_boardFace })
        RelightPanel(*panel);
}

//----------------------------------------------------------------------------
//! 部屋、掲示板、中央の依頼書以外の依頼書、看板を描く
//----------------------------------------------------------------------------
void GuildQuestBoard::DrawRoom(bool drawMainSheetPin)
{
    if (!m_initialized)
        return;

    for (LitPanel* panel : { &m_backWall, &m_frontWall, &m_floor, &m_ceiling, &m_leftWallBack, &m_leftWallFront,
        &m_leftWallAbove, &m_rightWall })
        DrawPanel(*panel);
    DrawDoor();

    // 掲示板の上の作品名の看板
    const Vector3 signCenter(0.0f, 30.6f, WALL_Z - 0.35f);
    DrawQuad(m_signTexture.Get(),
        Matrix4x4::CreateScale(21.0f, 5.25f, 1.0f) * Matrix4x4::CreateTranslation(signCenter),
        LightAt(signCenter) * 1.15f);

    // 掲示板の板の本体と枠
    const Color boardLight = LightAt(BOARD_CENTER);
    m_boardBody.Draw(Matrix4x4::CreateScale(BOARD_SIZE.x, BOARD_SIZE.y, BOARD_DEPTH) *
        Matrix4x4::CreateTranslation(BOARD_CENTER),
        Color(0.20f * boardLight.x, 0.13f * boardLight.y, 0.08f * boardLight.z, 1.0f));
    DrawPanel(m_boardFace);
    constexpr float FRAME = 1.3f;          // 枠の太さ
    constexpr float FRAME_DEPTH = 1.6f;    // 枠の奥行き
    const Color frameColor(0.15f * boardLight.x, 0.09f * boardLight.y, 0.055f * boardLight.z, 1.0f);
    const float frameZ = BOARD_CENTER.z - 0.3f;
    const float halfWidth = BOARD_SIZE.x * 0.5f + FRAME * 0.5f;
    const float halfHeight = BOARD_SIZE.y * 0.5f + FRAME * 0.5f;
    m_frameBar.Draw(Matrix4x4::CreateScale(BOARD_SIZE.x + FRAME * 2.0f, FRAME, FRAME_DEPTH) *
        Matrix4x4::CreateTranslation(BOARD_CENTER.x, BOARD_CENTER.y + halfHeight, frameZ), frameColor);
    m_frameBar.Draw(Matrix4x4::CreateScale(BOARD_SIZE.x + FRAME * 2.0f, FRAME, FRAME_DEPTH) *
        Matrix4x4::CreateTranslation(BOARD_CENTER.x, BOARD_CENTER.y - halfHeight, frameZ), frameColor);
    m_frameBar.Draw(Matrix4x4::CreateScale(FRAME, BOARD_SIZE.y, FRAME_DEPTH) *
        Matrix4x4::CreateTranslation(BOARD_CENTER.x - halfWidth, BOARD_CENTER.y, frameZ), frameColor);
    m_frameBar.Draw(Matrix4x4::CreateScale(FRAME, BOARD_SIZE.y, FRAME_DEPTH) *
        Matrix4x4::CreateTranslation(BOARD_CENTER.x + halfWidth, BOARD_CENTER.y, frameZ), frameColor);

    // 中央以外の依頼書と、その画鋲
    for (size_t i = 0; i < m_sideSheets.size(); ++i)
    {
        const SideSheet& sheet = m_sideSheets[i];
        const Matrix4x4 placement = Matrix4x4::CreateRotationZ(sheet.roll) * Matrix4x4::CreateTranslation(sheet.center);
        DrawQuad(sheet.texture.Get(), Matrix4x4::CreateScale(sheet.size.x, sheet.size.y, 1.0f) * placement,
            LightAt(sheet.center));
        const Vector3 pin = Vector3::Transform(Vector3(0.0f, sheet.size.y * 0.5f - 0.28f, -0.2f), placement);
        const Color pinColor = (i % 2 == 0) ? Color(0.55f, 0.10f, 0.07f, 1.0f) : Color(0.62f, 0.50f, 0.22f, 1.0f);
        m_pinHead.Draw(Matrix4x4::CreateTranslation(pin), pinColor * LightAt(pin));
    }
    if (drawMainSheetPin)
    {
        const Vector3 pin = GetMainSheetPinPosition();
        m_pinHead.Draw(Matrix4x4::CreateTranslation(pin), Color(0.55f, 0.10f, 0.07f, 1.0f) * LightAt(pin));
    }

    // 掲示板の両脇の松明と旗、手前の小物
    for (const Vector3& flame : TORCH_FLAMES)
        DrawProp(m_torchRenderer, Vector3(flame.x, flame.y - 3.0f, WALL_Z - 0.2f), 6.0f, 0.0f);
    DrawProp(m_bannerRenderer, Vector3(-31.0f, 14.0f, WALL_Z - 0.4f), 9.0f, 0.0f);
    DrawProp(m_bannerRenderer, Vector3(31.0f, 14.0f, WALL_Z - 0.4f), 9.0f, 0.0f);

    // 家具の高さは実物の寸法をワールドの単位 (1m が約8.2) に直した値
    DrawFittedProp(m_chandelier, Vector3(0.0f, 30.0f, 12.0f), 9.0f, 0.3f);
    DrawFittedProp(m_barrel, Vector3(-35.0f, 0.0f, 20.0f), 7.6f, 0.5f);
    DrawFittedProp(m_bucket, Vector3(-29.5f, 0.0f, 21.5f), 3.2f, 0.0f);
    DrawFittedProp(m_crate, Vector3(35.5f, 0.0f, 20.5f), 5.2f, 0.25f);
    DrawFittedProp(m_crate, Vector3(36.0f, 5.2f, 20.0f), 5.2f, -0.15f);
    DrawFittedProp(m_table, Vector3(24.0f, 0.0f, -14.0f), 6.2f, 0.15f);
    DrawFittedProp(m_chair, Vector3(17.0f, 0.0f, -16.0f), 7.6f, PI * 0.5f + 0.3f);
    DrawFittedProp(m_chair, Vector3(30.0f, 0.0f, -11.0f), 7.6f, -PI * 0.5f - 0.2f);
}

//----------------------------------------------------------------------------
//! 中央の飛竜の討伐依頼書を描く
//----------------------------------------------------------------------------
void GuildQuestBoard::DrawMainSheet(const SheetPose& pose, const Color& brightness, float roll)
{
    if (roll <= 0.0f || !m_mainSheetBackTexture || !m_cullFrontState)
    {
        const Matrix4x4 world = Matrix4x4::CreateScale(MAIN_SHEET_SIZE.x, MAIN_SHEET_SIZE.y, 1.0f) *
            Matrix4x4::CreateFromQuaternion(pose.rotation) * Matrix4x4::CreateTranslation(pose.position);
        DrawQuad(m_mainSheetTexture.Get(), world, brightness);
        return;
    }

    BuildRolledSheet(std::min(roll, 1.0f));
    m_rolledVertexBuffer.Modify(m_rolledVertices);
    Matrix4x4 world = Matrix4x4::CreateFromQuaternion(pose.rotation) * Matrix4x4::CreateTranslation(pose.position);
    Renderer::SetWorldMatrix(&world);
    ID3D11DeviceContext* context = Renderer::GetDeviceContext();
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_shader.SetGPU();
    Color clamped = brightness;
    clamped.w = std::clamp(clamped.w, 0.0f, 1.0f);
    SetTexturedMaterial(clamped);
    m_rolledVertexBuffer.SetGPU();
    m_rolledIndexBuffer.SetGPU();

    // 表の面は文字を書いた紙、裏の面は文字の無い紙を貼る。表と裏で、描かない面を入れ替えて2回描く
    Renderer::DisableCulling(true);
    ID3D11ShaderResourceView* front = m_mainSheetTexture.Get();
    context->PSSetShaderResources(0, 1, &front);
    context->DrawIndexed(m_rolledIndexCount, 0, 0);
    context->RSSetState(m_cullFrontState.Get());
    ID3D11ShaderResourceView* back = m_mainSheetBackTexture.Get();
    context->PSSetShaderResources(0, 1, &back);
    context->DrawIndexed(m_rolledIndexCount, 0, 0);
    Renderer::DisableCulling(true);
}

//----------------------------------------------------------------------------
//! 巻いている依頼書の筒の、高さの中央での軸の位置を返す
//----------------------------------------------------------------------------
Vector3 GuildQuestBoard::GetRollAxisOnSheet(float roll)
{
    // 平らなまま残る部分の右の端で、紙が裏の側へ曲がり始める。軸はその点から裏の側へ半径だけ離れた位置
    const float flatWidth = MAIN_SHEET_SIZE.x * (1.0f - std::clamp(roll, 0.0f, 1.0f));
    return Vector3(-MAIN_SHEET_SIZE.x * 0.5f + flatWidth, 0.0f, ROLL_RADIUS);
}

//----------------------------------------------------------------------------
//! 巻いた依頼書の頂点を、巻いた割合に合わせて書き換える
//----------------------------------------------------------------------------
void GuildQuestBoard::BuildRolledSheet(float roll)
{
    const float width = MAIN_SHEET_SIZE.x;
    const float flatWidth = width * (1.0f - std::clamp(roll, 0.0f, 1.0f));
    const Vector3 axis = GetRollAxisOnSheet(roll);
    for (int column = 0; column <= ROLL_COLUMNS; ++column)
    {
        // 紙の左の端からの、紙に沿った長さ
        const float along = width * static_cast<float>(column) / static_cast<float>(ROLL_COLUMNS);
        Vector3 position(-width * 0.5f + along, 0.0f, 0.0f);
        Vector3 normal(0.0f, 0.0f, -1.0f);
        if (along > flatWidth)
        {
            // 平らな部分の先は、軸の周りを渦巻きのように巻く。1周ごとに半径を少し小さくして、重なった紙を離す
            const float angle = (along - flatWidth) / ROLL_RADIUS;
            const float radius = std::max(0.05f, ROLL_RADIUS - ROLL_LAYER_GAP * angle / (2.0f * PI));
            normal = Vector3(std::sin(angle), 0.0f, -std::cos(angle));
            position = Vector3(axis.x, 0.0f, axis.z) + normal * radius;
        }
        const float u = along / width;
        for (int row = 0; row < 2; ++row)
        {
            VERTEX_3D& vertex = m_rolledVertices[static_cast<size_t>(row * (ROLL_COLUMNS + 1) + column)];
            vertex.Position = Vector3(position.x, MAIN_SHEET_SIZE.y * (row == 0 ? 0.5f : -0.5f), position.z);
            vertex.Normal = normal;
            vertex.Diffuse = Color(1.0f, 1.0f, 1.0f, 1.0f);
            vertex.TexCoord = Vector2(u, static_cast<float>(row));
        }
    }
}

//----------------------------------------------------------------------------
//! 依頼書の右寄りの中ほどに判を描く
//----------------------------------------------------------------------------
void GuildQuestBoard::DrawStamp(Stamp stamp, const SheetPose& pose, float scale, float alpha, const Color& brightness)
{
    if (alpha <= 0.0f)
        return;
    const float size = MAIN_SHEET_SIZE.x * 0.46f * scale;
    // 紙の面からわずかに手前へ出し、紙と同じ深度で判がちらつかないようにする
    const Matrix4x4 local = Matrix4x4::CreateScale(size, size, 1.0f) * Matrix4x4::CreateRotationZ(-0.24f) *
        Matrix4x4::CreateTranslation(MAIN_SHEET_SIZE.x * 0.20f, -MAIN_SHEET_SIZE.y * 0.02f, -0.03f);
    const Matrix4x4 world = local * Matrix4x4::CreateFromQuaternion(pose.rotation) *
        Matrix4x4::CreateTranslation(pose.position);
    Color color = brightness;
    color.w = alpha;
    DrawQuad(m_stampTextures[static_cast<size_t>(stamp)].Get(), world, color);
}

//----------------------------------------------------------------------------
//! 掲示板に留めてある中央の依頼書の位置と向きを返す
//----------------------------------------------------------------------------
GuildQuestBoard::SheetPose GuildQuestBoard::GetPinnedMainSheetPose() const
{
    SheetPose pose;
    pose.position = Vector3(-0.8f, 17.4f, 24.89f);
    pose.rotation = Quaternion::CreateFromYawPitchRoll(0.0f, 0.0f, -0.025f);
    return pose;
}

//----------------------------------------------------------------------------
//! 中央の依頼書を留めている画鋲の位置を返す
//----------------------------------------------------------------------------
Vector3 GuildQuestBoard::GetMainSheetPinPosition() const
{
    const SheetPose pose = GetPinnedMainSheetPose();
    return pose.position + Vector3::Transform(Vector3(0.0f, MAIN_SHEET_SIZE.y * 0.5f - 0.30f, -0.2f), pose.rotation);
}

//----------------------------------------------------------------------------
//! 中央の飛竜の討伐依頼書に書く文字を返す
//----------------------------------------------------------------------------
QuestPaper::SheetText GuildQuestBoard::MakeDragonQuestText()
{
    QuestPaper::SheetText text;
    text.category = L"討伐依頼";
    text.target = L"飛竜";
    text.body = {
        L"古き闘技場に飛竜が棲みついた。",
        L"炎を吐き、尾で薙ぎ払う。",
        L"腕に覚えのある者はこれを討て。",
    };
    text.fields = {
        { L"場所", L"古き闘技場" },
        { L"報酬", L"金貨 300枚" },
        { L"依頼主", L"王都ギルド" },
    };
    text.seed = 9u;
    return text;
}

//----------------------------------------------------------------------------
//! カメラの前に持った依頼書の位置と向きを返す
//----------------------------------------------------------------------------
GuildQuestBoard::SheetPose GuildQuestBoard::HeldSheetPose(const Camera& camera, float distance, const Vector2& offset, float roll)
{
    Vector3 forward = camera.GetLookat() - camera.GetPosition();
    forward.Normalize();
    Vector3 right = Vector3(0.0f, 1.0f, 0.0f).Cross(forward);
    right.Normalize();
    const Vector3 up = forward.Cross(right);

    // 依頼書のローカルの X を画面の右、Y を画面の上、Z を画面の奥へ向ける
    Matrix4x4 basis = Matrix4x4::Identity;
    basis._11 = right.x;   basis._12 = right.y;   basis._13 = right.z;
    basis._21 = up.x;      basis._22 = up.y;      basis._23 = up.z;
    basis._31 = forward.x; basis._32 = forward.y; basis._33 = forward.z;

    SheetPose pose;
    pose.rotation = Quaternion::CreateFromRotationMatrix(Matrix4x4::CreateRotationZ(roll) * basis);
    pose.position = camera.GetPosition() + forward * distance + right * offset.x + up * offset.y;
    return pose;
}

//----------------------------------------------------------------------------
//! 松明の炎と火の粉を加算合成で描く
//----------------------------------------------------------------------------
void GuildQuestBoard::DrawFlames(const Camera& camera)
{
    if (!m_initialized || !m_flameDepthState)
        return;
    ID3D11DeviceContext* context = Renderer::GetDeviceContext();
    context->OMSetDepthStencilState(m_flameDepthState.Get(), 0);
    Renderer::SetBlendState(BS_ADDITIVE);
    Renderer::DisableCulling(false);
    context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    m_shader.SetGPU();
    m_quadVertexBuffer.SetGPU();
    m_quadIndexBuffer.SetGPU();

    const Vector3 eye = camera.GetPosition();
    for (size_t i = 0; i < m_fires.size(); ++i)
    {
        const Vector3 base = TORCH_FLAMES[i] - Vector3(0.0f, FLAME_BASE_DROP, 0.0f);
        // 炎の面は縦を保ったまま、Y 軸の周りだけ回してカメラの側へ向ける。四角形の表の面は -Z の向きのため、+Z をカメラから離れる向きへ合わせる
        const Vector3 away = base - eye;
        const float yaw = std::atan2(away.x, away.z);
        const Matrix4x4 facing = Matrix4x4::CreateRotationY(yaw);

        Matrix4x4 world = Matrix4x4::CreateScale(FLAME_SIZE.x, FLAME_SIZE.y, 1.0f) *
            Matrix4x4::CreateTranslation(0.0f, FLAME_SIZE.y * 0.5f, 0.0f) * facing * Matrix4x4::CreateTranslation(base);
        Renderer::SetWorldMatrix(&world);
        const float strength = FLAME_STRENGTH * m_flicker[i];
        SetGlowingMaterial(Color(strength, strength, strength, 1.0f));
        ID3D11ShaderResourceView* flameTexture = m_fires[i].GetTexture();
        context->PSSetShaderResources(0, 1, &flameTexture);
        context->DrawIndexed(6, 0, 0);

        // 火の粉は生まれた直後に明るく、消える前は暗い赤へ変わりながら薄くなる
        ID3D11ShaderResourceView* emberTexture = m_emberTexture.Get();
        context->PSSetShaderResources(0, 1, &emberTexture);
        for (const TorchFire::Ember& ember : m_fires[i].GetEmbers())
        {
            const float life = ember.age / ember.life;
            const float fade = (1.0f - life) * std::min(1.0f, ember.age * 12.0f);
            const Color color(EMBER_COLOR.x, EMBER_COLOR.y * (1.0f - 0.5f * life), EMBER_COLOR.z * (1.0f - life), fade);
            Matrix4x4 emberWorld = Matrix4x4::CreateScale(ember.size, ember.size, 1.0f) * facing *
                Matrix4x4::CreateTranslation(base + ember.offset);
            Renderer::SetWorldMatrix(&emberWorld);
            SetGlowingMaterial(Color(color.x * 1.6f, color.y * 1.6f, color.z * 1.6f, fade));
            context->DrawIndexed(6, 0, 0);
        }
    }

    Renderer::DisableCulling(true);
    Renderer::SetBlendState(BS_ALPHABLEND);
    Renderer::SetDepthEnable(true);
}

//----------------------------------------------------------------------------
//! 松明の周りの光のにじみと、画面の四隅の暗がりを ImGui で画面の手前に描く
//----------------------------------------------------------------------------
void GuildQuestBoard::DrawAtmosphere(const Camera& camera, ImDrawList* drawList) const
{
    if (!m_initialized || drawList == nullptr)
        return;
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    const ImVec2 min = viewport->Pos;
    const ImVec2 size = viewport->Size;
    const ImVec2 max(min.x + size.x, min.y + size.y);
    const Matrix4x4 viewProjection = camera.GetViewMatrix() * camera.GetProjMatrix();

    // 松明の炎と、その周りの暖色の光のにじみを描く
    for (size_t i = 0; i < TORCH_FLAMES.size(); ++i)
    {
        const Vector4 clip = Vector4::Transform(Vector4(TORCH_FLAMES[i].x, TORCH_FLAMES[i].y, TORCH_FLAMES[i].z, 1.0f), viewProjection);
        if (clip.w <= 0.1f)
            continue;
        const ImVec2 screen(min.x + (clip.x / clip.w * 0.5f + 0.5f) * size.x,
            min.y + (0.5f - clip.y / clip.w * 0.5f) * size.y);
        // ワールドの1単位が画面で何ピクセルになるか。炎までの距離が近いほど大きい
        const float unit = size.y / (clip.w * 0.828f);
        // 炎そのものは DrawFlames で描くため、ここでは周りの空気に広がる光だけを描く
        const float flicker = m_flicker[i];
        AddRadialGlow(drawList, screen, ImVec2(unit * 11.0f * flicker, unit * 11.0f * flicker),
            IM_COL32(255, 150, 70, 46), IM_COL32(255, 150, 70, 0));
        AddRadialGlow(drawList, screen, ImVec2(unit * 3.2f * flicker, unit * 3.2f * flicker),
            IM_COL32(255, 190, 110, 70), IM_COL32(255, 160, 80, 0));
    }

    // 画面の四隅を暗くし、松明の光の届く掲示板へ目を向けさせる
    const ImU32 dark = IM_COL32(6, 4, 3, 200);
    const ImU32 clear = IM_COL32(6, 4, 3, 0);
    const float bandX = size.x * 0.22f;
    const float bandY = size.y * 0.24f;
    drawList->AddRectFilledMultiColor(min, ImVec2(min.x + bandX, max.y), dark, clear, clear, dark);
    drawList->AddRectFilledMultiColor(ImVec2(max.x - bandX, min.y), max, clear, dark, dark, clear);
    drawList->AddRectFilledMultiColor(min, ImVec2(max.x, min.y + bandY), dark, dark, clear, clear);
    drawList->AddRectFilledMultiColor(ImVec2(min.x, max.y - bandY), max, clear, clear, dark, dark);
}
