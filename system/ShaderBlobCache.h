//----------------------------------------------------------------------------
//! @file   ShaderBlobCache.h
//! @brief  実行時にコンパイルしたシェーダーのバイトコードを、プロセス内の表と shader_cache フォルダへ保存して再利用する関数群
//! @detail Release 版の実測で、GameScene の1回の読み込み約7.4秒のうち約6.9秒がシェーダーのコンパイル (モーションブラー約5.2秒、影約1.7秒) で、Debug 版ではタイトルの2組だけで約2.1秒かかります。
//!         保存したバイトコードを使うと、リトライと2回目以降の起動でこのコンパイルを省けます。
//!         鍵に shader フォルダの最も新しい更新時刻を含めるため、インクルードされるファイルを含めてどれか1つを保存し直すと、次の読み込みでコンパイルし直されます。
//----------------------------------------------------------------------------
#pragma once

#include <algorithm>
#include <cstdio>
#include <d3dcompiler.h>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <tuple>
#include <wrl/client.h>

namespace ShaderBlobCache
{
    //============================================================================
    //! @name プロセス内の表
    //============================================================================
    //!@{

    //! 表の鍵。ファイル名・入口の関数名・シェーダーモデル・shader フォルダの最も新しい更新時刻の組
    using Key = std::tuple<std::string, std::string, std::string, long long>;

    //  表の読み書きを排他するミューテックスを返す
    //! @detail 読み込み用のスレッドとメインスレッドの両方から呼ばれるため、表の読み書きを排他します。
    //!         コンパイルは排他の外で行うため、同じ鍵を同時に求められると両方でコンパイルし、後から登録した方で上書きされます。
    inline std::mutex& Mutex()
    {
        static std::mutex mutex;
        return mutex;
    }

    //  プロセスの間だけ保持する、鍵からバイトコードへの表を返す
    inline std::map<Key, Microsoft::WRL::ComPtr<ID3DBlob>>& Table()
    {
        static std::map<Key, Microsoft::WRL::ComPtr<ID3DBlob>> table;
        return table;
    }

    //!@}
    //============================================================================
    //! @name 鍵の作成
    //============================================================================
    //!@{

    //  シェーダーのファイルがあるフォルダの中で、最も新しい更新時刻を返す
    //! @param  [in] fileName シェーダーのファイルのパス
    //! @return ファイル時刻の刻みの値。フォルダを読めない場合は0。その場合も鍵としては一定の値なので、表の動作に支障はない
    inline long long NewestShaderWriteTime(const char* fileName)
    {
        std::error_code error;
        const std::filesystem::path directory = std::filesystem::path(fileName).parent_path();
        long long newest = 0;
        for (const auto& entry : std::filesystem::directory_iterator(directory.empty() ? "." : directory, error))
        {
            const auto time = entry.last_write_time(error);
            if (!error)
                newest = (std::max)(newest, static_cast<long long>(time.time_since_epoch().count()));
        }
        return newest;
    }

    //  コンパイルの条件から表の鍵を作る
    //! @param [in] fileName    シェーダーのファイルのパス。nullptr は空文字列として扱う
    //! @param [in] entryPoint  入口の関数名。nullptr は空文字列として扱う
    //! @param [in] shaderModel シェーダーモデル。nullptr は空文字列として扱う
    inline Key MakeKey(const char* fileName, const char* entryPoint, const char* shaderModel)
    {
        return Key(fileName ? fileName : "", entryPoint ? entryPoint : "", shaderModel ? shaderModel : "",
            NewestShaderWriteTime(fileName ? fileName : ""));
    }

    //!@}
    //============================================================================
    //! @name ディスクへの保存
    //============================================================================
    //!@{

    //  鍵とビルド構成 (Debug か Release か) のハッシュから、shader_cache フォルダの中のファイル名を作る
    //! @param  [in] key 表の鍵
    //! @detail シェーダーを保存し直すと鍵が変わるため、古いファイルは使われずに残ります。削除してもかまいません。
    //!         shader フォルダの中に置くと、書き込むたびにフォルダの更新時刻が変わって鍵が毎回変わるため、外のフォルダに置きます。
    inline std::filesystem::path DiskPath(const Key& key)
    {
#if defined(DEBUG) || defined(_DEBUG)
        constexpr const char* build = "debug";
#else
        constexpr const char* build = "release";
#endif
        const std::string text = std::get<0>(key) + "|" + std::get<1>(key) + "|" + std::get<2>(key) + "|" +
            std::to_string(std::get<3>(key)) + "|" + build;
        char name[32]{};
        std::snprintf(name, sizeof(name), "%016llx.cso",
            static_cast<unsigned long long>(std::hash<std::string>{}(text)));
        return std::filesystem::path("shader_cache") / name;
    }

    //  shader_cache フォルダからバイトコードを読み込む
    //! @param  [in]  key 表の鍵
    //! @param  [out] out 読み込んだバイトコード。失敗した場合は変えない
    //! @retval true  読み込みに成功
    //! @retval false ファイルが無いか、空か、読み込みに失敗
    inline bool LoadFromDisk(const Key& key, Microsoft::WRL::ComPtr<ID3DBlob>& out)
    {
        std::ifstream input(DiskPath(key), std::ios::binary | std::ios::ate);
        if (!input)
            return false;
        const std::streamsize size = input.tellg();
        if (size <= 0)
            return false;
        input.seekg(0, std::ios::beg);
        Microsoft::WRL::ComPtr<ID3DBlob> blob;
        if (FAILED(D3DCreateBlob(static_cast<SIZE_T>(size), &blob)))
            return false;
        if (!input.read(static_cast<char*>(blob->GetBufferPointer()), size))
            return false;
        out = blob;
        return true;
    }

    //  shader_cache フォルダへバイトコードを書き込む。失敗しても表の動作には影響しないため、結果は返さない
    //! @param [in] key  表の鍵
    //! @param [in] blob 書き込むバイトコード
    inline void SaveToDisk(const Key& key, ID3DBlob* blob)
    {
        std::error_code error;
        const std::filesystem::path path = DiskPath(key);
        std::filesystem::create_directories(path.parent_path(), error);
        // 書きかけのファイルを別に起動したプロセスで読まないよう、別名で書いてから置き換える
        const std::filesystem::path temporary = path.string() + ".tmp";
        {
            std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
            if (!output)
                return;
            output.write(static_cast<const char*>(blob->GetBufferPointer()),
                static_cast<std::streamsize>(blob->GetBufferSize()));
            if (!output)
                return;
        }
        std::filesystem::rename(temporary, path, error);
        if (error)
            std::filesystem::remove(temporary, error);
    }

    //!@}
    //============================================================================
    //! @name 取得と登録
    //============================================================================
    //!@{

    //  鍵に対応するバイトコードを、プロセス内の表、shader_cache フォルダの順に探す
    //! @param  [in]  key 表の鍵
    //! @param  [out] out 見つかったバイトコード。参照を1つ増やして渡すため、呼び出し側で Release する
    //! @retval true  見つかった
    //! @retval false 見つからなかった。out は変えない
    inline bool Find(const Key& key, ID3DBlob** out)
    {
        {
            std::lock_guard<std::mutex> lock(Mutex());
            const auto found = Table().find(key);
            if (found != Table().end())
            {
                *out = found->second.Get();
                (*out)->AddRef();
                return true;
            }
        }
        Microsoft::WRL::ComPtr<ID3DBlob> blob;
        if (!LoadFromDisk(key, blob))
            return false;
        std::lock_guard<std::mutex> lock(Mutex());
        Table()[key] = blob;
        *out = blob.Get();
        (*out)->AddRef();
        return true;
    }

    //  コンパイルしたバイトコードを、プロセス内の表と shader_cache フォルダへ登録する
    //! @param [in] key  表の鍵
    //! @param [in] blob 登録するバイトコード。nullptr の場合は何もしない
    inline void Store(const Key& key, ID3DBlob* blob)
    {
        if (!blob)
            return;
        {
            std::lock_guard<std::mutex> lock(Mutex());
            Table()[key] = blob;
        }
        SaveToDisk(key, blob);
    }

    //!@}

}    // namespace ShaderBlobCache
