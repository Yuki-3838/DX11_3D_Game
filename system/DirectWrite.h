//----------------------------------------------------------------------------
//! @file   DirectWrite.h
//! @brief  Direct2D と DirectWrite でバックバッファへ文字列を描画するクラスと、同梱フォントの読み込み
//! @detail 同梱のフォントファイルはシステムにインストールせず、カスタムフォントコレクションとして読み込みます。
//!         リンクするライブラリ (d2d1.lib、dwrite.lib) はこのヘッダーではなく、cpp 側かリンカーの設定で指定します。
//----------------------------------------------------------------------------
#pragma once

//============================================================================
//! @name Windows ヘッダーの設定
//============================================================================
//!@{

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN    //!< Windows ヘッダーのうち使用頻度の低い部分を除外する
#endif
#ifndef NOMINMAX
#define NOMINMAX               //!< std::min と std::max と衝突する min/max マクロの定義を抑制する
#endif

//!@}

#include <Windows.h>
#include <dxgi.h>
#include <d2d1.h>
#include <dwrite.h>
#include <wrl/client.h>

#include <algorithm>
#include <string>
#include <string_view>
#include <vector>

#include "CommonTypes.h"
#include <dcommon.h>
#include <SimpleMath.h>
#include <d2d1helper.h>
#include <utility>

namespace FontList
{

    //--------------------------------------------------------------
    //! フォントの種類
    //! @detail 値は DirectWrite::GetFontNames で得られるファミリー名の一覧の添字として使います。
    //--------------------------------------------------------------
    enum class FontName
    {
        MelodyLine = 0,    //!< MelodyLine-free.otf のフォント
        Google,            //!< NotoSansJP-Black.otf のフォント (Google の Noto Sans JP)
    };

    //  起動時から読み込む同梱フォントのファイルの一覧を返す
    //! @return 作業フォルダーからの相対パスの一覧
    inline const std::vector<std::wstring>& GetDefaultFontPaths()
    {
        static const std::vector<std::wstring> kPaths = {
            L"Assets\\font\\MelodyLine-free.otf",
            L"Assets\\font\\NotoSansJP-Black.otf",
        };
        return kPaths;
    }

    //  DirectWrite::AddFont で実行中に追加したフォントのファイルの一覧を返す
    //! @return 追加した順のパスの一覧。書き換えた後は RebuildAllFontPaths を呼び出す
    inline std::vector<std::wstring>& GetRuntimeFontPaths()
    {
        static std::vector<std::wstring> sPaths;
        return sPaths;
    }

    //  同梱フォントと追加フォントを合わせた一覧の保存先を返す
    //! @return RebuildAllFontPaths で作り直される一覧
    inline std::vector<std::wstring>& GetAllFontPathsCache()
    {
        static std::vector<std::wstring> sCache;
        return sCache;
    }

    //  同梱フォントの後ろに追加フォントを続けた一覧を、重複を除いて作り直す
    //! @return 作り直した一覧
    inline const std::vector<std::wstring>& RebuildAllFontPaths()
    {
        auto& cache = GetAllFontPathsCache();
        cache.clear();

        const auto& defaults = GetDefaultFontPaths();
        const auto& runtime = GetRuntimeFontPaths();

        cache.reserve(defaults.size() + runtime.size());

        for (const auto& path : defaults)
        {
            if (std::find(cache.begin(), cache.end(), path) == cache.end())
            {
                cache.emplace_back(path);
            }
        }

        for (const auto& path : runtime)
        {
            if (std::find(cache.begin(), cache.end(), path) == cache.end())
            {
                cache.emplace_back(path);
            }
        }

        return cache;
    }

    //  同梱フォントと追加フォントを合わせた一覧を返す。まだ作っていない場合は作る
    //! @return 重複を除いたフォントのファイルの一覧
    inline const std::vector<std::wstring>& GetAllFontPaths()
    {
        auto& cache = GetAllFontPathsCache();
        if (cache.empty())
        {
            return RebuildAllFontPaths();
        }
        return cache;
    }
}    // namespace FontList

//--------------------------------------------------------------
//! 文字列の描画に使うフォントと色の設定
//--------------------------------------------------------------
struct FontData
{
    FontList::FontName    font = FontList::FontName::Google;                   //!< 使うフォント。見つからない場合は Yu Gothic UI になる
    DWRITE_FONT_WEIGHT    fontWeight = DWRITE_FONT_WEIGHT_NORMAL;
    DWRITE_FONT_STYLE     fontStyle = DWRITE_FONT_STYLE_NORMAL;
    DWRITE_FONT_STRETCH   fontStretch = DWRITE_FONT_STRETCH_NORMAL;
    FLOAT                 fontSize = 40.0f;                                    //!< 文字の大きさ (DIP)
    std::wstring          localeName = L"ja-jp";                               //!< 文字の形の選び方に使うロケール
    DWRITE_TEXT_ALIGNMENT textAlignment = DWRITE_TEXT_ALIGNMENT_LEADING;
    D2D1_COLOR_F          Color = D2D1::ColorF(D2D1::ColorF::White);           //!< 文字の色
    D2D1_COLOR_F          shadowColor = D2D1::ColorF(D2D1::ColorF::Black);     //!< 影の色
    D2D1_POINT_2F         shadowOffset = D2D1::Point2F(2.0f, 2.0f);            //!< 文字から影までのずれ (DIP)。正の値で右下へずれる
};

//--------------------------------------------------------------
//! DrawStringPartial で文字列の一部の範囲だけに使うフォントと色
//--------------------------------------------------------------
struct PartialStyle
{
    UINT32              start = 0;                                             //!< 範囲の先頭の文字の位置。0 から始まる
    UINT32              length = 0;                                            //!< 範囲の文字の数。0 の場合はこの設定を使わない
    bool                useFont = false;                                       //!< true で font を範囲に使う
    FontList::FontName  font = FontList::FontName::Google;
    bool                useColor = false;                                      //!< true で color を範囲に使う
    D2D1_COLOR_F        color = D2D1::ColorF(D2D1::ColorF::White);
};

class CustomFontCollectionLoader;

//============================================================================
//! Direct2D と DirectWrite でバックバッファへ文字列を描画するクラス
//! @detail 描画の関数を1回呼び出すたびに、BeginDraw と EndDraw を1回ずつ呼び出します。
//!         同じ文字列を続けて描画する場合は、前回作ったテキストレイアウトを使い回します。
//============================================================================
class DirectWrite
{
public:
    //--------------------------------------------------------------
    //! @name 初期化
    //--------------------------------------------------------------
    //!@{

    DirectWrite() = default;

    //  描画に使う設定を指定して作る。デバイスの作成は Init で行う
    //! @param [in] setting フォントと色の設定
    explicit DirectWrite(const FontData& setting) : m_setting(setting) {}

    //  描画に使う設定を指定して作る。デバイスの作成は Init で行う
    //! @param [in] setting フォントと色の設定。nullptr の場合は FontData の既定値を使う
    explicit DirectWrite(const FontData* setting)
    {
        if (setting) { m_setting = *setting; }
    }

    //  Shutdown を呼び出してリソースを解放する
    ~DirectWrite();

    //  Direct2D のリソースとフォントローダーの登録を2つのオブジェクトで共有しないように、複製を禁止する
    DirectWrite(const DirectWrite&) = delete;
    DirectWrite& operator=(const DirectWrite&) = delete;

    //  スワップチェーンのバックバッファへ描画する Direct2D のレンダーターゲットを作り、同梱フォントを読み込む
    //! @param  [in] swapChain 描画先のバックバッファを持つスワップチェーン
    //! @return 作成の HRESULT
    //! @detail 前回の Init で作ったリソースは先に解放します。
    HRESULT Init(IDXGISwapChain* swapChain);

    //  フォントローダーの登録を解除し、全リソースを解放する。何度呼び出してもよい
    void    Shutdown();

    //!@}
    //--------------------------------------------------------------
    //! @name 設定
    //--------------------------------------------------------------
    //!@{

    //  フォントと色の設定を置き換え、テキストフォーマットとブラシを作り直す
    //! @param [in] setting 新しい設定
    void SetFont(FontData setting);

    //  FontData の各項目を引数で指定して SetFont を呼び出す
    //! @param [in] fontName      使うフォント
    //! @param [in] fontWeight    文字の太さ
    //! @param [in] fontStyle     斜体の指定
    //! @param [in] fontStretch   文字の幅の伸縮
    //! @param [in] fontSize      文字の大きさ (DIP)
    //! @param [in] localeName    文字の形の選び方に使うロケール
    //! @param [in] textAlignment 横方向の揃え方
    //! @param [in] color         文字の色
    //! @param [in] shadowColor   影の色
    //! @param [in] shadowOffset  文字から影までのずれ (DIP)
    void SetFonts(
        FontList::FontName    fontName,
        DWRITE_FONT_WEIGHT    fontWeight = DWRITE_FONT_WEIGHT_NORMAL,
        DWRITE_FONT_STYLE     fontStyle = DWRITE_FONT_STYLE_NORMAL,
        DWRITE_FONT_STRETCH   fontStretch = DWRITE_FONT_STRETCH_NORMAL,
        FLOAT                 fontSize = 20.0f,
        std::wstring          localeName = L"ja-jp",
        DWRITE_TEXT_ALIGNMENT textAlignment = DWRITE_TEXT_ALIGNMENT_LEADING,
        D2D1_COLOR_F          color = D2D1::ColorF(D2D1::ColorF::White),
        D2D1_COLOR_F          shadowColor = D2D1::ColorF(D2D1::ColorF::Black),
        D2D1_POINT_2F         shadowOffset = D2D1::Point2F(2.0f, 2.0f));

    //!@}
    //--------------------------------------------------------------
    //! @name 描画
    //--------------------------------------------------------------
    //!@{

    //  文字列を、左上を pos として描画する
    //! @param  [in] text    描画する文字列。改行の代わりの文字 (SetLineBreakMarker) は改行に置き換える
    //! @param  [in] pos     描画する位置 (DIP)。レンダーターゲットの左上が原点
    //! @param  [in] options 描画の指定 (切り取りなど)
    //! @param  [in] shadow  true で、文字の前に影を描画する
    //! @return 描画の HRESULT。Init の前は E_FAIL
    HRESULT DrawString(
        const std::wstring& text,
        Vector2 pos,
        D2D1_DRAW_TEXT_OPTIONS options = D2D1_DRAW_TEXT_OPTIONS_NONE,
        bool shadow = false);

    //  UTF-8 の文字列を、指定の矩形の中に描画する
    //! @param  [in] textUtf8 描画する文字列。UTF-8 として変換できない場合は ANSI コードページの文字列として扱う
    //! @param  [in] rect     描画する矩形 (DIP)
    //! @param  [in] options  描画の指定 (切り取りなど)
    //! @param  [in] shadow   true で、文字の前に影を描画する
    //! @return 描画の HRESULT。Init の前は E_FAIL
    HRESULT DrawString(
        const std::string& textUtf8,
        D2D1_RECT_F rect,
        D2D1_DRAW_TEXT_OPTIONS options = D2D1_DRAW_TEXT_OPTIONS_NONE,
        bool shadow = false);

    //  文字列を先頭から1文字ずつ表示を増やしながら描画し、範囲ごとにフォントと色を変える
    //! @param  [in] text        描画する文字列の全体
    //! @param  [in] pos         描画する位置 (DIP)。レンダーターゲットの左上が原点
    //! @param  [in] shadow      true で、文字の前に影を描画する
    //! @param  [in] styles      範囲ごとのフォントと色
    //! @param  [in] delayTime   1文字を表示するまでの時間 (秒)。0 以下で全体を一度に表示する
    //! @param  [in] elapsedTime 前回の呼び出しからの経過時間 (秒)。ResetText までの合計から表示する文字数が計算される
    //! @param  [in] options     描画の指定 (切り取りなど)
    //! @return 描画の HRESULT。Init の前は E_FAIL
    HRESULT DrawStringPartial(
        const std::wstring& text,
        DirectX::SimpleMath::Vector2 pos,
        bool shadow = false,
        const std::vector<PartialStyle>& styles = {},
        float delayTime = 0.2f,
        float elapsedTime = 0.1f,
        D2D1_DRAW_TEXT_OPTIONS options = D2D1_DRAW_TEXT_OPTIONS_NONE);

    //!@}
    //--------------------------------------------------------------
    //! @name フォントの読み込み
    //--------------------------------------------------------------
    //!@{

    //  RebuildFontCollection を呼び出す
    //! @return 読み込みの HRESULT
    HRESULT FontLoader();

    //  同梱フォントと追加フォントのファイルからフォントコレクションを作り直し、ファミリー名の一覧を更新する
    //! @return 読み込みの HRESULT。ファイルが1つでも見つからない場合は失敗を返す
    HRESULT RebuildFontCollection();

    //!@}
    //--------------------------------------------------------------
    //! @name 取得
    //--------------------------------------------------------------
    //!@{

    //  ファミリー名の一覧から、番号に対応する名前を返す
    //! @param  [in] index 一覧の番号。範囲外の場合は先頭の名前を返す
    //! @return ファミリー名。一覧が空の場合は空の文字列
    std::wstring GetFontName(int index) const;
    int          GetFontNameNum() const;
    const std::vector<std::wstring>& GetFontNames() const { return m_fontNames; }

    //  フォントコレクションの各ファミリーについて、指定のロケールの名前で一覧を作り直す
    //! @param  [in] customFontCollection 対象のフォントコレクション
    //! @param  [in] locale               名前のロケール。無い場合は ja-jp、en-us、先頭の名前の順に選ぶ
    //! @retval S_FALSE 名前が1つも得られなかった
    HRESULT GetFontFamilyName(
        IDWriteFontCollection* customFontCollection,
        std::wstring locale = L"ja-jp");

    //  フォントコレクションの各ファミリーについて、全ロケールの名前で一覧を作り直す
    //! @param  [in] customFontCollection 対象のフォントコレクション
    //! @retval S_FALSE 名前が1つも得られなかった
    HRESULT GetAllFontFamilyName(IDWriteFontCollection* customFontCollection);

    //!@}
    //--------------------------------------------------------------
    //! @name フォントと文字列の操作
    //--------------------------------------------------------------
    //!@{

    //  フォントファイルの参照を作り、ファイルが存在して読み込めることを確かめる
    //! @param  [in] fontPaths フォントのファイルの一覧
    //! @return 1つでも見つからないか読み込めない場合は失敗を返し、標準エラー出力へパスを書き出す
    HRESULT LoadFontFiles(const std::vector<std::wstring>& fontPaths);

    //  前回のテキストレイアウトと、DrawStringPartial の経過時間の合計を破棄する
    void ResetText();

    //  改行の代わりに使う文字を指定する。文字列の中のこの文字は描画の前に改行に置き換えられる
    //! @param [in] marker 改行の代わりにする文字
    void SetLineBreakMarker(wchar_t marker) { m_lineBreakMarker = marker; ResetText(); }

    //  テキストレイアウトの一部の範囲のフォントを変える
    //! @param  [in] textLayout 対象のテキストレイアウト
    //! @param  [in] fontName   範囲に使うフォント
    //! @param  [in] startChar  範囲の先頭の文字の位置
    //! @param  [in] length     範囲の文字の数
    //! @return 変更の HRESULT。フォントが見つからない場合は E_FAIL
    HRESULT ChangeTextFont(
        IDWriteTextLayout* textLayout,
        FontList::FontName fontName,
        UINT32 startChar,
        UINT32 length);

    //  フォントのファイルを追加し、フォントコレクションを作り直す
    //! @param  [in] fontPath 追加するフォントのファイルのパス
    //! @retval -1   ファイルが無い、または読み込めなかった。追加は取り消される
    //! @detail 追加済みのパスの場合は作り直さず、一覧での番号を返します。
    int     AddFont(const std::wstring& fontPath);

    //  ファミリー名でフォントを指定して設定を置き換える
    //! @param  [in] familyName フォントのファミリー名。追加したフォントに無い場合はシステムのフォントから探す
    //! @param  [in] setting    フォントと色の設定。setting.font は使わない
    void    SetFontByName(const std::wstring& familyName, FontData setting);

    //!@}

    //! 同梱フォントと追加フォントのフォントコレクション。既存の呼び出し側との互換性のため公開メンバーにしている
    Microsoft::WRL::ComPtr<IDWriteFontCollection> fontCollection = nullptr;

private:
    //  m_setting からテキストフォーマットとブラシを作り直す。フォントが使えない場合は Yu Gothic UI にする
    //! @return 作成の HRESULT
    HRESULT CreateTextFormat();

    //  m_setting の色から文字と影のブラシを作り直す
    //! @return 作成の HRESULT
    HRESULT CreateBrushes();

    //  前回と違う文字列の場合だけテキストレイアウトを作り直す
    //! @param  [in] text 描画する文字列
    //! @return 作成の HRESULT
    HRESULT CreateTextLayoutIfNeeded(const std::wstring& text);

    //  今のテキストレイアウトを描画する
    //! @param  [in] pos     描画する位置 (DIP)
    //! @param  [in] options 描画の指定
    //! @param  [in] shadow  true で、文字の前に影を描画する
    //! @return EndDraw の HRESULT
    HRESULT DrawCurrentTextLayout(D2D1_POINT_2F pos, D2D1_DRAW_TEXT_OPTIONS options, bool shadow);

    //  改行の代わりの文字を改行に置き換える
    //! @param  [in] text 置き換える前の文字列
    //! @return 置き換えた文字列
    std::wstring NormalizeText(std::wstring text) const;

    //  フォントの種類からファミリー名を求める
    //! @param  [in] fontName フォントの種類
    //! @return ファミリー名。一覧の範囲外の場合は先頭の名前、一覧が空の場合は Yu Gothic UI
    std::wstring ResolveFontFamilyName(FontList::FontName fontName) const;

    //  UTF-8 としてワイド文字列へ変換し、変換できない場合は ANSI コードページの文字列として変換する
    //! @param  [in] text 変換する文字列
    //! @return 変換した文字列
    std::wstring Utf8OrAcpToWide(std::string_view text) const;

    //  フォントコレクションの各ファミリーの名前でファミリー名の一覧を作り直す
    //! @param  [in] collection        対象のフォントコレクション
    //! @param  [in] locale            allLocalizedNames が false のときに選ぶ名前のロケール
    //! @param  [in] allLocalizedNames true で全ロケールの名前を一覧に入れる
    //! @retval S_FALSE 名前が1つも得られなかった
    HRESULT      RefreshFontNames(IDWriteFontCollection* collection, const std::wstring& locale, bool allLocalizedNames);

private:
    //--------------------------------------------------------------
    //! @name Direct2D と DirectWrite のリソース
    //--------------------------------------------------------------
    //!@{

    Microsoft::WRL::ComPtr<ID2D1Factory>          m_d2dFactory;
    Microsoft::WRL::ComPtr<ID2D1RenderTarget>     m_renderTarget;      //!< バックバッファへ描画するレンダーターゲット
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush>  m_textBrush;
    Microsoft::WRL::ComPtr<ID2D1SolidColorBrush>  m_shadowBrush;
    Microsoft::WRL::ComPtr<IDWriteFactory>        m_dwriteFactory;
    Microsoft::WRL::ComPtr<IDWriteTextFormat>     m_textFormat;
    Microsoft::WRL::ComPtr<IDWriteTextLayout>     m_textLayout;        //!< m_currentText のテキストレイアウト
    Microsoft::WRL::ComPtr<IDXGISurface>          m_backBuffer;
    Microsoft::WRL::ComPtr<CustomFontCollectionLoader> m_fontCollectionLoader;

    //!@}
    //--------------------------------------------------------------
    //! @name フォントの状態
    //--------------------------------------------------------------
    //!@{

    FontData m_setting;
    std::vector<std::wstring> m_fontNames;                                 //!< フォントコレクションのファミリー名の一覧
    std::vector<Microsoft::WRL::ComPtr<IDWriteFontFile>> m_fontFiles;      //!< LoadFontFiles で確かめたフォントファイルの参照

    //!@}
    //--------------------------------------------------------------
    //! @name 文字列の描画の状態
    //--------------------------------------------------------------
    //!@{

    std::wstring m_currentText;                     //!< m_textLayout を作った文字列。同じ文字列ならテキストレイアウトを作り直さない
    float        m_totalTime = 0.0f;                //!< DrawStringPartial の経過時間の合計 (秒)
    wchar_t      m_lineBreakMarker = L'ワ';         //!< 改行の代わりに使う文字
    bool         m_loaderRegistered = false;        //!< フォントローダーを DirectWrite に登録済みか
    UINT32       m_collectionKey = 0x44465731;      //!< フォントコレクションを識別するキー。文字コードで 'DFW1'

    //!@}
};

//============================================================================
//! カスタムフォントコレクションのフォントファイルを、パスの一覧から順に返す列挙子
//! @detail 参照カウントは 1 から始まり、0 になったときに自身を破棄します。
//============================================================================
class CustomFontFileEnumerator final : public IDWriteFontFileEnumerator
{
public:
    //  列挙するフォントファイルのパスを受け取る
    //! @param [in] factory       フォントファイルの参照を作るファクトリー
    //! @param [in] fontFilePaths 列挙するフォントのファイルの一覧
    CustomFontFileEnumerator(
        IDWriteFactory* factory,
        std::vector<std::wstring> fontFilePaths);

    //--------------------------------------------------------------
    //! @name 列挙子の IUnknown の継承関数
    //--------------------------------------------------------------
    //!@{

    IFACEMETHODIMP QueryInterface(REFIID iid, void** ppvObject) override;
    IFACEMETHODIMP_(ULONG) AddRef() override;
    IFACEMETHODIMP_(ULONG) Release() override;

    //!@}
    //--------------------------------------------------------------
    //! @name IDWriteFontFileEnumerator の継承関数
    //--------------------------------------------------------------
    //!@{

    //  次のファイルへ進む
    //! @param  [out] hasCurrentFile 進んだ先にファイルがあれば TRUE
    //! @return hasCurrentFile が nullptr の場合は E_POINTER
    IFACEMETHODIMP MoveNext(BOOL* hasCurrentFile) noexcept override;

    //  今のファイルの参照を作る
    //! @param  [out] fontFile 作ったフォントファイルの参照
    //! @return MoveNext の前や最後のファイルの後は E_FAIL
    IFACEMETHODIMP GetCurrentFontFile(IDWriteFontFile** fontFile) noexcept override;

    //!@}

private:
    volatile LONG m_refCount = 1;
    Microsoft::WRL::ComPtr<IDWriteFactory> m_factory;
    std::vector<std::wstring> m_fontFilePaths;
    int m_currentFileIndex = -1;    //!< 今のファイルの番号。最初の MoveNext で 0 になる
};

//============================================================================
//! 同梱フォントのファイルからカスタムフォントコレクションを作るローダー
//! @detail 参照カウントは 1 から始まり、0 になったときに自身を破棄します。
//============================================================================
class CustomFontCollectionLoader final : public IDWriteFontCollectionLoader
{
public:
    CustomFontCollectionLoader() = default;

    //  次に作る列挙子へ渡すフォントのファイルの一覧を置き換える
    //! @param [in] paths フォントのファイルの一覧
    void SetFontFilePaths(std::vector<std::wstring> paths)
    {
        m_fontFilePaths = std::move(paths);
    }

    //--------------------------------------------------------------
    //! @name ローダーの IUnknown の継承関数
    //--------------------------------------------------------------
    //!@{

    IFACEMETHODIMP QueryInterface(REFIID iid, void** ppvObject) override;
    IFACEMETHODIMP_(ULONG) AddRef() override;
    IFACEMETHODIMP_(ULONG) Release() override;

    //!@}
    //--------------------------------------------------------------
    //! @name IDWriteFontCollectionLoader の継承関数
    //--------------------------------------------------------------
    //!@{

    //  SetFontFilePaths で受け取った一覧を列挙する列挙子を作る
    //! @param  [in]  factory            フォントファイルの参照を作るファクトリー
    //! @param  [in]  collectionKey      (未使用) キーによらず同じ一覧を列挙する
    //! @param  [in]  collectionKeySize  (未使用) キーによらず同じ一覧を列挙する
    //! @param  [out] fontFileEnumerator 作った列挙子
    //! @return 作成の HRESULT
    IFACEMETHODIMP CreateEnumeratorFromKey(
        IDWriteFactory* factory,
        void const* collectionKey,
        UINT32 collectionKeySize,
        IDWriteFontFileEnumerator** fontFileEnumerator) noexcept override;

    //!@}

private:
    volatile LONG m_refCount = 1;
    std::vector<std::wstring> m_fontFilePaths;
};
