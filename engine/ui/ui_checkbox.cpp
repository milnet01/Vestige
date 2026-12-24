// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

#include "ui/ui_checkbox.h"
#include "renderer/text_renderer.h"
#include "ui/sprite_batch_renderer.h"
#include "ui/ui_border.h"

#include <cmath>

namespace Vestige
{

UICheckbox::UICheckbox()
{
    interactive = true;
    size = {180.0f, 20.0f};
    m_accessible.role = UIAccessibleRole::Checkbox;
}

void UICheckbox::activate()
{
    checked = !checked;
    onClick.emit();
}

void UICheckbox::render(SpriteBatchRenderer& batch,
                        const glm::vec2& parentOffset,
                        int screenWidth, int screenHeight)
{
    if (!visible || theme == nullptr) return;

    const glm::vec2 absPos = computeAbsolutePosition(parentOffset, screenWidth, screenHeight);
    const float box = theme->checkboxSize;

    // The click area follows the drawn box, as UIButton's follows its drawn
    // height: an authored size smaller than a scaled box would leave part of
    // the box unclickable.
    size = glm::max(size, glm::vec2(box));

    if (focused)
    {
        drawUIFocusRing(batch, absPos, {box, box}, *theme);
    }

    // Box.
    if (checked)
    {
        // Accent fill.
        batch.drawQuad(absPos, {box, box}, theme->accent);

        // Checkmark: the SpriteBatch can't rotate, so each stroke is a run
        // of small squares stepping one pixel diagonally. The offsets are
        // the design's, drawn for a 20 px box, and scale with the box.
        const float unit = box / 20.0f;
        const float ax = absPos.x;
        const float ay = absPos.y;
        const glm::vec4 markCol = glm::vec4(theme->accentInk, 1.0f);
        const glm::vec2 dot(2.0f * unit);
        // Short stroke, down and right from the left of the box.
        const int shortSteps = static_cast<int>(std::lround(4.0f * unit));
        for (int i = 0; i < shortSteps; ++i)
        {
            batch.drawQuad({ax + 5.0f * unit + static_cast<float>(i),
                             ay + 10.0f * unit + static_cast<float>(i)},
                            dot, markCol);
        }
        // Long stroke, up and right from the kink.
        const int longSteps = static_cast<int>(std::lround(8.0f * unit));
        for (int i = 0; i < longSteps; ++i)
        {
            batch.drawQuad({ax + 9.0f * unit + static_cast<float>(i),
                             ay + 14.0f * unit - static_cast<float>(i)},
                            dot, markCol);
        }
    }
    else
    {
        // Empty 1.5-px stroked box; hover brightens the stroke.
        const glm::vec4 stroke = hovered
            ? glm::vec4(theme->textPrimary, 1.0f)
            : theme->panelStrokeStrong;
        drawUIBorder(batch, absPos, {box, box}, stroke, theme->checkboxStroke);
    }

    // Label to the right (12 px gap per design).
    if (textRenderer != nullptr && !label.empty())
    {
        // The label and its gap grow with the interface scale (3D_E-0994).
        const float scale = 0.36f * theme->defaultTextScale;
        const float labelX = absPos.x + box + 12.0f * theme->defaultTextScale;
        const float labelY = textRenderer->topForCenteredCaps(absPos.y + box * 0.5f, scale);
        textRenderer->renderText2D(label, labelX, labelY, scale,
                                    theme->textPrimary,
                                    screenWidth, screenHeight);
    }
}

} // namespace Vestige
