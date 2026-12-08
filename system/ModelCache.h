//----------------------------------------------------------------------------
//! @file   ModelCache.h
//! @brief  Assimp で読み込んだモデルとモーションを、そのまま使える形で cache/model/ に保存するモデルキャッシュの読み書き
//! @detail Assimp による解析、PNG のテクスチャの展開、ゲーム用のデータへの変換を、2回目以降の読み込みで省くためのファイルです。
//!         元のファイルの大きさと更新時刻、kVersion、構造体の大きさのいずれかが変わったキャッシュは使わず、読み込み直して作り直します。
//!         保存する中身は CStaticMesh、CAnimationMesh、CAnimationData で書き、このファイルは読み書きの手段だけを持ちます。
//----------------------------------------------------------------------------
#pragma once

#include <cstdint>
#include <cstring>
#include <filesystem>
#include <string>
#include <type_traits>
#include <vector>

namespace ModelCache
{
    //! キャッシュのファイル形式の版。読み込みの処理 (AssimpPerse、CStaticMesh::Load、CAnimationMesh の読み込み、CAnimationData) を
    //! 変えて結果が変わるときは1つ上げる。上げると、それより前に保存したキャッシュは全て使われなくなる
    constexpr uint32_t kVersion = 1;

    //  モデルキャッシュを使うかを返す。dev_settings.ini の model_cache=0 で使わず、作りもしない
    bool Enabled();

    //--------------------------------------------------------------
    //! キャッシュが元のファイルと合っているかを確かめるための、ファイルの大きさと更新時刻
    //--------------------------------------------------------------
    struct FileStamp
    {
        uint64_t size = 0;          //!< ファイルの大きさ（バイト）
        int64_t writeTime = 0;      //!< std::filesystem::last_write_time の時刻をエポックからの刻みの数にした値

        //  大きさと更新時刻がどちらも等しいとき、同じ内容のファイルとみなす
        bool operator==(const FileStamp& other) const { return size == other.size && writeTime == other.writeTime; }
    };

    //  ファイルの大きさと更新時刻を求める
    //! @param  [in]  path      調べるファイルのパス
    //! @param  [out] outStamp  ファイルの大きさと更新時刻
    //! @retval true  取得に成功
    //! @retval false ファイルが無いか、大きさか更新時刻を取得できない
    bool GetStamp(const std::string& path, FileStamp& outStamp);

    //============================================================================
    //! キャッシュへ書く値をメモリへ溜め、最後にまとめてファイルへ書き出す書き込み側
    //! @detail 値は書いた順にそのままのバイト列で並べるため、Reader では同じ順と同じ型で読み出します。
    //============================================================================
    class Writer
    {
    public:
        //--------------------------------------------------------------
        //! @name 値の書き込み
        //--------------------------------------------------------------
        //!@{

        //  バイト列を末尾へ足す
        void Bytes(const void* data, size_t size)
        {
            const char* bytes = static_cast<const char*>(data);
            m_buffer.insert(m_buffer.end(), bytes, bytes + size);
        }

        //  メモリ上の表現をそのまま書くため、ポインターを持たないコピー可能な型だけを受け付ける
        template <class T>
        void Pod(const T& value)
        {
            static_assert(std::is_trivially_copyable_v<T>);
            Bytes(&value, sizeof(T));
        }

        //  32ビットの符号なし整数を書く
        void U32(uint32_t value) { Pod(value); }

        //  文字列を、32ビットの長さ（バイト）と終端の無い文字の並びで書く
        void String(const std::string& value)
        {
            U32(static_cast<uint32_t>(value.size()));
            Bytes(value.data(), value.size());
        }

        //  配列を、32ビットの要素数と要素のバイト列で書く
        template <class T>
        void PodVector(const std::vector<T>& values)
        {
            static_assert(std::is_trivially_copyable_v<T>);
            U32(static_cast<uint32_t>(values.size()));
            if (!values.empty())
                Bytes(values.data(), values.size() * sizeof(T));
        }

        //!@}
        //--------------------------------------------------------------
        //! @name ファイルへの保存と取得
        //--------------------------------------------------------------
        //!@{

        //  溜めたバイト列をファイルへ保存する。一時ファイルへ書いてから置き換えるため、途中で止まっても壊れたキャッシュを残さない
        //! @param  [in] path 保存先のパス。親のフォルダーが無ければ作る
        //! @retval true  保存に成功
        //! @retval false 書き込みか置き換えに失敗
        bool SaveTo(const std::filesystem::path& path) const;

        //  溜めたバイト列の大きさ（バイト）
        size_t Size() const { return m_buffer.size(); }

        //  溜めたバイト列の先頭
        const char* Data() const { return m_buffer.data(); }

        //!@}

    private:
        std::vector<char> m_buffer;    //!< 書いた順に並べたバイト列
    };

    //============================================================================
    //! キャッシュのファイルを読み込み、Writer で書いた順に値を読み出す読み出し側
    //! @detail 途中でデータが足りなくなった後は全ての読み出しが失敗し、Ok が false を返します。
    //!         呼び出し側は値ごとに確かめず、読み終えた後に Ok か AtEnd を1回確かめれば済みます。
    //============================================================================
    class Reader
    {
    public:
        //--------------------------------------------------------------
        //! @name 読み出す元の設定
        //--------------------------------------------------------------
        //!@{

        //  ファイル全体をメモリへ読み込み、先頭から読み出せる状態にする
        //! @param  [in] path 読み込むキャッシュのファイル
        //! @retval true  読み込みに成功
        //! @retval false ファイルが無いか、空か、読み込みに失敗
        bool Open(const std::filesystem::path& path);

        //  メモリ上のデータを複製して持ち、先頭から読み出せる状態にする
        void Assign(const char* data, size_t size)
        {
            m_buffer.assign(data, data + size);
            m_position = 0;
            m_ok = true;
        }

        //!@}
        //--------------------------------------------------------------
        //! @name 読み出しの状態
        //--------------------------------------------------------------
        //!@{

        //  ここまでの読み出しが全て成功していれば true を返す
        bool Ok() const { return m_ok; }

        //  全ての読み出しが成功し、データを最後まで読み終えていれば true を返す。余りのあるファイルを壊れたものとして扱うために使う
        bool AtEnd() const { return m_ok && m_position == m_buffer.size(); }

        //!@}
        //--------------------------------------------------------------
        //! @name 値の読み出し
        //--------------------------------------------------------------
        //!@{

        //  指定の大きさのバイト列を読み出す。足りない場合は nullptr を返し、以降の読み出しを全て失敗にする
        //! @param  [in] size 読み出す大きさ（バイト）
        //! @return 読み出したバイト列の先頭。Reader が持つバッファーを指すため、Reader より長く使わない
        const char* Bytes(size_t size)
        {
            if (!m_ok || m_buffer.size() - m_position < size)
            {
                m_ok = false;
                return nullptr;
            }
            const char* data = m_buffer.data() + m_position;
            m_position += size;
            return data;
        }

        //  Writer::Pod で書いた値を読み出す。失敗した場合は値初期化した値を返す
        template <class T>
        T Pod()
        {
            static_assert(std::is_trivially_copyable_v<T>);
            T value{};
            if (const char* data = Bytes(sizeof(T)))
                std::memcpy(&value, data, sizeof(T));
            return value;
        }

        //  32ビットの符号なし整数を読み出す
        uint32_t U32() { return Pod<uint32_t>(); }

        //  Writer::String で書いた文字列を読み出す。失敗した場合は空の文字列を返す
        std::string String()
        {
            const uint32_t size = U32();
            const char* data = Bytes(size);
            return data != nullptr ? std::string(data, size) : std::string();
        }

        //  Writer::PodVector で書いた配列を読み出す
        //! @param  [out] out 読み出した配列。失敗した場合は変更しない
        //! @retval true  読み出しに成功
        //! @retval false データが足りない
        template <class T>
        bool PodVector(std::vector<T>& out)
        {
            static_assert(std::is_trivially_copyable_v<T>);
            const uint32_t count = U32();
            const char* data = Bytes(static_cast<size_t>(count) * sizeof(T));
            if (data == nullptr)
                return false;
            out.resize(count);
            if (count > 0)
                std::memcpy(out.data(), data, static_cast<size_t>(count) * sizeof(T));
            return true;
        }

        //!@}

    private:
        std::vector<char> m_buffer;    //!< Open または Assign で読み込んだデータ全体
        size_t m_position = 0;         //!< 次に読み出す位置（先頭からのバイト数）
        bool m_ok = false;             //!< ここまでの読み出しが全て成功している
    };

    //--------------------------------------------------------------
    //! キャッシュのファイルの先頭に置く見出し。読み込むときに今の条件と比べ、1つでも違えばキャッシュを使わない
    //--------------------------------------------------------------
    struct Header
    {
        std::string kind;                 //!< キャッシュの種類。"static"、"anim"、"clip" のいずれか
        std::string source;               //!< 元のファイル。読み込みに渡したパス
        std::string option;               //!< テクスチャのフォルダーなど、同じファイルでも結果を変える読み込みの条件
        std::vector<uint32_t> layout;     //!< 保存する構造体の大きさ（バイト）の並び。VERTEX_3D などの定義が変わったキャッシュを読まないために使う
        FileStamp sourceStamp;            //!< 元のファイルの大きさと更新時刻

        //! 元のファイル以外で結果が変わるファイル (モデルの外にあるテクスチャなど) のパスと、大きさと更新時刻の組
        std::vector<std::pair<std::string, FileStamp>> dependencies;
    };

    //  キャッシュのファイルのパス (cache/model/元の名前_条件のハッシュ.種類.bin) を返す
    //! @param  [in] kind   キャッシュの種類
    //! @param  [in] source 元のファイルのパス
    //! @param  [in] option 読み込みの条件
    //! @return 元の名前の英数字以外を _ にし、同じ名前の別のファイルを kind、source、option の FNV-1a ハッシュで分けたパス
    std::filesystem::path PathFor(const std::string& kind, const std::string& source, const std::string& option);

    //  ファイル形式の識別値、kVersion、header の全ての項目を書く
    void WriteHeader(Writer& writer, const Header& header);

    //  見出しを読み出し、expected と同じか、元のファイルとテクスチャが変わっていないかを確かめる
    //! @param  [in] reader   先頭から読み出すキャッシュ
    //! @param  [in] expected 今の条件で MakeHeader から作った見出し
    //! @retval true  キャッシュを使える
    //! @retval false 条件が違うか、ファイルが変わっている。呼び出し側では元のファイルから読み込み直してキャッシュを保存し直す
    bool ReadAndCheckHeader(Reader& reader, const Header& expected);

    //  今の条件で見出しを作る。dependencies は空にするため、元のファイルを読み込んだ後に呼び出し側で設定する
    //! @param  [in]  kind      キャッシュの種類
    //! @param  [in]  source    元のファイルのパス
    //! @param  [in]  option    読み込みの条件
    //! @param  [in]  layout    保存する構造体の大きさの並び
    //! @param  [out] outHeader 作った見出し
    //! @retval true  作成に成功
    //! @retval false 元のファイルが無い。キャッシュは使わない
    bool MakeHeader(const std::string& kind, const std::string& source, const std::string& option,
        std::vector<uint32_t> layout, Header& outHeader);
}    // namespace ModelCache

#include "CTexture.h"

namespace ModelCache
{

    //--------------------------------------------------------------
    //! 生存している間に、このスレッドで読み込んだテクスチャの展開済みの画素を残させる
    //! @detail 画素をキャッシュへ書くために使い、破棄するときに CTexture::s_keepPixels を元の値に戻します。
    //--------------------------------------------------------------
    struct KeepPixelsScope
    {
        bool previous;    //!< 生成する前の CTexture::s_keepPixels の値。入れ子で使われても元に戻せるよう残す

        //  CTexture::s_keepPixels を true にする
        KeepPixelsScope() : previous(CTexture::s_keepPixels) { CTexture::s_keepPixels = true; }

        //  CTexture::s_keepPixels を生成する前の値に戻す
        ~KeepPixelsScope() { CTexture::s_keepPixels = previous; }

        //  1回の生成と破棄で1回だけ戻すため、コピーを禁止する
        KeepPixelsScope(const KeepPixelsScope&) = delete;
        KeepPixelsScope& operator=(const KeepPixelsScope&) = delete;
    };
}    // namespace ModelCache
