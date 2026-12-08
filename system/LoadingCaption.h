//----------------------------------------------------------------------------
//! @file   LoadingCaption.h
//! @brief  ローディング画面の右下に出す「NOW LOADING」と「PRESS ボタン名」の文字の描画
//----------------------------------------------------------------------------
#pragma once

#include <cctype>
#include <cmath>
#include <cstring>

#include "imgui/imgui.h"

//  画面の右下に「NOW LOADING」を、末尾の点の数を変えながら描画する
//! @param  [in] timeSeconds 点の数を決める時刻（秒）。0.4 秒ごとに点が0個から3個まで増えて繰り返す
//! @param  [in] alpha       文字の不透明度（0〜255）
//! @detail 読み込みで止まっているフレームでは時刻が進まないため、点の数も変わりません。
inline void DrawNowLoadingCaption(float timeSeconds, int alpha)
{
    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* drawList = ImGui::GetForegroundDrawList(viewport);
    ImFont* font = ImGui::GetFont();
    constexpr float FONT_SIZE = 24.0f;    // 文字の大きさ（ピクセル）
    // 点の数が変わっても文字が左右へ動かないよう、点3個の幅で右端を揃える
    const ImVec2 fullSize = font->CalcTextSizeA(FONT_SIZE, 1000.0f, 0.0f, "NOW LOADING...");
    // 画面の右端から 36 ピクセル、下端から 26 ピクセル離した位置
    const ImVec2 position(
        viewport->WorkPos.x + viewport->WorkSize.x - fullSize.x - 36.0f,
        viewport->WorkPos.y + viewport->WorkSize.y - fullSize.y - 26.0f);
    const int dots = static_cast<int>(std::fmod(timeSeconds * 2.5f, 4.0f));
    const char* text = dots == 0 ? "NOW LOADING" : dots == 1 ? "NOW LOADING." : dots == 2 ? "NOW LOADING.." : "NOW LOADING...";
    // 明るい背景の上でも読めるよう、右下へずらした黒い影を先に描く
    drawList->AddText(font, FONT_SIZE, ImVec2(position.x + 1.5f, position.y + 2.0f), IM_COL32(0, 0, 0, alpha * 3 / 4), text);
    // タイトル画面の作品名と同じ金色
    drawList->AddText(font, FONT_SIZE, position, IM_COL32(224, 190, 128, alpha), text);
}

//  読み込みが終わったあと、「NOW LOADING」と同じ位置へ「PRESS ボタン名」をゆっくり明滅させて描画する
//! @param  [in] buttonLabel 押すボタンの名前（GameInput::GetButtonLabel の戻り値）。大文字にして表示する
//! @param  [in] timeSeconds 明滅に使う時刻（秒）
//! @param  [in] alpha       文字の不透明度の上限（0〜255）
//! @detail 明滅させるのは、ボタンが押されるのを待っている状態であることを示すためです。
inline void DrawPressButtonCaption(const char* buttonLabel, float timeSeconds, int alpha)
{
    // 64 バイトに収まらない部分は切り捨てる
    char text[64] = "PRESS ";
    size_t length = std::strlen(text);
    for (const char* c = buttonLabel; *c != '\0' && length + 1 < sizeof(text); ++c)
        text[length++] = static_cast<char>(std::toupper(static_cast<unsigned char>(*c)));
    text[length] = '\0';

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImDrawList* drawList = ImGui::GetForegroundDrawList(viewport);
    ImFont* font = ImGui::GetFont();
    constexpr float FONT_SIZE = 24.0f;    // DrawNowLoadingCaption と同じ文字の大きさ（ピクセル）
    const ImVec2 size = font->CalcTextSizeA(FONT_SIZE, 1000.0f, 0.0f, text);
    const ImVec2 position(
        viewport->WorkPos.x + viewport->WorkSize.x - size.x - 36.0f,
        viewport->WorkPos.y + viewport->WorkSize.y - size.y - 26.0f);
    // 不透明度の倍率は 0.55〜1.0 の範囲で、約 2 秒の周期で変わる
    const float pulse = 0.55f + 0.45f * (0.5f + 0.5f * std::cos(timeSeconds * 3.2f));
    const int shown = static_cast<int>(static_cast<float>(alpha) * pulse);
    drawList->AddText(font, FONT_SIZE, ImVec2(position.x + 1.5f, position.y + 2.0f), IM_COL32(0, 0, 0, shown * 3 / 4), text);
    drawList->AddText(font, FONT_SIZE, position, IM_COL32(224, 190, 128, shown), text);
}
