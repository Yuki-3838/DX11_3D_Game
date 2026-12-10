//----------------------------------------------------------------------------
//! @file   QuestPaper.h
//! @brief  ギルドの依頼書・判・看板・板の画像を、ピクセルの計算と Direct2D の文字の描画で作る関数
//----------------------------------------------------------------------------
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <d3d11.h>
#include <wrl/client.h>

#include "CommonTypes.h"

namespace QuestPaper
{
    //--------------------------------------------------------------
    //! 依頼書に書く文字
    //--------------------------------------------------------------
    struct SheetText
    {
        std::wstring category;                //!< 依頼の種類。紙の上端に太い文字で書く
        std::wstring target;                  //!< 依頼の対象。紙の上部に大きな手書きの文字で書く
        std::vector<std::wstring> body;       //!< 依頼の内容。1要素を1行として手書きの文字で書く

        //! 項目名と内容の組。紙の下部に表の形で書く
        std::vector<std::pair<std::wstring, std::wstring>> fields;

        std::wstring recordLabel;    //!< 結果の欄の項目名。空の場合は結果の欄を書かない
        std::wstring recordValue;    //!< 結果の欄の内容。後から書き足した色のインクで書く
        uint32_t seed = 1;           //!< 紙の汚れと線の揺れを変えるための値
    };

    //--------------------------------------------------------------
    //! @name 画像の作成
    //! @detail どの関数も、ミップマップ付きの B8G8R8A8 のテクスチャを作ります。
    //!         色は乗算済みではないアルファで保存するため、Renderer の BS_ALPHABLEND と ImGui の画像の描画でそのまま使えます。
    //--------------------------------------------------------------
    //!@{

    //  縁の破れた紙に依頼書の文字を書いた画像を作る
    //! @param  [in]  text   書く文字
    //! @param  [in]  width  画像の幅（ピクセル）
    //! @param  [in]  height 画像の高さ（ピクセル）
    //! @param  [out] view   作ったテクスチャのシェーダーリソースビュー
    //! @retval true  作成に成功
    //! @retval false Direct3D か Direct2D のオブジェクトの作成に失敗
    bool CreateSheetTexture(const SheetText& text, int width, int height,
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& view);

    //  文字を書いていない、縁の破れた紙の画像を作る。依頼書の裏の面に使う
    //! @param  [in]  seed   紙の汚れと縁の破れ方を決める値。表の面と同じ値にすると、縁の形が表の面と揃う
    //! @param  [in]  width  画像の幅（ピクセル）
    //! @param  [in]  height 画像の高さ（ピクセル）
    //! @param  [out] view   作ったテクスチャのシェーダーリソースビュー
    //! @retval true  作成に成功
    //! @retval false テクスチャの作成に失敗
    bool CreateBlankSheetTexture(uint32_t seed, int width, int height,
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& view);

    //  インクのかすれた丸い判の画像を作る
    //! @param  [in]  text 判の中央に書く文字。2文字を想定する
    //! @param  [in]  ink  インクの色。アルファは使わない
    //! @param  [in]  seed かすれの模様を変えるための値
    //! @param  [in]  size 正方形の画像の一辺（ピクセル）
    //! @param  [out] view 作ったテクスチャのシェーダーリソースビュー
    //! @retval true  作成に成功
    //! @retval false Direct3D か Direct2D のオブジェクトの作成に失敗
    bool CreateStampTexture(const std::wstring& text, const Color& ink, uint32_t seed, int size,
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& view);

    //  作品名を彫って塗った木の看板の画像を作る
    //! @param  [in]  title     看板に書く作品名
    //! @param  [in]  width     画像の幅（ピクセル）
    //! @param  [in]  height    画像の高さ（ピクセル）
    //! @param  [out] view      作ったテクスチャのシェーダーリソースビュー
    //! @param  [in]  woodPhoto 下地に使う木の写真のファイルのパス。空か読めない場合は木目を計算で描く
    //! @retval true  作成に成功
    //! @retval false Direct3D か Direct2D のオブジェクトの作成に失敗
    bool CreateSignTexture(const std::wstring& title, int width, int height,
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& view, const std::string& woodPhoto = std::string());

    //  写真の画像ファイルを読み込み、ミップマップ付きのテクスチャを作る
    //! @param  [in]  path  画像ファイルのパス
    //! @param  [in]  tint  画像の色に掛ける色
    //! @param  [out] view  作ったテクスチャのシェーダーリソースビュー
    //! @param  [in]  saturation 色の鮮やかさ。1 で画像のまま、0 で灰色。tint を掛ける前に変える
    //! @retval true  作成に成功
    //! @retval false 画像の読み込みかテクスチャの作成に失敗
    //! @detail CTexture はミップマップを作らないため、壁や床に繰り返し貼ると遠くの模様がちらつきます。そのため床と壁の写真はこの関数で読みます。
    bool LoadPhotoTexture(const std::string& path, const Color& tint,
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& view, float saturation = 1.0f);

    //  横に並べた板の木目の画像を作る
    //! @param  [in]  width      画像の幅（ピクセル）
    //! @param  [in]  height     画像の高さ（ピクセル）
    //! @param  [in]  plankCount 縦に並べる板の枚数
    //! @param  [in]  brightness 木の色に掛ける明るさ。1 でクルミ材の色
    //! @param  [in]  seed       板の色と木目を変えるための値
    //! @param  [out] view       作ったテクスチャのシェーダーリソースビュー
    //! @retval true  作成に成功
    //! @retval false テクスチャの作成に失敗
    bool CreateWoodTexture(int width, int height, int plankCount, float brightness, uint32_t seed,
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& view);

    //!@}

    //  文字の描画に使う Direct2D と DirectWrite のオブジェクトを解放する。アプリケーションの終了時に呼ぶ
    void Shutdown();
}    // namespace QuestPaper
