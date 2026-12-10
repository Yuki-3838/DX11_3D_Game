//----------------------------------------------------------------------------
//! @file   UIFonts.cpp
//! @brief  タイトルとリザルトのメニューに使う ImGui のフォントの読み込み
//----------------------------------------------------------------------------
#include "UIFonts.h"

#include "imgui/imgui.h"

#include <fstream>

namespace
{
    //! メニューと小さな文字に使うフォントのファイルの候補。先頭から順に探し、最初に開けたファイルを使う
    //! UD デジタル教科書体と游明朝は Windows 10 以降の日本語版に入っている書体で、どちらも無い場合は同梱の Noto Sans JP を使う
    constexpr const char* FONT_CANDIDATES[] = {
        "C:\\Windows\\Fonts\\UDDigiKyokashoN-B.ttc",
        "C:\\Windows\\Fonts\\yumindb.ttf",
        "assets/font/NotoSansJP-Black.otf",
    };

    //! メニューと小さな文字で使う漢字。ここに無い漢字は表示されない
    constexpr const char* MENU_KANJI =
        "依頼受注討伐飛竜挑戻終了決定選択時間分秒達成失敗記録遊再一度左右上下";

    ImFont* g_menuFont = nullptr;       //!< メニューの項目のフォント
    ImFont* g_captionFont = nullptr;    //!< 小さな文字のフォント

    //! フォントの画像を作るまで残しておく必要がある、読み込む文字の範囲
    ImVector<ImWchar> g_glyphRanges;

    //----------------------------------------------------------------------------
    //! ファイルが開けるかを確かめる。ImGui は無いファイルを渡すとアサートで止まるため
    //! @param  [in] path 実行時の作業フォルダからの相対パス
    //! @retval true  開ける
    //! @retval false 開けない
    //----------------------------------------------------------------------------
    bool CanOpen(const char* path)
    {
        std::ifstream probe(path, std::ios::binary);
        return probe.is_open();
    }
}    // namespace

namespace UIFonts
{
    //----------------------------------------------------------------------------
    //! メニューのフォントを ImGui のフォントの画像へ追加する
    //----------------------------------------------------------------------------
    void Load()
    {
        ImGuiIO& io = ImGui::GetIO();

        // ASCII、全角の記号、仮名、メニューの漢字を範囲にする
        static const ImWchar BASE_RANGES[] = {
            0x0020, 0x007E,    // ASCII
            0x3000, 0x30FF,    // 全角の記号、ひらがな、カタカナ
            0xFF01, 0xFF5E,    // 全角の英数字
            0,
        };
        ImFontGlyphRangesBuilder builder;
        builder.AddRanges(BASE_RANGES);
        builder.AddText(MENU_KANJI);
        g_glyphRanges.clear();
        builder.BuildRanges(&g_glyphRanges);

        ImFontConfig config;
        config.OversampleH = 2;    // 横方向は2倍の解像度で字形を作り、文字の横の位置を滑らかにする
        config.OversampleV = 1;
        for (const char* path : FONT_CANDIDATES)
        {
            if (!CanOpen(path))
                continue;
            g_menuFont = io.Fonts->AddFontFromFileTTF(path, MENU_SIZE, &config, g_glyphRanges.Data);
            g_captionFont = io.Fonts->AddFontFromFileTTF(path, CAPTION_SIZE, &config, g_glyphRanges.Data);
            break;
        }
    }

    //----------------------------------------------------------------------------
    //! メニューの項目に使うフォントを返す
    //----------------------------------------------------------------------------
    ImFont* Menu()
    {
        return g_menuFont;
    }

    //----------------------------------------------------------------------------
    //! ボタン名などの小さな文字に使うフォントを返す
    //----------------------------------------------------------------------------
    ImFont* Caption()
    {
        return g_captionFont;
    }
}    // namespace UIFonts
