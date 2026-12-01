#pragma once
#include    <assimp\Importer.hpp>
#include    <assimp\scene.h>
#include    <assimp\postprocess.h>
#include    <assimp/cimport.h>
#include    <mutex>
#include    "CTexture.h"
#include    "CTreeNode.h"

namespace GM31 {namespace GE {namespace {}
namespace myAssimp
{
    struct VERTEX {
        aiVector3D  pos;                    // 位置
        aiVector3D  normal;                 // 法線
        aiColor4D   color;                  // 頂点カラー  
        aiVector3D  texcoord;               // テクスチャ座標    

        int         BoneIndex[4];           // ボーンインデックス
        float       BoneWeight[4];          // ボーンウェイト
        int         bonecnt = 0;            // ボーン数
    };

    struct SUBSET {
        std::string meshname;               // メッシュ名
        int materialindex;                  // マテリアルインデックス
        unsigned int VertexBase;            // 頂点バッファのベース
        unsigned int VertexNum;             // 頂点数
        unsigned int IndexBase;             // インデックスバッファのベース
        unsigned int IndexNum;              // インデックス数
        std::string  mtrlname;              // マテリアル名
    };

    struct MATERIAL {
        std::string mtrlname;                   // マテリアル名
        aiColor4D   Ambient;                    // アンビエント
        aiColor4D   Diffuse;                    // ディフューズ
        aiColor4D   Specular;                   // スペキュラ
        aiColor4D   Emission;                   // エミッション
        float       Shiness;                    // シャイネス
        std::string diffusetexturename;         // ディフューズテクスチャ名
    };

    // ウェイト情報
    struct WEIGHT {
        std::string bonename;                       // ボーン名
        std::string meshname;                       // メッシュ名
        float weight;                               // ウェイト値
        int vertexindex;                            // 頂点インデックス
    };

    //ボーン構造体
    struct BONE
    {
        std::string bonename;                       // ボーン名
        std::string meshname;                       // メッシュ名
        std::string armaturename;                   // アーマチュア名
        aiMatrix4x4 Matrix{};                       // 親子関係を考慮した行列
        aiMatrix4x4 AnimationMatrix{};              // 自分の事だけを考えた行列
        aiMatrix4x4 OffsetMatrix{};                 // ボーンオフセット行列
        int         idx;                            // 配列の何番目か            
        std::vector<WEIGHT> weights;                // このボーンが影響を与える頂点インデックス・ウェイト値
    };

    void GetModelData(
        std::string filename,
        std::string texturedirectory,
        bool pretransformVertices = false);

    // GetModelData は読み込んだ結果を共有の作業領域(この名前空間の変数)へ置き、呼び出し側が Get〜 で取り出す。
    // 裏のスレッドでも読む(敵の先読み EnemyPreload・GameScene の読み込み)ので、
    // GetModelData から取り出し終わるまでをこれで排他する(CStaticMesh::Load・CAnimationMesh の読み込み)。
    // CAnimationMesh の読み込みは中で CStaticMesh::Load を呼ぶので、同じスレッドから重ねて取れるようにしてある。
    inline std::recursive_mutex& LoadMutex()
    {
        static std::recursive_mutex mutex;
        return mutex;
    }

    std::vector<SUBSET> GetSubsets();

    std::vector<std::vector<VERTEX>> GetVertices();

    std::vector<std::vector<unsigned int>> GetIndices();

    std::vector<MATERIAL> GetMaterials();

    std::vector<std::unique_ptr<CTexture>> GetDiffuseTextures();

    std::unordered_map<std::string, BONE> GetBoneDictionary();
    std::unordered_map<std::string, aiMatrix4x4> GetNodeLocalMatrices();

    CTreeNode<std::string> GetBoneNameTree();
}
}   
} // namespace GM31::GE::AssimpPerse
