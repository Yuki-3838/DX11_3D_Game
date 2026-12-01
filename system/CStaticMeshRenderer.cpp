//----------------------------------------------------------------------------
//! @file  CStaticMeshRenderer.cpp
//! @brief 静的メッシュの描画の準備、サブセットごとの表示状態の切り替え、サブセットごとの描画
//----------------------------------------------------------------------------
#include "CStaticMeshRenderer.h"

#include <algorithm>
#include <cctype>
#include <string>

//----------------------------------------------------------------------------
//! メッシュの頂点とインデックスからバッファを作成し、サブセット・マテリアル・テクスチャを描画用に用意する
//----------------------------------------------------------------------------
void CStaticMeshRenderer::Init(CStaticMesh& mesh)
{
    // 同じインスタンスを別のメッシュで初期化し直した場合に、前のメッシュの描画用のデータを残さない
    m_Subsets.clear();
    m_SubsetVisible.clear();
    m_DiffuseTextures.clear();
    m_Materiales.clear();

    CMeshRenderer::Init(mesh);

    m_Subsets = mesh.GetSubsets();

    // 一部の FBX はマテリアルとサブセットの情報を持たず、頂点とインデックスだけが読み込まれることがある
    // その場合もメッシュ全体を1回で描画できるように、全インデックスを範囲とするサブセットを1つ作る
    if (m_Subsets.empty() && !mesh.GetIndices().empty())
    {
        SUBSET fallbackSubset{};
        fallbackSubset.IndexNum = static_cast<unsigned int>(mesh.GetIndices().size());
        fallbackSubset.VertexNum = static_cast<unsigned int>(mesh.GetVertices().size());
        fallbackSubset.IndexBase = 0;
        fallbackSubset.VertexBase = 0;
        fallbackSubset.MaterialIdx = 0;
        fallbackSubset.MtrlName = "FallbackMaterial";
        m_Subsets.push_back(fallbackSubset);
    }

    m_SubsetVisible.assign(m_Subsets.size(), true);

    m_DiffuseTextures = mesh.GetDiffuseTextures();

    std::vector<MATERIAL> materials = mesh.GetMaterials();

    // マテリアルを持たないメッシュでも描画できるように、テクスチャなしの不透明な既定のマテリアルを1つ作る
    if (materials.empty() && !mesh.GetIndices().empty())
    {
        MATERIAL fallbackMaterial{};
        fallbackMaterial.Ambient = Color(0.65f, 0.65f, 0.70f, 1.0f);
        fallbackMaterial.Diffuse = Color(0.85f, 0.85f, 0.90f, 1.0f);
        fallbackMaterial.Specular = Color(0.25f, 0.25f, 0.25f, 1.0f);
        fallbackMaterial.Emission = Color(0.0f, 0.0f, 0.0f, 1.0f);
        fallbackMaterial.Shiness = 16.0f;
        fallbackMaterial.TextureEnable = FALSE;
        materials.push_back(fallbackMaterial);
    }

    for (const MATERIAL& material : materials)
    {
        auto rendererMaterial = std::make_unique<CMaterial>();
        rendererMaterial->Create(material);
        m_Materiales.push_back(std::move(rendererMaterial));
    }
}

//----------------------------------------------------------------------------
//! メッシュ名またはマテリアル名にキーワードを含むサブセットの表示状態を変える。装備の一部だけを隠す場合に使う
//----------------------------------------------------------------------------
bool CStaticMeshRenderer::SetSubsetVisibleByKeyword(std::string_view keyword, bool visible)
{
    if (keyword.empty())
        return false;

    // 英字の大文字と小文字を区別せずに比べるため、キーワードと名前の両方を小文字へそろえる
    const auto toLowerAscii = [](std::string value)
    {
        std::transform(value.begin(), value.end(), value.begin(),
            [](unsigned char character)
            {
                return static_cast<char>(std::tolower(character));
            });
        return value;
    };

    const std::string searchKeyword = toLowerAscii(std::string(keyword));
    bool changed = false;
    for (std::size_t index = 0; index < m_Subsets.size(); ++index)
    {
        const SUBSET& subset = m_Subsets[index];
        const std::string meshName = toLowerAscii(subset.MeshName);
        const std::string materialName = toLowerAscii(subset.MtrlName);
        if (meshName.find(searchKeyword) == std::string::npos &&
            materialName.find(searchKeyword) == std::string::npos)
        {
            continue;
        }

        if (index >= m_SubsetVisible.size())
            m_SubsetVisible.resize(m_Subsets.size(), true);
        m_SubsetVisible[index] = visible;
        changed = true;
    }
    return changed;
}

//----------------------------------------------------------------------------
//! 表示状態のサブセットを、それぞれのマテリアルとテクスチャを設定して描画する
//----------------------------------------------------------------------------
void CStaticMeshRenderer::Draw()
{
    BeforeDraw();

    bool drewSubset = false;
    for (std::size_t index = 0; index < m_Subsets.size(); ++index)
    {
        if (index < m_SubsetVisible.size() && !m_SubsetVisible[index])
            continue;

        const SUBSET& subset = m_Subsets[index];
        if (m_Materiales.empty())
            continue;

        // FBX 側のマテリアル番号が欠けている、またはマテリアルの数を超えている場合も、先頭のマテリアルで描画を続ける
        const unsigned int materialIndex =
            subset.MaterialIdx < m_Materiales.size() ? subset.MaterialIdx : 0;
        if (!m_Materiales[materialIndex])
            continue;

        m_Materiales[materialIndex]->SetGPU();
        if (m_Materiales[materialIndex]->isDiffuseTextureEnable() &&
            materialIndex < m_DiffuseTextures.size() &&
            m_DiffuseTextures[materialIndex])
        {
            m_DiffuseTextures[materialIndex]->SetGPU();
        }

        if (subset.IndexNum == 0)
            continue;

        DrawSubset(subset.IndexNum, subset.IndexBase, subset.VertexBase);
        drewSubset = true;
    }

    // 描画できたサブセットが1つもない場合も、先頭のマテリアルでメッシュ全体を描画し、メッシュが見えなくならないようにする
    if (!drewSubset && m_IndexNum > 0 && !m_Materiales.empty() && m_Materiales[0])
    {
        m_Materiales[0]->SetGPU();
        DrawSubset(static_cast<unsigned int>(m_IndexNum), 0, 0);
    }
}
