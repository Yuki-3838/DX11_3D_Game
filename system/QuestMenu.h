//----------------------------------------------------------------------------
//! @file   QuestMenu.h
//! @brief  タイトルとリザルトの、掲示板の上に縦に並べるメニューの入力処理と描画
//----------------------------------------------------------------------------
#pragma once

#include "GameInput.h"
#include "Inputmanager.h"
#include "UIFonts.h"
#include "imgui/imgui.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <dinput.h>

namespace QuestMenu
{
    //! 項目の左上、右下の画面の座標。左、上、右、下の順に並べる
    using ItemRect = std::array<float, 4>;

    //! メニューの項目の行の高さ（ピクセル）
    constexpr float ROW_HEIGHT = 60.0f;

    //  メニューの選択を上下の入力とマウスで動かし、決定の入力を調べる
    //! @param  [in,out] selected      選んでいる項目の番号
    //! @param  [in]     count         項目の数
    //! @param  [in,out] previousMoveY 前のフレームの上下の入力。倒した瞬間だけ選択を動かすために使う
    //! @param  [in]     rects         項目ごとのマウスで選べる範囲。項目の数だけ並べる
    //! @retval true  決定の入力があった
    //! @retval false 決定の入力がない
    //! @detail 上下の入力はキーボードの W・S・上下の矢印キーと、ゲームパッドの左スティックです。
    //!         マウスを項目に重ねるとその項目を選び、左クリックで決定します。
    inline bool HandleInput(int& selected, int count, float& previousMoveY, const ItemRect* rects)
    {
        const GameInput& input = GameInput::Get();
        auto& keys = CInputManager::GetInstance();
        const float moveY = input.GetMove().y;
        constexpr float THRESHOLD = 0.5f;    // 倒したと見なすスティックの量
        const bool up = (moveY > THRESHOLD && previousMoveY <= THRESHOLD) || keys.IsKeyTriggered(DIK_UP);
        const bool down = (moveY < -THRESHOLD && previousMoveY >= -THRESHOLD) || keys.IsKeyTriggered(DIK_DOWN);
        previousMoveY = moveY;
        if (up)
            selected = (selected + count - 1) % count;
        if (down)
            selected = (selected + 1) % count;

        const ImGuiIO& io = ImGui::GetIO();
        for (int i = 0; i < count; ++i)
        {
            const ItemRect& rect = rects[i];
            const bool hovered = io.MousePos.x >= rect[0] && io.MousePos.x <= rect[2] &&
                io.MousePos.y >= rect[1] && io.MousePos.y <= rect[3];
            if (!hovered)
                continue;
            if (io.MouseDelta.x != 0.0f || io.MouseDelta.y != 0.0f)
                selected = i;
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            {
                selected = i;
                return true;
            }
        }
        return input.IsTriggered(GameAction::Confirm);
    }

    //  メニューの項目を縦に並べて描く
    //! @param  [in]  drawList 描画先
    //! @param  [in]  origin   最初の項目の文字の左上（画面の座標）
    //! @param  [in]  labels   項目の文字。UTF-8
    //! @param  [in]  count    項目の数
    //! @param  [in]  selected 選んでいる項目の番号
    //! @param  [in]  alpha    メニュー全体の不透明度（0〜1）
    //! @param  [in]  time     選んだ項目の印を揺らす時刻（秒）
    //! @param  [out] rects    項目ごとのマウスで選べる範囲。項目の数だけ並べる
    //! @detail 選んだ項目は明るい紙の色で書き、左に赤いインクの印、下に赤いインクの線を引きます。
    inline void Draw(ImDrawList* drawList, const ImVec2& origin, const char* const* labels, int count,
        int selected, float alpha, float time, ItemRect* rects)
    {
        ImFont* font = UIFonts::Menu() != nullptr ? UIFonts::Menu() : ImGui::GetFont();
        const float fontSize = UIFonts::MENU_SIZE;
        const int a = static_cast<int>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
        for (int i = 0; i < count; ++i)
        {
            const ImVec2 position(origin.x, origin.y + ROW_HEIGHT * static_cast<float>(i));
            const ImVec2 textSize = font->CalcTextSizeA(fontSize, 10000.0f, 0.0f, labels[i]);
            rects[i] = { position.x - 40.0f, position.y - 6.0f, position.x + textSize.x + 24.0f, position.y + textSize.y + 6.0f };
            const bool active = i == selected;
            const ImU32 shadow = IM_COL32(0, 0, 0, a * 3 / 4);
            const ImU32 color = active ? IM_COL32(246, 232, 204, a) : IM_COL32(176, 156, 126, a * 2 / 3);
            drawList->AddText(font, fontSize, ImVec2(position.x + 2.0f, position.y + 3.0f), shadow, labels[i]);
            drawList->AddText(font, fontSize, position, color, labels[i]);
            if (!active)
                continue;

            // 左の印は赤いインクの菱形。少しだけ左右に揺らし、選んでいる項目だと分かるようにする
            const float sway = std::sin(time * 4.0f) * 3.0f;
            const ImVec2 mark(position.x - 22.0f + sway, position.y + textSize.y * 0.55f);
            const ImU32 red = IM_COL32(176, 34, 24, a);
            drawList->AddQuadFilled(ImVec2(mark.x, mark.y - 9.0f), ImVec2(mark.x + 7.0f, mark.y),
                ImVec2(mark.x, mark.y + 9.0f), ImVec2(mark.x - 7.0f, mark.y), red);
            // 下の線は筆で引いたように、左から右へ細くする
            const float lineY = position.y + textSize.y + 2.0f;
            drawList->AddQuadFilled(ImVec2(position.x - 4.0f, lineY - 1.5f), ImVec2(position.x + textSize.x + 10.0f, lineY),
                ImVec2(position.x + textSize.x + 10.0f, lineY + 0.8f), ImVec2(position.x - 4.0f, lineY + 2.5f), red);
        }
    }

    //  決定と選択の操作の案内を、画面の右下に小さく描く
    //! @param [in] drawList 描画先
    //! @param [in] alpha    不透明度（0〜1）
    inline void DrawGuide(ImDrawList* drawList, float alpha)
    {
        const GameInput& input = GameInput::Get();
        char text[128];
        std::snprintf(text, sizeof(text), "%s 選択    %s 決定",
            input.GetDisplayDevice() == InputDevice::Gamepad ? "左スティック" : "W/S",
            input.GetButtonLabel(GameAction::Confirm));
        ImFont* font = UIFonts::Caption() != nullptr ? UIFonts::Caption() : ImGui::GetFont();
        const float fontSize = UIFonts::CAPTION_SIZE;
        ImGuiViewport* viewport = ImGui::GetMainViewport();
        const ImVec2 size = font->CalcTextSizeA(fontSize, 10000.0f, 0.0f, text);
        const ImVec2 position(viewport->Pos.x + viewport->Size.x - size.x - 36.0f,
            viewport->Pos.y + viewport->Size.y - size.y - 28.0f);
        const int a = static_cast<int>(std::clamp(alpha, 0.0f, 1.0f) * 255.0f);
        drawList->AddText(font, fontSize, ImVec2(position.x + 1.5f, position.y + 2.0f), IM_COL32(0, 0, 0, a * 3 / 4), text);
        drawList->AddText(font, fontSize, position, IM_COL32(214, 190, 150, a * 4 / 5), text);
    }
}    // namespace QuestMenu
