//----------------------------------------------------------------------------
//! @file  AssimpPerse.h
//! @brief Assimp でモデルを読み込み、頂点、インデックス、マテリアル、ボーンを取り出す処理
//----------------------------------------------------------------------------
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
    //--------------------------------------------------------------
    //! 読み込んだ頂点
    //--------------------------------------------------------------
    struct VERTEX {
        aiVector3D  pos;                //!< 位置
        aiVector3D  normal;             //!< 法線
        aiColor4D   color;              //!< 頂点カラー
        aiVector3D  texcoord;           //!< テクスチャ座標

        int         BoneIndex[4];       //!< 影響するボーンの番号。無い欄は -1
        float       BoneWeight[4];      //!< 影響するボーンのウェイト
        int         bonecnt = 0;        //!< 設定済みのボーンの数 (最大 4)
    };

    //--------------------------------------------------------------
    //! メッシュ1つ分の描画範囲
    //--------------------------------------------------------------
    struct SUBSET {
        std::string meshname;           //!< メッシュ名
        int materialindex;              //!< マテリアルの番号
        unsigned int VertexBase;        //!< 頂点バッファでの開始位置
        unsigned int VertexNum;         //!< 頂点数
        unsigned int IndexBase;         //!< インデックスバッファでの開始位置
        unsigned int IndexNum;          //!< インデックス数
        std::string  mtrlname;          //!< マテリアル名
    };

    //--------------------------------------------------------------
    //! 読み込んだマテリアル
    //--------------------------------------------------------------
    struct MATERIAL {
        std::string mtrlname;           //!< マテリアル名
        aiColor4D   Ambient;            //!< 環境光の色
        aiColor4D   Diffuse;            //!< 拡散反射の色
        aiColor4D   Specular;           //!< 鏡面反射の色
        aiColor4D   Emission;           //!< 自己発光の色
        float       Shiness;            //!< 鏡面反射の鋭さ

        //! ディフューズテクスチャのファイル名。無ければ空
        std::string diffusetexturename;
    };

    //--------------------------------------------------------------
    //! ボーンが1つの頂点へ与えるウェイト
    //--------------------------------------------------------------
    struct WEIGHT {
        std::string bonename;           //!< ボーン名
        std::string meshname;           //!< メッシュ名
        float weight;                   //!< ウェイト
        int vertexindex;                //!< メッシュの中での頂点の番号
    };

    //--------------------------------------------------------------
    //! 読み込んだボーン
    //--------------------------------------------------------------
    struct BONE
    {
        std::string bonename;           //!< ボーン名
        std::string meshname;           //!< メッシュ名。読み込みでは設定しない
        std::string armaturename;       //!< アーマチュア名。読み込みでは設定しない
        aiMatrix4x4 Matrix{};           //!< 親子関係を掛け合わせた行列

        //! 親から見た、このボーンだけの変形の行列
        aiMatrix4x4 AnimationMatrix{};

        aiMatrix4x4 OffsetMatrix{};     //!< ボーンオフセット行列
        int         idx;                //!< ボーンの通し番号

        //! このボーンが影響する頂点とウェイト
        std::vector<WEIGHT> weights;
    };

    //  モデルを読み込み、結果を作業領域へ置く。結果は Get から始まる関数で取り出す
    //! @param [in] filename             モデルのファイルのパス
    //! @param [in] texturedirectory     テクスチャを探すフォルダ
    //! @param [in] pretransformVertices true ならノードの変換を頂点へ適用した状態で読む
    //! @detail 呼ぶ前に LoadMutex() を取り、結果を取り出し終えるまで持ち続けてください。
    void GetModelData(
        std::string filename,
        std::string texturedirectory,
        bool pretransformVertices = false);

    //  読み込みの排他に使うミューテックスを取得する
    //! @return ミューテックス
    //! @detail GetModelData() は読み込んだ結果をこの名前空間の変数へ置き、呼び出し側が Get から始まる関数で取り出します。
    //!         敵の先読みやシーンの読み込みで別のスレッドからも読むため、GetModelData() から取り出し終わるまでをこれで排他します。
    //!         CAnimationMesh の読み込みは中で CStaticMesh::Load() を呼ぶため、同じスレッドから重ねて取れる recursive_mutex にしています。
    inline std::recursive_mutex& LoadMutex()
    {
        static std::recursive_mutex mutex;
        return mutex;
    }

    //  メッシュごとのサブセットを取得する。中身は取り出した側へ移す
    //! @return サブセット
    std::vector<SUBSET> GetSubsets();

    //  メッシュごとの頂点を取得する。中身は取り出した側へ移す
    //! @return メッシュごとの頂点
    std::vector<std::vector<VERTEX>> GetVertices();

    //  メッシュごとのインデックスを取得する。中身は取り出した側へ移す
    //! @return メッシュごとのインデックス
    std::vector<std::vector<unsigned int>> GetIndices();

    //  マテリアルを取得する
    //! @return マテリアル
    std::vector<MATERIAL> GetMaterials();

    //  マテリアルごとのディフューズテクスチャを取得する。中身は取り出した側へ移す
    //! @return テクスチャ。見つからなかったマテリアルは空
    std::vector<std::unique_ptr<CTexture>> GetDiffuseTextures();

    //  ボーンの辞書を取得する
    //! @return ボーン名をキーにしたボーン。シーンの全ノードを含む
    std::unordered_map<std::string, BONE> GetBoneDictionary();

    //  ノードごとの、親から見た変換行列を取得する
    //! @return ノード名をキーにした変換行列
    std::unordered_map<std::string, aiMatrix4x4> GetNodeLocalMatrices();

    //  ノード名の木構造を取得する。中身は取り出した側へ移す
    //! @return ノード名の木構造
    CTreeNode<std::string> GetBoneNameTree();
}    // namespace myAssimp
}    // namespace GE
}    // namespace GM31
