//----------------------------------------------------------------------------
//! @file   ModelCache.cpp
//! @brief  モデルキャッシュの見出しとファイルの読み書き、CTexture と CStaticMesh のキャッシュの読み書き
//----------------------------------------------------------------------------
#include "ModelCache.h"

#include <fstream>
#include <functional>
#include <cctype>
#include <sstream>
#include <system_error>
#include <thread>

namespace ModelCache
{
    namespace
    {
        //! キャッシュのファイルの先頭に置く識別値。リトルエンディアンで書くと、ファイルの先頭のバイト列は "DXMC" になる
        constexpr uint32_t kMagic = 0x434D5844;

        //----------------------------------------------------------------------------
        //! dev_settings.ini から key=値 の行を探し、値を返す
        //! @param  [in] key 設定の名前
        //! @return 行末の改行と空白を除いた値。行が無いかファイルが無い場合は空の文字列
        //! @detail GameScene の GetDevSetting と同じ形式を読みます。このファイルからは GameScene を参照できないため、ここで読みます。
        //----------------------------------------------------------------------------
        std::string ReadDevSetting(const std::string& key)
        {
            std::ifstream input("dev_settings.ini");
            std::string line;
            const std::string prefix = key + "=";
            while (std::getline(input, line))
            {
                if (line.rfind(prefix, 0) != 0)
                    continue;
                std::string value = line.substr(prefix.size());
                while (!value.empty() &&
                    (value.back() == '\r' || value.back() == '\n' || value.back() == ' ' || value.back() == '\t'))
                    value.pop_back();
                return value;
            }
            return std::string();
        }

        //----------------------------------------------------------------------------
        //! 文字列の 64ビットの FNV-1a ハッシュを求める
        //! @param  [in] text ハッシュを求める文字列
        //! @return ハッシュ値。初期値と乗数は FNV-1a の 64ビット版の規定値
        //----------------------------------------------------------------------------
        uint64_t Fnv1a64(const std::string& text)
        {
            uint64_t hash = 14695981039346656037ull;
            for (const unsigned char c : text)
            {
                hash ^= c;
                hash *= 1099511628211ull;
            }
            return hash;
        }

        //----------------------------------------------------------------------------
        //! ファイルの大きさと更新時刻を、ReadStamp で読み出す順に書く
        //----------------------------------------------------------------------------
        void WriteStamp(Writer& writer, const FileStamp& stamp)
        {
            writer.Pod(stamp.size);
            writer.Pod(stamp.writeTime);
        }

        //----------------------------------------------------------------------------
        //! WriteStamp で書いたファイルの大きさと更新時刻を読み出す
        //----------------------------------------------------------------------------
        FileStamp ReadStamp(Reader& reader)
        {
            FileStamp stamp;
            stamp.size = reader.Pod<uint64_t>();
            stamp.writeTime = reader.Pod<int64_t>();
            return stamp;
        }
    }    // namespace

    //----------------------------------------------------------------------------
    //! モデルキャッシュを使うかを返す。dev_settings.ini の model_cache=0 で使わず、作りもしない
    //----------------------------------------------------------------------------
    bool Enabled()
    {
        // ファイルを毎回読まないよう、最初の呼び出しで読んだ値を使い続ける
        static const bool enabled = ReadDevSetting("model_cache") != "0";
        return enabled;
    }

    //----------------------------------------------------------------------------
    //! ファイルの大きさと更新時刻を求める
    //----------------------------------------------------------------------------
    bool GetStamp(const std::string& path, FileStamp& outStamp)
    {
        std::error_code error;
        const std::filesystem::path filePath(path);
        const uintmax_t size = std::filesystem::file_size(filePath, error);
        if (error)
            return false;
        const auto writeTime = std::filesystem::last_write_time(filePath, error);
        if (error)
            return false;
        outStamp.size = static_cast<uint64_t>(size);
        outStamp.writeTime = static_cast<int64_t>(writeTime.time_since_epoch().count());
        return true;
    }

    //----------------------------------------------------------------------------
    //! キャッシュのファイルのパス (cache/model/元の名前_条件のハッシュ.種類.bin) を返す
    //----------------------------------------------------------------------------
    std::filesystem::path PathFor(const std::string& kind, const std::string& source, const std::string& option)
    {
        // フォルダーを開いて見たときにどのモデルのキャッシュか分かるよう、元の名前を英数字と - と _ だけにして残す
        // 同じ名前の別のファイルと条件の違いは、ハッシュで分ける
        std::string stem = std::filesystem::path(source).stem().string();
        for (char& c : stem)
        {
            const unsigned char u = static_cast<unsigned char>(c);
            if (!(std::isalnum(u) || c == '-' || c == '_'))
                c = '_';
        }
        std::ostringstream name;
        name << stem << "_" << std::hex << Fnv1a64(kind + "\n" + source + "\n" + option) << "." << kind << ".bin";
        return std::filesystem::path("cache") / "model" / name.str();
    }

    //----------------------------------------------------------------------------
    //! 溜めたバイト列をファイルへ保存する。一時ファイルへ書いてから置き換えるため、途中で止まっても壊れたキャッシュを残さない
    //----------------------------------------------------------------------------
    bool Writer::SaveTo(const std::filesystem::path& path) const
    {
        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        // 同じキャッシュを2つのスレッドで同時に作っても内容が混ざらないよう、一時ファイルの名前をスレッドごとに変える
        std::ostringstream suffix;
        suffix << ".tmp" << std::hash<std::thread::id>{}(std::this_thread::get_id());
        std::filesystem::path temporary = path;
        temporary += suffix.str();
        {
            std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
            if (!output)
                return false;
            output.write(m_buffer.data(), static_cast<std::streamsize>(m_buffer.size()));
            if (!output)
            {
                output.close();
                std::filesystem::remove(temporary, error);
                return false;
            }
        }
        std::filesystem::rename(temporary, path, error);
        if (error)
        {
            std::filesystem::remove(temporary, error);
            return false;
        }
        return true;
    }

    //----------------------------------------------------------------------------
    //! ファイル全体をメモリへ読み込み、先頭から読み出せる状態にする
    //----------------------------------------------------------------------------
    bool Reader::Open(const std::filesystem::path& path)
    {
        m_buffer.clear();
        m_position = 0;
        m_ok = false;
        std::ifstream input(path, std::ios::binary | std::ios::ate);
        if (!input)
            return false;
        const std::streamsize size = input.tellg();
        if (size <= 0)
            return false;
        input.seekg(0, std::ios::beg);
        m_buffer.resize(static_cast<size_t>(size));
        if (!input.read(m_buffer.data(), size))
            return false;
        m_ok = true;
        return true;
    }

    //----------------------------------------------------------------------------
    //! ファイル形式の識別値、kVersion、header の全ての項目を書く
    //----------------------------------------------------------------------------
    void WriteHeader(Writer& writer, const Header& header)
    {
        writer.U32(kMagic);
        writer.U32(kVersion);
        writer.String(header.kind);
        writer.String(header.source);
        writer.String(header.option);
        writer.PodVector(header.layout);
        WriteStamp(writer, header.sourceStamp);
        writer.U32(static_cast<uint32_t>(header.dependencies.size()));
        for (const auto& [path, stamp] : header.dependencies)
        {
            writer.String(path);
            WriteStamp(writer, stamp);
        }
    }

    //----------------------------------------------------------------------------
    //! 見出しを読み出し、expected と同じか、元のファイルとテクスチャが変わっていないかを確かめる
    //----------------------------------------------------------------------------
    bool ReadAndCheckHeader(Reader& reader, const Header& expected)
    {
        // 項目は WriteHeader で書いた順に読み出す
        if (reader.U32() != kMagic || reader.U32() != kVersion)
            return false;
        if (reader.String() != expected.kind ||
            reader.String() != expected.source ||
            reader.String() != expected.option)
            return false;
        std::vector<uint32_t> layout;
        if (!reader.PodVector(layout) || layout != expected.layout)
            return false;
        if (!(ReadStamp(reader) == expected.sourceStamp))
            return false;
        // 元のファイルが同じでも、モデルの外にあるテクスチャなどが変わると結果が変わるため、それらも今のファイルと比べる
        const uint32_t dependencyCount = reader.U32();
        for (uint32_t i = 0; i < dependencyCount && reader.Ok(); ++i)
        {
            const std::string path = reader.String();
            const FileStamp stored = ReadStamp(reader);
            FileStamp current;
            if (!GetStamp(path, current) || !(current == stored))
                return false;
        }
        return reader.Ok();
    }

    //----------------------------------------------------------------------------
    //! 今の条件で見出しを作る。dependencies は空にするため、元のファイルを読み込んだ後に呼び出し側で設定する
    //----------------------------------------------------------------------------
    bool MakeHeader(const std::string& kind, const std::string& source, const std::string& option,
        std::vector<uint32_t> layout, Header& outHeader)
    {
        outHeader.kind = kind;
        outHeader.source = source;
        outHeader.option = option;
        outHeader.layout = std::move(layout);
        outHeader.dependencies.clear();
        return GetStamp(source, outHeader.sourceStamp);
    }
}    // namespace ModelCache

#include <iostream>
#include "CStaticMesh.h"
#include "renderer.h"

//----------------------------------------------------------------------------
//! 保存しておいた RGBA の画素から、テクスチャとシェーダーリソースビューを作る
//----------------------------------------------------------------------------
bool CTexture::CreateFromRGBA(const unsigned char* pixels, int width, int height, const std::string& name)
{
    m_texname = name;
    m_width = width;
    m_height = height;
    m_bpp = 4;
    m_pixels.clear();

    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = static_cast<UINT>(width);              // 幅（ピクセル）
    desc.Height = static_cast<UINT>(height);            // 高さ（ピクセル）
    desc.MipLevels = 1;                                 // 保存した画素は元の解像度の1段だけのため、ミップマップを作らない
    desc.ArraySize = 1;                                 // 配列ではない1枚のテクスチャ
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;           // 保存した画素は RGBA の8ビット×4チャンネル
    desc.SampleDesc.Count = 1;                          // マルチサンプリングを使わない
    desc.Usage = D3D11_USAGE_DEFAULT;                   // 作成後に CPU から書き換えない
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;        // シェーダーから読み出すだけに使う

    D3D11_SUBRESOURCE_DATA subResource{};
    subResource.pSysMem = pixels;                               // 初期値として転送する画素
    subResource.SysMemPitch = static_cast<UINT>(width) * 4;     // 1行の大きさ（バイト）。1画素 4 バイトで行の間に余りは無い

    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(Renderer::GetDevice()->CreateTexture2D(&desc, &subResource, texture.GetAddressOf())))
        return false;
    return SUCCEEDED(Renderer::GetDevice()->CreateShaderResourceView(texture.Get(), nullptr, m_srv.GetAddressOf()));
}

namespace
{

    //----------------------------------------------------------------------------
    //! CStaticMesh のキャッシュへそのままのバイト列で書く構造体の大きさの並び。定義が変わったキャッシュを読まないために見出しへ書く
    //----------------------------------------------------------------------------
    std::vector<uint32_t> StaticMeshLayout()
    {
        return {
            static_cast<uint32_t>(sizeof(VERTEX_3D)),
            static_cast<uint32_t>(sizeof(MATERIAL)),
            static_cast<uint32_t>(sizeof(Matrix4x4)) };
    }

    //--------------------------------------------------------------
    //! テクスチャ1枚ごとに先頭へ書く、書き方の種類
    //! @detail 同じ画像を使うマテリアルが複数あるときは、画素を1回だけ書き、2回目以降は TextureSameAs で番号だけを書きます。
    //--------------------------------------------------------------
    enum : uint8_t { TextureNone = 0, TexturePixels = 1, TextureSameAs = 2 };
}    // namespace

//----------------------------------------------------------------------------
//! モデルファイルを読み込む。有効なモデルキャッシュがあればキャッシュから読み、なければ Assimp で読み込んでキャッシュを保存する
//----------------------------------------------------------------------------
void CStaticMesh::Load(std::string filename, std::string texturedirectory, bool pretransformVertices)
{
    const std::string option = texturedirectory + (pretransformVertices ? "|pretransform" : "");
    ModelCache::Header header;
    if (!ModelCache::Enabled() ||
        !ModelCache::MakeHeader("static", filename, option, StaticMeshLayout(), header))
    {
        LoadWithAssimp(filename, texturedirectory, pretransformVertices);
        return;
    }

    const std::filesystem::path cachePath = ModelCache::PathFor(header.kind, filename, option);
    {
        ModelCache::Reader reader;
        if (reader.Open(cachePath) && ModelCache::ReadAndCheckHeader(reader, header) &&
            ReadMeshCache(reader) && reader.AtEnd())
            return;
    }

    // キャッシュが無いか使えないため、Assimp で読み込み、展開したテクスチャの画素を残してキャッシュへ書く
    {
        ModelCache::KeepPixelsScope keepPixels;
        LoadWithAssimp(filename, texturedirectory, pretransformVertices);
    }
    header.dependencies = TextureDependencies();
    ModelCache::Writer writer;
    ModelCache::WriteHeader(writer, header);
    const bool written = WriteMeshCache(writer);
    // 画素はキャッシュへ書くためだけに残したため、GPU へ転送済みの今は解放する
    ReleaseTexturePixels();
    if (written && writer.SaveTo(cachePath))
        std::cout << "[ModelCache] saved " << cachePath.string() << std::endl;
}

//----------------------------------------------------------------------------
//! メッシュのデータをモデルキャッシュへ書き込む
//----------------------------------------------------------------------------
bool CStaticMesh::WriteMeshCache(ModelCache::Writer& writer) const
{
    // 書く順は ReadMeshCache で読み出す順と一致させる
    writer.PodVector(m_vertices);
    writer.PodVector(m_indices);
    writer.U32(static_cast<uint32_t>(m_subsets.size()));
    for (const SUBSET& subset : m_subsets)
    {
        writer.String(subset.MeshName);
        writer.String(subset.MtrlName);
        writer.U32(subset.IndexNum);
        writer.U32(subset.VertexNum);
        writer.U32(subset.IndexBase);
        writer.U32(subset.VertexBase);
        writer.U32(subset.MaterialIdx);
    }
    writer.PodVector(m_materials);
    writer.U32(static_cast<uint32_t>(m_diffusetexturenames.size()));
    for (const std::string& name : m_diffusetexturenames)
        writer.String(name);

    writer.U32(static_cast<uint32_t>(m_diffusetextures.size()));
    for (size_t i = 0; i < m_diffusetextures.size(); ++i)
    {
        CTexture* texture = m_diffusetextures[i].get();
        if (texture == nullptr)
        {
            writer.Pod(static_cast<uint8_t>(TextureNone));
            continue;
        }
        // 同じファイルから読み込んだテクスチャが前にあれば、画素を重ねて書かずにその番号だけを書く
        size_t sameAs = i;
        if (!texture->GetName().empty())
        {
            for (size_t j = 0; j < i; ++j)
            {
                const CTexture* other = m_diffusetextures[j].get();
                if (other != nullptr && other->GetName() == texture->GetName())
                {
                    sameAs = j;
                    break;
                }
            }
        }
        if (sameAs != i)
        {
            writer.Pod(static_cast<uint8_t>(TextureSameAs));
            writer.U32(static_cast<uint32_t>(sameAs));
            continue;
        }
        const std::vector<unsigned char>& pixels = texture->GetPixels();
        const size_t expected = static_cast<size_t>(texture->GetWidth()) * texture->GetHeight() * 4;
        if (expected == 0 || pixels.size() != expected)
            return false; // 画素が残っていないテクスチャは、KeepPixelsScope の外で読み込まれたものなので保存しない
        writer.Pod(static_cast<uint8_t>(TexturePixels));
        writer.String(texture->GetName());
        writer.Pod(static_cast<int32_t>(texture->GetWidth()));
        writer.Pod(static_cast<int32_t>(texture->GetHeight()));
        writer.Bytes(pixels.data(), pixels.size());
    }
    return true;
}

//----------------------------------------------------------------------------
//! モデルキャッシュからメッシュのデータを読み込む
//----------------------------------------------------------------------------
bool CStaticMesh::ReadMeshCache(ModelCache::Reader& reader)
{
    // 途中で失敗した場合に前のモデルのデータが残らないよう、先に全て空にする
    m_vertices.clear();
    m_indices.clear();
    m_subsets.clear();
    m_materials.clear();
    m_diffusetexturenames.clear();
    m_diffusetextures.clear();

    if (!reader.PodVector(m_vertices) || !reader.PodVector(m_indices))
        return false;
    const uint32_t subsetCount = reader.U32();
    for (uint32_t i = 0; i < subsetCount && reader.Ok(); ++i)
    {
        SUBSET subset{};
        subset.MeshName = reader.String();
        subset.MtrlName = reader.String();
        subset.IndexNum = reader.U32();
        subset.VertexNum = reader.U32();
        subset.IndexBase = reader.U32();
        subset.VertexBase = reader.U32();
        subset.MaterialIdx = reader.U32();
        m_subsets.push_back(std::move(subset));
    }
    if (!reader.PodVector(m_materials))
        return false;
    const uint32_t nameCount = reader.U32();
    for (uint32_t i = 0; i < nameCount && reader.Ok(); ++i)
        m_diffusetexturenames.push_back(reader.String());

    // TextureSameAs で前のテクスチャの画素を指せるよう、読み出した画素の位置と大きさをテクスチャごとに残す
    struct SavedPixels
    {
        const unsigned char* data = nullptr;    // reader のバッファーの中の RGBA の画素。reader が生きている間だけ有効
        int width = 0;                          // 幅（ピクセル）
        int height = 0;                         // 高さ（ピクセル）
        std::string name;                       // 元の画像のファイル名
    };
    const uint32_t textureCount = reader.U32();
    if (!reader.Ok())
        return false;
    std::vector<SavedPixels> saved(textureCount);
    for (uint32_t i = 0; i < textureCount && reader.Ok(); ++i)
    {
        const uint8_t kind = reader.Pod<uint8_t>();
        if (kind == TextureNone)
        {
            m_diffusetextures.push_back(nullptr);
            continue;
        }
        if (kind == TextureSameAs)
        {
            const uint32_t index = reader.U32();
            // 指せるのは画素を読み出し済みの前のテクスチャだけ。それ以外は壊れたキャッシュとして扱う
            if (index >= i || saved[index].data == nullptr)
                return false;
            saved[i] = saved[index];
        }
        else if (kind == TexturePixels)
        {
            saved[i].name = reader.String();
            saved[i].width = reader.Pod<int32_t>();
            saved[i].height = reader.Pod<int32_t>();
            if (saved[i].width <= 0 || saved[i].height <= 0)
                return false;
            saved[i].data = reinterpret_cast<const unsigned char*>(
                reader.Bytes(static_cast<size_t>(saved[i].width) * saved[i].height * 4));
            if (saved[i].data == nullptr)
                return false;
        }
        else
        {
            return false;
        }
        auto texture = std::make_unique<CTexture>();
        if (!texture->CreateFromRGBA(saved[i].data, saved[i].width, saved[i].height, saved[i].name))
            return false;
        m_diffusetextures.push_back(std::move(texture));
    }
    return reader.Ok();
}

//----------------------------------------------------------------------------
//! モデルの外にあるテクスチャのファイル名と更新時刻の組。いずれかが更新されたらキャッシュを作り直す判定に使う
//----------------------------------------------------------------------------
std::vector<std::pair<std::string, ModelCache::FileStamp>> CStaticMesh::TextureDependencies() const
{
    std::vector<std::pair<std::string, ModelCache::FileStamp>> dependencies;
    for (const auto& texture : m_diffusetextures)
    {
        if (texture == nullptr || texture->GetName().empty())
            continue; // モデルに埋め込まれたテクスチャの変更は、モデルのファイルの更新時刻で分かる
        ModelCache::FileStamp stamp;
        if (ModelCache::GetStamp(texture->GetName(), stamp))
            dependencies.emplace_back(texture->GetName(), stamp);
    }
    return dependencies;
}

//----------------------------------------------------------------------------
//! キャッシュへ書き込んだあとに不要になった、テクスチャの画素のメモリを解放する
//----------------------------------------------------------------------------
void CStaticMesh::ReleaseTexturePixels()
{
    for (auto& texture : m_diffusetextures)
    {
        if (texture != nullptr)
            texture->ReleasePixels();
    }
}
