//----------------------------------------------------------------------------
//! @file  AssimpPerse.cpp
//! @brief Assimp でモデルを読み込み、頂点、インデックス、マテリアル、ボーンを取り出す処理の実装
//----------------------------------------------------------------------------
#include    <vector>
#include    <utility>
#include    <iostream>
#include    <unordered_map>
#include <filesystem>
#include    <cassert>
#include    "CTexture.h"
#include    "AssimpPerse.h"
#include    "CTreeNode.h"
#include    "utility.h"

// Assimp はビルド構成ごとにライブラリを使い分ける。Debug 版 (mtd) は Visual Studio の入った PC にしか無い
// デバッグ版 CRT (ucrtbased.dll、MSVCP140D.dll) に依存し、配布物に入れると Visual Studio の無い PC で起動できないため、
// Release では再頒布可能 CRT (MSVCP140.dll) だけで動く版を使う。実行時は同名の DLL (assimp-vc143-mtd.dll または
// assimp-vc142-mt.dll) が作業フォルダに必要
#ifdef _DEBUG
#pragma comment(lib, "assimp-vc143-mtd.lib")
#else
#pragma comment(lib, "assimp-vc142-mt.lib")
#endif

namespace GM31 {namespace GE {namespace {}
namespace myAssimp{
    //! メッシュごとの頂点
    std::vector<std::vector<VERTEX>> g_vertices{};

    //! メッシュごとのインデックス
    std::vector<std::vector<unsigned int>> g_indices{};

    //! メッシュごとのサブセット
    std::vector<SUBSET> g_subsets{};

    //! マテリアル
    std::vector<MATERIAL> g_materials{};

    //! マテリアルごとのディフューズテクスチャ。見つからないマテリアルは空
    std::vector<std::unique_ptr<CTexture>> g_diffuseTextures;

    //! ボーン名をキーにしたボーンの辞書。シーンの全ノードを登録する
    std::unordered_map<std::string, BONE> g_BoneDictionary;

    //! ノード名ごとの、親から見た変換行列
    std::unordered_map<std::string, aiMatrix4x4> g_NodeLocalMatrices;

    //! メッシュ番号ごとの、ルートから見た変換行列
    std::vector<aiMatrix4x4> g_MeshGlobalTransforms;

    //! メッシュごとの、そのメッシュに影響するボーン
    std::vector<std::vector<BONE>>  g_BonesPerMeshes;

    //! ノード名の木構造
    CTreeNode<std::string>  g_AssimpNodeNameTree;

    //----------------------------------------------------------------------------
    //! ノードごとの、親から見た変換行列を取得する
    //----------------------------------------------------------------------------
    std::unordered_map<std::string, aiMatrix4x4> GetNodeLocalMatrices()
    {
        return g_NodeLocalMatrices;
    }

    //----------------------------------------------------------------------------
    //! ノード名の木構造を作り、ノードごとの変換行列を保存する
    //! @param [in]  node  たどるノード
    //! @param [out] ptree node に対応する木の節
    //----------------------------------------------------------------------------
    void CreateNodeTree(aiNode* node, CTreeNode<std::string>* ptree) {

        ptree->m_nodedata = std::string(node->mName.C_Str());
        g_NodeLocalMatrices[ptree->m_nodedata] = node->mTransformation;

        for (unsigned int n = 0; n < node->mNumChildren; n++)
        {
            std::unique_ptr<CTreeNode<std::string>> pchild = std::make_unique<CTreeNode<std::string>>();
            pchild->m_parent = ptree;
            ptree->Addchild(std::move(pchild));
            CreateNodeTree(node->mChildren[n], ptree->m_children[n].get());
        }
    }

    //----------------------------------------------------------------------------
    //! メッシュごとに、ルートから見た変換行列を保存する
    //! @param [in] node            たどるノード
    //! @param [in] parentTransform 親までの変換行列
    //! @detail glTF の装備のメッシュはシーンのノード側に変換を持つため、スキニングしないパーツが原点に描かれないよう、
    //!         ルートからの変換をすべて掛けた行列を保存します。
    //----------------------------------------------------------------------------
    void CreateMeshGlobalTransforms(aiNode* node, const aiMatrix4x4& parentTransform)
    {
        const aiMatrix4x4 globalTransform = parentTransform * node->mTransformation;
        for (unsigned int i = 0; i < node->mNumMeshes; ++i)
        {
            const unsigned int meshIndex = node->mMeshes[i];
            if (meshIndex >= g_MeshGlobalTransforms.size())
                g_MeshGlobalTransforms.resize(meshIndex + 1);
            g_MeshGlobalTransforms[meshIndex] = globalTransform;
        }
        for (unsigned int i = 0; i < node->mNumChildren; ++i)
            CreateMeshGlobalTransforms(node->mChildren[i], globalTransform);
    }

    //----------------------------------------------------------------------------
    //! ノード名の木構造を取得する。中身は取り出した側へ移す
    //----------------------------------------------------------------------------
    CTreeNode<std::string> GetBoneNameTree() 
    {
        return std::move(g_AssimpNodeNameTree);
    }

    //----------------------------------------------------------------------------
    //! ボーンの辞書を取得する
    //----------------------------------------------------------------------------
    std::unordered_map<std::string, BONE> GetBoneDictionary()
    {
        return g_BoneDictionary;
    }

    //----------------------------------------------------------------------------
    //! シーンの全ノードの名前で、中身が空のボーンを辞書へ登録する
    //! @param [in] node たどるノード
    //----------------------------------------------------------------------------
    void CreateEmptyBoneDictionary(aiNode* node)
    {
        BONE bone{};

        // 名前で引けるよう、中身が空のボーンを登録する
        g_BoneDictionary[node->mName.C_Str()] = bone;

        std::cout << node->mName.C_Str() << std::endl;

        for (unsigned int n = 0; n < node->mNumChildren; n++)
        {
            CreateEmptyBoneDictionary(node->mChildren[n]);
        }
    }

    //----------------------------------------------------------------------------
    //! メッシュに影響するボーンと、各ボーンが影響する頂点のウェイトを取得する
    //! @param [in] mesh 対象のメッシュ
    //! @return メッシュに影響するボーン
    //----------------------------------------------------------------------------
    std::vector<BONE> GetBonesPerMesh(const aiMesh* mesh)
    {
        std::vector<BONE> bones;        // このメッシュに影響するボーン

        for (unsigned int bidx = 0; bidx < mesh->mNumBones; bidx++) {

            BONE bone{};

            bone.bonename = std::string(mesh->mBones[bidx]->mName.C_Str());

            // meshname と armaturename は設定せず、空のまま

            // 読み込んだボーンをコンソールへ出力する
            std::cout
                << "(" << bidx << ")"
                << bone.bonename
                << "(" << bone.meshname << ")"
                << "(" << bone.armaturename << ")"
                << std::endl;

            bone.OffsetMatrix = mesh->mBones[bidx]->mOffsetMatrix;

            // このボーンが影響する頂点とウェイトを集める
            bone.weights.clear();
            for (unsigned int widx = 0; widx < mesh->mBones[bidx]->mNumWeights; widx++) {

                WEIGHT w;
                w.meshname = bone.meshname;
                w.bonename = bone.bonename;

                w.weight = mesh->mBones[bidx]->mWeights[widx].mWeight;
                w.vertexindex = mesh->mBones[bidx]->mWeights[widx].mVertexId;
                bone.weights.emplace_back(w);
            }

            bones.emplace_back(bone);

            // ボーンの辞書にもオフセット行列を設定する
            g_BoneDictionary[mesh->mBones[bidx]->mName.C_Str()].OffsetMatrix = mesh->mBones[bidx]->mOffsetMatrix;
        }

        return bones;
    }

    //----------------------------------------------------------------------------
    //! 各頂点に、影響するボーンの番号とウェイトを4つまで設定する
    //! @detail 5つ以上のボーンが影響する頂点は、先に見つかった4つだけを使います。
    //----------------------------------------------------------------------------
    void SetBoneDataToVertices() {

        // 影響するボーンが無い状態 (番号 -1、ウェイト 0) にする
        for (auto& vtbl : g_vertices) {
            for (auto& v : vtbl) {
                v.bonecnt = 0;
                for (int b = 0; b < 4; b++) {
                    v.BoneIndex[b] = -1;
                    v.BoneWeight[b] = 0.0f;
                }
            }
        }

        // メッシュごとに、影響するボーンのウェイトを頂点へ書き込む
        int subsetid = 0;
        for (auto& bones : g_BonesPerMeshes) {

            for (auto& bone : bones)
            {
                for (auto& w : bone.weights) {
                    int& idx = g_vertices[subsetid][w.vertexindex].bonecnt;
                    if (idx >= 4) {
                        continue;
                    }

                    g_vertices[subsetid][w.vertexindex].BoneWeight[idx] = w.weight;
                    g_vertices[subsetid][w.vertexindex].BoneIndex[idx] = g_BoneDictionary[w.bonename].idx;

                    // 次の空き欄へ進める
                    idx++;
                    assert(idx <= 4);
                }
            }
            subsetid++;
        }
    }

    //----------------------------------------------------------------------------
    //! ボーンの辞書、メッシュごとのボーン、頂点のボーン番号とウェイト、ノード名の木構造を作る
    //! @param [in] pScene 読み込んだシーン
    //----------------------------------------------------------------------------
    void GetBone(const aiScene* pScene)
    {
        // シーンの全ノードの名前で、中身が空のボーンを登録する
        CreateEmptyBoneDictionary(pScene->mRootNode);

        // 辞書の並び順でボーンに通し番号を付ける。この番号を頂点のボーン番号に使う
        unsigned int num = 0;                       
        for (auto& data : g_BoneDictionary) 
        {                                           
            data.second.idx = num;                  
            num++;                                  
        }                   

        for (unsigned int m = 0; m < pScene->mNumMeshes; m++)
        {
            aiMesh* mesh = pScene->mMeshes[m];

            std::vector<BONE> BonesPerMesh = GetBonesPerMesh(mesh);
            g_BonesPerMeshes.emplace_back(BonesPerMesh);
        }

        SetBoneDataToVertices();

        // ノード名の木構造と、ノードごとの変換行列を作る
        CreateNodeTree(pScene->mRootNode, &g_AssimpNodeNameTree);
    }

    //----------------------------------------------------------------------------
    //! マテリアルごとのディフューズテクスチャを取得する。中身は取り出した側へ移す
    //----------------------------------------------------------------------------
    std::vector<std::unique_ptr<CTexture>> GetDiffuseTextures()
    {
        return std::move(g_diffuseTextures);
    }

    //----------------------------------------------------------------------------
    //! マテリアルの色とディフューズテクスチャを読み込む
    //! @param [in] pScene           読み込んだシーン
    //! @param [in] texturedirectory テクスチャを探すフォルダ
    //----------------------------------------------------------------------------
    void GetMaterialData(const aiScene* pScene,std::string texturedirectory)
    {
        // マテリアルと同じ番号でテクスチャを入れるため、マテリアルの数だけ確保する
        g_diffuseTextures.resize(pScene->mNumMaterials);

        for (unsigned int m = 0; m < pScene->mNumMaterials; m++)
        {
            aiMaterial* material = pScene->mMaterials[m];

            std::string mtrlname = std::string(material->GetName().C_Str());
            std::cout << mtrlname << std::endl;

            aiColor4D ambient;
            aiColor4D diffuse;
            aiColor4D specular;
            aiColor4D emission;
            float shiness;

            // 取得できない値は既定の値にする
            if (AI_SUCCESS == aiGetMaterialColor(material, AI_MATKEY_COLOR_AMBIENT, &ambient)) {
            }
            else {
                    ambient = aiColor4D(0.0f, 0.0f, 0.0f, 0.0f);
            }

            // ディフューズは glTF のベースカラーを優先し、無ければディフューズ色、どちらも無ければ白にする
            aiColor3D baseColor{};
            if (AI_SUCCESS == material->Get(AI_MATKEY_BASE_COLOR, baseColor)) {
                 diffuse = aiColor4D(baseColor.r, baseColor.g, baseColor.b, 1.0f);
            }
            else if (AI_SUCCESS == aiGetMaterialColor(material, AI_MATKEY_COLOR_DIFFUSE, &diffuse)) {
            }
            else {
                 diffuse = aiColor4D(1.0f, 1.0f, 1.0f, 1.0f);
            }

            if (AI_SUCCESS == aiGetMaterialColor(material, AI_MATKEY_COLOR_SPECULAR, &specular)) {
            }
            else {
                    specular = aiColor4D(0.0f, 0.0f, 0.0f, 0.0f);
            }

            if (AI_SUCCESS == aiGetMaterialColor(material, AI_MATKEY_COLOR_EMISSIVE, &emission)) {
            }
            else {
                    emission = aiColor4D(0.0f, 0.0f, 0.0f, 0.0f);
            }

            if (AI_SUCCESS == aiGetMaterialFloat(material, AI_MATKEY_SHININESS, &shiness)) {
            }
            else {
                    shiness = 0.0f;
            }

            // ディフューズのテクスチャを読む。ディフューズが無ければベースカラーのテクスチャを使う
            std::vector<std::string> texpaths{};

            const aiTextureType diffuseTextureType =
                material->GetTextureCount(aiTextureType_DIFFUSE) > 0
                ? aiTextureType_DIFFUSE
                : aiTextureType_BASE_COLOR;

            for (unsigned int t = 0; t < material->GetTextureCount(diffuseTextureType); t++)
            {
                aiString path{};

                if (AI_SUCCESS != material->Get(AI_MATKEY_TEXTURE(diffuseTextureType, t), path))
                {
                    continue;
                }

                std::string texpath = std::string(path.C_Str());
                texpaths.push_back(texpath);

                if (auto tex = pScene->GetEmbeddedTexture(path.C_Str()))
                {
                    auto texture = std::make_unique<CTexture>();
                    bool sts = texture->LoadFromFemory(
                        (unsigned char*)tex->pcData,
                        tex->mWidth);
                    if (sts)
                    {
                        g_diffuseTextures[m] = std::move(texture);
                    }
                }
                else
                {
                    auto texture = std::make_unique<CTexture>();
                    // モデルに書かれたテクスチャの場所は、作成者の環境の絶対パス (例 "C:\BlenderProjects\FantasySword.jpg") のことがあり、
                    // そのままつなぐと存在しない場所を読んで失敗するため、ファイル名だけを取り出してテクスチャ置き場から探す
                    std::string texfile = texpath;
                    const size_t separator = texfile.find_last_of("/\\");
                    if (separator != std::string::npos)
                        texfile = texfile.substr(separator + 1);
                    std::string texname =
                        texturedirectory + std::string(1, static_cast<char>(47)) + texfile;
                    if (texture->Load(texname))
                    {
                        g_diffuseTextures[m] = std::move(texture);
                    }
                    else if (texfile != texpath)
                    {
                        // モデルと同じ場所へ相対パスで置いてある場合に備え、ファイル名だけで見つからなければ元のパスでも試す
                        std::string original =
                            texturedirectory + std::string(1, static_cast<char>(47)) + texpath;
                        if (texture->Load(original))
                            g_diffuseTextures[m] = std::move(texture);
                    }
                }
            }

            // ベースカラーのテクスチャが書かれていないモデル (Unreal Engine から書き出した FBX など) は、
            // テクスチャ置き場にあるマテリアル名と同じ名前の画像を使う (例 M_Wyvern_Body1_Inst.jpg)
            if (!g_diffuseTextures[m] && !mtrlname.empty())
            {
                for (const char* extension : { ".png", ".jpg", ".tga", ".bmp" })
                {
                    const std::string texname =
                        texturedirectory + std::string(1, static_cast<char>(47)) + mtrlname + extension;
                    if (!std::filesystem::exists(texname))
                        continue;
                    auto texture = std::make_unique<CTexture>();
                    if (texture->Load(texname))
                    {
                        texpaths.push_back(mtrlname + extension);
                        g_diffuseTextures[m] = std::move(texture);
                        break;
                    }
                }
            }

            MATERIAL mtrl{};

            mtrl.mtrlname = mtrlname;
            mtrl.Ambient = ambient;
            mtrl.Diffuse = diffuse;
            mtrl.Specular = specular;
            mtrl.Emission = emission;
            mtrl.Shiness = shiness;

            if (texpaths.size() == 0)
                mtrl.diffusetexturename = "";
            else
                mtrl.diffusetexturename = texpaths[0];

            g_materials.push_back(mtrl);
        }

    }

    //----------------------------------------------------------------------------
    //! モデルを読み込み、結果を作業領域へ置く
    //----------------------------------------------------------------------------
    void GetModelData(
        std::string filename,
        std::string texturedirectory,
        bool pretransformVertices)
    {
        const std::string& srcUtf8 = filename;

        Assimp::Importer importer;

        // pretransformVertices が true なら、ノードの変換を頂点へ適用した状態で読む
        unsigned int importFlags =
            aiProcessPreset_TargetRealtime_MaxQuality |
            aiProcess_ConvertToLeftHanded |
            aiProcess_PopulateArmatureData;
        if (pretransformVertices)
        {
            importFlags |= aiProcess_PreTransformVertices;
        }

        const aiScene* pScene = importer.ReadFile(
            srcUtf8.c_str(),
            importFlags);

        if (pScene == nullptr)
        {
            std::cout << "load error" << filename.c_str() << importer.GetErrorString() << std::endl;
        }
        assert(pScene != nullptr);

        // 前に読んだモデルの結果を消す
        g_vertices.clear();
        g_indices.clear();
        g_materials.clear();
        g_diffuseTextures.clear();
        g_subsets.clear();
        g_BoneDictionary.clear();
        g_BonesPerMeshes.clear();
        g_NodeLocalMatrices.clear();
        g_MeshGlobalTransforms.clear();
        CreateMeshGlobalTransforms(pScene->mRootNode, aiMatrix4x4());
        const std::string extension = std::filesystem::path(filename).extension().string();
        const bool isGltf = extension == ".gltf" || extension == ".glb";

        GetMaterialData(pScene,texturedirectory);

        g_vertices.resize(pScene->mNumMeshes);

        for (unsigned int m = 0; m < pScene->mNumMeshes; m++)
        {
            aiMesh* mesh = pScene->mMeshes[m];
            g_vertices[m].reserve(mesh->mNumVertices);

            // Unreal Engine から書き出した FBX は使っていない頂点カラーの層を黒で書き出し、そのまま使うと
            // テクスチャに黒を掛けて真っ黒になるため、頂点カラーが全て黒 (0,0,0) のメッシュは色を持たないものとして白で扱う
            bool useVertexColors = mesh->HasVertexColors(0);
            if (useVertexColors)
            {
                bool anyColor = false;
                for (unsigned int vidx = 0; vidx < mesh->mNumVertices && !anyColor; vidx++)
                {
                    const aiColor4D& color = mesh->mColors[0][vidx];
                    anyColor = color.r > 0.0f || color.g > 0.0f || color.b > 0.0f;
                }
                useVertexColors = anyColor;
            }

            for (unsigned int vidx = 0; vidx < mesh->mNumVertices; vidx++)
            {
                VERTEX  v{};

                v.pos = mesh->mVertices[vidx];
                if (isGltf && !mesh->HasBones() && m < g_MeshGlobalTransforms.size())
                {
                    // 頂点は変換前の位置のため、スキニングしない glTF の装備にはノードの変換を1度だけ適用する
                    const Matrix4x4 nodeTransform =
                        utility::aiMtxToDxMtx(g_MeshGlobalTransforms[m]);
                    const Vector3 transformed = Vector3::Transform(
                        Vector3(v.pos.x, v.pos.y, v.pos.z), nodeTransform);
                    v.pos = aiVector3D(transformed.x, transformed.y, transformed.z);
                }

                if (mesh->HasNormals()) {
                    v.normal = mesh->mNormals[vidx];
                }
                else
                {
                    v.normal = aiVector3D(0.0f, 0.0f, 0.0f);
                }
                if (isGltf && !mesh->HasBones() && m < g_MeshGlobalTransforms.size() && mesh->HasNormals())
                {
                    const Matrix4x4 nodeTransform =
                        utility::aiMtxToDxMtx(g_MeshGlobalTransforms[m]);
                    const Vector3 transformed = Vector3::TransformNormal(
                        Vector3(v.normal.x, v.normal.y, v.normal.z), nodeTransform);
                    v.normal = aiVector3D(transformed.x, transformed.y, transformed.z);
                }

                if (useVertexColors) {
                    v.color = mesh->mColors[0][vidx];
                }
                else
                {
                    v.color = aiColor4D(1.0f, 1.0f, 1.0f, 1.0f);
                }

                // UV は 0 番目の層だけを使う
                if (mesh->HasTextureCoords(0)) {
                    v.texcoord = mesh->mTextureCoords[0][vidx];
                }
                else
                {
                    v.texcoord = aiVector3D(0.0f, 0.0f, 0.0f);
                }

                g_vertices[m].push_back(v);
            }
        }

        // メッシュごとにインデックスを集める
        g_indices.resize(pScene->mNumMeshes);
        for (unsigned int m = 0; m < pScene->mNumMeshes; m++)
        {
            aiMesh* mesh = pScene->mMeshes[m];
            g_indices[m].reserve(static_cast<size_t>(mesh->mNumFaces) * 3);

            for (unsigned int fidx = 0; fidx < mesh->mNumFaces; fidx++)
            {
                aiFace face = mesh->mFaces[fidx];

                assert(face.mNumIndices <= 3);  // 点や線の面も受け付ける

                for (unsigned int i = 0; i < face.mNumIndices; i++)
                {
                    g_indices[m].push_back(face.mIndices[i]);
                }
            }
        }

        // メッシュごとにサブセットを作る
        g_subsets.resize(pScene->mNumMeshes);
        for (unsigned int m = 0; m < g_subsets.size(); m++)
        {
            g_subsets[m].IndexNum = static_cast<unsigned int>(g_indices[m].size());
            g_subsets[m].VertexNum = static_cast<unsigned int>(g_vertices[m].size());
            g_subsets[m].VertexBase = 0;
            g_subsets[m].IndexBase = 0;
            g_subsets[m].meshname = std::string(pScene->mMeshes[m]->mName.C_Str());
            g_subsets[m].mtrlname = g_materials[pScene->mMeshes[m]->mMaterialIndex].mtrlname;
            g_subsets[m].materialindex = pScene->mMeshes[m]->mMaterialIndex;
        }

        // 前のメッシュまでの頂点数とインデックス数を足し、結合したバッファの中での開始位置を求める
        for (int m = 0; m < g_subsets.size(); m++)
        {
            g_subsets[m].VertexBase = 0;
            for (int i = m - 1; i >= 0; i--) {
                g_subsets[m].VertexBase += g_subsets[i].VertexNum;
            }

            g_subsets[m].IndexBase = 0;
            for (int i = m - 1; i >= 0; i--) {
                g_subsets[m].IndexBase += g_subsets[i].IndexNum;
            }
        }

        GetBone(pScene);
    }

    //----------------------------------------------------------------------------
    //! メッシュごとのサブセットを取得する。中身は取り出した側へ移す
    //----------------------------------------------------------------------------
    std::vector<SUBSET> GetSubsets() 
    {
        return std::move(g_subsets);
    }

    //----------------------------------------------------------------------------
    //! メッシュごとの頂点を取得する。中身は取り出した側へ移す
    //----------------------------------------------------------------------------
    std::vector<std::vector<VERTEX>> GetVertices() 
    {
        return std::move(g_vertices);
    }

    //----------------------------------------------------------------------------
    //! メッシュごとのインデックスを取得する。中身は取り出した側へ移す
    //----------------------------------------------------------------------------
    std::vector<std::vector<unsigned int>> GetIndices() 
    {
        return std::move(g_indices);
    }

    //----------------------------------------------------------------------------
    //! マテリアルを取得する
    //----------------------------------------------------------------------------
    std::vector<MATERIAL> GetMaterials()
    {
        return g_materials;
    }
}    // namespace myAssimp
}    // namespace GE
}    // namespace GM31
