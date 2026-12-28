// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file dialog_layout.h
/// @brief Sizes and places dialog buttons by their text, so that none is cut
///        off, drawn over another or outside its window when the text is larger.
#pragma once

#include <imgui.h>

#include <algorithm>

namespace Vestige
{

/// @brief How much larger the text is than the editor's normal 18 px; never
///        below 1. Multiply a size chosen for normal text by it.
inline float dialogScale()
{
    constexpr float NORMAL_FONT_SIZE = 18.0f;
    return std::max(1.0f, ImGui::GetFontSize() / NORMAL_FONT_SIZE);
}

/// @brief A window size chosen for normal text, grown with the text and kept
///        within the screen.
inline ImVec2 dialogSize(float width, float height)
{
    const ImVec2 screen = ImGui::GetMainViewport()->WorkSize;
    return ImVec2(std::min(width * dialogScale(), screen.x * 0.95f),
                  std::min(height * dialogScale(), screen.y * 0.95f));
}

/// @brief The width of a button that shows all of @a label.
inline float fittedButtonWidth(const char* label, float minWidth = 0.0f)
{
    const float text = ImGui::CalcTextSize(label, nullptr, true).x;
    return std::max(minWidth, text + ImGui::GetStyle().FramePadding.x * 2.0f);
}

/// @brief A button at least @a minWidth wide that shows all of @a label.
inline bool fittedButton(const char* label, float minWidth = 0.0f)
{
    return ImGui::Button(label, ImVec2(fittedButtonWidth(label, minWidth), 0.0f));
}

/// @brief Selects the last button drawn when its box opens, and marks it, so
///        that Enter presses the button the user sees marked.
inline void selectFromStart()
{
    ImGui::SetItemDefaultFocus();
    if (ImGui::IsWindowAppearing())
    {
        ImGui::SetNavCursorVisible(true);  // else only after a Tab or arrow key
    }
}

/// @brief True in the frame Escape asks to close the box being drawn. While a
///        field takes text, Escape only ends the typing.
inline bool isBoxEscaped()
{
    return ImGui::IsWindowFocused(ImGuiFocusedFlags_ChildWindows)
        && ImGui::IsKeyPressed(ImGuiKey_Escape, false) && !ImGui::GetIO().WantTextInput;
}

/// @brief A box's button that changes nothing: Cancel, or its like. It is
///        selected from the start, and Escape presses it too.
inline bool cancelButton(const char* label, float minWidth = 0.0f)
{
    const bool isPressed = fittedButton(label, minWidth);
    selectFromStart();
    return isPressed || isBoxEscaped();
}

/// @brief For a box that sizes itself to its contents: puts the next item,
///        @a width wide, beside the last one while the box can still grow on
///        the screen, else on the next line.
/// @param gap The space between the two; negative for the normal spacing.
inline void sameLineInBox(float width, float gap = -1.0f)
{
    const ImGuiStyle& style = ImGui::GetStyle();
    const float space = gap < 0.0f ? style.ItemSpacing.x : gap;
    const float boxWidth = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + space + width
                           + style.WindowPadding.x;
    // ImGui grows such a box no further than this.
    const float widest = ImGui::GetMainViewport()->WorkSize.x
                         - style.DisplaySafeAreaPadding.x * 2.0f;
    if (boxWidth <= widest)
    {
        ImGui::SameLine(0.0f, gap);
    }
}

/// @brief Puts the next item, @a width wide, beside the last one when the
///        window has room for it, else on the next line. Not for a window that
///        sizes itself to its contents: that one has to grow, so use
///        sameLineInBox().
/// @return True when it goes beside the last item.
inline bool sameLineIfFits(float width)
{
    const float edge = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    const float end = ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width;
    if (end > edge)
    {
        return false;
    }
    ImGui::SameLine();
    return true;
}

/// @brief As sameLineIfFits(), against the window's right edge.
inline void sameLineRightAligned(float width)
{
    if (sameLineIfFits(width))
    {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + ImGui::GetContentRegionAvail().x - width);
    }
}

} // namespace Vestige
