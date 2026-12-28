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

/// @brief The editor's text size at scale 1, in pixels.
inline constexpr float NORMAL_FONT_SIZE = 18.0f;

/// @brief How much larger the text is than normal; never below 1. Multiply a
///        size chosen for normal text by it.
inline float dialogScale()
{
    return std::max(1.0f, ImGui::GetFontSize() / NORMAL_FONT_SIZE);
}

/// @brief True while the text is larger than normal, so that a panel holds
///        less of it and may need another layout.
inline bool isTextEnlarged()
{
    return dialogScale() > 1.0f;
}

/// @brief A length in pixels chosen for normal text, grown with the text.
inline float scaledPx(float pixels)
{
    return pixels * dialogScale();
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
/// @param minWidth The least width, the same at every text size: larger text
///        widens the button itself, and room in a narrow window is scarce.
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

/// @brief ImGui::Begin() for a panel. With enlarged text, plain text wraps at
///        the panel's edge, controls leave room for their labels, and what is
///        still too wide can be scrolled to sideways. At normal text it is
///        ImGui::Begin(). End it with ImGui::End(), whatever it returns.
/// @param firstSize The size it opens with the first time, for normal text and
///        used with enlarged text. A SetNextWindowSize() before the call goes first.
bool beginPanel(const char* title, bool* isOpen = nullptr, ImVec2 firstSize = ImVec2(440.0f, 360.0f));

/// @brief How far into a box that sizes itself its text goes before it wraps:
///        @a width pixels for normal text, grown with the text, or to the box's
///        edge when the screen is narrower than that.
inline float boxTextWrap(float width)
{
    // 0.95 as in dialogSize(), which is the widest a box gets.
    const float widestBox = ImGui::GetMainViewport()->WorkSize.x * 0.95f;
    return std::min(scaledPx(width), widestBox - ImGui::GetStyle().WindowPadding.x);
}

/// @brief Gives a file browser its usual size, grown with the text, for the first
///        time it opens. The browser keeps a size in pixels, so call this before
///        each Display(). Once open, it is resized as every floating window is.
template <typename FileBrowser>
void fitFileBrowser(FileBrowser& browser)
{
    const ImVec2 size = dialogSize(700.0f, 450.0f);
    // A minimised window has no size, and the browser accepts nothing below 1.
    browser.SetWindowSize(std::max(1, static_cast<int>(size.x)), std::max(1, static_cast<int>(size.y)));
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

/// @brief True when a list or small box, such as a combo's, was on show in the
///        last frame. The Escape that closes one closes it before the frame
///        starts, so asking what is open now misses it.
bool wasPopupShown();

/// @brief Closes a file browser when Escape is pressed in it, as its Cancel
///        button does. What is on top of it goes first: while a name is being
///        typed Escape only ends the typing, and with a list or the New Folder
///        box open it only closes that. Call before the browser's Display(), and
///        leave out its own CloseOnEsc flag, which asks for neither.
template <typename FileBrowser>
void closeFileBrowserOnEscape(FileBrowser& browser)
{
    if (browser.IsOpened() && ImGui::IsKeyPressed(ImGuiKey_Escape, false)
        && !ImGui::GetIO().WantTextInput && !wasPopupShown())
    {
        browser.Close();
    }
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

/// @brief Puts text beside the last item when there is room for it, else on
///        the next line.
inline void textBesideIfFits(const char* text, bool isDimmed = false)
{
    sameLineIfFits(ImGui::CalcTextSize(text).x);
    if (isDimmed)
    {
        ImGui::TextDisabled("%s", text);
    }
    else
    {
        ImGui::TextUnformatted(text);
    }
}

/// @brief Flags for a colour field: where its @a numberCount numbers would be
///        too narrow to read, it shows only the colour, and a click opens the
///        picker that has the numbers.
/// @param widestNumber The longest number the field may show.
inline ImGuiColorEditFlags colourFieldFlags(int numberCount, const char* widestNumber = "255")
{
    const ImGuiStyle& style = ImGui::GetStyle();
    const float numberWidth = ImGui::CalcTextSize(widestNumber).x + style.ItemInnerSpacing.x;
    const float needed = numberWidth * static_cast<float>(numberCount) + ImGui::GetFrameHeight();
    return isTextEnlarged() && ImGui::CalcItemWidth() < needed ? ImGuiColorEditFlags_NoInputs
                                                               : ImGuiColorEditFlags_None;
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
