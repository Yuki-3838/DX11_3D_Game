//----------------------------------------------------------------------------
//! @file   meshmanager.h
//! @brief  メッシュ・メッシュレンダラー・シェーダーを文字列のキーで共有する管理クラス
//----------------------------------------------------------------------------
#pragma once

#include <memory>
#include <unordered_map>
#include <string>
#include "CMesh.h"
#include "CMeshRenderer.h"
#include "CShader.h"
#include "noncopyable.h"

//============================================================================
//! 文字列のキーでリソースを登録・検索する静的な管理クラス
//! @detail リソースの型ごとにテンプレートが実体化され、型ごとに別のコンテナを持ちます。
//!         登録したリソースはプログラムの終了まで解放されません。
//============================================================================
template <typename ResourceType>
class ResourceManager : NonCopyable {
    //! 登録済みのリソース。型ごとに別のコンテナになるため、型が違えば同じキーを使ってよい
    static inline std::unordered_map<std::string, std::unique_ptr<ResourceType>> m_container{};
public:
    //  キーに対応付けてリソースを登録し、所有権を管理クラスへ移す
    //! @param  [in] key  リソースを識別する文字列。Get と Contains にも同じ文字列を渡す
    //! @param  [in] data 登録するリソース。ResourceType の派生型でもよい
    //! @retval true  登録した
    //! @retval false 同じキーが登録済み。先に登録したリソースを残し、data は破棄される
    template<class T>
    static bool Register(const std::string& key, std::unique_ptr<T> data) {
        if (m_container.contains(key)) return false;

        m_container.emplace(key, std::move(data));
        return true;
    }

    //  キーに対応するリソースを T のポインターとして返す
    //! @param  [in] key 登録時に渡した文字列
    //! @retval nullptr キーが登録されていない
    //! @detail 型の検査はしないため、登録時の型と T が一致することを呼び出し側で保証してください。
    template<class T = ResourceType>
    static T* Get(const std::string& key) {
        // operator[] はキーが存在しない場合に空の要素を新規作成するため、find で探す
        auto it = m_container.find(key);
        if (it != m_container.end()) {
            return static_cast<T*>(it->second.get());
        }
        return nullptr;
    }

    //  キーのリソースが登録済みかを調べる
    //! @param  [in] key 登録時に渡した文字列
    //! @retval true  登録済み
    //! @retval false 未登録
    static bool Contains(const std::string& key) {
        return m_container.contains(key);
    }
};

using ShaderManager = ResourceManager<CShader>;    //!< シェーダーを登録・検索する管理クラス

//============================================================================
//! メッシュとメッシュレンダラーの登録と検索をまとめた静的な管理クラス
//! @detail メッシュとメッシュレンダラーは別のコンテナに登録されるため、同じキーを両方に使えます。
//============================================================================
class MeshManager : NonCopyable {
public:
    //--------------------------------------------------------------
    //! @name メッシュ
    //--------------------------------------------------------------
    //!@{

    //  キーに対応付けてメッシュを登録する
    //! @param  [in] key      メッシュを識別する文字列
    //! @param  [in] meshdata 登録するメッシュ。CMesh の派生型でもよい
    //! @retval true  登録した
    //! @retval false 同じキーが登録済み。meshdata は破棄される
    template<class T>
    static bool RegisterMesh(const std::string& key, std::unique_ptr<T> meshdata) {
        return ResourceManager<CMesh>::Register(key, std::move(meshdata));
    }

    //  キーに対応するメッシュを T のポインターとして返す
    //! @param  [in] key 登録時に渡した文字列
    //! @retval nullptr キーが登録されていない
    template<class T = CMesh>
    static T* getMesh(const std::string& key) {
        return ResourceManager<CMesh>::Get<T>(key);
    }

    //  キーのメッシュが登録済みかを調べる
    //! @param  [in] key 登録時に渡した文字列
    //! @retval true  登録済み
    //! @retval false 未登録
    static bool ContainsMesh(const std::string& key) {
        return ResourceManager<CMesh>::Contains(key);
    }

    //!@}
    //--------------------------------------------------------------
    //! @name メッシュレンダラー
    //--------------------------------------------------------------
    //!@{

    //  キーに対応付けてメッシュレンダラーを登録する
    //! @param  [in] key  メッシュレンダラーを識別する文字列
    //! @param  [in] data 登録するメッシュレンダラー。CMeshRenderer の派生型でもよい
    //! @retval true  登録した
    //! @retval false 同じキーが登録済み。data は破棄される
    template<class T>
    static bool RegisterMeshRenderer(const std::string& key, std::unique_ptr<T> data) {
        return ResourceManager<CMeshRenderer>::Register(key, std::move(data));
    }

    //  キーに対応するメッシュレンダラーを T のポインターとして返す
    //! @param  [in] key 登録時に渡した文字列
    //! @retval nullptr キーが登録されていない
    template<class T = CMeshRenderer>
    static T* getRenderer(const std::string& key) {
        return ResourceManager<CMeshRenderer>::Get<T>(key);
    }

    //  キーのメッシュレンダラーが登録済みかを調べる
    //! @param  [in] key 登録時に渡した文字列
    //! @retval true  登録済み
    //! @retval false 未登録
    static bool ContainsRenderer(const std::string& key) {
        return ResourceManager<CMeshRenderer>::Contains(key);
    }

    //!@}
};