// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

#include "ui/settings_page_layout.h"

#include "localization/localization_service.h"
#include "renderer/text_renderer.h"
#include "ui/ui_checkbox.h"
#include "ui/ui_design_canvas.h"
#include "ui/ui_dropdown.h"
#include "ui/ui_label.h"
#include "ui/ui_scroll_rows.h"
#include "ui/ui_slider.h"
#include "ui/ui_theme.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace Vestige
{

namespace SettingsPageLayout
{

namespace
{

// Sizes at 1x. Text heights are the line's, from its top to under its descenders.
constexpr float kCaptionHeight      = 13.0f;
constexpr float kTitleHeight        = 55.0f;
constexpr float kStatusHeight       = 20.0f;
constexpr float kButtonHeight       = 40.0f;   // UITheme::buttonHeightSmall
constexpr float kFooterButtonsWidth = 480.0f;  // the three buttons and their gaps
constexpr float kStatusRoom         = 370.0f;  // "CHANGES COULD NOT BE SAVED" at its larger size
constexpr float kControlWidth       = 420.0f;  // a slider with its value text
constexpr float kLabelColumn        = 532.0f;
constexpr float kNarrowestLabelColumn = 260.0f;
constexpr float kRowStepBeside      = 52.0f;   // a 40 px dropdown and a gap
constexpr float kRowStepStacked     = 72.0f;   // a 24 px label line above it
constexpr float kStackedLabelLine   = 24.0f;
constexpr float kSidebarStep        = 56.0f;

float grown(float at1x, const Frame& f)
{
    return at1x * f.ui;
}

} // namespace

Frame frameFor(const UITheme& theme)
{
    Frame f;
    f.ui = theme.defaultTextScale;
    const float s = f.ui;
    // Empty space shrinks from its design size at 1x to its least at 2x.
    const float t = std::clamp(s - 1.0f, 0.0f, 1.0f);
    const auto space = [t](float at1x, float least) { return at1x + (least - at1x) * t; };
    const glm::vec2 canvas(kDesignCanvasWidth, kDesignCanvasHeight);

    f.modalPos  = {space(120.0f, 24.0f), space(80.0f, 16.0f)};
    f.modalSize = canvas - 2.0f * f.modalPos;
    f.insetX    = space(48.0f, 24.0f);
    const float modalRight  = f.modalPos.x + f.modalSize.x;
    const float modalBottom = f.modalPos.y + f.modalSize.y;

    // Header. The title is the largest text, so it is the one that stops
    // growing, at double size.
    f.showCaption = s <= 2.0f;
    f.titleScale  = 0.95f * std::min(s, 2.0f);
    f.closeSize   = {160.0f * s, kButtonHeight * s};
    f.closePos    = {modalRight - space(40.0f, 24.0f) - f.closeSize.x,
                     f.modalPos.y + space(32.0f, 12.0f)};
    if (f.showCaption)
    {
        f.captionY    = f.modalPos.y + space(28.0f, 12.0f);
        f.titleY      = f.captionY + kCaptionHeight * s + space(19.0f, 4.0f);
        f.headerRuleY = f.titleY + kTitleHeight * s + 5.0f;
    }
    else
    {
        const float height = std::max(kTitleHeight * 2.0f, f.closeSize.y);
        f.titleY      = f.modalPos.y + 12.0f + (height - kTitleHeight * 2.0f) * 0.5f;
        f.headerRuleY = f.modalPos.y + 12.0f + height + 12.0f;
    }

    // Footer, from the bottom up.
    f.footerButtonsY     = modalBottom - space(30.0f, 16.0f) - kButtonHeight * s;
    f.footerButtonsRight = modalRight - space(120.0f, 24.0f);
    const float statusX  = f.modalPos.x + f.insetX;
    const float besideButtons =
        f.footerButtonsRight - kFooterButtonsWidth * s - f.insetX - statusX;
    if (besideButtons >= kStatusRoom * s)
    {
        f.statusY     = f.footerButtonsY + 18.0f * s;
        f.statusWidth = besideButtons;
        f.footerRuleY = f.footerButtonsY - 16.0f;
    }
    else
    {
        f.statusY     = f.footerButtonsY - 8.0f - kStatusHeight * s;
        f.statusWidth = f.modalSize.x - 2.0f * f.insetX;
        f.footerRuleY = f.statusY - 8.0f;
    }

    // Sidebar.
    f.sidebarWidth    = std::max(300.0f, 160.0f * s);
    f.sidebarIndent   = space(48.0f, 24.0f);
    f.sidebarFirstRow = f.headerRuleY + space(26.0f, 14.0f);

    // Rows: the control beside its label, or under it where the label would be squeezed.
    f.labelX     = f.modalPos.x + f.sidebarWidth + space(48.0f, 32.0f);
    f.scrollBarX = modalRight - space(80.0f, 40.0f);
    const float contentRight = f.scrollBarX - 20.0f;
    f.firstRow = f.headerRuleY + space(36.0f, 12.0f);
    f.controlX = std::min(f.labelX + kLabelColumn * s, contentRight - kControlWidth * s);
    if (f.controlX - f.labelX >= kNarrowestLabelColumn * s)
    {
        f.controlWidth   = kControlWidth * s;
        f.labelWidth     = f.controlX - f.labelX - 16.0f * s;
        f.labelOffsetY   = 10.0f * s;
        f.rowStep        = kRowStepBeside * s;
    }
    else
    {
        f.controlX       = f.labelX;
        f.controlWidth   = std::min(kControlWidth * s, contentRight - f.labelX);
        f.labelWidth     = contentRight - f.labelX;
        f.controlOffsetY = kStackedLabelLine * s;
        f.rowStep        = kRowStepStacked * s;
    }
    return f;
}

float sidebarStep(const Frame& frame, std::size_t count)
{
    const float room = (frame.footerRuleY - frame.sidebarFirstRow)
                     / static_cast<float>(std::max<std::size_t>(count, 1));
    return std::min(grown(kSidebarStep, frame), room);
}

float rowY(int row, const Frame& frame)
{
    return frame.firstRow + frame.rowStep * static_cast<float>(row);
}

glm::vec2 controlPosition(int row, const UITheme& theme)
{
    const Frame frame = frameFor(theme);
    return {frame.controlX, rowY(row, frame) + frame.controlOffsetY};
}

std::unique_ptr<UIScrollRows> makePageRoot(const UITheme& theme, std::size_t rowCount)
{
    const Frame frame = frameFor(theme);
    auto root = std::make_unique<UIScrollRows>();
    root->position = {0.0f, 0.0f};
    root->size = {kDesignCanvasWidth, kDesignCanvasHeight};
    root->anchor = Anchor::TOP_LEFT;
    root->interactive = false;
    root->viewTop = frame.firstRow;
    root->viewHeight = frame.footerRuleY - frame.firstRow;
    root->rowStep = frame.rowStep;
    root->rowCount = static_cast<int>(rowCount);
    root->scrollBarX = frame.scrollBarX;
    root->theme = &theme;
    // A grouping element, not a panel a screen reader should announce.
    root->accessible().role = UIAccessibleRole::Unknown;
    return root;
}

void addRowLabels(UIElement& root, const char* const* keys, std::size_t count,
                  const UITheme& theme, TextRenderer* text)
{
    const Frame frame = frameFor(theme);
    for (std::size_t row = 0; row < count; ++row)
    {
        auto label = std::make_unique<UILabel>();
        label->text = std::string(tr(keys[row]));
        label->position = {frame.labelX, rowY(static_cast<int>(row), frame) + frame.labelOffsetY};
        // Text grows with the interface scale; a label too wide for its
        // column is drawn smaller, so it never runs under the control
        // (3D_E-0994, user 2026-11-20).
        label->scale = 0.34f * theme.defaultTextScale;
        if (text != nullptr)
        {
            label->scale = text->scaleToFit(label->text, label->scale, frame.labelWidth);
        }
        label->color = theme.textPrimary;
        label->textRenderer = text;
        root.addChild(std::move(label));
    }
}

std::unique_ptr<UIDropdown> makeDropdown(const char* const* keys, std::size_t count,
                                         const UITheme& theme, TextRenderer* text,
                                         int row, const char* labelKey)
{
    auto d = std::make_unique<UIDropdown>();
    for (std::size_t i = 0; i < count; ++i)
    {
        d->options.push_back({keys[i], std::string(tr(keys[i]))});
    }
    const Frame frame = frameFor(theme);
    d->position = controlPosition(row, theme);
    d->size = {std::min(grown(320.0f, frame), frame.controlWidth), grown(40.0f, frame)};
    d->theme = &theme;
    d->textRenderer = text;
    d->accessible().label = std::string(tr(labelKey));
    return d;
}

std::unique_ptr<UICheckbox> makeCheckbox(const UITheme& theme, TextRenderer* text,
                                         int row, const char* labelKey)
{
    auto c = std::make_unique<UICheckbox>();
    const Frame frame = frameFor(theme);
    c->position = controlPosition(row, theme) + glm::vec2(0.0f, grown(10.0f, frame));
    c->size = {grown(24.0f, frame), grown(20.0f, frame)};
    c->theme = &theme;
    c->textRenderer = text;
    c->accessible().label = std::string(tr(labelKey));
    return c;
}

std::unique_ptr<UISlider> makeSlider(const UITheme& theme, TextRenderer* text, int row,
                                     const char* labelKey, float minValue, float maxValue,
                                     float keyStep, std::function<std::string(float)> formatter)
{
    auto s = std::make_unique<UISlider>();
    const Frame frame = frameFor(theme);
    s->position = controlPosition(row, theme);
    s->size = {frame.controlWidth, grown(44.0f, frame)};
    s->minValue = minValue;
    s->maxValue = maxValue;
    s->value = minValue;
    s->keyStep = keyStep;
    s->formatter = std::move(formatter);
    s->theme = &theme;
    s->textRenderer = text;
    s->accessible().label = std::string(tr(labelKey));
    return s;
}

std::string percentText(float value)
{
    return UISlider::composePercentText(static_cast<int>(std::lround(value * 100.0f)));
}

} // namespace SettingsPageLayout

} // namespace Vestige
