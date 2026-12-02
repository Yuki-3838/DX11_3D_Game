//----------------------------------------------------------------------------
//! @file   DirectWrite.cpp
//! @brief  Direct2D と DirectWrite でバックバッファへ文字列を描画するクラスと、同梱フォントの読み込み
//! @detail フォントが見つからない場合や読み込めない場合は、Windows に標準で入っている Yu Gothic UI で描画します。
//----------------------------------------------------------------------------
#include "DirectWrite.h"

#include <cassert>
#include <cstdio>
#include <new>
#include <limits>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")

using Microsoft::WRL::ComPtr;

namespace
{

    //----------------------------------------------------------------------------
    //! ComPtr が持つインターフェースを解放する
    //! @param [in] ptr 解放する ComPtr
    //----------------------------------------------------------------------------
    template<class T>
    void SafeReset(ComPtr<T>& ptr)
    {
        ptr.Reset();
    }

    //----------------------------------------------------------------------------
    //! ポインターが nullptr かどうかを HRESULT で返す
    //! @param  [in] p 調べるポインター
    //! @retval S_OK      nullptr ではない
    //! @retval E_POINTER nullptr
    //----------------------------------------------------------------------------
    HRESULT HrIfNull(const void* p)
    {
        return p ? S_OK : E_POINTER;
    }

    //----------------------------------------------------------------------------
    //! 指定のコードページのマルチバイト文字列をワイド文字列へ変換する
    //! @param  [in] codePage 変換元のコードページ (CP_UTF8 など)
    //! @param  [in] flags    MultiByteToWideChar へ渡す指定
    //! @param  [in] text     変換する文字列
    //! @return 変換した文字列。変換できない場合は空の文字列
    //----------------------------------------------------------------------------
    std::wstring MultiByteToWide(UINT codePage, DWORD flags, std::string_view text)
    {
        if (text.empty()) { return {}; }

        // MultiByteToWideChar の長さの引数は int のため、int に収まらない長さは変換しない
        if (text.size() > static_cast<size_t>(std::numeric_limits<int>::max()))
        {
            return {};
        }

        // 1回目の呼び出しで変換後の文字数を求め、2回目で確保した領域へ変換する
        const int srcLen = static_cast<int>(text.size());
        const int len = MultiByteToWideChar(
            codePage,
            flags,
            text.data(),
            srcLen,
            nullptr,
            0);

        if (len <= 0) { return {}; }

        std::wstring result(static_cast<size_t>(len), L'\0');
        const int converted = MultiByteToWideChar(
            codePage,
            flags,
            text.data(),
            srcLen,
            result.data(),
            len);

        if (converted <= 0) { return {}; }
        return result;
    }

    //----------------------------------------------------------------------------
    //! パスにファイルがあるかを調べる。フォルダーはファイルとして扱わない
    //! @param  [in] path 調べるパス
    //! @retval true  ファイルがある
    //! @retval false 無い、またはフォルダー
    //----------------------------------------------------------------------------
    bool FileExists(const std::wstring& path)
    {
        const DWORD attr = GetFileAttributesW(path.c_str());
        return attr != INVALID_FILE_ATTRIBUTES &&
               (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
    }
}    // namespace

//----------------------------------------------------------------------------
//! 列挙するフォントファイルのパスを受け取る
//----------------------------------------------------------------------------
CustomFontFileEnumerator::CustomFontFileEnumerator(
    IDWriteFactory* factory,
    std::vector<std::wstring> fontFilePaths)
    : m_factory(factory)
    , m_fontFilePaths(std::move(fontFilePaths))
{
}

//----------------------------------------------------------------------------
//! IUnknown と IDWriteFontFileEnumerator のインターフェースを返す
//----------------------------------------------------------------------------
HRESULT CustomFontFileEnumerator::QueryInterface(REFIID iid, void** ppvObject)
{
    if (!ppvObject) { return E_POINTER; }

    if (iid == __uuidof(IUnknown) || iid == __uuidof(IDWriteFontFileEnumerator))
    {
        *ppvObject = static_cast<IDWriteFontFileEnumerator*>(this);
        AddRef();
        return S_OK;
    }

    *ppvObject = nullptr;
    return E_NOINTERFACE;
}

//----------------------------------------------------------------------------
//! 参照カウントを1つ増やす
//----------------------------------------------------------------------------
ULONG CustomFontFileEnumerator::AddRef()
{
    return static_cast<ULONG>(InterlockedIncrement(&m_refCount));
}

//----------------------------------------------------------------------------
//! 参照カウントを1つ減らし、0 になったら自身を破棄する
//----------------------------------------------------------------------------
ULONG CustomFontFileEnumerator::Release()
{
    const ULONG count = static_cast<ULONG>(InterlockedDecrement(&m_refCount));
    if (count == 0) { delete this; }
    return count;
}

//----------------------------------------------------------------------------
//! 次のファイルへ進む
//----------------------------------------------------------------------------
HRESULT CustomFontFileEnumerator::MoveNext(BOOL* hasCurrentFile) noexcept
{
    if (!hasCurrentFile) { return E_POINTER; }

    ++m_currentFileIndex;
    *hasCurrentFile =
        (m_currentFileIndex >= 0 &&
         m_currentFileIndex < static_cast<int>(m_fontFilePaths.size()))
        ? TRUE
        : FALSE;

    return S_OK;
}

//----------------------------------------------------------------------------
//! 今のファイルの参照を作る
//----------------------------------------------------------------------------
HRESULT CustomFontFileEnumerator::GetCurrentFontFile(IDWriteFontFile** fontFile) noexcept
{
    if (!fontFile) { return E_POINTER; }
    *fontFile = nullptr;

    if (!m_factory) { return E_FAIL; }
    if (m_currentFileIndex < 0 ||
        m_currentFileIndex >= static_cast<int>(m_fontFilePaths.size()))
    {
        return E_FAIL;
    }

    return m_factory->CreateFontFileReference(
        m_fontFilePaths[static_cast<size_t>(m_currentFileIndex)].c_str(),
        nullptr,
        fontFile);
}

//----------------------------------------------------------------------------
//! IUnknown と IDWriteFontCollectionLoader のインターフェースを返す
//----------------------------------------------------------------------------
HRESULT CustomFontCollectionLoader::QueryInterface(REFIID iid, void** ppvObject)
{
    if (!ppvObject) { return E_POINTER; }

    if (iid == __uuidof(IUnknown) || iid == __uuidof(IDWriteFontCollectionLoader))
    {
        *ppvObject = static_cast<IDWriteFontCollectionLoader*>(this);
        AddRef();
        return S_OK;
    }

    *ppvObject = nullptr;
    return E_NOINTERFACE;
}

//----------------------------------------------------------------------------
//! 参照カウントを1つ増やす
//----------------------------------------------------------------------------
ULONG CustomFontCollectionLoader::AddRef()
{
    return static_cast<ULONG>(InterlockedIncrement(&m_refCount));
}

//----------------------------------------------------------------------------
//! 参照カウントを1つ減らし、0 になったら自身を破棄する
//----------------------------------------------------------------------------
ULONG CustomFontCollectionLoader::Release()
{
    const ULONG count = static_cast<ULONG>(InterlockedDecrement(&m_refCount));
    if (count == 0) { delete this; }
    return count;
}

//----------------------------------------------------------------------------
//! SetFontFilePaths で受け取った一覧を列挙する列挙子を作る
//----------------------------------------------------------------------------
HRESULT CustomFontCollectionLoader::CreateEnumeratorFromKey(
    IDWriteFactory* factory,
    void const* /*collectionKey*/,
    UINT32 /*collectionKeySize*/,
    IDWriteFontFileEnumerator** fontFileEnumerator) noexcept
{
    if (!factory || !fontFileEnumerator) { return E_POINTER; }
    *fontFileEnumerator = nullptr;

    auto* enumerator = new (std::nothrow) CustomFontFileEnumerator(
        factory,
        m_fontFilePaths);

    if (!enumerator) { return E_OUTOFMEMORY; }

    *fontFileEnumerator = enumerator;
    return S_OK;
}

//----------------------------------------------------------------------------
//! Shutdown を呼び出してリソースを解放する
//----------------------------------------------------------------------------
DirectWrite::~DirectWrite()
{
    Shutdown();
}

//----------------------------------------------------------------------------
//! フォントローダーの登録を解除し、全リソースを解放する。何度呼び出してもよい
//----------------------------------------------------------------------------
void DirectWrite::Shutdown()
{
    if (m_loaderRegistered && m_dwriteFactory && m_fontCollectionLoader)
    {
        m_dwriteFactory->UnregisterFontCollectionLoader(m_fontCollectionLoader.Get());
    }

    m_loaderRegistered = false;

    m_fontFiles.clear();
    m_fontNames.clear();
    m_currentText.clear();
    m_totalTime = 0.0f;

    fontCollection.Reset();
    m_textLayout.Reset();
    m_textFormat.Reset();
    m_textBrush.Reset();
    m_shadowBrush.Reset();
    m_fontCollectionLoader.Reset();
    m_dwriteFactory.Reset();
    m_renderTarget.Reset();
    m_backBuffer.Reset();
    m_d2dFactory.Reset();
}

//----------------------------------------------------------------------------
//! スワップチェーンのバックバッファへ描画する Direct2D のレンダーターゲットを作り、同梱フォントを読み込む
//----------------------------------------------------------------------------
HRESULT DirectWrite::Init(IDXGISwapChain* swapChain)
{
    if (!swapChain) { return E_POINTER; }

    Shutdown();

    HRESULT hr = swapChain->GetBuffer(0, IID_PPV_ARGS(m_backBuffer.GetAddressOf()));
    if (FAILED(hr)) { return hr; }

    hr = D2D1CreateFactory(
        D2D1_FACTORY_TYPE_SINGLE_THREADED,
        m_d2dFactory.GetAddressOf());
    if (FAILED(hr)) { return hr; }

    const D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_PREMULTIPLIED));

    hr = m_d2dFactory->CreateDxgiSurfaceRenderTarget(
        m_backBuffer.Get(),
        &props,
        m_renderTarget.GetAddressOf());
    if (FAILED(hr)) { return hr; }

    m_renderTarget->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_CLEARTYPE);

    hr = DWriteCreateFactory(
        DWRITE_FACTORY_TYPE_SHARED,
        __uuidof(IDWriteFactory),
        reinterpret_cast<IUnknown**>(m_dwriteFactory.GetAddressOf()));
    if (FAILED(hr)) { return hr; }

    m_fontCollectionLoader.Attach(new (std::nothrow) CustomFontCollectionLoader());
    if (!m_fontCollectionLoader) { return E_OUTOFMEMORY; }

    hr = m_dwriteFactory->RegisterFontCollectionLoader(m_fontCollectionLoader.Get());
    if (FAILED(hr)) { return hr; }
    m_loaderRegistered = true;

    hr = FontLoader();
    if (FAILED(hr)) { return hr; }

    return CreateTextFormat();
}

//----------------------------------------------------------------------------
//! フォントと色の設定を置き換え、テキストフォーマットとブラシを作り直す
//----------------------------------------------------------------------------
void DirectWrite::SetFont(FontData setting)
{
    m_setting = std::move(setting);

    const HRESULT hr = CreateTextFormat();
    assert(SUCCEEDED(hr) && "DirectWrite::SetFont failed.");
}

//----------------------------------------------------------------------------
//! FontData の各項目を引数で指定して SetFont を呼び出す
//----------------------------------------------------------------------------
void DirectWrite::SetFonts(
    FontList::FontName fontName,
    DWRITE_FONT_WEIGHT fontWeight,
    DWRITE_FONT_STYLE fontStyle,
    DWRITE_FONT_STRETCH fontStretch,
    FLOAT fontSize,
    std::wstring localeName,
    DWRITE_TEXT_ALIGNMENT textAlignment,
    D2D1_COLOR_F color,
    D2D1_COLOR_F shadowColor,
    D2D1_POINT_2F shadowOffset)
{
    FontData setting;
    setting.font = fontName;
    setting.fontWeight = fontWeight;
    setting.fontStyle = fontStyle;
    setting.fontStretch = fontStretch;
    setting.fontSize = fontSize;
    setting.localeName = std::move(localeName);
    setting.textAlignment = textAlignment;
    setting.Color = color;
    setting.shadowColor = shadowColor;
    setting.shadowOffset = shadowOffset;

    SetFont(setting);
}

//----------------------------------------------------------------------------
//! m_setting からテキストフォーマットとブラシを作り直す。フォントが使えない場合は Yu Gothic UI にする
//----------------------------------------------------------------------------
HRESULT DirectWrite::CreateTextFormat()
{
    if (!m_dwriteFactory || !m_renderTarget) { return E_FAIL; }

    m_textFormat.Reset();
    m_textLayout.Reset();
    m_currentText.clear();

    std::wstring familyName = ResolveFontFamilyName(m_setting.font);
    IDWriteFontCollection* collection = fontCollection.Get();

    if (familyName.empty())
    {
        familyName = L"Yu Gothic UI";
        collection = nullptr;
    }

    HRESULT hr = m_dwriteFactory->CreateTextFormat(
        familyName.c_str(),
        collection,
        m_setting.fontWeight,
        m_setting.fontStyle,
        m_setting.fontStretch,
        m_setting.fontSize,
        m_setting.localeName.c_str(),
        m_textFormat.GetAddressOf());
    if (FAILED(hr))
    {
        // 指定のフォントが使えない場合は、Windows に標準で入っている Yu Gothic UI に切り替える
        hr = m_dwriteFactory->CreateTextFormat(
            L"Yu Gothic UI",
            nullptr,
            m_setting.fontWeight,
            m_setting.fontStyle,
            m_setting.fontStretch,
            m_setting.fontSize,
            m_setting.localeName.c_str(),
            m_textFormat.GetAddressOf());
        if (FAILED(hr)) { return hr; }
    }

    hr = m_textFormat->SetTextAlignment(m_setting.textAlignment);
    if (FAILED(hr)) { return hr; }

    return CreateBrushes();
}

//----------------------------------------------------------------------------
//! m_setting の色から文字と影のブラシを作り直す
//----------------------------------------------------------------------------
HRESULT DirectWrite::CreateBrushes()
{
    if (!m_renderTarget) { return E_FAIL; }

    m_textBrush.Reset();
    m_shadowBrush.Reset();

    HRESULT hr = m_renderTarget->CreateSolidColorBrush(
        m_setting.Color,
        m_textBrush.GetAddressOf());
    if (FAILED(hr)) { return hr; }

    return m_renderTarget->CreateSolidColorBrush(
        m_setting.shadowColor,
        m_shadowBrush.GetAddressOf());
}

//----------------------------------------------------------------------------
//! 文字列を、左上を pos として描画する
//----------------------------------------------------------------------------
HRESULT DirectWrite::DrawString(
    const std::wstring& text,
    DirectX::SimpleMath::Vector2 pos,
    D2D1_DRAW_TEXT_OPTIONS options,
    bool shadow)
{
    if (!m_renderTarget || !m_dwriteFactory || !m_textFormat) { return E_FAIL; }

    const std::wstring normalized = NormalizeText(text);

    HRESULT hr = CreateTextLayoutIfNeeded(normalized);
    if (FAILED(hr)) { return hr; }

    return DrawCurrentTextLayout(
        D2D1::Point2F(pos.x, pos.y),
        options,
        shadow);
}

//----------------------------------------------------------------------------
//! UTF-8 の文字列を、指定の矩形の中に描画する
//----------------------------------------------------------------------------
HRESULT DirectWrite::DrawString(
    const std::string& textUtf8,
    D2D1_RECT_F rect,
    D2D1_DRAW_TEXT_OPTIONS options,
    bool shadow)
{
    if (!m_renderTarget || !m_textFormat || !m_textBrush) { return E_FAIL; }

    const std::wstring text = NormalizeText(Utf8OrAcpToWide(textUtf8));

    m_renderTarget->BeginDraw();

    if (shadow && m_shadowBrush)
    {
        const D2D1_RECT_F shadowRect = D2D1::RectF(
            rect.left + m_setting.shadowOffset.x,
            rect.top + m_setting.shadowOffset.y,
            rect.right + m_setting.shadowOffset.x,
            rect.bottom + m_setting.shadowOffset.y);

        m_renderTarget->DrawTextW(
            text.c_str(),
            static_cast<UINT32>(text.size()),
            m_textFormat.Get(),
            shadowRect,
            m_shadowBrush.Get(),
            options);
    }

    m_renderTarget->DrawTextW(
        text.c_str(),
        static_cast<UINT32>(text.size()),
        m_textFormat.Get(),
        rect,
        m_textBrush.Get(),
        options);

    return m_renderTarget->EndDraw();
}

//----------------------------------------------------------------------------
//! 前回と違う文字列の場合だけテキストレイアウトを作り直す
//----------------------------------------------------------------------------
HRESULT DirectWrite::CreateTextLayoutIfNeeded(const std::wstring& text)
{
    if (!m_dwriteFactory || !m_textFormat || !m_renderTarget) { return E_FAIL; }

    if (m_textLayout && m_currentText == text) { return S_OK; }

    m_currentText = text;
    m_textLayout.Reset();

    const D2D1_SIZE_F targetSize = m_renderTarget->GetSize();

    return m_dwriteFactory->CreateTextLayout(
        text.c_str(),
        static_cast<UINT32>(text.size()),
        m_textFormat.Get(),
        targetSize.width,
        targetSize.height,
        m_textLayout.GetAddressOf());
}

//----------------------------------------------------------------------------
//! 今のテキストレイアウトを描画する
//----------------------------------------------------------------------------
HRESULT DirectWrite::DrawCurrentTextLayout(
    D2D1_POINT_2F pos,
    D2D1_DRAW_TEXT_OPTIONS options,
    bool shadow)
{
    if (!m_renderTarget || !m_textLayout || !m_textBrush) { return E_FAIL; }

    m_renderTarget->BeginDraw();

    if (shadow && m_shadowBrush)
    {
        m_renderTarget->DrawTextLayout(
            D2D1::Point2F(
                pos.x + m_setting.shadowOffset.x,
                pos.y + m_setting.shadowOffset.y),
            m_textLayout.Get(),
            m_shadowBrush.Get(),
            options);
    }

    m_renderTarget->DrawTextLayout(
        pos,
        m_textLayout.Get(),
        m_textBrush.Get(),
        options);

    return m_renderTarget->EndDraw();
}

//----------------------------------------------------------------------------
//! 文字列を先頭から1文字ずつ表示を増やしながら描画し、範囲ごとにフォントと色を変える
//----------------------------------------------------------------------------
HRESULT DirectWrite::DrawStringPartial(
    const std::wstring& text,
    DirectX::SimpleMath::Vector2 pos,
    bool shadow,
    const std::vector<PartialStyle>& styles,
    float delayTime,
    float elapsedTime,
    D2D1_DRAW_TEXT_OPTIONS options)
{
    if (!m_renderTarget || !m_dwriteFactory || !m_textFormat) { return E_FAIL; }

    const std::wstring normalized = NormalizeText(text);

    m_totalTime += elapsedTime;

    size_t displayCount = normalized.size();
    if (delayTime > 0.0f)
    {
        displayCount = static_cast<size_t>(m_totalTime / delayTime);
        displayCount = std::min(displayCount, normalized.size());
    }

    const std::wstring partialText = normalized.substr(0, displayCount);

    const bool needsNewLayout =
        !m_textLayout ||
        m_currentText != partialText ||
        !styles.empty(); // 範囲ごとの色のブラシはテキストレイアウトに設定されるため、styles がある場合は毎回作り直す

    if (needsNewLayout)
    {
        m_currentText = partialText;
        m_textLayout.Reset();

        const D2D1_SIZE_F targetSize = m_renderTarget->GetSize();
        HRESULT hr = m_dwriteFactory->CreateTextLayout(
            partialText.c_str(),
            static_cast<UINT32>(partialText.size()),
            m_textFormat.Get(),
            targetSize.width,
            targetSize.height,
            m_textLayout.GetAddressOf());
        if (FAILED(hr)) { return hr; }

        const UINT32 totalLen = static_cast<UINT32>(partialText.size());
        for (const PartialStyle& style : styles)
        {
            if (style.start >= totalLen || style.length == 0) { continue; }

            const UINT32 length = std::min<UINT32>(
                style.length,
                totalLen - style.start);

            const DWRITE_TEXT_RANGE range = { style.start, length };

            if (style.useFont)
            {
                const std::wstring familyName = ResolveFontFamilyName(style.font);
                if (!familyName.empty())
                {
                    hr = m_textLayout->SetFontFamilyName(familyName.c_str(), range);
                    if (FAILED(hr)) { return hr; }
                }
            }

            if (style.useColor)
            {
                ComPtr<ID2D1SolidColorBrush> brush;
                hr = m_renderTarget->CreateSolidColorBrush(style.color, brush.GetAddressOf());
                if (FAILED(hr)) { return hr; }

                hr = m_textLayout->SetDrawingEffect(brush.Get(), range);
                if (FAILED(hr)) { return hr; }
            }
        }
    }

    return DrawCurrentTextLayout(
        D2D1::Point2F(pos.x, pos.y),
        options,
        shadow);
}

//----------------------------------------------------------------------------
//! RebuildFontCollection を呼び出す
//----------------------------------------------------------------------------
HRESULT DirectWrite::FontLoader()
{
    return RebuildFontCollection();
}

//----------------------------------------------------------------------------
//! 同梱フォントと追加フォントのファイルからフォントコレクションを作り直し、ファミリー名の一覧を更新する
//----------------------------------------------------------------------------
HRESULT DirectWrite::RebuildFontCollection()
{
    if (!m_dwriteFactory || !m_fontCollectionLoader) { return E_FAIL; }

    const std::vector<std::wstring> paths = FontList::RebuildAllFontPaths();

    HRESULT hr = LoadFontFiles(paths);
    if (FAILED(hr)) { return hr; }

    m_fontCollectionLoader->SetFontFilePaths(paths);
    fontCollection.Reset();

    hr = m_dwriteFactory->CreateCustomFontCollection(
        m_fontCollectionLoader.Get(),
        &m_collectionKey,
        sizeof(m_collectionKey),
        fontCollection.GetAddressOf());
    if (FAILED(hr)) { return hr; }

    hr = RefreshFontNames(fontCollection.Get(), L"ja-jp", false);
    if (FAILED(hr)) { return hr; }

    ResetText();
    return S_OK;
}

//----------------------------------------------------------------------------
//! フォントファイルの参照を作り、ファイルが存在して読み込めることを確かめる
//----------------------------------------------------------------------------
HRESULT DirectWrite::LoadFontFiles(const std::vector<std::wstring>& fontPaths)
{
    if (!m_dwriteFactory) { return E_FAIL; }

    m_fontFiles.clear();
    m_fontFiles.reserve(fontPaths.size());

    for (const auto& path : fontPaths)
    {
        if (!FileExists(path))
        {
            std::fwprintf(stderr, L"Font file not found: %s\n", path.c_str());
            return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
        }

        ComPtr<IDWriteFontFile> fontFile;
        HRESULT hr = m_dwriteFactory->CreateFontFileReference(
            path.c_str(),
            nullptr,
            fontFile.GetAddressOf());
        if (FAILED(hr))
        {
            std::fwprintf(stderr, L"Failed to load font file: %s\n", path.c_str());
            return hr;
        }

        m_fontFiles.emplace_back(fontFile);
    }

    return S_OK;
}

//----------------------------------------------------------------------------
//! ファミリー名の一覧から、番号に対応する名前を返す
//----------------------------------------------------------------------------
std::wstring DirectWrite::GetFontName(int index) const
{
    if (m_fontNames.empty()) { return {}; }

    if (index < 0 || index >= static_cast<int>(m_fontNames.size()))
    {
        return m_fontNames.front();
    }

    return m_fontNames[static_cast<size_t>(index)];
}

//----------------------------------------------------------------------------
//! ファミリー名の一覧の数を返す
//----------------------------------------------------------------------------
int DirectWrite::GetFontNameNum() const
{
    return static_cast<int>(m_fontNames.size());
}

//----------------------------------------------------------------------------
//! フォントコレクションの各ファミリーについて、指定のロケールの名前で一覧を作り直す
//----------------------------------------------------------------------------
HRESULT DirectWrite::GetFontFamilyName(
    IDWriteFontCollection* customFontCollection,
    std::wstring locale)
{
    return RefreshFontNames(customFontCollection, locale, false);
}

//----------------------------------------------------------------------------
//! フォントコレクションの各ファミリーについて、全ロケールの名前で一覧を作り直す
//----------------------------------------------------------------------------
HRESULT DirectWrite::GetAllFontFamilyName(IDWriteFontCollection* customFontCollection)
{
    return RefreshFontNames(customFontCollection, L"ja-jp", true);
}

//----------------------------------------------------------------------------
//! フォントコレクションの各ファミリーの名前でファミリー名の一覧を作り直す
//----------------------------------------------------------------------------
HRESULT DirectWrite::RefreshFontNames(
    IDWriteFontCollection* collection,
    const std::wstring& locale,
    bool allLocalizedNames)
{
    if (!collection) { return E_POINTER; }

    m_fontNames.clear();

    const UINT32 familyCount = collection->GetFontFamilyCount();
    for (UINT32 i = 0; i < familyCount; ++i)
    {
        ComPtr<IDWriteFontFamily> fontFamily;
        HRESULT hr = collection->GetFontFamily(i, fontFamily.GetAddressOf());
        if (FAILED(hr)) { return hr; }

        ComPtr<IDWriteLocalizedStrings> familyNames;
        hr = fontFamily->GetFamilyNames(familyNames.GetAddressOf());
        if (FAILED(hr)) { return hr; }

        if (allLocalizedNames)
        {
            const UINT32 nameCount = familyNames->GetCount();
            for (UINT32 j = 0; j < nameCount; ++j)
            {
                UINT32 length = 0;
                hr = familyNames->GetStringLength(j, &length);
                if (FAILED(hr)) { return hr; }

                std::wstring name(length + 1, L'\0');
                hr = familyNames->GetString(j, name.data(), length + 1);
                if (FAILED(hr)) { return hr; }

                if (!name.empty() && name.back() == L'\0') { name.pop_back(); }
                if (std::find(m_fontNames.begin(), m_fontNames.end(), name) == m_fontNames.end())
                {
                    m_fontNames.emplace_back(std::move(name));
                }
            }
        }
        else
        {
            UINT32 index = 0;
            BOOL exists = FALSE;

            hr = familyNames->FindLocaleName(locale.c_str(), &index, &exists);
            if (FAILED(hr)) { return hr; }

            if (!exists)
            {
                hr = familyNames->FindLocaleName(L"ja-jp", &index, &exists);
                if (FAILED(hr)) { return hr; }
            }

            if (!exists)
            {
                hr = familyNames->FindLocaleName(L"en-us", &index, &exists);
                if (FAILED(hr)) { return hr; }
            }

            if (!exists) { index = 0; }

            UINT32 length = 0;
            hr = familyNames->GetStringLength(index, &length);
            if (FAILED(hr)) { return hr; }

            std::wstring name(length + 1, L'\0');
            hr = familyNames->GetString(index, name.data(), length + 1);
            if (FAILED(hr)) { return hr; }

            if (!name.empty() && name.back() == L'\0') { name.pop_back(); }
            if (std::find(m_fontNames.begin(), m_fontNames.end(), name) == m_fontNames.end())
            {
                m_fontNames.emplace_back(std::move(name));
            }
        }
    }

    return m_fontNames.empty() ? S_FALSE : S_OK;
}

//----------------------------------------------------------------------------
//! 前回のテキストレイアウトと、DrawStringPartial の経過時間の合計を破棄する
//----------------------------------------------------------------------------
void DirectWrite::ResetText()
{
    m_textLayout.Reset();
    m_currentText.clear();
    m_totalTime = 0.0f;
}

//----------------------------------------------------------------------------
//! テキストレイアウトの一部の範囲のフォントを変える
//----------------------------------------------------------------------------
HRESULT DirectWrite::ChangeTextFont(
    IDWriteTextLayout* textLayout,
    FontList::FontName fontName,
    UINT32 startChar,
    UINT32 length)
{
    if (!textLayout) { return E_POINTER; }

    const std::wstring familyName = ResolveFontFamilyName(fontName);
    if (familyName.empty()) { return E_FAIL; }

    const DWRITE_TEXT_RANGE range = { startChar, length };
    return textLayout->SetFontFamilyName(familyName.c_str(), range);
}

//----------------------------------------------------------------------------
//! フォントのファイルを追加し、フォントコレクションを作り直す
//----------------------------------------------------------------------------
int DirectWrite::AddFont(const std::wstring& fontPath)
{
    if (!FileExists(fontPath)) { return -1; }

    const auto& defaults = FontList::GetDefaultFontPaths();
    for (size_t i = 0; i < defaults.size(); ++i)
    {
        if (defaults[i] == fontPath) { return static_cast<int>(i); }
    }

    auto& runtime = FontList::GetRuntimeFontPaths();
    for (size_t i = 0; i < runtime.size(); ++i)
    {
        if (runtime[i] == fontPath)
        {
            return static_cast<int>(defaults.size() + i);
        }
    }

    runtime.emplace_back(fontPath);
    FontList::RebuildAllFontPaths();

    HRESULT hr = RebuildFontCollection();
    if (FAILED(hr))
    {
        runtime.pop_back();
        FontList::RebuildAllFontPaths();
        RebuildFontCollection();
        return -1;
    }

    return static_cast<int>(m_fontNames.size()) - 1;
}

//----------------------------------------------------------------------------
//! ファミリー名でフォントを指定して設定を置き換える
//----------------------------------------------------------------------------
void DirectWrite::SetFontByName(const std::wstring& familyName, FontData setting)
{
    m_setting = std::move(setting);

    if (!m_dwriteFactory || !m_renderTarget) { return; }

    m_textFormat.Reset();
    m_textLayout.Reset();
    m_currentText.clear();

    HRESULT hr = m_dwriteFactory->CreateTextFormat(
        familyName.c_str(),
        fontCollection.Get(),
        m_setting.fontWeight,
        m_setting.fontStyle,
        m_setting.fontStretch,
        m_setting.fontSize,
        m_setting.localeName.c_str(),
        m_textFormat.GetAddressOf());

    if (FAILED(hr))
    {
        hr = m_dwriteFactory->CreateTextFormat(
            familyName.c_str(),
            nullptr,
            m_setting.fontWeight,
            m_setting.fontStyle,
            m_setting.fontStretch,
            m_setting.fontSize,
            m_setting.localeName.c_str(),
            m_textFormat.GetAddressOf());
    }

    assert(SUCCEEDED(hr) && "DirectWrite::SetFontByName failed.");
    if (FAILED(hr)) { return; }

    m_textFormat->SetTextAlignment(m_setting.textAlignment);
    CreateBrushes();
}

//----------------------------------------------------------------------------
//! 改行の代わりの文字を改行に置き換える
//----------------------------------------------------------------------------
std::wstring DirectWrite::NormalizeText(std::wstring text) const
{
    for (wchar_t& ch : text)
    {
        if (ch == m_lineBreakMarker)
        {
            ch = L'\n';
        }
    }
    return text;
}

//----------------------------------------------------------------------------
//! フォントの種類からファミリー名を求める
//----------------------------------------------------------------------------
std::wstring DirectWrite::ResolveFontFamilyName(FontList::FontName fontName) const
{
    const int index = static_cast<int>(fontName);
    if (index >= 0 && index < static_cast<int>(m_fontNames.size()))
    {
        return m_fontNames[static_cast<size_t>(index)];
    }

    if (!m_fontNames.empty())
    {
        return m_fontNames.front();
    }

    return L"Yu Gothic UI";
}

//----------------------------------------------------------------------------
//! UTF-8 としてワイド文字列へ変換し、変換できない場合は ANSI コードページの文字列として変換する
//----------------------------------------------------------------------------
std::wstring DirectWrite::Utf8OrAcpToWide(std::string_view text) const
{
    std::wstring result = MultiByteToWide(CP_UTF8, MB_ERR_INVALID_CHARS, text);
    if (!result.empty() || text.empty())
    {
        return result;
    }

    return MultiByteToWide(CP_ACP, 0, text);
}
