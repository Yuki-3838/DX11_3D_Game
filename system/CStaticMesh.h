//----------------------------------------------------------------------------
//! @file   CStaticMesh.h
//! @brief  モデルファイルから頂点・インデックス・サブセット・マテリアル・テクスチャを読み込む静的メッシュ
//----------------------------------------------------------------------------
#pragma once

#include    <string>
#include    <vector>
#include    <memory>
#include    "CTexture.h"
#include    "CMesh.h"
#include    "ModelCache.h"
#include    "renderer.h"

//============================================================================
//! モデルファイル1つぶんの静的メッシュのデータ
//! @detail 読み込んだ結果はモデルキャッシュ (ModelCache.h) へ保存し、次の起動からは Assimp を通さずにキャッシュから読み込みます。
//============================================================================
class CStaticMesh : public CMesh {
public:
    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

    //  モデルファイルを読み込む。有効なモデルキャッシュがあればキャッシュから読み、なければ Assimp で読み込んでキャッシュを保存する
    //! @param [in] filename             モデルファイルのパス
    //! @param [in] texturedirectory     モデルの外にあるテクスチャのファイルを探すフォルダー
    //! @param [in] pretransformVertices true のとき、ノードの変換を頂点へ適用した座標で読み込む (Assimp の aiProcess_PreTransformVertices)
    void Load(std::string filename, std::string texturedirectory="", bool pretransformVertices = false);

    //!@}
    //--------------------------------------------------------------
    //! @name 取得
    //--------------------------------------------------------------
    //!@{

    //  描画用のマテリアルの作成に渡すマテリアルの配列。添字は SUBSET::MaterialIdx と対応する
    const std::vector<MATERIAL>& GetMaterials() {
        return m_materials;
    }

    //  マテリアルごとに分けた描画の単位の配列
    const std::vector<SUBSET>& GetSubsets() {
        return m_subsets;
    }

    //  マテリアルごとのディフューズテクスチャのファイル名。テクスチャを持たないマテリアルは空文字列
    const std::vector<std::string>& GetDiffuseTextureNames() {
        return m_diffusetexturenames;
    }

    //  読み込んだディフューズテクスチャの所有権を呼び出し側へ移す
    //! @return マテリアルごとのディフューズテクスチャ。2回目以降の呼び出しでは空の配列
    std::vector<std::unique_ptr<CTexture>> GetDiffuseTextures() {
        return std::move(m_diffusetextures);
    }

    //!@}
    //--------------------------------------------------------------
    //! @name 読み込みの実装
    //--------------------------------------------------------------
    //!@{

protected:
    //  モデルキャッシュを使わずに Assimp でモデルファイルを読み込む
    //! @param  [in] filename             モデルファイルのパス
    //! @param  [in] texturedirectory     モデルの外にあるテクスチャのファイルを探すフォルダー
    //! @param  [in] pretransformVertices true のとき、ノードの変換を頂点へ適用した座標で読み込む
    //! @detail ボーンの情報も Assimp の作業領域から取り出す必要がある CAnimationMesh の読み込みでは、キャッシュを通さずにこの関数を使います。
    void LoadWithAssimp(const std::string& filename, const std::string& texturedirectory, bool pretransformVertices);

    //!@}
    //--------------------------------------------------------------
    //! @name モデルキャッシュの読み書き
    //--------------------------------------------------------------
    //!@{

    //  メッシュのデータをモデルキャッシュへ書き込む。定義は ModelCache.cpp
    //! @retval true  書き込みに成功
    //! @retval false 書き込みに失敗
    bool WriteMeshCache(ModelCache::Writer& writer) const;

    //  モデルキャッシュからメッシュのデータを読み込む。定義は ModelCache.cpp
    //! @retval true  読み込みに成功
    //! @retval false 読み込みに失敗
    bool ReadMeshCache(ModelCache::Reader& reader);

    //  モデルの外にあるテクスチャのファイル名と更新時刻の組。いずれかが更新されたらキャッシュを作り直す判定に使う
    std::vector<std::pair<std::string, ModelCache::FileStamp>> TextureDependencies() const;

    //  キャッシュへ書き込んだあとに不要になった、テクスチャの画素のメモリを解放する
    void ReleaseTexturePixels();

    //!@}
    //--------------------------------------------------------------
    //! @name 読み込んだデータ
    //--------------------------------------------------------------
    //!@{

private:
    std::vector<MATERIAL> m_materials;

    //! マテリアルごとのディフューズテクスチャのファイル名。テクスチャを持たないマテリアルは空文字列
    std::vector<std::string> m_diffusetexturenames;

    std::vector<SUBSET> m_subsets;

    //! 添字はマテリアルの番号。GetDiffuseTextures で所有権を移したあとは空になる
    std::vector<std::unique_ptr<CTexture>>  m_diffusetextures;

    //!@}
};