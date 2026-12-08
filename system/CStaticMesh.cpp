//----------------------------------------------------------------------------
//! @file  CStaticMesh.cpp
//! @brief Assimp で読み込んだモデルのデータを、静的メッシュの頂点・インデックス・サブセット・マテリアルへ変換する
//! @detail モデルキャッシュを使う読み込み (CStaticMesh::Load) とキャッシュの読み書きの定義は ModelCache.cpp にあります。
//----------------------------------------------------------------------------
#include    <memory>
#include    <utility>
#include    "commontypes.h"
#include    "CStaticMesh.h"
#include    "AssimpPerse.h"

//----------------------------------------------------------------------------
//! モデルキャッシュを使わずに Assimp でモデルファイルを読み込む
//----------------------------------------------------------------------------
void CStaticMesh::LoadWithAssimp(const std::string& filename, const std::string& texturedirectory, bool pretransformVertices)
{
    // Assimp の読み込みの作業領域はスレッド間で共有されるため、別のスレッドの読み込みと重ならないように、取り出し終わるまで排他する
    std::lock_guard<std::recursive_mutex> assimpLock(GM31::GE::myAssimp::LoadMutex());
    std::vector<GM31::GE::myAssimp::SUBSET> subsets{};
    std::vector<std::vector<GM31::GE::myAssimp::VERTEX>> vertices{};    // 添字はモデル内のメッシュの番号
    std::vector<std::vector<unsigned int>> indices{};                   // 添字はモデル内のメッシュの番号
    std::vector<GM31::GE::myAssimp::MATERIAL> materials{};
    std::vector<std::unique_ptr<CTexture>> embededtextures{};

    // 同じインスタンスで別のモデルを読み直した場合に、前のモデルのデータを残さない
    m_vertices.clear();
    m_indices.clear();
    m_subsets.clear();
    m_materials.clear();
    m_diffusetexturenames.clear();
    m_diffusetextures.clear();

    GM31::GE::myAssimp::GetModelData(filename, texturedirectory, pretransformVertices);

    subsets = GM31::GE::myAssimp::GetSubsets();
    vertices = GM31::GE::myAssimp::GetVertices();
    indices = GM31::GE::myAssimp::GetIndices();
    materials = GM31::GE::myAssimp::GetMaterials();

    m_diffusetextures = GM31::GE::myAssimp::GetDiffuseTextures();

    // 頂点の総数ぶんの容量を先に確保し、頂点数の多いモデルで追加のたびに起きる再確保とコピーを避ける
    size_t totalVertexCount = 0;
    for (const auto& mv : vertices) {
        totalVertexCount += mv.size();
    }
    m_vertices.reserve(totalVertexCount);

    // メッシュごとに分かれた頂点を1つの頂点の配列へつなげる。各メッシュの開始位置は SUBSET::VertexBase に記録されている
    for (auto& mv : vertices)
    {
        for (const auto& v : mv)
        {
            VERTEX_3D vertex{};
            vertex.Position = Vector3(v.pos.x, v.pos.y, v.pos.z);
            vertex.Normal = Vector3(v.normal.x, v.normal.y, v.normal.z);
            vertex.TexCoord = Vector2(v.texcoord.x, v.texcoord.y);
            vertex.Diffuse = Color(v.color.r, v.color.g, v.color.b, v.color.a);

            for (int i = 0; i < 4; i++)
            {
                vertex.BoneIndex[i] = v.BoneIndex[i];
                vertex.BoneWeight[i] = v.BoneWeight[i];
            }

            m_vertices.emplace_back(vertex);
        }

        // 変換を終えたメッシュの Assimp 側の頂点のメモリを、関数の終わりを待たずに解放し、読み込み中のメモリの最大量を抑える
        mv.clear();
        mv.shrink_to_fit();
    }

    // インデックスも頂点と同じく、総数ぶんの容量を先に確保してから1つの配列へつなげる
    size_t totalIndexCount = 0;
    for (const auto& mi : indices) {
        totalIndexCount += mi.size();
    }
    m_indices.reserve(totalIndexCount);

    for (auto& mi : indices)
    {
        for (const auto index : mi)
        {
            m_indices.emplace_back(index);
        }

        mi.clear();
        mi.shrink_to_fit();
    }

    for (const auto& sub : subsets)
    {
        SUBSET subset{};
        subset.MeshName = sub.meshname;
        subset.VertexBase = sub.VertexBase;
        subset.VertexNum = sub.VertexNum;
        subset.IndexBase = sub.IndexBase;
        subset.IndexNum = sub.IndexNum;
        subset.MtrlName = sub.mtrlname;
        subset.MaterialIdx = sub.materialindex;    // m_materials と m_diffusetextures の添字
        m_subsets.emplace_back(subset);
    }

    // テクスチャ名の配列はマテリアルの配列と同じ添字で参照されるため、テクスチャを持たないマテリアルにも空文字列を入れて添字を揃える
    for (const auto& m : materials)
    {
        MATERIAL material{};
        material.Ambient = Color(m.Ambient.r, m.Ambient.g, m.Ambient.b, m.Ambient.a);
        material.Diffuse = Color(m.Diffuse.r, m.Diffuse.g, m.Diffuse.b, m.Diffuse.a);
        material.Specular = Color(m.Specular.r, m.Specular.g, m.Specular.b, m.Specular.a);
        material.Emission = Color(m.Emission.r, m.Emission.g, m.Emission.b, m.Emission.a);
        material.Shiness = m.Shiness;
        if (m.diffusetexturename.empty())
        {
            material.TextureEnable = FALSE;
            m_diffusetexturenames.emplace_back("");
        }
        else
        {
            material.TextureEnable = TRUE;
            m_diffusetexturenames.emplace_back(m.diffusetexturename);
        }

        m_materials.emplace_back(material);
    }
}
