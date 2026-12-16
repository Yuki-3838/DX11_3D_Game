//----------------------------------------------------------------------------
//! @file   ArenaWallVisual.h
//! @brief  闘技場を囲む石の城壁の見た目を作って描画するクラス
//----------------------------------------------------------------------------
#pragma once

#include <algorithm>

#include <cmath>
#include <iostream>
#include <string>
#include <vector>
#include <wrl/client.h>

#include "CIndexBuffer.h"
#include "CMaterial.h"
#include "CShader.h"
#include "CStaticMesh.h"
#include "CVertexBuffer.h"
#include "CommonTypes.h"
#include "renderer.h"
#include "stb_image.h"

//============================================================================
//! 胸壁の付いた石壁のモデルを、闘技場の壁の多角形に沿って並べて描画するクラス
//! @detail モデルは Poly Haven の「Modular Fort 01」(CC0) の厚い石壁 (wall_thick_straight_01) を1枚分だけ OBJ にしたものです。
//!         このクラスは見た目だけを受け持ち、衝突判定は行いません。壁の内側の面を衝突用の壁の内側の面に合わせ、
//!         厚みは外側へ伸ばすため、見た目の壁で闘技場が狭くなることはありません。
//!         全枚数の頂点を読み込み時に1つの頂点バッファへまとめ、マテリアル (石積み・縁石) ごとに1回ずつ描画します。
//!         ゲームの照明シェーダーでは、光と反対を向いた半周の壁の明るさが 0.15 まで下がり、ほぼ黒になります。
//!         そのため照明は頂点カラーで付け、夕日の向きから光が来るとして日の当たる面を明るく、足元を暗くします。
//!         キャラクターが落とす影は、照明のないシェーダーでも描画されます。
//!         遠くの壁で石の目地がちらつかないように、テクスチャはミップマップまで作って使います。
//============================================================================
class ArenaWallVisual
{
public:
    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

    //  石壁のモデルとテクスチャを読み込み、segments 枚の壁を1つの頂点バッファとインデックスバッファにまとめる
    //  描画コンテキストを使わないため、メインスレッドの描画と同時に別のスレッドで呼べる
    //! @param  [in] radius         中心から衝突用の壁の板の中心までの距離 (メートル)
    //! @param  [in] segments       壁の枚数。i 枚目は Y 軸回りの角度 2πi/segments に置き、衝突用の壁と同じ並びにする
    //! @param  [in] height         胸壁の上端までの壁の高さ (メートル)
    //! @param  [in] collisionDepth 衝突用の壁の厚み (メートル)。見た目の内側の面を衝突用の壁の内側の面に合わせるために使う
    //! @detail 描画できるようになるのは、この後に FinishOnMainThread を呼んでからです。
    //!         モデルかテクスチャを読み込めなかった場合、FinishOnMainThread で false が返ります。
    void LoadOnWorker(float radius, int segments, float height, float collisionDepth)
    {
        m_ready = false;
        m_loaded = false;
        CStaticMesh mesh;
        mesh.Load(MODEL_PATH, TEXTURE_DIRECTORY, true);
        const std::vector<VERTEX_3D>& sourceVertices = mesh.GetVertices();
        const std::vector<unsigned int>& sourceIndices = mesh.GetIndices();
        if (sourceVertices.empty() || sourceIndices.empty())
        {
            std::cout << "[ArenaWall] model load failed: " << MODEL_PATH << std::endl;
            return;
        }

        // モデルの大きさ (メートル)。モデルは内側の面が z=0 で、厚みが +z へ伸びる向きで書き出されている
        Vector3 minimum(1e9f, 1e9f, 1e9f), maximum(-1e9f, -1e9f, -1e9f);
        for (const VERTEX_3D& v : sourceVertices)
        {
            minimum = Vector3::Min(minimum, v.Position);
            maximum = Vector3::Max(maximum, v.Position);
        }
        const Vector3 size = maximum - minimum;
        // 厚みが -z へ伸びる向きで書き出されたモデルでも使えるように、その場合は z を反転する
        const bool mirrorZ = std::fabs(minimum.z) > std::fabs(maximum.z);
        if (size.y <= 0.0f || size.x <= 0.0f)
            return;

        const float step = 6.2831853f / static_cast<float>(segments);    // 壁1枚分の角度 (ラジアン)。2π を枚数で割った値
        const float innerRadius = radius - collisionDepth * 0.5f;
        // 壁の根元は、闘技場の外の地面 (ArenaOutskirts::OUTSKIRTS_Y = -4) より下から始める
        // 床の高さ (-0.29) から立ち上げると、壁の外側の根元と外の地面との間に隙間が見える
        const float baseY = -5.0f;
        // 高さを壁の高さに合わせる倍率。厚みにも同じ倍率を使い、石の縦横の比率を保つ
        const float scaleY = (height - baseY) / size.y;
        const float depth = size.z * scaleY;
        // 横幅は、隣り合う壁の外側の面の角どうしがつながる幅まで伸ばす。角に隙間があると、上から見たときに外が見える
        // 内側では隣の壁へ少し入り込むが、凸多角形の内側から見ると、入り込んだ部分は隣の壁の裏に隠れる
        const float outerChord = 2.0f * (innerRadius + depth) * std::tan(step * 0.5f);
        const float scaleX = outerChord / size.x;
        m_thickness = depth;

        // 夕日の方向。FlightBackdrop の太陽と同じ値で、カメラが向く -Z 側の低い空にある
        Vector3 toSun(0.16f, 0.30f, -0.94f);
        toSun.Normalize();

        std::vector<VERTEX_3D> vertices;
        std::vector<unsigned int> indices;
        vertices.reserve(sourceVertices.size() * segments);
        indices.reserve(sourceIndices.size() * segments);
        m_batches.clear();

        // マテリアル (サブセット) ごとに全枚数分のインデックスを続けて並べ、1回の描画で全枚数を描画できるようにする
        const std::vector<SUBSET>& subsets = mesh.GetSubsets();
        std::vector<std::pair<unsigned int, unsigned int>> ranges;   // サブセットごとの (元のインデックスの開始位置, インデックスの数)
        std::vector<unsigned int> subsetVertexBase;
        if (subsets.empty())
        {
            ranges.push_back({ 0u, static_cast<unsigned int>(sourceIndices.size()) });
            subsetVertexBase.push_back(0u);
        }
        for (const SUBSET& subset : subsets)
        {
            ranges.push_back({ subset.IndexBase, subset.IndexNum });
            subsetVertexBase.push_back(subset.VertexBase);
        }

        // 壁ごとに元の頂点全体を複製するため、i 枚目の頂点は vertexCount * i から始まる
        const unsigned int vertexCount = static_cast<unsigned int>(sourceVertices.size());
        for (int i = 0; i < segments; ++i)
        {
            const float angle = step * static_cast<float>(i);
            const Matrix4x4 rotation = Matrix4x4::CreateRotationY(angle);
            const Vector3 inner(std::sin(angle) * innerRadius, baseY, std::cos(angle) * innerRadius);
            for (const VERTEX_3D& source : sourceVertices)
            {
                Vector3 local(
                    source.Position.x * scaleX,
                    (source.Position.y - minimum.y) * scaleY,
                    (mirrorZ ? -source.Position.z : source.Position.z) * scaleY);
                // 軸ごとに違う倍率で拡大した面の法線は、各軸の倍率で割ってから正規化すると面に垂直なまま保たれる
                Vector3 normal(
                    source.Normal.x / scaleX,
                    source.Normal.y / scaleY,
                    (mirrorZ ? -source.Normal.z : source.Normal.z) / scaleY);
                if (normal.LengthSquared() > 0.0f)
                    normal.Normalize();
                VERTEX_3D v = source;
                v.Position = Vector3::Transform(local, rotation) + inner;
                v.Normal = Vector3::TransformNormal(normal, rotation);
                v.Diffuse = Shade(v.Normal, local.y / (height - baseY), toSun);
                vertices.push_back(v);
            }
        }
        for (std::size_t s = 0; s < ranges.size(); ++s)
        {
            Batch batch;
            batch.indexStart = static_cast<unsigned int>(indices.size());
            for (int i = 0; i < segments; ++i)
            {
                const unsigned int base = vertexCount * static_cast<unsigned int>(i) + subsetVertexBase[s];
                for (unsigned int k = 0; k + 2 < ranges[s].second; k += 3)
                {
                    const unsigned int a = sourceIndices[ranges[s].first + k];
                    const unsigned int b = sourceIndices[ranges[s].first + k + 1];
                    const unsigned int c = sourceIndices[ranges[s].first + k + 2];
                    // z を反転したモデルでは三角形の頂点の巡回の向きも逆になるため、b と c を入れ替えて表面を外へ向ける
                    indices.push_back(base + a);
                    indices.push_back(base + (mirrorZ ? c : b));
                    indices.push_back(base + (mirrorZ ? b : c));
                }
            }
            batch.indexCount = static_cast<unsigned int>(indices.size()) - batch.indexStart;
            const std::string materialName = s < subsets.size() ? subsets[s].MtrlName : std::string("wall");
            batch.texture = TextureFor(materialName);
            if (batch.indexCount > 0)
                m_batches.push_back(batch);
        }

        m_vertexBuffer.Create(vertices);
        m_indexBuffer.Create(indices);
        m_shader.Create("shader/unlitTextureVS.hlsl", "shader/unlitTexturePS.hlsl");

        m_loaded = !m_batches.empty();
        for (const Batch& batch : m_batches)
            m_loaded = m_loaded && batch.texture != nullptr;
        std::cout << "[ArenaWall] model=" << MODEL_PATH << " panels=" << segments
            << " tris=" << indices.size() / 3 << " thickness=" << depth << std::endl;
    }

    //  LoadOnWorker で作ったテクスチャのミップマップとマテリアルを、描画コンテキストを使って仕上げる
    //! @retval true  描画できる
    //! @retval false LoadOnWorker で読み込みに失敗していた。Draw では何も描画しない
    //! @detail 描画コンテキストは同時に1つのスレッドからしか使えないため、メインスレッドで呼びます。
    bool FinishOnMainThread()
    {
        ID3D11DeviceContext* context = Renderer::GetDeviceContext();
        for (WallTexture& texture : m_textures)
        {
            if (!texture.source)
                continue;
            // 画素は GPU のメモリーにあるため、ここでの複製と縮小は GPU への命令だけで済み、メインスレッドは待たない
            context->CopySubresourceRegion(texture.mipped.Get(), 0, 0, 0, 0, texture.source.Get(), 0, nullptr);
            context->GenerateMips(texture.view.Get());
            texture.source.Reset();
        }

        // 明るさは頂点カラーで付けるため、マテリアルはテクスチャの色をそのまま出す白にする
        MATERIAL material{};
        material.Ambient = Color(0.0f, 0.0f, 0.0f, 0.0f);
        material.Diffuse = Color(1.0f, 1.0f, 1.0f, 1.0f);
        material.Emission = Color(0.0f, 0.0f, 0.0f, 0.0f);
        material.Specular = Color(0.0f, 0.0f, 0.0f, 0.0f);    // 石の表面に光沢を出さない
        material.Shiness = 0.0f;
        material.TextureEnable = TRUE;
        m_material.Create(material);

        m_ready = m_loaded;
        return m_ready;
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 描画
    //--------------------------------------------------------------
    //!@{

    //  全枚数の壁を、マテリアルごとに1回ずつ描画する。FinishOnMainThread で true が返るまでは何もしない
    void Draw()
    {
        if (!m_ready)
            return;
        // 頂点の位置は LoadOnWorker でワールド座標へ変換済みのため、ワールド行列は単位行列にする
        Matrix4x4 world = Matrix4x4::Identity;
        Renderer::SetWorldMatrix(&world);
        ID3D11DeviceContext* context = Renderer::GetDeviceContext();
        context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        m_shader.SetGPU();
        m_material.SetGPU();
        m_vertexBuffer.SetGPU();
        m_indexBuffer.SetGPU();
        for (const Batch& batch : m_batches)
        {
            context->PSSetShaderResources(0, 1, &batch.texture);
            context->DrawIndexed(batch.indexCount, batch.indexStart, 0);
        }
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 取得
    //--------------------------------------------------------------
    //!@{

    //  FinishOnMainThread まで終わり、描画できるかを返す
    //! @retval true  描画できる
    //! @retval false FinishOnMainThread を呼んでいない、または読み込みに失敗した
    bool IsReady() const { return m_ready; }

    //  内側の面から外側の面までの見た目の壁の厚み (メートル) を返す
    //! @return LoadOnWorker の前は 0
    float GetThickness() const { return m_thickness; }

    //!@}

private:
    //--------------------------------------------------------------
    //! @name 読み込むファイルの場所
    //--------------------------------------------------------------
    //!@{

    //! 石壁1枚分のモデル
    static constexpr const char* MODEL_PATH = "assets/model/ModularFort/arena_wall_thick.obj";

    //! 石壁のテクスチャを置いたフォルダー
    static constexpr const char* TEXTURE_DIRECTORY = "assets/model/ModularFort/textures";

    //!@}

    //--------------------------------------------------------------
    //! 1回の DrawIndexed で描画するマテリアル1つ分のインデックスの範囲
    //--------------------------------------------------------------
    struct Batch
    {
        unsigned int indexStart = 0;    //!< インデックスバッファ内の開始位置
        unsigned int indexCount = 0;    //!< 全枚数分のインデックスの数
        //! このマテリアルの色のテクスチャ。所有者は m_textures で、ここでは参照だけを持つ
        ID3D11ShaderResourceView* texture = nullptr;
    };

    //--------------------------------------------------------------
    //! 石壁のテクスチャ1種類分
    //--------------------------------------------------------------
    struct WallTexture
    {
        std::string key;                                    //!< 種類の名前 (wall、trim、plaster)
        Microsoft::WRL::ComPtr<ID3D11Texture2D> source;     //!< 画像の画素だけを持つ複製元。ミップマップを作った後は空
        Microsoft::WRL::ComPtr<ID3D11Texture2D> mipped;     //!< 描画に使う、全ミップレベルの領域を持つテクスチャ
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;    //!< mipped のシェーダーリソースビュー
    };

    //  日の当たり方・空からの光・足元の暗さを掛け合わせて、頂点の明るさを計算する
    //! @param  [in] normal      ワールド座標の単位法線
    //! @param  [in] heightRatio 壁の根元を 0、上端を 1 とした頂点の高さの割合
    //! @param  [in] toSun       頂点から太陽へ向かう単位ベクトル
    //! @return 頂点カラー。アルファは 1
    static Color Shade(const Vector3& normal, float heightRatio, const Vector3& toSun)
    {
        const float sun = std::max(normal.Dot(toSun), 0.0f);
        // 上を向いた面ほど空からの光を多く受ける。真下向きで 0、真上向きで 1
        const float sky = 0.5f + 0.5f * std::clamp(normal.y, -1.0f, 1.0f);
        // 地面に接する部分の影として、根元ほど暗くする。根元で 0.62 倍、上端で 1 倍
        const float ground = 0.62f + 0.38f * std::sqrt(std::clamp(heightRatio, 0.0f, 1.0f));
        const float light = (0.58f + 0.30f * sky + 0.55f * sun) * ground;
        // 赤を強め青を弱めて、夕日の色をわずかに加える
        return Color(light * 1.10f, light * 1.00f, light * 0.90f, 1.0f);
    }

    //  マテリアル名 (modular_fort_01_wall_1 など) に対応する色のテクスチャを返す。初めての種類は読み込んで保持する
    //! @param  [in] materialName モデルのマテリアル名。trim、plaster を含む名前はその種類、それ以外は wall として扱う
    //! @retval nullptr           テクスチャを読み込めなかった
    ID3D11ShaderResourceView* TextureFor(const std::string& materialName)
    {
        const char* key = "wall";
        if (materialName.find("trim") != std::string::npos)
            key = "trim";
        else if (materialName.find("plaster") != std::string::npos)
            key = "plaster";
        for (const WallTexture& entry : m_textures)
        {
            if (entry.key == key)
                return entry.view.Get();
        }
        WallTexture texture;
        texture.key = key;
        const std::string path = std::string(TEXTURE_DIRECTORY) + "/modular_fort_01_" + key + "_diff_2k.jpg";
        if (!LoadTexture(path, texture))
            return nullptr;
        m_textures.push_back(texture);
        return texture.view.Get();
    }

    //  画像ファイルを RGBA 8 ビットで読み込み、画素を持つ複製元と、全ミップレベルの領域を持つ描画用のテクスチャを作る
    //! @param  [in]  path   画像ファイルのパス
    //! @param  [out] output 作ったテクスチャ。mipped の中身は FinishOnMainThread で書き込まれる
    //! @retval true         作成できた
    //! @retval false        画像の読み込みかテクスチャの作成に失敗した
    static bool LoadTexture(const std::string& path, WallTexture& output)
    {
        int width = 0, height = 0, channels = 0;
        unsigned char* pixels = stbi_load(path.c_str(), &width, &height, &channels, 4);
        if (pixels == nullptr)
        {
            std::cout << "[ArenaWall] texture load failed: " << path << std::endl;
            return false;
        }
        // GenerateMips はレンダーターゲットとしても使えるテクスチャにしか使えないため、描画先にもできる指定にする
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = static_cast<UINT>(width);
        desc.Height = static_cast<UINT>(height);
        desc.MipLevels = 0;                                  // 0 で、1x1 までの全ミップレベルの領域を確保する
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;            // stbi_load で RGBA 各 8 ビットに揃えた画素の並びと同じ形式
        desc.SampleDesc.Count = 1;                           // マルチサンプリングを使わない
        desc.Usage = D3D11_USAGE_DEFAULT;                    // 作成後に CopySubresourceRegion と GenerateMips で書き込む
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;    // GenerateMips の条件で描画先にも指定する
        desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;  // GenerateMips を使うための指定

        // 初期値つきでミップマップのあるテクスチャを作るには全レベルの画素が要るため、最上位のレベルだけの複製元を別に作る
        D3D11_TEXTURE2D_DESC sourceDesc = desc;
        sourceDesc.MipLevels = 1;                            // 画像と同じ大きさのレベルだけ
        sourceDesc.Usage = D3D11_USAGE_IMMUTABLE;            // 作成後は CopySubresourceRegion の複製元にするだけで、書き換えない
        sourceDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE;   // IMMUTABLE では描画先の指定ができない
        sourceDesc.MiscFlags = 0;                            // GenerateMips を使わない
        D3D11_SUBRESOURCE_DATA initialData{};
        initialData.pSysMem = pixels;                                // 作成と同時に転送する画素
        initialData.SysMemPitch = static_cast<UINT>(width) * 4;      // 1行のバイト数。RGBA で1ピクセル4バイト

        ID3D11Device* device = Renderer::GetDevice();
        const bool ok =
            SUCCEEDED(device->CreateTexture2D(&sourceDesc, &initialData, output.source.GetAddressOf())) &&
            SUCCEEDED(device->CreateTexture2D(&desc, nullptr, output.mipped.GetAddressOf())) &&
            SUCCEEDED(device->CreateShaderResourceView(output.mipped.Get(), nullptr, output.view.GetAddressOf()));
        stbi_image_free(pixels);
        return ok;
    }

    //--------------------------------------------------------------
    //! @name 描画リソース
    //--------------------------------------------------------------
    //!@{

    CVertexBuffer<VERTEX_3D> m_vertexBuffer;    //!< 全枚数分の頂点。ワールド座標に変換済み
    CIndexBuffer m_indexBuffer;                 //!< マテリアルごとに全枚数分を続けて並べたインデックス
    CMaterial m_material;
    CShader m_shader;
    std::vector<Batch> m_batches;               //!< マテリアルごとの描画範囲

    //! テクスチャの種類 (wall、trim、plaster) ごとの読み込み済みテクスチャ。同じ種類を2回読み込まないために保持する
    std::vector<WallTexture> m_textures;

    //!@}

    float m_thickness = 0.0f;    //!< 見た目の壁の厚み (メートル)。内側の面から外側の面まで
    bool m_loaded = false;       //!< LoadOnWorker でモデルと全テクスチャを読み込めたか
    bool m_ready = false;        //!< FinishOnMainThread まで終わり、描画できるか
};
