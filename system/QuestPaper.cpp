//----------------------------------------------------------------------------
//! @file   QuestPaper.cpp
//! @brief  ギルドの依頼書・判・看板・板の画像の作成。紙と木はピクセルの計算で作り、文字と線は Direct2D で描く
//----------------------------------------------------------------------------
#include "QuestPaper.h"

#include "renderer.h"
#include "stb_image.h"

#include <algorithm>
#include <cmath>
#include <functional>

#include <d2d1.h>
#include <dwrite_3.h>

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")

namespace
{
    //--------------------------------------------------------------
    //! 文字の書体の種類
    //--------------------------------------------------------------
    enum class FontKind
    {
        Brush,    //!< 筆で書いた書体。依頼の対象名に使う
        Pen,      //!< ペンで書いた書体。依頼の内容と項目の内容に使う
        Serif,    //!< 太い明朝体。見出し、項目名、判に使う
        Heavy     //!< 同梱の Noto Sans JP の Black の太さ。看板に使う
    };

    //--------------------------------------------------------------
    //! Windows に入っている書体の候補。書体の名前と太さの組
    //--------------------------------------------------------------
    struct FontCandidate
    {
        const wchar_t* family;
        DWRITE_FONT_WEIGHT weight;
    };

    //============================================================================
    //! @name 書体の候補
    //! @detail 先頭から順に探し、最初に見つかった書体を使います。
    //!         HG 行書体は Microsoft Office に付属する書体のため、入っていない PC では
    //!         Windows 10 以降の日本語版に入っている UD デジタル教科書体と游明朝を使います。
    //============================================================================
    //!@{

    constexpr FontCandidate BRUSH_FONTS[] = {
        { L"HGGyoshotai", DWRITE_FONT_WEIGHT_NORMAL },
        { L"UD Digi Kyokasho N-B", DWRITE_FONT_WEIGHT_NORMAL },
        { L"UD Digi Kyokasho N", DWRITE_FONT_WEIGHT_BOLD },
        { L"Yu Mincho", DWRITE_FONT_WEIGHT_DEMI_BOLD },
    };
    constexpr FontCandidate PEN_FONTS[] = {
        { L"UD Digi Kyokasho N-R", DWRITE_FONT_WEIGHT_NORMAL },
        { L"UD Digi Kyokasho N", DWRITE_FONT_WEIGHT_NORMAL },
        { L"Yu Mincho", DWRITE_FONT_WEIGHT_NORMAL },
        { L"MS Mincho", DWRITE_FONT_WEIGHT_NORMAL },
    };
    constexpr FontCandidate SERIF_FONTS[] = {
        { L"Yu Mincho", DWRITE_FONT_WEIGHT_DEMI_BOLD },
        { L"BIZ UDMincho", DWRITE_FONT_WEIGHT_NORMAL },
        { L"MS Mincho", DWRITE_FONT_WEIGHT_NORMAL },
    };

    //! 看板に使う同梱のフォントのファイル
    constexpr const wchar_t* HEAVY_FONT_PATH = L"assets\\font\\NotoSansJP-Black.otf";

    //! どの候補も見つからない場合に使う書体
    constexpr const wchar_t* FALLBACK_FONT_FAMILY = L"Meiryo";

    //!@}

    //--------------------------------------------------------------
    //! 文字の描画に使う Direct2D と DirectWrite のオブジェクト
    //! @detail 最初の画像の作成のときに作り、Shutdown まで使い続けます。
    //--------------------------------------------------------------
    struct TextResources
    {
        ComPtr<ID2D1Factory> d2dFactory;
        ComPtr<IDWriteFactory5> writeFactory;
        ComPtr<IDWriteFontCollection> systemCollection;      //!< Windows に入っている書体の集まり
        ComPtr<IDWriteFontCollection1> heavyCollection;      //!< 同梱の Noto Sans JP。読めなかった場合は空
        std::wstring heavyFamily;                            //!< heavyCollection の書体の名前
        bool attempted = false;                              //!< 作成を一度試したか。失敗しても繰り返さない
    };

    //! 画像の作成で共有する、文字の描画のオブジェクト
    TextResources g_text;

    //============================================================================
    //! @name 模様の計算
    //============================================================================
    //!@{

    //----------------------------------------------------------------------------
    //! 整数の格子点から 0〜1 の擬似乱数を求める
    //! @param  [in] x    格子点の横の番号
    //! @param  [in] y    格子点の縦の番号
    //! @param  [in] seed 同じ格子点から別の値を作るための値
    //! @return 0〜1 の値。同じ引数からは同じ値を返す
    //----------------------------------------------------------------------------
    float Hash(int x, int y, uint32_t seed)
    {
        uint32_t value = static_cast<uint32_t>(x) * 374761393u + static_cast<uint32_t>(y) * 668265263u + seed * 2246822519u;
        value = (value ^ (value >> 13u)) * 1274126177u;
        value ^= value >> 16u;
        return static_cast<float>(value & 0xFFFFFFu) / 16777215.0f;
    }

    //----------------------------------------------------------------------------
    //! 格子点の擬似乱数を滑らかに補間した、連続した 0〜1 の値を求める
    //! @param  [in] x    横の位置。1 ごとに格子点がある
    //! @param  [in] y    縦の位置。1 ごとに格子点がある
    //! @param  [in] seed 模様を変えるための値
    //! @return 0〜1 の値
    //----------------------------------------------------------------------------
    float ValueNoise(float x, float y, uint32_t seed)
    {
        const float floorX = std::floor(x);
        const float floorY = std::floor(y);
        const int ix = static_cast<int>(floorX);
        const int iy = static_cast<int>(floorY);
        float fx = x - floorX;
        float fy = y - floorY;
        // 格子点の上で値の変化が急にならないよう、3次式で補間の割合を滑らかにする
        fx = fx * fx * (3.0f - 2.0f * fx);
        fy = fy * fy * (3.0f - 2.0f * fy);
        const float top = Hash(ix, iy, seed) + (Hash(ix + 1, iy, seed) - Hash(ix, iy, seed)) * fx;
        const float bottom = Hash(ix, iy + 1, seed) + (Hash(ix + 1, iy + 1, seed) - Hash(ix, iy + 1, seed)) * fx;
        return top + (bottom - top) * fy;
    }

    //----------------------------------------------------------------------------
    //! 細かさの違う ValueNoise を重ねた、0〜1 の値を求める
    //! @param  [in] x       横の位置
    //! @param  [in] y       縦の位置
    //! @param  [in] seed    模様を変えるための値
    //! @param  [in] octaves 重ねる枚数。1枚ごとに2倍の細かさと半分の強さにする
    //! @return おおよそ 0〜1 の値
    //----------------------------------------------------------------------------
    float Fbm(float x, float y, uint32_t seed, int octaves)
    {
        float sum = 0.0f;
        float amplitude = 0.5f;
        float total = 0.0f;
        for (int i = 0; i < octaves; ++i)
        {
            sum += ValueNoise(x, y, seed + static_cast<uint32_t>(i) * 101u) * amplitude;
            total += amplitude;
            x *= 2.03f;
            y *= 2.03f;
            amplitude *= 0.5f;
        }
        return sum / total;
    }

    //----------------------------------------------------------------------------
    //! 値の範囲を 0〜1 に変換し、両端の変化を滑らかにする
    //! @param  [in] edge0 0 にする値
    //! @param  [in] edge1 1 にする値
    //! @param  [in] value 変換する値
    //! @return 0〜1 の値
    //----------------------------------------------------------------------------
    float SmoothStep(float edge0, float edge1, float value)
    {
        const float t = std::clamp((value - edge0) / (edge1 - edge0), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    //!@}

    //--------------------------------------------------------------
    //! 乗算済みではないアルファの RGBA の画像。1ピクセルを 0〜1 の4つの値で持つ
    //--------------------------------------------------------------
    struct Canvas
    {
        int width = 0;
        int height = 0;
        std::vector<Color> pixels;    //!< 左上から右へ並べ、行ごとに下へ進む

        Canvas(int w, int h) : width(w), height(h), pixels(static_cast<size_t>(w) * h) {}

        Color& At(int x, int y) { return pixels[static_cast<size_t>(y) * width + x]; }
    };

    //----------------------------------------------------------------------------
    //! 写真の上端から指定の割合の帯を、画像の大きさへ縮めて描く
    //! @param  [in,out] canvas     描く先の画像
    //! @param  [in]     path       写真の画像ファイルのパス
    //! @param  [in]     bandHeight 使う帯の高さの、写真の高さに対する割合
    //! @param  [in]     tint       写真の色に掛ける色
    //! @retval true  描いた
    //! @retval false パスが空か、写真を読めなかった。canvas は変えない
    //! @detail 縮める向きの画素を平均して、細かい木目が縮めたときにざらつかないようにします。
    //----------------------------------------------------------------------------
    bool PaintPhoto(Canvas& canvas, const std::string& path, float bandHeight, const Color& tint)
    {
        if (path.empty())
            return false;
        int photoWidth = 0;
        int photoHeight = 0;
        int channels = 0;
        stbi_uc* photo = stbi_load(path.c_str(), &photoWidth, &photoHeight, &channels, 4);
        if (photo == nullptr)
            return false;
        const float stepX = static_cast<float>(photoWidth) / static_cast<float>(canvas.width);
        const float stepY = static_cast<float>(photoHeight) * bandHeight / static_cast<float>(canvas.height);
        const int samplesX = std::max(1, static_cast<int>(stepX));
        const int samplesY = std::max(1, static_cast<int>(stepY));
        for (int y = 0; y < canvas.height; ++y)
        {
            for (int x = 0; x < canvas.width; ++x)
            {
                float sum[3] = { 0.0f, 0.0f, 0.0f };
                for (int sy = 0; sy < samplesY; ++sy)
                {
                    const int py = std::min(photoHeight - 1, static_cast<int>(y * stepY) + sy);
                    for (int sx = 0; sx < samplesX; ++sx)
                    {
                        const int px = std::min(photoWidth - 1, static_cast<int>(x * stepX) + sx);
                        const stbi_uc* pixel = photo + (static_cast<size_t>(py) * photoWidth + px) * 4;
                        sum[0] += pixel[0];
                        sum[1] += pixel[1];
                        sum[2] += pixel[2];
                    }
                }
                const float scale = 1.0f / (255.0f * static_cast<float>(samplesX * samplesY));
                canvas.At(x, y) = Color(sum[0] * scale * tint.x, sum[1] * scale * tint.y, sum[2] * scale * tint.z, 1.0f);
            }
        }
        stbi_image_free(photo);
        return true;
    }

    //============================================================================
    //! @name 紙と木の模様
    //============================================================================
    //!@{

    //----------------------------------------------------------------------------
    //! 縁が破れて焼けた紙の模様を描く
    //! @param [in,out] canvas 描く先の画像
    //! @param [in]     seed   汚れと破れ方を変えるための値
    //! @detail 縁から少し内側を透明にし、境目の位置を模様でずらして破れた縁に見せます。
    //!         縁の近くと、ところどころの染みを茶色に暗くします。
    //----------------------------------------------------------------------------
    void PaintParchment(Canvas& canvas, uint32_t seed)
    {
        const Color light(0.93f, 0.86f, 0.70f, 1.0f);
        const Color dark(0.80f, 0.70f, 0.51f, 1.0f);
        const Color stain(0.58f, 0.42f, 0.24f, 1.0f);
        const Color burnt(0.36f, 0.22f, 0.11f, 1.0f);
        const float aspect = static_cast<float>(canvas.height) / static_cast<float>(canvas.width);
        for (int y = 0; y < canvas.height; ++y)
        {
            const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(canvas.height);
            for (int x = 0; x < canvas.width; ++x)
            {
                const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(canvas.width);
                // 紙のむら。大きな明暗に、細かい繊維の明暗を重ねる
                const float cloud = Fbm(u * 5.0f, v * 5.0f * aspect, seed, 4);
                const float fiber = ValueNoise(u * 140.0f, v * 9.0f * aspect, seed + 7u) - 0.5f;
                const float grain = Hash(x, y, seed + 13u) - 0.5f;
                Color color = Color::Lerp(light, dark, std::clamp(cloud * 1.3f - 0.15f, 0.0f, 1.0f));
                const float fine = fiber * 0.035f + grain * 0.03f;
                color = Color(color.x + fine, color.y + fine, color.z + fine, 1.0f);

                // ところどころに薄い染みを付ける
                const float blot = SmoothStep(0.60f, 0.78f, Fbm(u * 2.6f + 3.1f, v * 2.6f * aspect + 1.7f, seed + 29u, 3));
                color = Color::Lerp(color, stain, blot * 0.22f);

                // 紙の縁までの距離（幅を 1 とした長さ）
                const float edgeDistance = std::min({ u, 1.0f - u, v * aspect, (1.0f - v) * aspect });
                const float ragged = (Fbm(u * 26.0f, v * 26.0f * aspect, seed + 41u, 3) - 0.5f) * 0.03f;
                const float torn = edgeDistance - 0.016f + ragged;
                const float alpha = SmoothStep(0.0f, 0.004f, torn);
                // 縁に近いほど焼けた茶色にする
                const float scorch = 1.0f - SmoothStep(0.0f, 0.07f, torn + ragged * 0.8f);
                color = Color::Lerp(color, burnt, scorch * 0.65f);
                color.w = alpha;
                canvas.At(x, y) = color;
            }
        }
    }

    //----------------------------------------------------------------------------
    //! 横に並べた板の木目を描く
    //! @param [in,out] canvas     描く先の画像
    //! @param [in]     plankCount 縦に並べる板の枚数
    //! @param [in]     brightness 色に掛ける明るさ
    //! @param [in]     seed       板の色と木目を変えるための値
    //----------------------------------------------------------------------------
    void PaintWood(Canvas& canvas, int plankCount, float brightness, uint32_t seed)
    {
        const Color dark(0.20f, 0.12f, 0.075f, 1.0f);
        const Color light(0.42f, 0.27f, 0.16f, 1.0f);
        const float aspect = static_cast<float>(canvas.width) / static_cast<float>(canvas.height);
        for (int y = 0; y < canvas.height; ++y)
        {
            const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(canvas.height);
            const float plankPosition = v * static_cast<float>(plankCount);
            const int plank = std::min(static_cast<int>(plankPosition), plankCount - 1);
            const float inPlank = plankPosition - static_cast<float>(plank);
            // 板ごとに色と木目の位置を変える
            const float plankTone = Hash(plank, 0, seed) * 0.35f - 0.12f;
            const float plankOffset = Hash(plank, 1, seed) * 50.0f;
            for (int x = 0; x < canvas.width; ++x)
            {
                const float u = (static_cast<float>(x) + 0.5f) / static_cast<float>(canvas.width);
                // 木目の縞は板の長さの向きに伸ばす。縞の位置を模様でずらして曲がった木目にする
                const float warp = Fbm(u * aspect * 1.2f + plankOffset, inPlank * 1.5f, seed + 3u, 3) * 7.0f;
                const float rings = 0.5f + 0.5f * std::sin((inPlank * 9.0f + warp) * 6.2832f);
                const float streak = ValueNoise(u * aspect * 2.0f + plankOffset, v * 180.0f, seed + 5u);
                float tone = rings * 0.55f + streak * 0.45f + plankTone;
                Color color = Color::Lerp(dark, light, std::clamp(tone, 0.0f, 1.0f));

                // 板の継ぎ目を暗くする
                const float seam = 1.0f - SmoothStep(0.0f, 0.045f, std::min(inPlank, 1.0f - inPlank));
                color = Color::Lerp(color, Color(0.05f, 0.03f, 0.02f, 1.0f), seam * 0.85f);

                const float grain = (Hash(x, y, seed + 9u) - 0.5f) * 0.025f;
                color = Color((color.x + grain) * brightness, (color.y + grain) * brightness,
                    (color.z + grain) * brightness, 1.0f);
                canvas.At(x, y) = color;
            }
        }
    }

    //!@}
    //============================================================================
    //! @name Direct2D と DirectWrite の準備
    //============================================================================
    //!@{

    //----------------------------------------------------------------------------
    //! 1つのフォントのファイルから、そのフォントだけを持つフォントの集まりを作る
    //! @param  [in]  path       実行時の作業フォルダからの相対パス
    //! @param  [out] collection 作ったフォントの集まり
    //! @param  [out] family     フォントの書体の名前
    //! @retval true  作成に成功
    //! @retval false ファイルが無いか、フォントとして読めない
    //----------------------------------------------------------------------------
    bool LoadFontCollection(const wchar_t* path, ComPtr<IDWriteFontCollection1>& collection, std::wstring& family)
    {
        wchar_t fullPath[MAX_PATH]{};
        if (GetFullPathNameW(path, MAX_PATH, fullPath, nullptr) == 0)
            return false;
        if (GetFileAttributesW(fullPath) == INVALID_FILE_ATTRIBUTES)
            return false;

        ComPtr<IDWriteFontFile> file;
        if (FAILED(g_text.writeFactory->CreateFontFileReference(fullPath, nullptr, file.GetAddressOf())))
            return false;
        ComPtr<IDWriteFontSetBuilder1> builder;
        if (FAILED(g_text.writeFactory->CreateFontSetBuilder(builder.GetAddressOf())))
            return false;
        if (FAILED(builder->AddFontFile(file.Get())))
            return false;
        ComPtr<IDWriteFontSet> fontSet;
        if (FAILED(builder->CreateFontSet(fontSet.GetAddressOf())))
            return false;
        if (FAILED(g_text.writeFactory->CreateFontCollectionFromFontSet(fontSet.Get(), collection.GetAddressOf())))
            return false;

        // 書体の名前はファイルごとに違うため、集まりの最初の書体から英語の名前を読み出す
        ComPtr<IDWriteFontFamily> fontFamily;
        if (FAILED(collection->GetFontFamily(0, fontFamily.GetAddressOf())))
            return false;
        ComPtr<IDWriteLocalizedStrings> names;
        if (FAILED(fontFamily->GetFamilyNames(names.GetAddressOf())))
            return false;
        UINT32 index = 0;
        BOOL exists = FALSE;
        names->FindLocaleName(L"en-us", &index, &exists);
        if (!exists)
            index = 0;
        UINT32 length = 0;
        if (FAILED(names->GetStringLength(index, &length)))
            return false;
        family.resize(length + 1);
        if (FAILED(names->GetString(index, family.data(), length + 1)))
            return false;
        family.resize(length);
        return true;
    }

    //----------------------------------------------------------------------------
    //! Direct2D と DirectWrite のファクトリーと、同梱のフォントを用意する
    //! @retval true  ファクトリーを使える。フォントは読めなかった場合も Windows のフォントで代わりに書ける
    //! @retval false ファクトリーを作れない
    //----------------------------------------------------------------------------
    bool EnsureTextResources()
    {
        if (g_text.attempted)
            return g_text.d2dFactory && g_text.writeFactory;
        g_text.attempted = true;

        if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, g_text.d2dFactory.GetAddressOf())))
            return false;
        if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory5),
            reinterpret_cast<IUnknown**>(g_text.writeFactory.GetAddressOf()))))
        {
            g_text.d2dFactory.Reset();
            return false;
        }
        g_text.writeFactory->GetSystemFontCollection(g_text.systemCollection.GetAddressOf());
        if (!LoadFontCollection(HEAVY_FONT_PATH, g_text.heavyCollection, g_text.heavyFamily))
            g_text.heavyCollection.Reset();
        return true;
    }

    //----------------------------------------------------------------------------
    //! 書体の候補から、Windows に入っている最初の書体を選ぶ
    //! @param  [in]  candidates 書体の候補
    //! @param  [out] weight     選んだ書体の太さ
    //! @return 選んだ書体の名前。どの候補も無い場合は FALLBACK_FONT_FAMILY
    //----------------------------------------------------------------------------
    template <size_t N>
    const wchar_t* ChooseSystemFont(const FontCandidate (&candidates)[N], DWRITE_FONT_WEIGHT& weight)
    {
        for (const FontCandidate& candidate : candidates)
        {
            UINT32 index = 0;
            BOOL exists = FALSE;
            if (g_text.systemCollection &&
                SUCCEEDED(g_text.systemCollection->FindFamilyName(candidate.family, &index, &exists)) && exists)
            {
                weight = candidate.weight;
                return candidate.family;
            }
        }
        weight = DWRITE_FONT_WEIGHT_NORMAL;
        return FALLBACK_FONT_FAMILY;
    }

    //----------------------------------------------------------------------------
    //! 文字の書式を作る
    //! @param  [in] kind      書体の種類
    //! @param  [in] size      文字の大きさ（ピクセル）
    //! @param  [in] alignment 横の揃え方
    //! @return 作った書式。作れなかった場合は空
    //! @detail 段落は描画の範囲の縦の中央に置きます。範囲の幅に収まらない文字は折り返しません。
    //----------------------------------------------------------------------------
    ComPtr<IDWriteTextFormat> MakeFormat(FontKind kind, float size, DWRITE_TEXT_ALIGNMENT alignment)
    {
        IDWriteFontCollection* collection = nullptr;
        const wchar_t* family = FALLBACK_FONT_FAMILY;
        DWRITE_FONT_WEIGHT weight = DWRITE_FONT_WEIGHT_NORMAL;
        switch (kind)
        {
        case FontKind::Brush:
            family = ChooseSystemFont(BRUSH_FONTS, weight);
            break;
        case FontKind::Pen:
            family = ChooseSystemFont(PEN_FONTS, weight);
            break;
        case FontKind::Serif:
            family = ChooseSystemFont(SERIF_FONTS, weight);
            break;
        case FontKind::Heavy:
            weight = DWRITE_FONT_WEIGHT_BLACK;
            if (g_text.heavyCollection)
            {
                collection = g_text.heavyCollection.Get();
                family = g_text.heavyFamily.c_str();
            }
            break;
        }

        ComPtr<IDWriteTextFormat> format;
        if (FAILED(g_text.writeFactory->CreateTextFormat(family, collection, weight,
            DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"ja-jp", format.GetAddressOf())))
        {
            return nullptr;
        }
        format->SetTextAlignment(alignment);
        format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        return format;
    }

    //!@}
    //============================================================================
    //! @name 文字と線の描画
    //============================================================================
    //!@{

    //----------------------------------------------------------------------------
    //! インクで書いた文字を描く
    //! @param [in] target 描画先
    //! @param [in] format 文字の書式
    //! @param [in] text   書く文字
    //! @param [in] rect   文字を置く範囲（ピクセル）
    //! @param [in] ink    インクの色
    //! @param [in] brush  色を変えて使い回すブラシ
    //! @detail 少しずらした薄い文字を先に描き、紙にインクがにじんだ見た目にします。
    //----------------------------------------------------------------------------
    void DrawInkText(ID2D1RenderTarget& target, IDWriteTextFormat* format, const std::wstring& text,
        const D2D1_RECT_F& rect, const D2D1_COLOR_F& ink, ID2D1SolidColorBrush& brush)
    {
        if (format == nullptr || text.empty())
            return;
        const UINT32 length = static_cast<UINT32>(text.size());
        brush.SetColor(D2D1::ColorF(ink.r, ink.g, ink.b, ink.a * 0.18f));
        const D2D1_RECT_F bleed = D2D1::RectF(rect.left + 0.9f, rect.top + 1.1f, rect.right + 0.9f, rect.bottom + 1.1f);
        target.DrawText(text.c_str(), length, format, bleed, &brush);
        brush.SetColor(ink);
        target.DrawText(text.c_str(), length, format, rect, &brush);
    }

    //----------------------------------------------------------------------------
    //! 手で引いたように少し揺れる線を描く
    //! @param [in] target 描画先
    //! @param [in] brush  線の色のブラシ
    //! @param [in] from   線の始点（ピクセル）
    //! @param [in] to     線の終点（ピクセル）
    //! @param [in] width  線の太さ（ピクセル）
    //! @param [in] wobble 線と直角の向きへずらす最大の長さ（ピクセル）
    //! @param [in] seed   揺れ方を変えるための値
    //----------------------------------------------------------------------------
    void DrawHandLine(ID2D1RenderTarget& target, ID2D1Brush& brush, D2D1_POINT_2F from, D2D1_POINT_2F to,
        float width, float wobble, uint32_t seed)
    {
        constexpr int SEGMENTS = 16;    // 線を分ける数
        const float dx = to.x - from.x;
        const float dy = to.y - from.y;
        const float length = std::sqrt(dx * dx + dy * dy);
        if (length < 1.0f)
            return;
        const float normalX = -dy / length;
        const float normalY = dx / length;
        D2D1_POINT_2F previous = from;
        for (int i = 1; i <= SEGMENTS; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(SEGMENTS);
            // 両端は始点と終点に合わせ、途中だけを揺らす
            const float offset = i == SEGMENTS ? 0.0f
                : (ValueNoise(t * 5.0f, 0.5f, seed) - 0.5f) * 2.0f * wobble;
            const D2D1_POINT_2F point = D2D1::Point2F(
                from.x + dx * t + normalX * offset, from.y + dy * t + normalY * offset);
            target.DrawLine(previous, point, &brush, width * (0.85f + 0.3f * Hash(i, 0, seed)));
            previous = point;
        }
    }

    //!@}
    //============================================================================
    //! @name テクスチャの作成
    //============================================================================
    //!@{

    //----------------------------------------------------------------------------
    //! ミップマップ付きのテクスチャを作り、最も大きい画像へ BGRA の値を書き込んで縮小版を作る
    //! @param  [in]  bgra   乗算済みではないアルファの BGRA の値。1ピクセル4バイト
    //! @param  [in]  width  画像の幅（ピクセル）
    //! @param  [in]  height 画像の高さ（ピクセル）
    //! @param  [out] view   作ったテクスチャのシェーダーリソースビュー
    //! @retval true  作成に成功
    //! @retval false テクスチャかシェーダーリソースビューの作成に失敗
    //----------------------------------------------------------------------------
    bool CreateMippedTexture(const std::vector<uint8_t>& bgra, int width, int height,
        ComPtr<ID3D11ShaderResourceView>& view)
    {
        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = static_cast<UINT>(width);
        desc.Height = static_cast<UINT>(height);
        desc.MipLevels = 0;                                                       // 1×1 までの全てのミップマップ
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;   // GenerateMips には描画先の指定も必要
        desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;

        ComPtr<ID3D11Texture2D> texture;
        view.Reset();
        ID3D11Device* device = Renderer::GetDevice();
        if (FAILED(device->CreateTexture2D(&desc, nullptr, texture.GetAddressOf())))
            return false;
        ID3D11DeviceContext* context = Renderer::GetDeviceContext();
        context->UpdateSubresource(texture.Get(), 0, nullptr, bgra.data(), static_cast<UINT>(width) * 4, 0);
        if (FAILED(device->CreateShaderResourceView(texture.Get(), nullptr, view.GetAddressOf())))
            return false;
        context->GenerateMips(view.Get());
        return true;
    }

    //----------------------------------------------------------------------------
    //! 画像を BGRA の値へ変換し、透明なピクセルの色を指定の色にそろえる
    //! @param  [in] canvas      変換する画像
    //! @param  [in] transparent 透明なピクセルに入れる色。縮小版で縁が黒くにじまないようにするため
    //! @return 乗算済みではないアルファの BGRA の値
    //----------------------------------------------------------------------------
    std::vector<uint8_t> ToBgra(const Canvas& canvas, const Color& transparent)
    {
        std::vector<uint8_t> bgra(canvas.pixels.size() * 4);
        const auto toByte = [](float value) {
            return static_cast<uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
        };
        for (size_t i = 0; i < canvas.pixels.size(); ++i)
        {
            const Color& pixel = canvas.pixels[i];
            const Color& color = pixel.w <= 0.0f ? transparent : pixel;
            bgra[i * 4 + 0] = toByte(color.z);
            bgra[i * 4 + 1] = toByte(color.y);
            bgra[i * 4 + 2] = toByte(color.x);
            bgra[i * 4 + 3] = toByte(pixel.w);
        }
        return bgra;
    }

    //----------------------------------------------------------------------------
    //! 画像の上へ Direct2D で描き足し、描き足した結果を画像へ読み戻す
    //! @param  [in,out] canvas 下地の画像。描き足した結果で置き換える
    //! @param  [in]     draw   Direct2D で描き足す処理
    //! @retval true  描き足しと読み戻しに成功
    //! @retval false Direct3D か Direct2D のオブジェクトの作成に失敗。canvas は下地のまま残る
    //! @detail Direct2D で描けるのはミップマップが1枚のテクスチャだけのため、描画用の1枚のテクスチャで描き、
    //!         CPU から読めるテクスチャへ写して読み戻します。Direct2D では乗算済みのアルファで描かれるため、
    //!         読み戻すときに乗算済みではないアルファへ戻します。
    //----------------------------------------------------------------------------
    bool DrawOnCanvas(Canvas& canvas, const std::function<void(ID2D1RenderTarget&, ID2D1SolidColorBrush&)>& draw)
    {
        if (!EnsureTextResources())
            return false;
        ID3D11Device* device = Renderer::GetDevice();
        ID3D11DeviceContext* context = Renderer::GetDeviceContext();

        // 下地を乗算済みのアルファで書き込む
        std::vector<uint8_t> premultiplied(canvas.pixels.size() * 4);
        for (size_t i = 0; i < canvas.pixels.size(); ++i)
        {
            const Color& pixel = canvas.pixels[i];
            const float alpha = std::clamp(pixel.w, 0.0f, 1.0f);
            premultiplied[i * 4 + 0] = static_cast<uint8_t>(std::clamp(pixel.z * alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
            premultiplied[i * 4 + 1] = static_cast<uint8_t>(std::clamp(pixel.y * alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
            premultiplied[i * 4 + 2] = static_cast<uint8_t>(std::clamp(pixel.x * alpha, 0.0f, 1.0f) * 255.0f + 0.5f);
            premultiplied[i * 4 + 3] = static_cast<uint8_t>(alpha * 255.0f + 0.5f);
        }

        D3D11_TEXTURE2D_DESC desc{};
        desc.Width = static_cast<UINT>(canvas.width);
        desc.Height = static_cast<UINT>(canvas.height);
        desc.MipLevels = 1;                  // Direct2D の描画先にするため1枚だけ
        desc.ArraySize = 1;
        desc.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
        desc.SampleDesc.Count = 1;
        desc.Usage = D3D11_USAGE_DEFAULT;
        desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA initial{};
        initial.pSysMem = premultiplied.data();
        initial.SysMemPitch = static_cast<UINT>(canvas.width) * 4;
        ComPtr<ID3D11Texture2D> drawTexture;
        if (FAILED(device->CreateTexture2D(&desc, &initial, drawTexture.GetAddressOf())))
            return false;

        ComPtr<IDXGISurface> surface;
        if (FAILED(drawTexture.As(&surface)))
            return false;
        const D2D1_RENDER_TARGET_PROPERTIES properties = D2D1::RenderTargetProperties(
            D2D1_RENDER_TARGET_TYPE_DEFAULT,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            96.0f, 96.0f);
        ComPtr<ID2D1RenderTarget> target;
        if (FAILED(g_text.d2dFactory->CreateDxgiSurfaceRenderTarget(surface.Get(), &properties, target.GetAddressOf())))
            return false;
        ComPtr<ID2D1SolidColorBrush> brush;
        if (FAILED(target->CreateSolidColorBrush(D2D1::ColorF(0.0f, 0.0f, 0.0f, 1.0f), brush.GetAddressOf())))
            return false;
        target->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        target->BeginDraw();
        draw(*target.Get(), *brush.Get());
        if (FAILED(target->EndDraw()))
            return false;

        // CPU から読めるテクスチャへ写して読み戻す
        desc.Usage = D3D11_USAGE_STAGING;
        desc.BindFlags = 0;
        desc.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        ComPtr<ID3D11Texture2D> readTexture;
        if (FAILED(device->CreateTexture2D(&desc, nullptr, readTexture.GetAddressOf())))
            return false;
        context->CopyResource(readTexture.Get(), drawTexture.Get());
        D3D11_MAPPED_SUBRESOURCE mapped{};
        if (FAILED(context->Map(readTexture.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
            return false;
        for (int y = 0; y < canvas.height; ++y)
        {
            const uint8_t* row = static_cast<const uint8_t*>(mapped.pData) + static_cast<size_t>(mapped.RowPitch) * y;
            for (int x = 0; x < canvas.width; ++x)
            {
                const float alpha = static_cast<float>(row[x * 4 + 3]) / 255.0f;
                const float inverse = alpha > 0.0f ? 1.0f / alpha : 0.0f;
                canvas.At(x, y) = Color(
                    static_cast<float>(row[x * 4 + 2]) / 255.0f * inverse,
                    static_cast<float>(row[x * 4 + 1]) / 255.0f * inverse,
                    static_cast<float>(row[x * 4 + 0]) / 255.0f * inverse,
                    alpha);
            }
        }
        context->Unmap(readTexture.Get(), 0);
        return true;
    }

    //!@}
}    // namespace

namespace QuestPaper
{
    //----------------------------------------------------------------------------
    //! 縁の破れた紙に依頼書の文字を書いた画像を作る
    //----------------------------------------------------------------------------
    bool CreateSheetTexture(const SheetText& text, int width, int height,
        ComPtr<ID3D11ShaderResourceView>& view)
    {
        Canvas canvas(width, height);
        PaintParchment(canvas, text.seed);

        const float w = static_cast<float>(width);
        const float h = static_cast<float>(height);
        DrawOnCanvas(canvas, [&](ID2D1RenderTarget& target, ID2D1SolidColorBrush& brush) {
            const D2D1_COLOR_F ink = D2D1::ColorF(0.17f, 0.10f, 0.06f, 0.92f);
            const D2D1_COLOR_F redInk = D2D1::ColorF(0.55f, 0.10f, 0.06f, 0.85f);
            const D2D1_COLOR_F lateInk = D2D1::ColorF(0.10f, 0.12f, 0.24f, 0.95f);
            const float margin = w * 0.10f;
            const float left = margin;
            const float right = w - margin;

            // 依頼の種類の見出しと、その下の2本の線
            const auto heading = MakeFormat(FontKind::Serif, w * 0.085f, DWRITE_TEXT_ALIGNMENT_CENTER);
            DrawInkText(target, heading.Get(), text.category, D2D1::RectF(left, h * 0.05f, right, h * 0.14f), ink, brush);
            brush.SetColor(ink);
            DrawHandLine(target, brush, D2D1::Point2F(left, h * 0.150f), D2D1::Point2F(right, h * 0.150f),
                w * 0.006f, w * 0.002f, text.seed + 1u);
            DrawHandLine(target, brush, D2D1::Point2F(left, h * 0.162f), D2D1::Point2F(right, h * 0.162f),
                w * 0.0025f, w * 0.002f, text.seed + 2u);

            // 依頼の対象を大きく書き、赤いインクの丸で囲む
            const auto targetFormat = MakeFormat(FontKind::Brush, w * 0.22f, DWRITE_TEXT_ALIGNMENT_CENTER);
            DrawInkText(target, targetFormat.Get(), text.target, D2D1::RectF(left, h * 0.18f, right, h * 0.38f), ink, brush);
            brush.SetColor(redInk);
            target.DrawEllipse(D2D1::Ellipse(D2D1::Point2F(w * 0.5f, h * 0.285f), w * 0.33f, h * 0.095f),
                &brush, w * 0.007f);

            // 依頼の内容
            const auto bodyFormat = MakeFormat(FontKind::Pen, w * 0.050f, DWRITE_TEXT_ALIGNMENT_LEADING);
            float lineY = h * 0.41f;
            const float lineStep = h * 0.052f;
            for (const std::wstring& line : text.body)
            {
                DrawInkText(target, bodyFormat.Get(), line, D2D1::RectF(left, lineY, right, lineY + lineStep), ink, brush);
                lineY += lineStep;
            }

            // 項目の表。項目名は太い文字、内容は手書きの文字で書き、行の間に細い線を引く
            const auto labelFormat = MakeFormat(FontKind::Serif, w * 0.036f, DWRITE_TEXT_ALIGNMENT_LEADING);
            const auto valueFormat = MakeFormat(FontKind::Pen, w * 0.050f, DWRITE_TEXT_ALIGNMENT_LEADING);
            float rowY = std::max(lineY + h * 0.02f, h * 0.60f);
            const float rowHeight = h * 0.058f;
            uint32_t lineSeed = text.seed + 10u;
            for (const auto& [label, value] : text.fields)
            {
                DrawInkText(target, labelFormat.Get(), label, D2D1::RectF(left, rowY, left + w * 0.22f, rowY + rowHeight), ink, brush);
                DrawInkText(target, valueFormat.Get(), value, D2D1::RectF(left + w * 0.24f, rowY, right, rowY + rowHeight), ink, brush);
                rowY += rowHeight;
                brush.SetColor(D2D1::ColorF(ink.r, ink.g, ink.b, 0.45f));
                DrawHandLine(target, brush, D2D1::Point2F(left, rowY), D2D1::Point2F(right, rowY),
                    w * 0.002f, w * 0.0015f, lineSeed++);
            }

            // 結果の欄。依頼書を受け取った後で書き足した記録として、別の色のインクで書く
            if (!text.recordLabel.empty())
            {
                const float recordY = rowY + h * 0.035f;
                DrawInkText(target, labelFormat.Get(), text.recordLabel,
                    D2D1::RectF(left, recordY, left + w * 0.30f, recordY + h * 0.075f), ink, brush);
                const auto recordFormat = MakeFormat(FontKind::Pen, w * 0.075f, DWRITE_TEXT_ALIGNMENT_LEADING);
                DrawInkText(target, recordFormat.Get(), text.recordValue,
                    D2D1::RectF(left + w * 0.31f, recordY - h * 0.004f, right, recordY + h * 0.075f), lateInk, brush);
                brush.SetColor(D2D1::ColorF(lateInk.r, lateInk.g, lateInk.b, 0.7f));
                DrawHandLine(target, brush, D2D1::Point2F(left + w * 0.30f, recordY + h * 0.075f),
                    D2D1::Point2F(right, recordY + h * 0.073f), w * 0.004f, w * 0.002f, text.seed + 40u);
            }
        });

        return CreateMippedTexture(ToBgra(canvas, Color(0.36f, 0.22f, 0.11f, 0.0f)), width, height, view);
    }

    //----------------------------------------------------------------------------
    //! 文字を書いていない、縁の破れた紙の画像を作る
    //----------------------------------------------------------------------------
    bool CreateBlankSheetTexture(uint32_t seed, int width, int height,
        ComPtr<ID3D11ShaderResourceView>& view)
    {
        Canvas canvas(width, height);
        PaintParchment(canvas, seed);
        return CreateMippedTexture(ToBgra(canvas, Color(0.36f, 0.22f, 0.11f, 0.0f)), width, height, view);
    }

    //----------------------------------------------------------------------------
    //! インクのかすれた丸い判の画像を作る
    //----------------------------------------------------------------------------
    bool CreateStampTexture(const std::wstring& text, const Color& ink, uint32_t seed, int size,
        ComPtr<ID3D11ShaderResourceView>& view)
    {
        Canvas canvas(size, size);
        for (Color& pixel : canvas.pixels)
            pixel = Color(ink.x, ink.y, ink.z, 0.0f);

        const float s = static_cast<float>(size);
        const bool drawn = DrawOnCanvas(canvas, [&](ID2D1RenderTarget& target, ID2D1SolidColorBrush& brush) {
            brush.SetColor(D2D1::ColorF(ink.x, ink.y, ink.z, 1.0f));
            const D2D1_POINT_2F center = D2D1::Point2F(s * 0.5f, s * 0.5f);
            target.DrawEllipse(D2D1::Ellipse(center, s * 0.445f, s * 0.445f), &brush, s * 0.055f);
            target.DrawEllipse(D2D1::Ellipse(center, s * 0.365f, s * 0.365f), &brush, s * 0.016f);
            const auto format = MakeFormat(FontKind::Serif, s * 0.30f, DWRITE_TEXT_ALIGNMENT_CENTER);
            if (format)
            {
                target.DrawText(text.c_str(), static_cast<UINT32>(text.size()), format.Get(),
                    D2D1::RectF(0.0f, s * 0.04f, s, s * 0.94f), &brush);
            }
        });
        if (!drawn)
            return false;

        // 紙の凹凸でインクが付かなかった部分を作るため、アルファを模様で減らす
        for (int y = 0; y < size; ++y)
        {
            for (int x = 0; x < size; ++x)
            {
                const float u = static_cast<float>(x) / s;
                const float v = static_cast<float>(y) / s;
                const float blotch = SmoothStep(0.30f, 0.52f, Fbm(u * 7.0f, v * 7.0f, seed, 4));
                const float speck = Hash(x / 2, y / 2, seed + 3u) < 0.07f ? 0.35f : 1.0f;
                // 判を少し傾けて押したため、片側だけ薄くする
                const float pressure = 0.72f + 0.28f * SmoothStep(0.0f, 1.0f, u * 0.6f + v * 0.4f);
                Color& pixel = canvas.At(x, y);
                pixel.w *= std::clamp((0.35f + 0.65f * blotch) * speck * pressure, 0.0f, 1.0f);
                pixel.x = ink.x;
                pixel.y = ink.y;
                pixel.z = ink.z;
            }
        }
        return CreateMippedTexture(ToBgra(canvas, Color(ink.x, ink.y, ink.z, 0.0f)), size, size, view);
    }

    //----------------------------------------------------------------------------
    //! 作品名を彫って塗った木の看板の画像を作る
    //----------------------------------------------------------------------------
    bool CreateSignTexture(const std::wstring& title, int width, int height,
        ComPtr<ID3D11ShaderResourceView>& view, const std::string& woodPhoto)
    {
        Canvas canvas(width, height);
        if (!PaintPhoto(canvas, woodPhoto, 0.25f, Color(0.78f, 0.62f, 0.46f, 1.0f)))
            PaintWood(canvas, 2, 1.05f, 77u);
        const float w = static_cast<float>(width);
        const float h = static_cast<float>(height);
        // 縁を暗くし、厚みのある板に見せる
        for (int y = 0; y < height; ++y)
        {
            for (int x = 0; x < width; ++x)
            {
                const float edge = std::min({ static_cast<float>(x), w - 1.0f - x, static_cast<float>(y), h - 1.0f - y });
                const float shade = 0.45f + 0.55f * SmoothStep(0.0f, h * 0.10f, edge);
                Color& pixel = canvas.At(x, y);
                pixel = Color(pixel.x * shade, pixel.y * shade, pixel.z * shade, 1.0f);
            }
        }

        DrawOnCanvas(canvas, [&](ID2D1RenderTarget& target, ID2D1SolidColorBrush& brush) {
            const auto format = MakeFormat(FontKind::Heavy, h * 0.42f, DWRITE_TEXT_ALIGNMENT_CENTER);
            if (format)
            {
                ComPtr<IDWriteTextLayout> layout;
                if (SUCCEEDED(g_text.writeFactory->CreateTextLayout(title.c_str(), static_cast<UINT32>(title.size()),
                    format.Get(), w, h, layout.GetAddressOf())))
                {
                    // 文字の間を少し空け、彫った文字の看板らしい間隔にする
                    ComPtr<IDWriteTextLayout1> spaced;
                    if (SUCCEEDED(layout.As(&spaced)))
                    {
                        const DWRITE_TEXT_RANGE all{ 0, static_cast<UINT32>(title.size()) };
                        spaced->SetCharacterSpacing(h * 0.012f, h * 0.012f, 0.0f, all);
                    }
                    const float offsetY = -h * 0.02f;
                    // 彫った溝の明るい縁、溝の影、塗った金色の順に描く
                    brush.SetColor(D2D1::ColorF(1.0f, 0.86f, 0.60f, 0.35f));
                    target.DrawTextLayout(D2D1::Point2F(-h * 0.012f, offsetY - h * 0.012f), layout.Get(), &brush);
                    brush.SetColor(D2D1::ColorF(0.04f, 0.02f, 0.01f, 0.9f));
                    target.DrawTextLayout(D2D1::Point2F(h * 0.018f, offsetY + h * 0.024f), layout.Get(), &brush);
                    brush.SetColor(D2D1::ColorF(0.86f, 0.68f, 0.36f, 1.0f));
                    target.DrawTextLayout(D2D1::Point2F(0.0f, offsetY), layout.Get(), &brush);
                }
            }
            // 四隅の鉄の釘
            const float nailInset = h * 0.13f;
            const D2D1_POINT_2F nails[4] = {
                D2D1::Point2F(nailInset, nailInset), D2D1::Point2F(w - nailInset, nailInset),
                D2D1::Point2F(nailInset, h - nailInset), D2D1::Point2F(w - nailInset, h - nailInset) };
            for (const D2D1_POINT_2F& nail : nails)
            {
                brush.SetColor(D2D1::ColorF(0.05f, 0.05f, 0.05f, 0.9f));
                target.FillEllipse(D2D1::Ellipse(D2D1::Point2F(nail.x + 2.0f, nail.y + 3.0f), h * 0.045f, h * 0.045f), &brush);
                brush.SetColor(D2D1::ColorF(0.30f, 0.29f, 0.27f, 1.0f));
                target.FillEllipse(D2D1::Ellipse(nail, h * 0.04f, h * 0.04f), &brush);
                brush.SetColor(D2D1::ColorF(0.62f, 0.60f, 0.55f, 0.8f));
                target.FillEllipse(D2D1::Ellipse(D2D1::Point2F(nail.x - h * 0.012f, nail.y - h * 0.012f), h * 0.014f, h * 0.014f), &brush);
            }
        });

        return CreateMippedTexture(ToBgra(canvas, Color(0.2f, 0.12f, 0.07f, 0.0f)), width, height, view);
    }

    //----------------------------------------------------------------------------
    //! 写真の画像ファイルを読み込み、ミップマップ付きのテクスチャを作る
    //----------------------------------------------------------------------------
    bool LoadPhotoTexture(const std::string& path, const Color& tint, ComPtr<ID3D11ShaderResourceView>& view,
        float saturation)
    {
        int width = 0;
        int height = 0;
        int channels = 0;
        stbi_uc* pixels = stbi_load(path.c_str(), &width, &height, &channels, 4);
        if (pixels == nullptr)
            return false;
        std::vector<uint8_t> bgra(static_cast<size_t>(width) * height * 4);
        const auto toByte = [](float value) {
            return static_cast<uint8_t>(std::clamp(value, 0.0f, 255.0f) + 0.5f);
        };
        for (size_t i = 0; i < static_cast<size_t>(width) * height; ++i)
        {
            // 明るさを保ったまま、灰色との間で鮮やかさを変える
            const float red = pixels[i * 4 + 0];
            const float green = pixels[i * 4 + 1];
            const float blue = pixels[i * 4 + 2];
            const float gray = red * 0.299f + green * 0.587f + blue * 0.114f;
            bgra[i * 4 + 0] = toByte((gray + (blue - gray) * saturation) * tint.z);
            bgra[i * 4 + 1] = toByte((gray + (green - gray) * saturation) * tint.y);
            bgra[i * 4 + 2] = toByte((gray + (red - gray) * saturation) * tint.x);
            bgra[i * 4 + 3] = 255;
        }
        stbi_image_free(pixels);
        return CreateMippedTexture(bgra, width, height, view);
    }

    //----------------------------------------------------------------------------
    //! 横に並べた板の木目の画像を作る
    //----------------------------------------------------------------------------
    bool CreateWoodTexture(int width, int height, int plankCount, float brightness, uint32_t seed,
        ComPtr<ID3D11ShaderResourceView>& view)
    {
        Canvas canvas(width, height);
        PaintWood(canvas, plankCount, brightness, seed);
        return CreateMippedTexture(ToBgra(canvas, Color(0.2f, 0.12f, 0.07f, 0.0f)), width, height, view);
    }

    //----------------------------------------------------------------------------
    //! 文字の描画に使う Direct2D と DirectWrite のオブジェクトを解放する
    //----------------------------------------------------------------------------
    void Shutdown()
    {
        g_text = TextResources{};
    }
}    // namespace QuestPaper
