// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file settings_page_layout.h
/// @brief 3D_E-0759 — the row layout and control makers the player Settings
///        pages share (Display, Audio, Controls, Accessibility).
///
/// Internal to the pages: each page puts a label on the left of a row and its
/// control on the right, inside one container element that the sidebar shows
/// or hides.
#pragma once

#include <cstddef>
#include <functional>
#include <glm/glm.hpp>

#include <memory>
#include <string>

namespace Vestige
{

class TextRenderer;
class UICheckbox;
class UIDropdown;
class UIElement;
class UIScrollRows;
class UISlider;
struct UITheme;

namespace SettingsPageLayout
{

/// @brief Where the parts of the Settings screen sit on the 1920x1080 design
///        canvas at one theme's text scale. The chrome (menu_prefabs.cpp) and
///        the pages both place themselves from it.
///
/// Text, buttons and rows grow with the scale. The margins round them shrink
/// first; past about double scale the header's caption goes, the save status
/// moves above the footer buttons, and a control sits under its label instead
/// of beside it. Rows that still do not fit scroll.
struct Frame
{
    float ui = 1.0f;         ///< The text scale this frame is for.

    glm::vec2 modalPos{0.0f};
    glm::vec2 modalSize{0.0f};
    float insetX = 0.0f;     ///< Modal edge to its header, footer and rules.

    bool  showCaption = true;
    float captionY = 0.0f;
    float titleY = 0.0f;
    float titleScale = 0.0f;
    glm::vec2 closePos{0.0f};
    glm::vec2 closeSize{0.0f};
    float headerRuleY = 0.0f;

    float sidebarWidth = 0.0f;
    float sidebarIndent = 0.0f;    ///< Sidebar edge to its text.
    float sidebarFirstRow = 0.0f;

    float labelX = 0.0f;
    float labelWidth = 0.0f;
    float controlX = 0.0f;
    float controlWidth = 0.0f;     ///< The most a control may take.
    float labelOffsetY = 0.0f;     ///< Row top to its label.
    float controlOffsetY = 0.0f;   ///< Row top to its control.
    float firstRow = 0.0f;
    float rowStep = 0.0f;          ///< Top of one row to the top of the next.
    float scrollBarX = 0.0f;

    float footerRuleY = 0.0f;      ///< Rows and the sidebar end above it.
    float statusY = 0.0f;
    float statusWidth = 0.0f;
    float footerButtonsY = 0.0f;
    float footerButtonsRight = 0.0f;
};

/// @brief The frame at @a theme's text scale. At 1x it is the design's own.
Frame frameFor(const UITheme& theme);

/// @brief The height of one of @a count sidebar categories.
float sidebarStep(const Frame& frame, std::size_t count);

/// @brief The top of row @a row with every row showing.
float rowY(int row, const Frame& frame);

/// @brief The top-left of row @a row's control.
glm::vec2 controlPosition(int row, const UITheme& theme);

/// @brief The page's container, at the canvas origin, so a child's position
///        is the same as on the canvas itself. Not interactive. It shows the
///        rows that fit above the footer rule and scrolls to the rest.
std::unique_ptr<UIScrollRows> makePageRoot(const UITheme& theme, std::size_t rowCount);

/// @brief Adds one label per row, in order, to @a root.
void addRowLabels(UIElement& root, const char* const* keys, std::size_t count,
                  const UITheme& theme, TextRenderer* text);

/// @brief A dropdown whose options are the string-table @a keys.
std::unique_ptr<UIDropdown> makeDropdown(const char* const* keys, std::size_t count,
                                         const UITheme& theme, TextRenderer* text,
                                         int row, const char* labelKey);

template <std::size_t N>
std::unique_ptr<UIDropdown> makeDropdown(const char* const (&keys)[N], const UITheme& theme,
                                         TextRenderer* text, int row, const char* labelKey)
{
    return makeDropdown(keys, N, theme, text, row, labelKey);
}

std::unique_ptr<UICheckbox> makeCheckbox(const UITheme& theme, TextRenderer* text,
                                         int row, const char* labelKey);

/// @brief A slider from @a minValue to @a maxValue that Left / Right move by
///        @a keyStep, showing its value through @a formatter.
std::unique_ptr<UISlider> makeSlider(const UITheme& theme, TextRenderer* text, int row,
                                     const char* labelKey, float minValue, float maxValue,
                                     float keyStep, std::function<std::string(float)> formatter);

/// @brief Shows 0..1 as a whole percent ("80 %").
std::string percentText(float value);

/// @brief The index of @a value in @a values, or 0 when absent.
template <typename T, std::size_t N>
int indexOf(const T (&values)[N], const T& value)
{
    for (std::size_t i = 0; i < N; ++i)
    {
        if (values[i] == value)
        {
            return static_cast<int>(i);
        }
    }
    return 0;
}

} // namespace SettingsPageLayout

} // namespace Vestige
