// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

#include "ui/ui_keybind_row.h"
#include "localization/localization_service.h"
#include "renderer/text_renderer.h"
#include "ui/sprite_batch_renderer.h"
#include "ui/ui_border.h"

#include <string>

namespace Vestige
{

UIKeybindRow::UIKeybindRow()
{
    interactive = true;
    size = {520.0f, 48.0f};
    m_accessible.role = UIAccessibleRole::KeybindRow;
}

void UIKeybindRow::render(SpriteBatchRenderer& batch,
                          const glm::vec2& parentOffset,
                          int screenWidth, int screenHeight)
{
    if (!visible || theme == nullptr) return;

    const glm::vec2 absPos = computeAbsolutePosition(parentOffset, screenWidth, screenHeight);
    const float keyW    = theme->keybindKeyMinWidth;
    const float keyH    = theme->keybindKeyHeight;
    // Text, and the room kept for it, grow with the interface scale (3D_E-0994).
    const float ui      = theme->defaultTextScale;
    const float clearW  = 60.0f * ui;
    const float gap     = 16.0f * ui;
    const float keyX    = absPos.x + size.x - clearW - gap - keyW;

    if (focused)
    {
        drawUIFocusRing(batch, absPos, size, *theme);
    }

    // Label (left). One too wide for the room left of the key is drawn smaller.
    if (textRenderer != nullptr && !label.empty())
    {
        const float scale = textRenderer->scaleToFit(label, 0.34f * ui,
                                                     keyX - gap - absPos.x);
        textRenderer->renderText2D(label,
                                    absPos.x,
                                    textRenderer->topForCenteredCaps(
                                        absPos.y + size.y * 0.5f, scale),
                                    scale, theme->textPrimary,
                                    screenWidth, screenHeight);
    }

    // Key-cap (right-of-CLEAR).
    const float keyY = absPos.y + (size.y - keyH) * 0.5f;
    const glm::vec4 keyStroke = (listening || hovered)
        ? theme->accent
        : theme->panelStrokeStrong;
    drawUIBorder(batch, {keyX, keyY}, {keyW, keyH}, keyStroke,
                 theme->panelBorderWidth);

    if (textRenderer != nullptr)
    {
        const std::string keyLabel = listening
            ? std::string(tr("ui.keybind.press_key"))
            : (keyText.empty() ? "—" : keyText);
        const glm::vec3 keyColor = (listening || hovered)
            ? glm::vec3(theme->accent)
            : theme->textPrimary;
        // Centred in the box; text too wide for it is drawn smaller.
        const float pad = 8.0f * ui;
        const float scale = textRenderer->scaleToFit(keyLabel, 0.26f * ui, keyW - 2.0f * pad);
        const float tx = keyX + (keyW - textRenderer->measureTextWidth(keyLabel) * scale) * 0.5f;
        const float ty = textRenderer->topForCenteredCaps(keyY + keyH * 0.5f, scale);
        textRenderer->renderText2D(keyLabel, tx, ty, scale, keyColor,
                                    screenWidth, screenHeight);
    }

    // CLEAR action (right edge).
    if (textRenderer != nullptr)
    {
        const float cx = absPos.x + size.x - clearW;
        const float clearScale = 0.22f * ui;
        const float cy = textRenderer->topForCenteredCaps(absPos.y + size.y * 0.5f, clearScale);
        textRenderer->renderText2D(std::string(tr("ui.keybind.clear")),
                                    cx, cy, clearScale,
                                    theme->textSecondary,
                                    screenWidth, screenHeight);
    }
}

} // namespace Vestige
