//----------------------------------------------------------------------------
//! @file   CTexture.h
//! @brief  画像ファイルから作る2Dテクスチャとシェーダーリソースビュー
//----------------------------------------------------------------------------
#pragma once

#include    <d3d11.h>
#include    <string>
#include    <wrl/client.h>                          // ComPtr の定義
#include    <filesystem>
#include    <vector>
#include    "NonCopyable.h"

using Microsoft::WRL::ComPtr;

//============================================================================
//! 画像ファイルから作る2Dテクスチャとシェーダーリソースビュー
//! @detail 画像は stb_image で RGBA の8ビット×4チャンネルへ展開し、ミップマップなしのテクスチャにします。
//============================================================================
class CTexture : NonCopyable
{
    std::string m_texname{};                        //!< 読み込んだファイルの名前
    ComPtr<ID3D11ShaderResourceView> m_srv{};       //!< SetGPU で設定するビュー

    int m_width{};                                  //!< 幅（ピクセル）
    int m_height{};                                 //!< 高さ（ピクセル）
    int m_bpp{};                                    //!< 1ピクセルあたりのチャンネル数
public:
    //  画像ファイルを読み込み、テクスチャとシェーダーリソースビューを作る
    //! @param  [in] filename 画像ファイルのパス。UTF-8 の文字列として扱う
    //! @retval true          作成に成功
    //! @retval false         ファイルの読み込み、画像の展開、テクスチャの作成のいずれかに失敗
    bool Load(const std::string& filename);

    //  メモリ上にある画像ファイルの内容から、テクスチャとシェーダーリソースビューを作る
    //! @param  [in] data 画像ファイルの内容。stb_image で展開できる形式
    //! @param  [in] len  data のバイト数
    //! @retval true      作成に成功
    //! @retval false     テクスチャかシェーダーリソースビューの作成に失敗
    bool LoadFromFemory(const unsigned char* data,int len);

    //  画像ファイルを読み込み、テクスチャとシェーダーリソースビューを作る
    //! @param  [in] filename 画像ファイルのパス。日本語を含むパスも開けるよう UTF-8 の文字列で受け取る
    //! @retval true          作成に成功
    //! @retval false         ファイルの読み込み、画像の展開、テクスチャの作成のいずれかに失敗
    bool Load(const std::u8string& filename);

    //  ピクセルステージのテクスチャのスロット 0 へ設定する
    void SetGPU();

    //  幅（ピクセル）を返す
    int GetWidth() { return m_width; }

    //  高さ（ピクセル）を返す
    int GetHeight() { return m_height; }

    //! true の間、このスレッドの Load と LoadFromFemory で展開した RGBA の画素を m_pixels に残す
    //! モデルのキャッシュのファイルへ画素を保存するためで、ModelCache.h の KeepPixelsScope で切り替える
    static inline thread_local bool s_keepPixels = false;

    //  保存しておいた RGBA の画素から、テクスチャとシェーダーリソースビューを作る（定義は ModelCache.cpp）
    //! @param  [in] pixels RGBA の8ビット×4チャンネルの画素。width × height × 4 バイト
    //! @param  [in] width  幅（ピクセル）
    //! @param  [in] height 高さ（ピクセル）
    //! @param  [in] name   GetName で返す名前
    //! @retval true        作成に成功
    //! @retval false       テクスチャかシェーダーリソースビューの作成に失敗
    bool CreateFromRGBA(const unsigned char* pixels, int width, int height, const std::string& name);

    //  s_keepPixels が true の間に読み込んだ RGBA の画素を返す。それ以外の場合は空
    const std::vector<unsigned char>& GetPixels() const { return m_pixels; }

    //  キャッシュへの保存が済んだ画素のメモリを解放する
    void ReleasePixels() { m_pixels.clear(); m_pixels.shrink_to_fit(); }

    //  読み込んだファイルの名前を返す
    const std::string& GetName() const { return m_texname; }
private:
    std::vector<unsigned char> m_pixels{};          //!< s_keepPixels が true の間に残した RGBA の画素
public:
};