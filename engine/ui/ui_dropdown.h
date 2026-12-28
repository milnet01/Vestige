// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ui_dropdown.h
/// @brief Combobox / select widget with popup menu.
#pragma once

#include "ui/ui_element.h"
#include "ui/ui_theme.h"

#include <string>
#include <vector>

namespace Vestige
{

class TextRenderer;

/// @brief A single option in a dropdown menu.
struct UIDropdownOption
{
    std::string value;   ///< Stable id used by callers.
    std::string label;   ///< Display text.
};

/// @brief Settings dropdown matching the design's `.dropdown` component.
///
/// A box with a caret; hover brightens its border. `render` draws the box
/// only, and `renderOpenList` draws the list beside it while `open` is true.
/// The selected row has an accent bar on its left edge and accent text; the
/// highlighted row, which the arrow keys move, has an accent outline. A list
/// longer than the theme's `dropdownMenuMaxHeight` shows whole rows and a
/// scroll bar, and follows the highlight.
/// The widget handles its own keys and presses (`activate`, `adjust`,
/// `pointerPress`): they change `selectedIndex` and fire
/// `onSelectionChanged`. A caller may also set `selectedIndex` directly,
/// which fires nothing.
class UIDropdown : public UIElement
{
public:
    UIDropdown();

    void render(SpriteBatchRenderer& batch, const glm::vec2& parentOffset,
                int screenWidth, int screenHeight) override;

    std::vector<UIDropdownOption> options;
    int   selectedIndex = 0;
    bool  open          = false;
    bool  hovered       = false;

    const UITheme* theme = nullptr;
    TextRenderer*  textRenderer = nullptr;

    /// @brief Returns the currently selected option's label, or "" if out of range.
    const std::string& currentLabel() const;

    /// @brief Top of the open list, relative to the box's top-left: below the
    ///        box, or above it where the screen's bottom edge is too near, or
    ///        over it where neither side has room.
    float listTop() const;

    /// @brief The option row under @a local (relative to the box's top-left)
    ///        in the open list, or -1. Rows scrolled out of the list are not
    ///        hit (3D_E-0746).
    int optionAt(const glm::vec2& local) const;

    /// @brief Closes the list; selects @a index and fires
    ///        `onSelectionChanged` when it names an option.
    void choose(int index);

    /// @brief Keyboard activation opens the list, or picks the highlighted
    ///        option of an open one.
    void activate() override;

    /// @brief The option the arrow keys are on in the open list, or -1 before
    ///        the list was opened.
    int highlightedIndex() const { return m_highlighted; }

    /// @brief Scrolls the open list by @a rows (positive: later options come
    ///        into view), stopping at either end. False when it all shows.
    bool scrollList(int rows);

    /// @brief Moves the selection one option toward @a direction, clamped,
    ///        and fires `onSelectionChanged` when it changed. With the list
    ///        open it moves the highlight instead and fires nothing. Always
    ///        returns true (3D_E-0035).
    bool adjust(int direction) override;

    /// @brief A press opens a closed list. On an open list it picks the row
    ///        under the press, or closes the list when no row is there.
    void pointerPress(const glm::vec2& local) override;

    /// @brief Fired with the chosen index when the user picks an option.
    Signal<int> onSelectionChanged;

    /// @brief Draws the open list at `listTop()`. `render` does not, so that
    ///        UISystem can draw it after every canvas and no later widget
    ///        covers it (3D_E-0035).
    void renderOpenList(SpriteBatchRenderer& batch, int screenWidth, int screenHeight);

    /// @brief Top-left of the box as `render` last drew it.
    const glm::vec2& lastAbsolutePosition() const { return m_lastAbsPos; }

private:
    int   shownRows() const;          ///< How many rows the open list shows.
    float visibleMenuHeight() const;
    void  openList();                 ///< Opens it with the selected option highlighted.
    void  highlight(int index);       ///< Clamped; scrolls the list to show the option.
    int   m_highlighted = -1;
    int   m_firstRow    = 0;          ///< The option at the top of the open list.
    glm::vec2 m_lastAbsPos{0.0f};  ///< Where render() last drew the box.
    float m_lastScreenHeight = 0.0f;  ///< Screen height at the last render(); 0 before it.
};

} // namespace Vestige
