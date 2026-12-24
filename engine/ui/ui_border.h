// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ui_border.h
/// @brief The stroked rectangle the UI widgets share: panel borders,
///        key-caps, and the keyboard focus ring.
#pragma once

#include "ui/sprite_batch_renderer.h"
#include "ui/ui_theme.h"

#include <glm/glm.hpp>

namespace Vestige
{

/// @brief Strokes the inside edge of the rectangle (@a pos, @a size) with four
///        quads, each @a thickness pixels wide. A see-through colour or a zero
///        thickness draws nothing.
inline void drawUIBorder(SpriteBatchRenderer& batch, const glm::vec2& pos,
                         const glm::vec2& size, const glm::vec4& color, float thickness)
{
    if (color.a <= 0.0f || thickness <= 0.0f)
    {
        return;
    }
    batch.drawQuad(pos, {size.x, thickness}, color);                                  // top
    batch.drawQuad({pos.x, pos.y + size.y - thickness}, {size.x, thickness}, color);  // bottom
    batch.drawQuad(pos, {thickness, size.y}, color);                                  // left
    batch.drawQuad({pos.x + size.x - thickness, pos.y}, {thickness, size.y}, color);  // right
}

/// @brief Draws the keyboard focus ring round the rectangle (@a pos, @a size).
///
/// The ring sits outside the control, `focusRingOffset` pixels away, in the
/// theme's accent. Every control that takes keyboard focus draws this one, so
/// the ring looks the same wherever focus lands.
inline void drawUIFocusRing(SpriteBatchRenderer& batch, const glm::vec2& pos,
                            const glm::vec2& size, const UITheme& theme)
{
    const float offset = theme.focusRingOffset;
    drawUIBorder(batch, pos - glm::vec2(offset), size + glm::vec2(2.0f * offset),
                 theme.accent, theme.focusRingThickness);
}

} // namespace Vestige
