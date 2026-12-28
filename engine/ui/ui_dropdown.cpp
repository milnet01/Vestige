// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

#include "ui/ui_dropdown.h"
#include "renderer/text_renderer.h"
#include "ui/sprite_batch_renderer.h"
#include "ui/ui_border.h"

#include <algorithm>
#include <cstddef>

namespace Vestige
{

UIDropdown::UIDropdown()
{
    interactive = true;
    size = {220.0f, 40.0f};
    m_accessible.role = UIAccessibleRole::Dropdown;
}

namespace
{
constexpr float kItemHeight = 36.0f;  ///< Height of one row in the open list, at 1x.
constexpr float kMenuGap    = 4.0f;   ///< Gap between the box and the list.
constexpr float kTextScale  = 0.30f;  ///< Text scale at 1x.
constexpr float kPadX       = 16.0f;  ///< Text inset from the box's sides, at 1x.
constexpr float kCaretWidth = 8.0f;   ///< Room kept for the caret, at 1x.

/// The interface scale the text and the list's rows grow with (3D_E-0994).
float uiScale(const UITheme* theme)
{
    return theme != nullptr ? theme->defaultTextScale : 1.0f;
}
}

int UIDropdown::shownRows() const
{
    const int all = static_cast<int>(options.size());
    if (theme == nullptr)
    {
        return all;
    }
    const int fit = static_cast<int>(theme->dropdownMenuMaxHeight / (kItemHeight * uiScale(theme)));
    return std::min(std::max(fit, 1), all);
}

float UIDropdown::visibleMenuHeight() const
{
    return kItemHeight * uiScale(theme) * static_cast<float>(shownRows());
}

bool UIDropdown::scrollList(int rows)
{
    const int lastFirstRow = static_cast<int>(options.size()) - shownRows();
    m_firstRow = std::clamp(m_firstRow + rows, 0, lastFirstRow);
    return lastFirstRow > 0;
}

void UIDropdown::highlight(int index)
{
    if (options.empty())
    {
        return;
    }
    m_highlighted = std::clamp(index, 0, static_cast<int>(options.size()) - 1);
    if (m_highlighted < m_firstRow)
    {
        m_firstRow = m_highlighted;
    }
    m_firstRow = std::max(m_firstRow, m_highlighted - shownRows() + 1);
}

void UIDropdown::openList()
{
    open = true;
    m_firstRow = 0;
    highlight(selectedIndex);
}

float UIDropdown::listTop() const
{
    const float below = size.y + kMenuGap;
    const float menuH = visibleMenuHeight();
    if (m_lastScreenHeight <= 0.0f || m_lastAbsPos.y + below + menuH <= m_lastScreenHeight)
    {
        return below;
    }
    const float above = -(kMenuGap + menuH);
    if (m_lastAbsPos.y + above >= 0.0f)
    {
        return above;
    }
    return std::max(m_lastScreenHeight - menuH, 0.0f) - m_lastAbsPos.y;
}

int UIDropdown::optionAt(const glm::vec2& local) const
{
    const float top = listTop();
    if (local.x < 0.0f || local.x > size.x || local.y < top)
    {
        return -1;
    }
    const float itemH = kItemHeight * uiScale(theme);
    const int row = static_cast<int>((local.y - top) / itemH);
    return row < shownRows() ? m_firstRow + row : -1;
}

void UIDropdown::choose(int index)
{
    open = false;
    if (index < 0 || static_cast<std::size_t>(index) >= options.size())
    {
        return;
    }
    selectedIndex = index;
    onSelectionChanged.emit(index);
}

bool UIDropdown::adjust(int direction)
{
    if (options.empty())
    {
        return true;
    }
    if (open)
    {
        highlight(m_highlighted + ((direction < 0) ? -1 : 1));
        return true;
    }
    const int last = static_cast<int>(options.size()) - 1;
    const int next = std::clamp(selectedIndex + ((direction < 0) ? -1 : 1), 0, last);
    if (next != selectedIndex)
    {
        selectedIndex = next;
        onSelectionChanged.emit(next);
    }
    return true;
}

void UIDropdown::activate()
{
    if (open)
    {
        choose(m_highlighted);
    }
    else
    {
        openList();
    }
}

void UIDropdown::pointerPress(const glm::vec2& local)
{
    if (!open)
    {
        openList();
        return;
    }
    // Open: a press on a row picks it; anywhere else closes the list.
    choose(optionAt(local));
}

namespace
{
const std::string EMPTY_LABEL;
} // namespace

const std::string& UIDropdown::currentLabel() const
{
    if (selectedIndex < 0 || static_cast<size_t>(selectedIndex) >= options.size())
    {
        return EMPTY_LABEL;
    }
    return options[static_cast<size_t>(selectedIndex)].label;
}

void UIDropdown::render(SpriteBatchRenderer& batch,
                        const glm::vec2& parentOffset,
                        int screenWidth, int screenHeight)
{
    if (!visible || theme == nullptr) return;

    size.y = theme->dropdownHeight;
    if (size.x < theme->dropdownMinWidth) size.x = theme->dropdownMinWidth;

    const glm::vec2 absPos = computeAbsolutePosition(parentOffset, screenWidth, screenHeight);
    m_lastAbsPos = absPos;
    m_lastScreenHeight = static_cast<float>(screenHeight);

    // Background — hover brightens.
    if (hovered || open)
    {
        batch.drawQuad(absPos, size, theme->panelBgHover);
    }

    // Border — accent when open, panelStrokeStrong on hover, panelStroke at rest.
    glm::vec4 strokeColor;
    if (open)        strokeColor = theme->accent;
    else if (hovered) strokeColor = theme->panelStrokeStrong;
    else              strokeColor = theme->panelStroke;
    drawUIBorder(batch, absPos, size, strokeColor, theme->panelBorderWidth);

    if (focused)
    {
        drawUIFocusRing(batch, absPos, size, *theme);
    }

    // Label + caret.
    if (textRenderer != nullptr)
    {
        const float ui     = uiScale(theme);
        const float pad    = kPadX * ui;
        const float caretX = absPos.x + size.x - pad - kCaretWidth * ui;
        // A label too wide for the room left of the caret is drawn smaller.
        const float scale  = textRenderer->scaleToFit(currentLabel(), kTextScale * ui,
                                                      caretX - pad - (absPos.x + pad));
        textRenderer->renderText2D(currentLabel(),
                                    absPos.x + pad,
                                    textRenderer->topForCenteredCaps(
                                        absPos.y + size.y * 0.5f, scale),
                                    scale, theme->textPrimary,
                                    screenWidth, screenHeight);
        // Caret on the right (mono ▼ / ▲ glyph). FreeType + the engine font
        // may not include arrow glyphs reliably; use a v / ^ ASCII approximation.
        const std::string caret = open ? "^" : "v";
        textRenderer->renderText2D(caret, caretX,
                                    textRenderer->topForCenteredCaps(
                                        absPos.y + size.y * 0.5f, kTextScale * ui),
                                    kTextScale * ui, theme->textSecondary,
                                    screenWidth, screenHeight);
    }
}

void UIDropdown::renderOpenList(SpriteBatchRenderer& batch, int screenWidth, int screenHeight)
{
    // Drawn by UISystem after every canvas, so no later sibling covers the
    // open list (3D_E-0035). Uses where render() last put the box.
    const glm::vec2 absPos = m_lastAbsPos;
    if (open && !options.empty() && textRenderer != nullptr && theme != nullptr)
    {
        const float ui          = uiScale(theme);
        const float itemH       = kItemHeight * ui;
        const float pad         = kPadX * ui;
        const float menuH       = visibleMenuHeight();
        const glm::vec2 menuPos{absPos.x, absPos.y + listTop()};
        const glm::vec2 menuSize{size.x, menuH};

        batch.drawQuad(menuPos, menuSize, theme->bgRaised);
        drawUIBorder(batch, menuPos, menuSize, theme->panelStrokeStrong,
                     theme->panelBorderWidth);

        const int   shown    = shownRows();
        const int   all      = static_cast<int>(options.size());
        const float barWidth = shown < all ? theme->sliderTrackHeight * 2.0f : 0.0f;
        if (shown < all)
        {
            const glm::vec2 track{menuPos.x + menuSize.x - barWidth, menuPos.y};
            const float perRow = menuH / static_cast<float>(all);
            batch.drawQuad(track, {barWidth, menuH}, theme->rule);
            batch.drawQuad(track + glm::vec2(0.0f, perRow * static_cast<float>(m_firstRow)),
                           {barWidth, perRow * static_cast<float>(shown)}, theme->accent);
        }

        for (int row = 0; row < shown; ++row)
        {
            const int   option = m_firstRow + row;
            const float yOff   = static_cast<float>(row) * itemH;
            const std::string& label = options[static_cast<std::size_t>(option)].label;

            if (option == m_highlighted)
            {
                const glm::vec2 rowPos{menuPos.x, menuPos.y + yOff};
                const glm::vec2 rowSize{menuSize.x - barWidth, itemH};
                batch.drawQuad(rowPos, rowSize, theme->panelBgHover);
                drawUIBorder(batch, rowPos, rowSize, theme->accent, theme->focusRingThickness);
            }

            const bool selected = (option == selectedIndex);
            // The bar marks the chosen row by shape, so it can be told apart
            // without seeing the colour of its text.
            if (selected)
            {
                batch.drawQuad({menuPos.x, menuPos.y + yOff},
                               {theme->buttonAccentTickWidth, itemH}, theme->accent);
            }
            const glm::vec3 col = selected ? glm::vec3(theme->accent) : theme->textPrimary;
            const float scale = textRenderer->scaleToFit(label, kTextScale * ui,
                                                         size.x - 2.0f * pad);
            textRenderer->renderText2D(label,
                                        menuPos.x + pad,
                                        textRenderer->topForCenteredCaps(
                                            menuPos.y + yOff + itemH * 0.5f, scale),
                                        scale, col,
                                        screenWidth, screenHeight);
        }
    }
}

} // namespace Vestige
