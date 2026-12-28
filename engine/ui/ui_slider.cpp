// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

#include "ui/ui_slider.h"
#include "localization/localization_service.h"
#include "renderer/text_renderer.h"
#include "ui/sprite_batch_renderer.h"
#include "ui/ui_border.h"

#include <algorithm>
#include <cstdio>

namespace Vestige
{

UISlider::UISlider()
{
    interactive = true;
    size = {280.0f, 44.0f};
    m_accessible.role = UIAccessibleRole::Slider;
}

float UISlider::ratio() const
{
    if (maxValue <= minValue) return 0.0f;
    return std::clamp((value - minValue) / (maxValue - minValue), 0.0f, 1.0f);
}

namespace
{
constexpr float kValueColumnWidth = 72.0f;  ///< Room for the value text, at 1x.
constexpr float kTrackGap         = 24.0f;  ///< Track to value text, at 1x.
constexpr float kValueInset       = 8.0f;   ///< Value text to the control's right edge, at 1x.
}

float UISlider::trackWidth() const
{
    // The value text grows with the interface scale, so its column does too.
    const float ui = theme != nullptr ? theme->defaultTextScale : 1.0f;
    return std::max(size.x - (kValueColumnWidth + kTrackGap) * ui, 1.0f);
}

bool UISlider::adjust(int direction)
{
    const float step = (keyStep > 0.0f) ? keyStep : (maxValue - minValue) / 20.0f;
    const float sign = (direction < 0) ? -1.0f : 1.0f;
    const float next = std::clamp(value + sign * step, minValue, maxValue);
    if (next != value)
    {
        value = next;
        onValueChanged.emit(value);
    }
    return true;
}

void UISlider::pointerPress(const glm::vec2& local)
{
    pointerDrag(local);
}

void UISlider::pointerDrag(const glm::vec2& local)
{
    const float r = std::clamp(local.x / trackWidth(), 0.0f, 1.0f);
    const float next = minValue + r * (maxValue - minValue);
    if (next != value)
    {
        value = next;
        onValueChanged.emit(value);
    }
}

void UISlider::render(SpriteBatchRenderer& batch,
                      const glm::vec2& parentOffset,
                      int screenWidth, int screenHeight)
{
    if (!visible || theme == nullptr) return;

    const glm::vec2 absPos = computeAbsolutePosition(parentOffset, screenWidth, screenHeight);
    const float trackY = absPos.y + size.y * 0.5f - theme->sliderTrackHeight * 0.5f;
    const float trackX = absPos.x;
    const float trackW = trackWidth();
    const float r = ratio();

    if (focused)
    {
        drawUIFocusRing(batch, absPos, size, *theme);
    }

    // Track background.
    batch.drawQuad({trackX, trackY},
                    {trackW, theme->sliderTrackHeight},
                    theme->progressBarEmpty);

    // Tick marks (1-px verticals across the track).
    if (ticks > 0)
    {
        for (int i = 0; i <= ticks; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(ticks);
            batch.drawQuad({trackX + t * trackW - 0.5f, trackY},
                            {1.0f, theme->sliderTrackHeight},
                            theme->rule);
        }
    }

    // Track fill.
    if (r > 0.0f)
    {
        batch.drawQuad({trackX, trackY},
                        {trackW * r, theme->sliderTrackHeight},
                        theme->accent);
    }

    // Thumb (16x16, accent ring around bone-coloured fill).
    const float thumbCx = trackX + trackW * r;
    const float thumbCy = absPos.y + size.y * 0.5f;
    const float ts      = theme->sliderThumbSize;
    const float tb      = theme->sliderThumbBorder;
    // Outer (border) quad.
    batch.drawQuad({thumbCx - ts * 0.5f, thumbCy - ts * 0.5f},
                    {ts, ts}, theme->accent);
    // Inner fill (textPrimary).
    batch.drawQuad({thumbCx - ts * 0.5f + tb, thumbCy - ts * 0.5f + tb},
                    {ts - 2.0f * tb, ts - 2.0f * tb},
                    glm::vec4(theme->textPrimary, 1.0f));

    // Value readout (mono, right-aligned, tabular).
    if (textRenderer != nullptr)
    {
        std::string formatted;
        if (formatter)
        {
            formatted = formatter(value);
        }
        else
        {
            formatted = composePercentText(static_cast<int>(value + 0.5f));
        }
        // Right-aligned inside the control, clear of the focus ring round it. It
        // grows with the interface scale; a value too wide for its column is
        // drawn smaller.
        const float ui = theme->defaultTextScale;
        const float scale = textRenderer->scaleToFit(formatted, 0.32f * ui,
                                                     (kValueColumnWidth - kValueInset) * ui);
        const float x = absPos.x + size.x - kValueInset * ui
                      - textRenderer->measureTextWidth(formatted) * scale;
        const float y = textRenderer->topForCenteredCaps(absPos.y + size.y * 0.5f, scale);
        textRenderer->renderText2D(formatted, x, y, scale,
                                    theme->textSecondary,
                                    screenWidth, screenHeight);
    }
}

std::string UISlider::composePercentText(int percent)
{
    return trf("ui.slider.percent", {{"value", std::to_string(percent)}});
}

} // namespace Vestige
