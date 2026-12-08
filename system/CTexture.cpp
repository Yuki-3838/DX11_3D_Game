//----------------------------------------------------------------------------
//! @file  CTexture.cpp
//! @brief 画像ファイルから作る2Dテクスチャとシェーダーリソースビュー
//----------------------------------------------------------------------------
#include    <iostream>
#include    <fstream>

#include    "CTexture.h"
#include    "stb_image.h"
#include    "renderer.h"

//----------------------------------------------------------------------------
//! 画像ファイルを読み込み、テクスチャとシェーダーリソースビューを作る
//----------------------------------------------------------------------------
bool CTexture::Load(const std::u8string& filename)
{
    // std::filesystem::path を経由して開くことで、日本語を含むパスも開ける
    std::filesystem::path filepath = filename;
    m_texname.assign(reinterpret_cast<const char*>(filename.data()), filename.size()); // UTF-8 のバイト列のまま保持する

    std::ifstream ifs(filepath, std::ios::binary | std::ios::ate);
    if (!ifs) {
        std::cerr << "Failed to open file: " << m_texname << std::endl;
        return false;
    }

    std::streamsize size = ifs.tellg();
    ifs.seekg(0, std::ios::beg);

    std::vector<unsigned char> buffer(size);
    if (!ifs.read(reinterpret_cast<char*>(buffer.data()), size)) {
        std::cerr << "Failed to read file: " << m_texname << std::endl;
        return false;
    }

    // 元の画像のチャンネル数にかかわらず RGBA の4チャンネルへ展開する
    unsigned char* pixels = stbi_load_from_memory(
        buffer.data(), static_cast<int>(buffer.size()),
        &m_width, &m_height, &m_bpp, STBI_rgb_alpha);

    if (!pixels) {
        std::cerr << "Failed to decode image: " << m_texname << std::endl;
        return false;
    }
    if (s_keepPixels)
        m_pixels.assign(pixels, pixels + static_cast<size_t>(m_width) * m_height * 4);

    ComPtr<ID3D11Texture2D> pTexture;
    D3D11_TEXTURE2D_DESC desc{};
    desc.Width = m_width;                               // 展開した画像の幅（ピクセル）
    desc.Height = m_height;                             // 展開した画像の高さ（ピクセル）
    desc.MipLevels = 1;                                 // ミップマップは作らない
    desc.ArraySize = 1;                                 // 配列ではない1枚のテクスチャ
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;           // stb_image で展開した RGBA の並びと同じ
    desc.SampleDesc.Count = 1;                          // マルチサンプリングなし
    desc.Usage = D3D11_USAGE_DEFAULT;                   // 作成後に CPU から書き換えない
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;        // シェーダーから読み出すだけ

    D3D11_SUBRESOURCE_DATA subResource{};
    subResource.pSysMem = pixels;                       // 初期値として転送する画素
    subResource.SysMemPitch = m_width * 4;              // 1行のバイト数。RGBA で1ピクセル4バイト

    HRESULT hr = Renderer::GetDevice()->CreateTexture2D(&desc, &subResource, pTexture.GetAddressOf());
    if (FAILED(hr)) {
        stbi_image_free(pixels);
        return false;
    }

    hr = Renderer::GetDevice()->CreateShaderResourceView(pTexture.Get(), nullptr, m_srv.GetAddressOf());
    stbi_image_free(pixels);

    return SUCCEEDED(hr);
}

//----------------------------------------------------------------------------
//! 画像ファイルを読み込み、テクスチャとシェーダーリソースビューを作る
//----------------------------------------------------------------------------
bool CTexture::Load(const std::string& filename)
{
    bool sts = true;


        // 日本語を含むパスも開けるよう、UTF-8 の文字列として u8string 版の Load へ渡す
        std::u8string u8s(filename.begin(),filename.end());
        sts =Load(u8s);
        if (sts == false) {
            return false;
        }
        return true;

}

//----------------------------------------------------------------------------
//! メモリ上にある画像ファイルの内容から、テクスチャとシェーダーリソースビューを作る
//----------------------------------------------------------------------------
bool CTexture::LoadFromFemory(const unsigned char* Data,int len) {

    bool sts = true;
    unsigned char* pixels;

    // 元の画像のチャンネル数にかかわらず RGBA の4チャンネルへ展開する
    pixels = stbi_load_from_memory(Data, 
        len, 
        &m_width, 
        &m_height, 
        &m_bpp, 
        STBI_rgb_alpha);
    if (pixels != nullptr && s_keepPixels)
        m_pixels.assign(pixels, pixels + static_cast<size_t>(m_width) * m_height * 4);

    ComPtr<ID3D11Texture2D> pTexture;

    D3D11_TEXTURE2D_DESC desc;
    ZeroMemory(&desc, sizeof(desc));

    desc.Width = m_width;                               // 展開した画像の幅（ピクセル）
    desc.Height = m_height;                             // 展開した画像の高さ（ピクセル）
    desc.MipLevels = 1;                                 // ミップマップは作らない
    desc.ArraySize = 1;                                 // 配列ではない1枚のテクスチャ
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;           // stb_image で展開した RGBA の並びと同じ
    desc.SampleDesc.Count = 1;                          // マルチサンプリングなし
    desc.Usage = D3D11_USAGE_DEFAULT;                   // 作成後に CPU から書き換えない
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;        // シェーダーから読み出すだけ
    desc.CPUAccessFlags = 0;                            // CPU から読み書きしない

    D3D11_SUBRESOURCE_DATA subResource{};
    subResource.pSysMem = pixels;                       // 初期値として転送する画素
    subResource.SysMemPitch = desc.Width * 4;           // 1行のバイト数。RGBA で1ピクセル4バイト
    subResource.SysMemSlicePitch = 0;                   // 2Dテクスチャでは使われない

    ID3D11Device* device = Renderer::GetDevice();

    HRESULT hr = device->CreateTexture2D(&desc, &subResource, pTexture.GetAddressOf());
    if (FAILED(hr)) {
        stbi_image_free(pixels);
        return false;
    }

    hr = device->CreateShaderResourceView(pTexture.Get(), nullptr, m_srv.GetAddressOf());
    if (FAILED(hr)) {
        stbi_image_free(pixels);
        return false;
    }

    stbi_image_free(pixels);

    return true;
}

//----------------------------------------------------------------------------
//! ピクセルステージのテクスチャのスロット 0 へ設定する
//----------------------------------------------------------------------------
void CTexture::SetGPU()
{
    ID3D11DeviceContext* devicecontext = Renderer::GetDeviceContext();
    devicecontext->PSSetShaderResources(0, 1, m_srv.GetAddressOf());
}
