// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ui_text_backing.h
/// @brief Text that stands on the game picture, with a dark plate behind it.
#pragma once

#include "renderer/text_renderer.h"
#include "ui/sprite_batch_renderer.h"

#include <glm/glm.hpp>

#include <string>

namespace Vestige
{

/// @brief How solid the plate is. Over a white picture this still gives every text
///        colour of every theme 4.5:1 (WCAG 1.4.3).
inline constexpr float TEXT_PLATE_OPACITY = 0.94f;

/// @brief Draws @a text with its top left at @a pos, over a nearly black plate,
///        so it can be read whatever the picture behind it shows. Call it inside
///        a UI layer: the layer draws every plate before any text.
inline void renderTextOnBacking(SpriteBatchRenderer& batch, TextRenderer& textRenderer,
                                const std::string& text, const glm::vec2& pos, float scale,
                                const glm::vec3& color, int screenWidth, int screenHeight,
                                float alpha = 1.0f)
{
    if (!textRenderer.isInitialized())
    {
        return;
    }
    const float lineHeight = textRenderer.getFont().getLineHeight() * scale;
    const glm::vec2 margin(0.25f * lineHeight, 0.1f * lineHeight);
    const glm::vec2 textSize(textRenderer.measureTextWidth(text) * scale, lineHeight);
    batch.drawQuad(pos - margin, textSize + 2.0f * margin,
                   glm::vec4(0.0f, 0.0f, 0.0f, TEXT_PLATE_OPACITY * alpha));
    textRenderer.renderText2D(text, pos.x, pos.y, scale, color, screenWidth, screenHeight, alpha);
}

} // namespace Vestige
