// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

#include "ui/menu_prefabs.h"
#include "localization/localization_service.h"
#include "systems/ui_system.h"
#include "ui/settings_page_layout.h"
#include "ui/ui_button.h"
#include "ui/ui_crosshair.h"
#include "ui/ui_design_canvas.h"
#include "ui/ui_frame_hook.h"
#include "ui/ui_fps_counter.h"
#include "ui/ui_label.h"
#include "ui/ui_notification_toast.h"
#include "ui/ui_panel.h"
#include "ui/ui_scroll_rows.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

namespace Vestige
{

namespace
{

// Convenience builders that DRY up the boilerplate of new+configure+addChild.
std::unique_ptr<UIPanel> makePanel(const glm::vec2& pos, const glm::vec2& sz,
                                    const glm::vec4& bg)
{
    auto p = std::make_unique<UIPanel>();
    p->position = pos;
    p->size     = sz;
    p->backgroundColor = bg;
    p->anchor   = Anchor::TOP_LEFT;
    return p;
}

std::unique_ptr<UILabel> makeLabel(const std::string& text,
                                    const glm::vec2& pos, float scale,
                                    const glm::vec3& color,
                                    TextRenderer* textRenderer)
{
    auto l = std::make_unique<UILabel>();
    l->text = text;
    l->position = pos;
    l->scale = scale;
    l->color = color;
    l->anchor = Anchor::TOP_LEFT;
    l->textRenderer = textRenderer;
    return l;
}

// The x that centres @a text, drawn at @a scale, on @a centreX. Without a text
// renderer there is nothing to measure, so @a guessWidth (unscaled px) stands
// in, as it did for every label before 3D_E-0760.
float centredX(const std::string& text, float scale, float centreX,
               float guessWidth, const TextRenderer* textRenderer)
{
    const float width = textRenderer != nullptr
        ? textRenderer->measureTextWidth(text) * scale
        : guessWidth;
    return centreX - width * 0.5f;
}

std::unique_ptr<UIButton> makeButton(const std::string& label,
                                      const glm::vec2& pos,
                                      const glm::vec2& sz,
                                      UIButtonStyle style,
                                      const UITheme& theme,
                                      TextRenderer* textRenderer)
{
    auto b = std::make_unique<UIButton>();
    b->label    = label;
    b->position = pos;
    b->size     = sz;
    b->style    = style;
    b->anchor   = Anchor::TOP_LEFT;
    b->theme    = &theme;
    b->textRenderer = textRenderer;
    return b;
}

// The size of a text line at scale 1, from its top to under its descenders.
constexpr float kLineHeight = 58.0f;

// How wide @a text is drawn at @a scale, or @a guessWidth without a text
// renderer to measure it.
float textWidth(const std::string& text, float scale, float guessWidth,
                const TextRenderer* textRenderer)
{
    return textRenderer != nullptr ? textRenderer->measureTextWidth(text) * scale : guessWidth;
}

// A panel over the whole window. The menus are laid out on the design canvas,
// which leaves bars beside it in a window of another shape; this reaches over
// any such bar. It is eight canvases wide and high, centred on the canvas.
std::unique_ptr<UIPanel> makeBackdrop(const glm::vec4& bg)
{
    const glm::vec2 canvas(kDesignCanvasWidth, kDesignCanvasHeight);
    return makePanel(-3.5f * canvas, 8.0f * canvas, bg);
}

// Adds a column of menu buttons, @a step apart from the top of one to the top
// of the next, starting at the first one's position. They go straight on the
// canvas when all of them end above @a bottom; else into a list that shows the
// rows that fit, scrolls with the wheel, and follows the keyboard focus.
void addButtonColumn(UICanvas& canvas, const UITheme& theme,
                     std::vector<std::unique_ptr<UIButton>> buttons, float step, float bottom)
{
    if (buttons.empty())
    {
        return;
    }
    const glm::vec2 topLeft = buttons.front()->position;
    const float buttonHeight = buttons.front()->drawnHeight();
    const float right = topLeft.x + buttons.front()->size.x;
    const float end = topLeft.y + step * static_cast<float>(buttons.size() - 1) + buttonHeight;
    if (end <= bottom + 0.5f)  // half a pixel: the sums are rounded
    {
        for (auto& button : buttons)
        {
            canvas.addElement(std::move(button));
        }
        return;
    }

    auto list = std::make_unique<UIScrollRows>();
    list->size       = {kDesignCanvasWidth, kDesignCanvasHeight};
    list->viewTop    = topLeft.y;
    // Whole rows only, so the scroll bar ends by the last button on show. The
    // last row needs no gap below its button.
    const float rowsThatFit = std::floor((bottom - topLeft.y + step - buttonHeight) / step);
    list->viewHeight = step * std::max(rowsThatFit, 1.0f);
    list->rowStep    = step;
    list->rowCount   = static_cast<int>(buttons.size());
    list->scrollBarX = right + 8.0f * theme.defaultTextScale;
    list->theme      = &theme;
    for (auto& button : buttons)
    {
        list->addChild(std::move(button));
    }
    canvas.addElement(std::move(list));
}

// Wiring helper — connects a button's onClick to `uiSystem->applyIntent(...)`
// iff the caller passed a UISystem. Keeps the 3-arg path free of any UISystem
// coupling and avoids touching `b->interactive` when no system is available.
void wireIntent(UIButton* b, UISystem* uiSystem, GameScreenIntent intent)
{
    if (!uiSystem || !b)
    {
        return;
    }
    b->interactive = true;
    UISystem* ui = uiSystem;
    b->onClick.connect([ui, intent]() { ui->applyIntent(intent); });
}

void buildMainMenuImpl(UICanvas& canvas, const UITheme& theme,
                        TextRenderer* textRenderer, UISystem* uiSystem)
{
    // Every size below is the design's at 1x times the interface scale. What
    // room that leaves goes to the buttons first: the tagline and wordmark
    // shrink, then go, and past that the buttons scroll.
    const float ui = theme.defaultTextScale;
    constexpr float kLeft  = 96.0f;
    constexpr float kRight = kDesignCanvasWidth - 96.0f;
    constexpr float kGap   = 24.0f;  // least space between two groups

    canvas.addElement(makeBackdrop(theme.bgBase));

    // Top chrome — caption + version + hairline rule.
    const float captionScale = 0.22f * ui;
    const float captionY = 56.0f / ui;
    const float ruleY    = captionY + 30.0f * ui;
    canvas.addElement(makeLabel("VESTIGE  3D ENGINE",  // i18n-exempt: product name
                                  {kLeft, captionY}, captionScale, theme.textSecondary, textRenderer));
    canvas.addElement(makeLabel(std::string("v ") + VESTIGE_ENGINE_VERSION + "  OPENGL 4.5  MIT",
                                  {kRight - 280.0f * ui, captionY}, captionScale,
                                  theme.textSecondary, textRenderer));
    canvas.addElement(makePanel({kLeft, ruleY}, {kRight - kLeft, 1}, theme.rule));

    // Footer — copyright, and keyboard hints on the right, or on their own
    // line under it where the two would meet.
    const float footerScale = 0.20f * ui;
    const std::string copyright = "(c) 2026 ANTHONY SCHEMEL  MIT";  // i18n-exempt: copyright
    const std::string hints(Vestige::tr("ui.menu.hints"));
    const float copyrightEnd = kLeft + textWidth(copyright, footerScale, 200.0f * ui, textRenderer);
    const float hintsWidth   = textWidth(hints, footerScale, 330.0f * ui, textRenderer);
    const float hintsY       = kDesignCanvasHeight - 44.0f - 12.0f * ui;
    const float beside       = std::max(kRight - 600.0f * ui, copyrightEnd + 2.0f * kGap);
    const bool  oneLine      = beside + hintsWidth <= kRight;
    const float footerTop    = oneLine ? hintsY : hintsY - footerScale * kLineHeight;
    canvas.addElement(makeLabel(copyright, {kLeft, footerTop}, footerScale,
                                  theme.textSecondary, textRenderer));
    canvas.addElement(makeLabel(hints, {oneLine ? beside : kLeft, hintsY}, footerScale,
                                  theme.textSecondary, textRenderer));

    // Menu buttons — a vertical stack on the left. Each item carries an
    // optional intent; Templates is intentionally null (per-game concern).
    // Labels resolve through tr() (Phase 10 Localization L4) — the first
    // call-site migration proving the string-table path end-to-end. tr() falls
    // back to English then to the key itself, so a menu built without a
    // registered LocalizationService (unit tests, editor preview) still renders
    // a sensible string.
    struct MenuItem
    {
        const char*      key;
        UIButtonStyle    style;
        GameScreenIntent intent;
        bool             hasIntent;
    };
    const MenuItem items[] = {
        {"ui.menu.new_walkthrough", UIButtonStyle::DEFAULT, GameScreenIntent::NewWalkthrough, true},
        {"ui.menu.continue",        UIButtonStyle::DEFAULT, GameScreenIntent::Continue,       true},
        {"ui.menu.templates",       UIButtonStyle::DEFAULT, GameScreenIntent::OpenMainMenu,   false},
        {"ui.menu.settings",        UIButtonStyle::DEFAULT, GameScreenIntent::OpenSettings,   true},
        {"ui.menu.quit",            UIButtonStyle::DANGER,  GameScreenIntent::QuitToDesktop,  true},
    };
    const float buttonHeight = theme.buttonHeight;
    const float buttonStep   = buttonHeight + 12.0f * ui;
    const float columnHeight = buttonStep * static_cast<float>(std::size(items) - 1) + buttonHeight;
    const float columnBottom = footerTop - kGap;
    const float columnTop    = std::max(std::min(520.0f, columnBottom - columnHeight), ruleY + kGap);

    // Tagline + wordmark, at their design place while that is above the
    // buttons, else just under the rule.
    const float taglineLine   = 24.0f * ui;
    const float wordmarkRoom  = columnTop - kGap - (ruleY + kGap) - taglineLine;
    const float wordmarkScale = std::min(1.4f * ui, wordmarkRoom / kLineHeight);
    if (wordmarkScale >= 1.4f)
    {
        const float brandHeight = taglineLine + wordmarkScale * kLineHeight;
        const float brandY = std::min(220.0f, columnTop - kGap - brandHeight);
        canvas.addElement(makeLabel(std::string(Vestige::tr("ui.menu.tagline")),
                                      {kLeft, brandY}, captionScale, theme.textSecondary, textRenderer));
        auto wordmark = makeLabel("Vestige",  // i18n-exempt: product name
                                    {kLeft, brandY + taglineLine}, wordmarkScale,
                                    theme.textPrimary, textRenderer);
        wordmark->size = {720, 168};
        canvas.addElement(std::move(wordmark));
    }
    // No chapter caption: the public build has no chapter content to name
    // (3D_E-1066); a caption returns when the loaded scene supplies one.

    std::vector<std::unique_ptr<UIButton>> buttons;
    float y = columnTop;
    for (const auto& it : items)
    {
        auto b = makeButton(std::string(Vestige::tr(it.key)), {kLeft, y},
                             {std::min(520.0f * ui, kRight - kLeft), buttonHeight},
                             it.style, theme, textRenderer);
        if (it.hasIntent)
        {
            wireIntent(b.get(), uiSystem, it.intent);
        }
        buttons.push_back(std::move(b));
        y += buttonStep;
    }
    addButtonColumn(canvas, theme, std::move(buttons), buttonStep, columnBottom);

    // 3D_E-0744: the design's "last session" card showed made-up data
    // (scene, pillar). It returns when a save system records a real session.
}

void buildPauseMenuImpl(UICanvas& canvas, const UITheme& theme,
                         TextRenderer* textRenderer, UISystem* uiSystem)
{
    // Every text and button grows with the interface scale; the empty space
    // between them is what is left, shared out in the design's proportions.
    // Too little space left: the headline goes, and past that the buttons scroll.
    const float ui = theme.defaultTextScale;
    constexpr float kButtonCount    = 7.0f;
    constexpr float kTitleHeight    = 16.0f;
    constexpr float kSubtitleHeight = 13.0f;
    constexpr float kHeadlineHeight = 58.0f;
    const float buttonHeight = theme.buttonHeightSmall;
    const float buttonStep   = buttonHeight + 16.0f * ui;
    const float columnHeight = buttonStep * (kButtonCount - 1.0f) + buttonHeight;
    const float textAndButtons = (kTitleHeight + kSubtitleHeight) * ui + columnHeight;
    // The design's spaces, top to bottom: above the title, under it, above the
    // panel, panel to headline, headline to buttons, buttons to panel edge, and
    // under the panel. Without a headline the fifth goes.
    constexpr float kSpaces           = 160.0f + 24.0f + 47.0f + 80.0f + 82.0f + 164.0f + 60.0f;
    constexpr float kHeadlineSpace    = 82.0f;
    constexpr float kLeastWithHeadline = 0.2f;
    constexpr float kLeast             = 0.1f;
    float space = (kDesignCanvasHeight - textAndButtons - kHeadlineHeight * ui) / kSpaces;
    const bool showHeadline = space >= kLeastWithHeadline;
    if (!showHeadline)
    {
        space = std::max((kDesignCanvasHeight - textAndButtons) / (kSpaces - kHeadlineSpace), kLeast);
    }
    const float titleY    = 160.0f * space;
    const float subtitleY = titleY + kTitleHeight * ui + 24.0f * space;
    const float panelY    = subtitleY + kSubtitleHeight * ui + 47.0f * space;
    const float headlineY = panelY + 80.0f * space;
    const float columnTop = showHeadline
        ? headlineY + kHeadlineHeight * ui + kHeadlineSpace * space
        : headlineY;
    const float panelH    = kDesignCanvasHeight - 60.0f * space - panelY;
    const float columnBottom = panelY + panelH - 80.0f * space;
    const float panelW = std::min(720.0f * ui, kDesignCanvasWidth - 48.0f);
    const float panelX = (kDesignCanvasWidth - panelW) * 0.5f;

    // Scrim (tinted dark overlay).
    canvas.addElement(makeBackdrop({0.039f, 0.031f, 0.024f, 0.72f}));

    // "PAUSED" caption above the panel, centred on the screen (3D_E-0760), on a
    // plate of its own: the scrim alone leaves it hard to read over a bright picture.
    const std::string title(Vestige::tr("ui.pause.title"));
    const std::string subtitle(Vestige::tr("ui.pause.subtitle"));
    const float captionWidth = std::max(textWidth(title, 0.28f * ui, 200.0f * ui, textRenderer),
                                        textWidth(subtitle, 0.22f * ui, 480.0f * ui, textRenderer));
    const float plateWidth  = captionWidth + 48.0f * ui;
    const float plateTop    = std::max(titleY - 8.0f * ui, 0.0f);
    const float plateBottom = std::min(subtitleY + (0.22f * kLineHeight + 8.0f) * ui, panelY);
    canvas.addElement(makePanel({960.0f - 0.5f * plateWidth, plateTop},
                                {plateWidth, plateBottom - plateTop}, theme.panelBg));
    canvas.addElement(makeLabel(title,
                                  {centredX(title, 0.28f * ui, 960.0f, 200.0f * ui, textRenderer), titleY},
                                  0.28f * ui, glm::vec3(theme.accent), textRenderer));
    canvas.addElement(makeLabel(subtitle,
                                  {centredX(subtitle, 0.22f * ui, 960.0f, 480.0f * ui, textRenderer), subtitleY},
                                  0.22f * ui, theme.textSecondary, textRenderer));

    // Modal panel.
    canvas.addElement(makePanel({panelX, panelY}, {panelW, panelH}, theme.panelBg));

    // Corner brackets — 18×18 angles in accent at each corner.
    constexpr float bracketLen = 18.0f;
    constexpr float bracketThick = 2.0f;
    auto cornerStripeH = [&](float x, float y) {
        canvas.addElement(makePanel({x, y}, {bracketLen, bracketThick}, theme.accent));
    };
    auto cornerStripeV = [&](float x, float y) {
        canvas.addElement(makePanel({x, y}, {bracketThick, bracketLen}, theme.accent));
    };
    // Top-left
    cornerStripeH(panelX, panelY);
    cornerStripeV(panelX, panelY);
    // Top-right
    cornerStripeH(panelX + panelW - bracketLen, panelY);
    cornerStripeV(panelX + panelW - bracketThick, panelY);
    // Bottom-left
    cornerStripeH(panelX, panelY + panelH - bracketThick);
    cornerStripeV(panelX, panelY + panelH - bracketLen);
    // Bottom-right
    cornerStripeH(panelX + panelW - bracketLen, panelY + panelH - bracketThick);
    cornerStripeV(panelX + panelW - bracketThick, panelY + panelH - bracketLen);

    // Headline inside the panel.
    if (showHeadline)
    {
        const std::string headline(Vestige::tr("ui.pause.headline"));
        const float headlineScale = textRenderer != nullptr
            ? textRenderer->scaleToFit(headline, ui, panelW - 48.0f)
            : ui;
        canvas.addElement(makeLabel(headline,
                                      {centredX(headline, headlineScale, panelX + panelW * 0.5f,
                                                440.0f * ui, textRenderer),
                                       headlineY},
                                      headlineScale, theme.textPrimary, textRenderer));
    }

    // Buttons.
    struct PauseItem
    {
        const char*      key;         // string-table key (3D_E-0024)
        UIButtonStyle    style;
        const char*      shortcut;    // nullable
        GameScreenIntent intent;
        bool             hasIntent;   // Save / Save As / Load: no save system yet, so disabled (3D_E-1048).
    };
    const PauseItem items[] = {
        {"ui.pause.resume",         UIButtonStyle::PRIMARY, "ESC", GameScreenIntent::Resume,        true},
        {"ui.pause.save",           UIButtonStyle::DEFAULT, nullptr, GameScreenIntent::OpenMainMenu, false},
        {"ui.pause.save_as",        UIButtonStyle::DEFAULT, nullptr, GameScreenIntent::OpenMainMenu, false},
        {"ui.pause.load",           UIButtonStyle::DEFAULT, nullptr, GameScreenIntent::OpenMainMenu, false},
        {"ui.pause.settings",       UIButtonStyle::DEFAULT, nullptr, GameScreenIntent::OpenSettings, true},
        {"ui.pause.quit_to_main",   UIButtonStyle::DEFAULT, nullptr, GameScreenIntent::QuitToMain,   true},
        {"ui.pause.quit_to_desktop", UIButtonStyle::DANGER,  nullptr, GameScreenIntent::QuitToDesktop, true},
    };
    static_assert(std::size(items) == static_cast<std::size_t>(kButtonCount));
    const float padX = std::min(56.0f * ui, 96.0f);
    std::vector<std::unique_ptr<UIButton>> buttons;
    float by = columnTop;
    for (const auto& it : items)
    {
        auto b = makeButton(std::string(Vestige::tr(it.key)), {panelX + padX, by},
                             {panelW - 2.0f * padX, buttonHeight},
                             it.style, theme, textRenderer);
        b->small = true;
        if (it.shortcut)
        {
            b->shortcut.text    = it.shortcut;
            b->shortcut.present = true;
        }
        if (it.hasIntent)
        {
            wireIntent(b.get(), uiSystem, it.intent);
        }
        else
        {
            b->disabled = true;
        }
        buttons.push_back(std::move(b));
        by += buttonStep;
    }
    addButtonColumn(canvas, theme, std::move(buttons), buttonStep, columnBottom);

    // 3D_E-0744: the design's location line and autosave / slot footer showed
    // made-up data; they return when a save system supplies the real values.
}

// The "01  " number prefix is not text to translate and is joined in code.
std::string numberedCategory(std::size_t index, const char* key)
{
    return "0" + std::to_string(index + 1) + "  " + std::string(Vestige::tr(key));
}

// The footer's status line. A failed save must be noticed, so it is larger.
constexpr float kFooterStatusScale  = 0.22f;
constexpr float kFooterFailureScale = 0.34f;

// A category's name, centred in its sidebar row; drawn smaller when it is too
// wide for the sidebar.
std::unique_ptr<UILabel> makeCategoryLabel(const std::string& text, float rowTop, float rowHeight,
                                           const glm::vec3& color,
                                           const SettingsPageLayout::Frame& frame,
                                           TextRenderer* textRenderer)
{
    constexpr float kTextHeight = 20.0f;
    float scale = 0.34f * frame.ui;
    if (textRenderer != nullptr)
    {
        scale = textRenderer->scaleToFit(text, scale,
                                         frame.sidebarWidth - frame.sidebarIndent - 12.0f);
    }
    return makeLabel(text,
                     {frame.modalPos.x + frame.sidebarIndent,
                      rowTop + (rowHeight - kTextHeight * frame.ui) * 0.5f},
                     scale, color, textRenderer);
}

// The legacy sidebar: five labels with Display highlighted; nothing reacts.
void addStaticSettingsCategories(UICanvas& canvas, const UITheme& theme,
                                 TextRenderer* textRenderer, const SettingsPageLayout::Frame& frame)
{
    const float step = SettingsPageLayout::sidebarStep(frame, kSettingsCategories.size());
    const float left = frame.modalPos.x;
    for (std::size_t i = 0; i < kSettingsCategories.size(); ++i)
    {
        const float catY = frame.sidebarFirstRow + static_cast<float>(i) * step;
        // Active-highlight strip on the first item (Display) — accent vertical bar.
        if (i == 0)
        {
            canvas.addElement(makePanel({left, catY}, {2.0f, step}, theme.accent));
            canvas.addElement(makePanel({left + 2.0f, catY},
                                          {frame.sidebarWidth - 2.0f, step}, theme.panelBgHover));
        }
        const glm::vec3 col = (i == 0)
            ? glm::vec3(theme.accent)
            : theme.textPrimary;
        canvas.addElement(makeCategoryLabel(numberedCategory(i, kSettingsCategories[i].key),
                                            catY, step, col, frame, textRenderer));
    }
}

// 3D_E-0759: one focusable button per category. Activating one moves the
// highlight (accent strip, hover fill, accent text) to it and reports it.
void addSettingsCategoryButtons(UICanvas& canvas, const UITheme& theme,
                                TextRenderer* textRenderer,
                                const SettingsMenuActions& actions,
                                const SettingsPageLayout::Frame& frame)
{
    const float step  = SettingsPageLayout::sidebarStep(frame, actions.categories.size());
    const float left  = frame.modalPos.x;
    const float width = frame.sidebarWidth;
    struct CategoryRow
    {
        UIPanel* strip = nullptr;
        UIPanel* fill  = nullptr;
        UILabel* label = nullptr;
    };
    auto rows = std::make_shared<std::vector<CategoryRow>>();
    const UITheme* th = &theme;
    auto highlight = [rows, th](std::size_t active)
    {
        for (std::size_t i = 0; i < rows->size(); ++i)
        {
            const bool on = (i == active);
            (*rows)[i].strip->visible = on;
            (*rows)[i].fill->visible  = on;
            (*rows)[i].label->color   = on ? glm::vec3(th->accent) : th->textPrimary;
        }
    };

    for (std::size_t i = 0; i < actions.categories.size(); ++i)
    {
        const char* key = actions.categories[i].c_str();
        const float catY = frame.sidebarFirstRow + static_cast<float>(i) * step;

        auto strip = makePanel({left, catY}, {2.0f, step}, theme.accent);
        auto fill  = makePanel({left + 2.0f, catY}, {width - 2.0f, step}, theme.panelBgHover);
        // No caption of its own: the label drawn over it carries the text,
        // so the hover fill sits behind the words.
        auto button = makeButton("", {left, catY}, {width, step},  // i18n-exempt: no caption
                                 UIButtonStyle::GHOST, theme, textRenderer);
        button->keepHeight = true;  // It fills its row, whatever the row's height.
        button->accessible().label = std::string(Vestige::tr(key));
        auto label = makeCategoryLabel(numberedCategory(i, key), catY, step, theme.textPrimary,
                                       frame, textRenderer);

        rows->push_back({strip.get(), fill.get(), label.get()});
        button->onClick.connect([highlight, i, select = actions.selectCategory]()
        {
            highlight(i);
            if (select)
            {
                select(static_cast<int>(i));
            }
        });

        canvas.addElement(std::move(strip));
        canvas.addElement(std::move(fill));
        canvas.addElement(std::move(button));
        canvas.addElement(std::move(label));
    }
    highlight(static_cast<std::size_t>(std::max(actions.activeCategory, 0)));
}

void buildSettingsMenuImpl(UICanvas& canvas, const UITheme& theme,
                            TextRenderer* textRenderer, UISystem* uiSystem,
                            const SettingsMenuActions* actions = nullptr)
{
    const SettingsPageLayout::Frame frame = SettingsPageLayout::frameFor(theme);
    const float ui = frame.ui;
    const float innerX = frame.modalPos.x + frame.insetX;
    const float innerWidth = frame.modalSize.x - 2.0f * frame.insetX;

    // Darkened backdrop.
    canvas.addElement(makeBackdrop({0.039f, 0.031f, 0.024f, 0.55f}));

    // Modal panel.
    // Opaque, unlike the theme's panel colour: Settings opens over the pause
    // menu, which showed through a see-through panel (3D_E-0760).
    glm::vec4 modalBg = theme.panelBg;
    modalBg.a = 1.0f;
    canvas.addElement(makePanel(frame.modalPos, frame.modalSize, modalBg));

    // Header — "Settings" title + ESC close button.
    if (frame.showCaption)
    {
        canvas.addElement(makeLabel(std::string(Vestige::tr("ui.settings.caption")),
                                      {innerX, frame.captionY},
                                      0.22f * ui, theme.textSecondary, textRenderer));
    }
    canvas.addElement(makeLabel(std::string(Vestige::tr("ui.settings.title")),
                                  {innerX, frame.titleY},
                                  frame.titleScale, theme.textPrimary, textRenderer));
    auto closeBtn = makeButton(std::string(Vestige::tr("ui.settings.close")),
                                frame.closePos, frame.closeSize,
                                UIButtonStyle::GHOST, theme, textRenderer);
    closeBtn->small = true;
    wireIntent(closeBtn.get(), uiSystem, GameScreenIntent::CloseSettings);
    canvas.addElement(std::move(closeBtn));

    // Header bottom rule.
    canvas.addElement(makePanel({innerX, frame.headerRuleY}, {innerWidth, 1}, theme.ruleStrong));

    // Sidebar — one row per category, and a rule between it and the pages.
    const float sidebarRuleY = frame.headerRuleY + 10.0f;
    canvas.addElement(makePanel({frame.modalPos.x + frame.sidebarWidth, sidebarRuleY},
                                  {1, frame.footerRuleY - sidebarRuleY}, theme.ruleStrong));

    if (actions != nullptr && !actions->categories.empty())
    {
        addSettingsCategoryButtons(canvas, theme, textRenderer, *actions, frame);
    }
    else
    {
        addStaticSettingsCategories(canvas, theme, textRenderer, frame);
    }

    // Footer — Restore Defaults / Revert / Apply buttons + dirty indicator.
    canvas.addElement(makePanel({innerX, frame.footerRuleY}, {innerWidth, 1}, theme.ruleStrong));
    auto status = makeLabel(std::string(Vestige::tr(SettingsFooterKey::kSaved)),
                            {innerX, frame.statusY},
                            kFooterStatusScale * ui, theme.textSecondary, textRenderer);

    // Right to left: Apply, Revert, Restore Defaults.
    float footerX = frame.footerButtonsRight;
    auto footerButton = [&](const char* key, float widthAt1x, UIButtonStyle style)
    {
        const float width = widthAt1x * ui;
        auto button = makeButton(std::string(Vestige::tr(key)),
                                 {footerX - width, frame.footerButtonsY},
                                 {width, theme.buttonHeightSmall}, style, theme, textRenderer);
        button->small = true;
        footerX -= width + 20.0f * ui;
        return button;
    };
    auto applyBtn = footerButton(SettingsFooterKey::kApply, 120.0f, UIButtonStyle::PRIMARY);
    applyBtn->disabled = true;
    auto revertBtn = footerButton(SettingsFooterKey::kRevert, 120.0f, UIButtonStyle::DEFAULT);
    revertBtn->disabled = true;
    auto defaultsBtn = footerButton(SettingsFooterKey::kRestoreDefaults, 200.0f,
                                    UIButtonStyle::GHOST);

    // 3D_E-0035: with actions, the footer buttons work, and Apply / Revert
    // and the status line follow isDirty() each frame.
    if (actions != nullptr)
    {
        if (actions->restoreDefaults) defaultsBtn->onClick.connect(actions->restoreDefaults);
        if (actions->revert)          revertBtn->onClick.connect(actions->revert);
        if (actions->apply)           applyBtn->onClick.connect(actions->apply);
        UIButton* revert = revertBtn.get();
        UIButton* apply  = applyBtn.get();
        UILabel*  label  = status.get();
        canvas.addElement(std::make_unique<UIFrameHook>(
            [revert, apply, label, th = &theme, ui, room = frame.statusWidth, textRenderer,
             isDirty = actions->isDirty, saveFailed = actions->saveFailed]()
            {
                const bool dirty  = isDirty && isDirty();
                const bool failed = dirty && saveFailed && saveFailed();
                revert->disabled = !dirty;
                apply->disabled  = !dirty;
                label->text = std::string(Vestige::tr(
                    failed ? SettingsFooterKey::kSaveFailed
                           : dirty ? SettingsFooterKey::kUnsaved : SettingsFooterKey::kSaved));
                label->scale = (failed ? kFooterFailureScale : kFooterStatusScale) * ui;
                if (textRenderer != nullptr)
                {
                    label->scale = textRenderer->scaleToFit(label->text, label->scale, room);
                }
                label->color = failed ? th->textPrimary : th->textSecondary;
            }));
    }

    canvas.addElement(std::move(status));
    canvas.addElement(std::move(defaultsBtn));
    canvas.addElement(std::move(revertBtn));
    canvas.addElement(std::move(applyBtn));
}

} // namespace (anonymous)

// -- Public 3-arg (legacy) overloads ----------------------------------------

void buildMainMenu(UICanvas& canvas, const UITheme& theme,
                    TextRenderer* textRenderer)
{
    buildMainMenuImpl(canvas, theme, textRenderer, nullptr);
}

void buildPauseMenu(UICanvas& canvas, const UITheme& theme,
                     TextRenderer* textRenderer)
{
    buildPauseMenuImpl(canvas, theme, textRenderer, nullptr);
}

void buildSettingsMenu(UICanvas& canvas, const UITheme& theme,
                        TextRenderer* textRenderer)
{
    buildSettingsMenuImpl(canvas, theme, textRenderer, nullptr);
}

// -- Public 4-arg overloads (slice 12.2) — wire signals to UISystem ---------

void buildMainMenu(UICanvas& canvas, const UITheme& theme,
                    TextRenderer* textRenderer, UISystem& uiSystem)
{
    buildMainMenuImpl(canvas, theme, textRenderer, &uiSystem);
}

void buildPauseMenu(UICanvas& canvas, const UITheme& theme,
                     TextRenderer* textRenderer, UISystem& uiSystem)
{
    buildPauseMenuImpl(canvas, theme, textRenderer, &uiSystem);
}

void buildSettingsMenu(UICanvas& canvas, const UITheme& theme,
                        TextRenderer* textRenderer, UISystem& uiSystem)
{
    buildSettingsMenuImpl(canvas, theme, textRenderer, &uiSystem);
}

void buildSettingsMenu(UICanvas& canvas, const UITheme& theme,
                        TextRenderer* textRenderer, UISystem& uiSystem,
                        const SettingsMenuActions& actions)
{
    buildSettingsMenuImpl(canvas, theme, textRenderer, &uiSystem, &actions);
}

// -- Phase 10 slice 12.4: default HUD prefab --------------------------------

void buildDefaultHud(UICanvas& canvas, const UITheme& theme,
                      TextRenderer* textRenderer, UISystem& /*uiSystem*/)
{
    // (1) Crosshair — centred, theme-coloured. UICrosshair ignores anchor
    // internally (always renders at screen centre) but we still tag the
    // anchor so the accessibility walk and hit-test see a sensible slot.
    auto crosshair = std::make_unique<UICrosshair>();
    crosshair->anchor     = Anchor::CENTER;
    crosshair->armLength  = theme.crosshairLength;
    crosshair->thickness  = theme.crosshairThickness;
    crosshair->color      = theme.crosshair;
    canvas.addElement(std::move(crosshair));

    // (2) FPS counter — hidden by default. A debug flag toggles visibility.
    // Anchored top-left with a small inset so it doesn't collide with the
    // screen edge under high-contrast.
    auto fps = std::make_unique<UIFpsCounter>();
    fps->anchor       = Anchor::TOP_LEFT;
    fps->position     = {16.0f, 16.0f};
    fps->color        = theme.textSecondary;
    fps->textRenderer = textRenderer;
    fps->visible      = false;
    canvas.addElement(std::move(fps));

    // (3) Interaction-prompt anchor — an invisible slot at the bottom-centre
    // where game code attaches its `UIInteractionPrompt` widgets (the
    // prompt itself is a `UIWorldLabel` subclass, not a fixed HUD widget,
    // so we only reserve the layout slot here). 4 body-lines of inset
    // above the bottom edge matches the design doc.
    auto promptSlot = std::make_unique<UIPanel>();
    promptSlot->anchor          = Anchor::BOTTOM_CENTER;
    promptSlot->size            = {360.0f, theme.typeBody * 2.0f};
    // A bottom-anchored element's top-left sits at the anchor point plus
    // position, so the offsets are negative: centred, and its bottom edge
    // 4 body-lines above the screen bottom.
    promptSlot->position        = {-promptSlot->size.x * 0.5f,
                                   -(promptSlot->size.y + theme.typeBody * 4.0f)};
    promptSlot->backgroundColor = glm::vec4(0.0f);  // Fully transparent.
    canvas.addElement(std::move(promptSlot));

    // (4) Notification stack.
    buildNotificationStack(canvas, theme);
}

void buildNotificationStack(UICanvas& canvas, const UITheme& theme)
{
    // Three pre-created toast slots at TOP_RIGHT,
    // stacked vertically with a small gap. Each slot starts at alpha 0;
    // game code pushes notifications into the queue, and UISystem::update
    // copies them into these widgets each frame. The container panel itself is an
    // invisible layout holder (drawn with alpha 0 so hit-tests still pass
    // through cleanly).
    // Sized for a title and one body line at 1x; the text inside grows with
    // the interface scale, so the boxes do too.
    const float ui           = theme.defaultTextScale;
    const float toastWidth   = 320.0f * ui;
    const float toastHeight  = 56.0f * ui;
    const float toastGap     = 8.0f * ui;
    const float stackHeight  = NotificationQueue::DEFAULT_CAPACITY * toastHeight
                             + (NotificationQueue::DEFAULT_CAPACITY - 1) * toastGap;

    auto stack = std::make_unique<UIPanel>();
    stack->anchor          = Anchor::TOP_RIGHT;
    stack->size            = {toastWidth, stackHeight};
    // A right-anchored panel's top-left sits at the anchor point plus
    // position, so X is negative: its right edge is 24 px inside the
    // screen edge, which keeps the stack clear of the screen bevel.
    stack->position        = {-(toastWidth + 24.0f), 24.0f};
    stack->backgroundColor = glm::vec4(0.0f);

    for (std::size_t i = 0; i < NotificationQueue::DEFAULT_CAPACITY; ++i)
    {
        auto toast = std::make_unique<UINotificationToast>();
        toast->anchor = Anchor::TOP_LEFT;
        toast->position = {0.0f, static_cast<float>(i) * (toastHeight + toastGap)};
        toast->size = {toastWidth, toastHeight};
        toast->accentWidth = theme.buttonAccentTickWidth;
        toast->backgroundColor = theme.panelBg;
        toast->alpha = 0.0f;  // Empty until the queue populates it.
        stack->addChild(std::move(toast));
    }
    canvas.addElement(std::move(stack));
}

} // namespace Vestige
