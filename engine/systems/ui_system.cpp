// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ui_system.cpp
/// @brief UISystem implementation.
#include "systems/ui_system.h"
#include "core/engine.h"
#include "core/logger.h"
#include "core/system_events.h"
#include "renderer/renderer.h"
#include "renderer/text_renderer.h"
#include "ui/menu_prefabs.h"
#include "ui/subtitle_renderer.h"
#include "ui/ui_dropdown.h"
#include "ui/ui_fps_counter.h"
#include "ui/ui_notification_toast.h"
#include "ui/ui_panel.h"
#include "ui/ui_overlay_gl_state.h"
#include "ui/ui_scroll_rows.h"

#include <GLFW/glfw3.h>
#include <glad/gl.h>

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace Vestige
{

namespace
{

// S4: depth-first walk; a child's tab position follows the parent's.
// Invisible subtrees are skipped wholesale — a screen reader wouldn't
// announce them either (`collectAccessible` uses the same rule).
void collectTabOrderRecursive(const UIElement* el,
                               std::vector<UIElement*>& out)
{
    if (el == nullptr || !el->visible)
    {
        return;
    }
    if (el->interactive)
    {
        out.push_back(const_cast<UIElement*>(el));
    }
    for (size_t i = 0; i < el->getChildCount(); ++i)
    {
        collectTabOrderRecursive(el->getChildAt(i), out);
    }
}

// The showing UIScrollRows of @a canvas. Only top-level ones: that is where
// the Settings pages put theirs, and a hidden page's is left out.
std::vector<UIScrollRows*> collectScrollRows(UICanvas& canvas)
{
    std::vector<UIScrollRows*> out;
    for (size_t i = 0; i < canvas.getElementCount(); ++i)
    {
        auto* rows = dynamic_cast<UIScrollRows*>(canvas.getElementAt(i));
        if (rows != nullptr && rows->visible)
        {
            out.push_back(rows);
        }
    }
    return out;
}

std::vector<UIElement*> collectTabOrderFromCanvas(const UICanvas& canvas)
{
    std::vector<UIElement*> out;
    for (size_t i = 0; i < canvas.getElementCount(); ++i)
    {
        collectTabOrderRecursive(canvas.getElementAt(i), out);
    }
    return out;
}

// Where the player is on a screen: what the keyboard has reached and how far
// each list is scrolled. A rebuilt screen has the same controls in the same
// order, so their numbers find the place again.
struct ScreenPlace
{
    int focusIndex = -1;          // in tab order; -1: the focus is not on this canvas
    bool focusShows = false;      // it is not in a row that is scrolled out of view
    std::vector<int> firstRows;   // of each showing UIScrollRows
};

ScreenPlace placeOn(UICanvas& canvas, const UIElement* focused)
{
    ScreenPlace place;
    const std::vector<UIElement*> order = collectTabOrderFromCanvas(canvas);
    const auto it = std::find(order.begin(), order.end(), focused);
    if (it != order.end())
    {
        place.focusIndex = static_cast<int>(it - order.begin());
    }
    place.focusShows = place.focusIndex >= 0;
    for (const UIScrollRows* rows : collectScrollRows(canvas))
    {
        place.firstRows.push_back(rows->firstRow());
        place.focusShows = place.focusShows && rows->shows(focused);
    }
    return place;
}

// The element at place @a index of @a order, or null outside it.
UIElement* elementAt(const std::vector<UIElement*>& order, int index)
{
    return index >= 0 && index < static_cast<int>(order.size())
        ? order[static_cast<std::size_t>(index)]
        : nullptr;
}

// Scrolls @a canvas back to @a place and returns the element that had the
// focus there, or null.
UIElement* returnToPlace(UICanvas& canvas, const ScreenPlace& place)
{
    const std::vector<UIScrollRows*> scrollers = collectScrollRows(canvas);
    for (std::size_t i = 0; i < std::min(scrollers.size(), place.firstRows.size()); ++i)
    {
        scrollers[i]->scrollRows(place.firstRows[i] - scrollers[i]->firstRow());
    }
    return elementAt(collectTabOrderFromCanvas(canvas), place.focusIndex);
}

bool hasVisibleElement(const UICanvas& canvas)
{
    for (size_t i = 0; i < canvas.getElementCount(); ++i)
    {
        if (canvas.getElementAt(i)->visible)
        {
            return true;
        }
    }
    return false;
}

// The toasts directly inside @a element, when it is a panel, in slot order.
std::vector<UINotificationToast*> toastSlotsOf(UIElement* element)
{
    std::vector<UINotificationToast*> slots;
    auto* stack = dynamic_cast<UIPanel*>(element);
    for (std::size_t c = 0; stack != nullptr && c < stack->getChildCount(); ++c)
    {
        if (auto* toast = dynamic_cast<UINotificationToast*>(stack->getChildAt(c)))
        {
            slots.push_back(toast);
        }
    }
    return slots;
}

// Copies the @a active notifications into the toast slots of @a canvas, the
// i-th into slot i, and makes the other slots invisible (3D_E-1059). A toast
// that grew pushes the slots after it down, so a stack must run from top to
// bottom. From the first that would end below the canvas on, they stay
// invisible; the top one always shows. Returns how many have room: all of them
// when the canvas has no slots, or no known size (a height of 0).
std::size_t fillToastSlots(UICanvas& canvas, const std::vector<ActiveNotification>& active,
                           const UITheme& theme, TextRenderer* text, int canvasWidth,
                           int canvasHeight)
{
    std::size_t withRoom = active.size();
    for (std::size_t i = 0; i < canvas.getElementCount(); ++i)
    {
        UIElement* stack = canvas.getElementAt(i);
        const std::vector<UINotificationToast*> slots = toastSlotsOf(stack);
        const glm::vec2 stackPos =
            stack->computeAbsolutePosition(glm::vec2(0.0f), canvasWidth, canvasHeight);
        float grown = 0.0f;  // how much taller the toasts above have become
        for (std::size_t slot = 0; slot < slots.size(); ++slot)
        {
            UINotificationToast* toast = slots[slot];
            if (slot >= std::min(active.size(), withRoom))
            {
                toast->alpha = 0.0f;
                continue;
            }
            toast->updateFromNotification(active[slot], theme, text);
            toast->shiftDownBy(grown);
            grown += toast->growth();

            const float bottom =
                toast->computeAbsolutePosition(stackPos, canvasWidth, canvasHeight).y
                + toast->size.y;
            if (slot > 0 && canvasHeight > 0 && bottom > static_cast<float>(canvasHeight))
            {
                withRoom = slot;
                toast->alpha = 0.0f;
            }
        }
    }
    return withRoom;
}

bool hasToastSlots(UICanvas& canvas)
{
    for (std::size_t i = 0; i < canvas.getElementCount(); ++i)
    {
        if (!toastSlotsOf(canvas.getElementAt(i)).empty())
        {
            return true;
        }
    }
    return false;
}

// Draws one layer: its sprites, then its text. `draw` gets the size the layer
// is laid out in: the design canvas's, or the window's.
template <typename Draw>
void drawLayer(SpriteBatchRenderer& batch, TextRenderer* text, int windowWidth, int windowHeight,
               bool onDesignCanvas, Draw&& draw)
{
    const int width  = onDesignCanvas ? kDesignCanvasWidth : windowWidth;
    const int height = onDesignCanvas ? kDesignCanvasHeight : windowHeight;
    const UIDesignMapping mapping = onDesignCanvas
        ? UIDesignMapping::forWindow(windowWidth, windowHeight)
        : UIDesignMapping{};
    const glm::mat4 projection = mapping.projection(windowWidth, windowHeight);

    const bool batchText = text != nullptr && text->isInitialized();
    if (batchText)
    {
        text->beginBatch2D(width, height, projection);
    }
    batch.begin(projection, 1.0f / mapping.scale);
    draw(width, height);
    batch.end();
    if (batchText && text->isBatching())
    {
        text->endBatch2D();
    }
}

} // namespace

bool UISystem::initialize(Engine& engine)
{
    m_engine = &engine;

    if (!m_spriteBatch.initialize(engine.getAssetPath()))
    {
        Logger::warning("[UISystem] Sprite batch renderer initialization failed "
                        "— in-game UI will be unavailable");
    }

    // 3D_E-0024 — a language switch re-builds the open screens' text on the
    // next update, never inside the synchronous publish.
    m_languageSub = engine.getEventBus().subscribe<LanguageChangedEvent>(
        [this](const LanguageChangedEvent&) { markTextStale(); });

    Logger::info("[UISystem] Initialized");
    return true;
}

void UISystem::shutdown()
{
    if (m_engine != nullptr && m_languageSub != 0)
    {
        m_engine->getEventBus().unsubscribe(m_languageSub);
        m_languageSub = 0;
    }
    dropInputTargets();  // the canvases they point into go
    m_modalCanvas.clear();
    m_canvas.clear();
    m_worldCanvas.clear();
    m_menuToasts.clear();
    m_spriteBatch.shutdown();
    m_engine = nullptr;
    Logger::info("[UISystem] Shut down");
}

void UISystem::update(float deltaTime)
{
    // The cursor-over-interactive cache is maintained by `updateMouseHit()`
    // (called from the engine input loop). Modal capture is sticky until
    // game code clears it via `setModalCapture(false)`.
    //
    // Slice 12.4 — tick the notification queue so toasts fade in, plateau,
    // and fade out automatically. The active theme's `transitionDuration`
    // drives the envelope; reduced-motion collapses it to a rectangle.
    // While a game's own dialog hides the toasts they do not age: the player
    // would come back to find that a message had come and gone unseen.
    if (!dialogHidesToasts())
    {
        m_notifications.advance(deltaTime, m_theme.transitionDuration);
    }
    // Before the toasts are filled in, so new slots are not empty for a frame.
    if (m_textStale)
    {
        m_textStale = false;
        rebuildScreens(true, !m_modalStack.empty());
    }

    static const std::vector<ActiveNotification> NONE;
    const std::vector<ActiveNotification>& active = m_notifications.active();
    const bool onMenu = menuShowsToasts();
    const std::size_t roomOnHud = fillToastSlots(m_canvas, onMenu ? NONE : active, m_theme,
                                                 m_textRenderer, m_windowWidth, m_windowHeight);
    const std::size_t roomOnMenu = fillToastSlots(m_menuToasts, onMenu ? active : NONE,
                                                  themeFor(getCurrentScreen()), m_textRenderer,
                                                  kDesignCanvasWidth, kDesignCanvasHeight);
    m_notifications.showOnlyOldest(onMenu ? roomOnMenu : roomOnHud);
    tickFpsCounters(deltaTime);
}

bool UISystem::menuShowsToasts() const
{
    return usesDesignCanvas(getCurrentScreen());
}

bool UISystem::dialogHidesToasts()
{
    return !m_modalStack.empty() && !menuShowsToasts() && hasToastSlots(m_canvas);
}

void UISystem::tickFpsCounters(float deltaTime)
{
    for (std::size_t i = 0; i < m_canvas.getElementCount(); ++i)
    {
        if (auto* counter = dynamic_cast<UIFpsCounter*>(m_canvas.getElementAt(i)))
        {
            counter->tick(deltaTime);
        }
    }
}

void UISystem::rebuildScreens(bool rebuildRoot, bool rebuildModal)
{
    // With no builder the elements are the game's own, and nothing would put
    // them back.
    const GameScreen root  = m_rootScreen;
    const GameScreen modal = getTopModalScreen();
    rebuildRoot  = rebuildRoot && resolveBuilder(root);
    rebuildModal = rebuildModal && resolveBuilder(modal);
    if (!rebuildRoot && !rebuildModal)
    {
        return;
    }
    const ScreenPlace rootPlace  = placeOn(m_canvas, m_focusedElement);
    const ScreenPlace modalPlace = placeOn(m_modalCanvas, m_focusedElement);
    dropInputTargets();  // the elements they may point at are rebuilt
    if (rebuildRoot)
    {
        m_canvas.clear();
        buildScreen(root, m_canvas);
    }
    if (rebuildModal)
    {
        m_modalCanvas.clear();
        buildScreen(modal, m_modalCanvas);
    }

    UIElement* rootFocus  = returnToPlace(m_canvas, rootPlace);
    UIElement* modalFocus = returnToPlace(m_modalCanvas, modalPlace);
    setFocusedElement(modalFocus != nullptr ? modalFocus : rootFocus);
    if (rootPlace.focusShows || modalPlace.focusShows)
    {
        revealFocusedElement();  // fewer rows may fit than before
    }

    if (rebuildRoot)
    {
        onScreenRebuilt.emit(root);
    }
    if (rebuildModal)
    {
        onScreenRebuilt.emit(modal);
    }
}

void UISystem::buildScreen(GameScreen screen, UICanvas& canvas)
{
    if (auto builder = resolveBuilder(screen))
    {
        builder(canvas, themeFor(screen), m_textRenderer, *this);
    }
    if (usesDesignCanvas(screen))
    {
        m_menuToasts.clear();
        buildNotificationStack(m_menuToasts, themeFor(screen));
    }
}

UITheme& UISystem::themeFor(GameScreen screen)
{
    return usesDesignCanvas(screen) && m_menuEnlargement != 1.0f ? m_menuTheme : m_theme;
}

void UISystem::fitMenusToWindow(int windowWidth, int windowHeight)
{
    m_windowWidth  = windowWidth;
    m_windowHeight = windowHeight;
    m_menuMapping = UIDesignMapping::forWindow(windowWidth, windowHeight);
    if (m_menuMapping.textEnlargement(scaleFactorOf(m_scalePreset)) == m_menuEnlargement)
    {
        return;
    }
    rebuildMenuTheme();
    rebuildScreens(usesDesignCanvas(m_rootScreen), usesDesignCanvas(getTopModalScreen()));
}

void UISystem::setBaseTheme(const UITheme& base)
{
    m_baseTheme = base;
    rebuildTheme();
}

void UISystem::markOpenScreensStale()
{
    m_textStale = m_textStale || m_rootScreen != GameScreen::None || !m_modalStack.empty();
}

void UISystem::changeScalePreset(UIScalePreset preset)
{
    if (preset != m_scalePreset)
    {
        markOpenScreensStale();
    }
    m_scalePreset = preset;
}

void UISystem::changeHighContrast(bool enabled)
{
    if (enabled != m_highContrast)
    {
        markOpenScreensStale();
    }
    m_highContrast = enabled;
}

void UISystem::setScalePreset(UIScalePreset preset)
{
    changeScalePreset(preset);
    rebuildTheme();
}

void UISystem::setHighContrastMode(bool enabled)
{
    changeHighContrast(enabled);
    rebuildTheme();
}

void UISystem::setReducedMotion(bool enabled)
{
    m_reducedMotion = enabled;
    rebuildTheme();
}

void UISystem::applyAccessibilityBatch(UIScalePreset scale,
                                        bool highContrast,
                                        bool reducedMotion)
{
    changeScalePreset(scale);
    changeHighContrast(highContrast);
    m_reducedMotion = reducedMotion;
    rebuildTheme();
}

void UISystem::rebuildTheme()
{
    UITheme t = m_baseTheme.withScale(scaleFactorOf(m_scalePreset));
    if (m_highContrast)
    {
        t = t.withHighContrast();
    }
    if (m_reducedMotion)
    {
        t = t.withReducedMotion();
    }
    m_theme = t;
    rebuildMenuTheme();
}

void UISystem::rebuildMenuTheme()
{
    m_menuEnlargement = m_menuMapping.textEnlargement(scaleFactorOf(m_scalePreset));
    m_menuTheme = m_theme.withScale(m_menuEnlargement);
}

void UISystem::renderUI(int screenWidth, int screenHeight)
{
    fitMenusToWindow(screenWidth, screenHeight);

    // Phase 10.7 slice B2 — subtitles share the overlay pass. They
    // run when the engine has captions active, even if the
    // canvas is empty (accessibility baseline must not depend on
    // game code populating a UICanvas first).
    const bool rootHasElements  = m_canvas.getElementCount() > 0;
    const bool modalHasElements = m_modalCanvas.getElementCount() > 0;
    const bool worldHasVisible  = hasVisibleElement(m_worldCanvas);
    // Not over a menu: they would hide its buttons, and their time stands
    // still with the game's, so they are back when it closes.
    const bool hasSubtitles =
        m_engine != nullptr && !isMenuOpen() &&
        !m_engine->getSubtitleQueue().activeSubtitles().empty();
    if (!m_spriteBatch.isInitialized() ||
        (!rootHasElements && !modalHasElements && !worldHasVisible && !hasSubtitles))
    {
        return;
    }

    const UIOverlayGlState overlayState(screenWidth, screenHeight);

    // Phase 10.9 Pe1 — text is batched: each widget's `renderText2D` call
    // accumulates and is drawn in one upload + draw at `endBatch2D`.
    // The engine injects its own text renderer as `m_textRenderer`, which is
    // what the widgets draw with.
    TextRenderer* textPtrForBatch = m_textRenderer;
    if (textPtrForBatch == nullptr && m_engine != nullptr)
    {
        textPtrForBatch = m_engine->getRenderer().getTextRenderer();
    }

    // World labels, the root canvas, then the modal over it — each a layer
    // of its own, so the modal covers the root's text and not only its
    // panels (3D_E-0749).
    renderUICanvasLayers({worldHasVisible ? &m_worldCanvas : nullptr,
                          {rootHasElements ? &m_canvas : nullptr,
                           usesDesignCanvas(m_rootScreen)},
                          {modalHasElements ? &m_modalCanvas : nullptr,
                           usesDesignCanvas(getTopModalScreen())}},
                         m_spriteBatch, textPtrForBatch, screenWidth, screenHeight);

    // 3D_E-0035: an open dropdown list is its own layer over both canvases,
    // so the widgets below its box never cover it.
    if (m_openDropdown != nullptr && !m_openDropdown->open)
    {
        m_openDropdown = nullptr;
    }
    if (m_openDropdown != nullptr)
    {
        // It opened from the active canvas; a screen change would have closed it.
        drawLayer(m_spriteBatch, textPtrForBatch, screenWidth, screenHeight,
                  activeOnDesignCanvas(),
                  [this](int width, int height)
                  { m_openDropdown->renderOpenList(m_spriteBatch, width, height); });
    }

    // A menu's notifications are a layer of their own too, over whatever the
    // menu, or a game's own builder for it, has put there.
    if (menuShowsToasts())
    {
        renderUICanvasLayers({{&m_menuToasts, true}}, m_spriteBatch, textPtrForBatch,
                             screenWidth, screenHeight);
    }

    // Subtitles last so they sit on top of the HUD. Layout is computed
    // against the text renderer's actual font pixel size so plate
    // width matches rendered glyph width byte-for-byte.
    if (hasSubtitles && textPtrForBatch != nullptr && textPtrForBatch->isInitialized())
    {
        TextRenderer& text = *textPtrForBatch;
        text.beginBatch2D(screenWidth, screenHeight);
        m_spriteBatch.begin(screenWidth, screenHeight);
        SubtitleLayoutParams params;
        params.screenWidth   = screenWidth;
        params.screenHeight  = screenHeight;
        params.fontPixelSize = text.getFont().getPixelSize();
        params.fontTextHeightPx = text.getTextHeight();
        params.highContrast  = m_highContrast;
        auto lines = computeSubtitleLayout(
            m_engine->getSubtitleQueue(),
            params,
            [&text](const std::string& s) { return text.measureTextWidth(s); });
        m_engine->getSubtitleQueue().showOnlyNewest(lines.size());
        renderSubtitles(lines, m_spriteBatch, text,
                        screenWidth, screenHeight);  // ends the sprite batch
        text.endBatch2D();
    }
}

void renderUICanvasLayers(std::initializer_list<UICanvasLayer> layers,
                          SpriteBatchRenderer& batch, TextRenderer* text,
                          int screenWidth, int screenHeight)
{
    for (const UICanvasLayer& layer : layers)
    {
        if (layer.canvas == nullptr)
        {
            continue;
        }
        drawLayer(batch, text, screenWidth, screenHeight, layer.onDesignCanvas,
                  [&batch, &layer](int width, int height)
                  { layer.canvas->render(batch, width, height); });
    }
}

// -- Phase 10 slice 12.2: screen-stack machinery ----------------------------

void UISystem::updateMouseHit(const glm::vec2& cursor, int screenWidth, int screenHeight)
{
    fitMenusToWindow(screenWidth, screenHeight);
    const auto hits = [&](const UICanvas& canvas, GameScreen screen)
    {
        return usesDesignCanvas(screen)
            ? canvas.hitTest(m_menuMapping.toCanvas(cursor), kDesignCanvasWidth,
                             kDesignCanvasHeight)
            : canvas.hitTest(cursor, screenWidth, screenHeight);
    };
    // Modal canvas takes priority when present — a click that hits the
    // modal must not also register on the root canvas underneath.
    m_cursorOverInteractive = hits(m_modalCanvas, getTopModalScreen())
                           || hits(m_canvas, m_rootScreen);
}

void UISystem::setScreenBuilder(GameScreen screen, ScreenBuilder builder)
{
    if (builder)
    {
        m_screenBuilders[screen] = std::move(builder);
    }
    else
    {
        m_screenBuilders.erase(screen);
    }
}

UISystem::ScreenBuilder UISystem::defaultBuilderFor(GameScreen screen)
{
    switch (screen)
    {
        case GameScreen::MainMenu:
            return [](UICanvas& c, const UITheme& th, TextRenderer* tr, UISystem& ui)
            {
                buildMainMenu(c, th, tr, ui);
            };
        case GameScreen::Paused:
            return [](UICanvas& c, const UITheme& th, TextRenderer* tr, UISystem& ui)
            {
                buildPauseMenu(c, th, tr, ui);
            };
        case GameScreen::Settings:
            return [](UICanvas& c, const UITheme& th, TextRenderer* tr, UISystem& ui)
            {
                buildSettingsMenu(c, th, tr, ui);
            };
        case GameScreen::Playing:
            // Default HUD: crosshair + FPS counter (hidden) + interaction
            // prompt anchor + top-right notification stack. Game projects
            // override with `setScreenBuilder` to add health bar, inventory,
            // minimap, etc. on top of this baseline (slice 12.4).
            return [](UICanvas& c, const UITheme& th, TextRenderer* tr, UISystem& ui)
            {
                buildDefaultHud(c, th, tr, ui);
            };
        case GameScreen::None:
        case GameScreen::Loading:
        case GameScreen::Exiting:
            // No built-in prefab for these — games supply their own via
            // setScreenBuilder. Loading is a splash screen the game
            // project decorates; None/Exiting intentionally render nothing.
            return {};
    }
    return {};
}

UISystem::ScreenBuilder UISystem::resolveBuilder(GameScreen screen) const
{
    const auto it = m_screenBuilders.find(screen);
    if (it != m_screenBuilders.end() && it->second)
    {
        return it->second;
    }
    return defaultBuilderFor(screen);
}

void UISystem::setRootScreen(GameScreen screen)
{
    // Clear any modals and the root canvas before rebuilding. Modal capture
    // is dropped — the caller can re-raise a modal by pushing one.
    dropInputTargets();  // 3D_E-0745: the canvases they point into go
    m_modalStack.clear();
    m_focusUnderModals.clear();
    m_modalCanvas.clear();
    m_canvas.clear();
    m_modalCapture = false;

    if (screen == GameScreen::MainMenu && m_engine != nullptr)
    {
        // The game is over: what was being said must not go on in the next one.
        m_engine->getSubtitleQueue().clear();
    }

    m_rootScreen = screen;
    buildScreen(screen, m_canvas);
    onRootScreenChanged.emit(screen);
}

void UISystem::pushModalScreen(GameScreen screen)
{
    // The modal-stack model is single-slot in slice 12.2 — the existing
    // canvas gets rebuilt for each push/pop. Deeper stacks arrive in a
    // later slice if a design calls for nested dialogs.
    m_focusUnderModals.push_back(placeOn(activeCanvas(), m_focusedElement).focusIndex);
    dropInputTargets();  // 3D_E-0745: may point into the old modal
    m_modalCanvas.clear();
    m_modalStack.push_back(screen);
    buildScreen(screen, m_modalCanvas);
    m_modalCapture = true;
    onModalPushed.emit(screen);
}

void UISystem::popModalScreen()
{
    if (m_modalStack.empty())
    {
        return;
    }
    const GameScreen popped = m_modalStack.back();
    m_modalStack.pop_back();
    const int focusIndex = m_focusUnderModals.back();
    m_focusUnderModals.pop_back();
    dropInputTargets();  // 3D_E-0745: may point into the popped modal
    m_modalCanvas.clear();

    if (m_modalStack.empty())
    {
        m_modalCapture = false;
    }
    else
    {
        buildScreen(m_modalStack.back(), m_modalCanvas);
    }

    setFocusedElement(elementAt(collectTabOrderFromCanvas(activeCanvas()), focusIndex));
    revealFocusedElement();
    onModalPopped.emit(popped);
}

bool UISystem::isMenuOpen() const
{
    return !m_modalStack.empty() || m_rootScreen == GameScreen::MainMenu
        || m_rootScreen == GameScreen::Paused || m_rootScreen == GameScreen::Settings;
}

void UISystem::applyIntent(GameScreenIntent intent)
{
    const GameScreen current = getCurrentScreen();
    const GameScreen next    = applyGameScreenIntent(current, intent);
    if (next == current)
    {
        return;  // Invalid intent for this screen — pure function is total.
    }
    Logger::info(std::string("[UISystem] ") + gameScreenIntentLabel(intent) + ": "
                 + gameScreenLabel(current) + " -> " + gameScreenLabel(next));

    // Modal close: pop (do not touch the root). The pure function maps
    // Settings + CloseSettings → MainMenu, but the real "return to
    // previous" semantics lives here: the root screen under the modal is
    // preserved by construction, so popping is always correct.
    if (!m_modalStack.empty() && intent == GameScreenIntent::CloseSettings)
    {
        popModalScreen();
        return;
    }

    // Modal open: Settings stacks on top of MainMenu or Paused.
    if (intent == GameScreenIntent::OpenSettings && next == GameScreen::Settings)
    {
        pushModalScreen(GameScreen::Settings);
        return;
    }

    // Everything else is a root-screen change.
    setRootScreen(next);
}

// ---------------------------------------------------------------------------
// Phase 10.9 Slice 3 S4: keyboard navigation.
// ---------------------------------------------------------------------------

void UISystem::setFocusedElement(UIElement* el)
{
    if (m_focusedElement == el)
    {
        return;
    }
    if (m_openDropdown != el)
    {
        closeOpenDropdown();
    }
    if (m_focusedElement != nullptr)
    {
        m_focusedElement->focused = false;
    }
    m_focusedElement = el;
    if (m_focusedElement != nullptr)
    {
        m_focusedElement->focused = true;
    }
}

bool UISystem::handleKey(int key, int mods, bool isRepeat)
{
    // Tab order: modal takes precedence iff it has at least one
    // interactive element (an empty modal canvas — rare, programmatic
    // — must not black-hole keyboard navigation).
    auto order = collectTabOrderFromCanvas(m_modalCanvas);
    if (order.empty())
    {
        order = collectTabOrderFromCanvas(m_canvas);
    }

    auto advance = [&](int step)
    {
        if (order.empty())
        {
            return;
        }
        const auto it = std::find(order.begin(), order.end(), m_focusedElement);
        // No existing focus: a forward step seeds at 0, a backward
        // step seeds at the end.
        size_t at = (it != order.end()) ? static_cast<size_t>(it - order.begin())
                  : (step >= 0)         ? order.size() - 1u
                                        : 0u;
        for (size_t tried = 0; tried < order.size(); ++tried)
        {
            at = (at + (step >= 0 ? 1u : order.size() - 1u)) % order.size();
            if (order[at]->isEnabled())
            {
                setFocusedElement(order[at]);
                revealFocusedElement();
                return;
            }
        }
    };

    const bool shift = (mods & GLFW_MOD_SHIFT) != 0;
    const bool listOpen = m_openDropdown != nullptr && m_openDropdown->open;

    switch (key)
    {
        case GLFW_KEY_ESCAPE:
            closeOpenDropdown();
            return listOpen;
        case GLFW_KEY_TAB:
            closeOpenDropdown();
            advance(shift ? -1 : +1);
            return true;
        case GLFW_KEY_RIGHT:
        case GLFW_KEY_LEFT:
        {
            // 3D_E-0035: a focused slider or dropdown takes Left / Right.
            const int direction = (key == GLFW_KEY_RIGHT) ? +1 : -1;
            if (m_focusedElement == nullptr || !m_focusedElement->adjust(direction))
            {
                advance(direction);
            }
            return true;
        }
        case GLFW_KEY_DOWN:
        case GLFW_KEY_UP:
        {
            const int direction = (key == GLFW_KEY_DOWN) ? +1 : -1;
            if (listOpen)
            {
                m_openDropdown->adjust(direction);
            }
            else
            {
                advance(direction);
            }
            return true;
        }
        case GLFW_KEY_ENTER:
        case GLFW_KEY_KP_ENTER:
        case GLFW_KEY_SPACE:
            if (m_focusedElement != nullptr)
            {
                // 3D_E-0746: a disabled element swallows the key and does nothing.
                // Held down, the key activates once, not over and over.
                if (m_focusedElement->isEnabled() && !isRepeat)
                {
                    // Read before activating: activation may change screens.
                    auto* dropdown = dynamic_cast<UIDropdown*>(m_focusedElement);
                    const std::uint32_t generation = m_inputGeneration;
                    m_focusedElement->activate();
                    if (dropdown != nullptr && generation == m_inputGeneration)
                    {
                        // 3D_E-0035: a list opened from the keyboard is drawn
                        // and takes the next mouse press, like a clicked one.
                        m_openDropdown = dropdown->open ? dropdown : nullptr;
                        m_openDropdownAbsPos = dropdown->lastAbsolutePosition();
                    }
                }
                return true;
            }
            // No focused element: the key was not consumed — lets game
            // code still react to Enter / Space for non-UI bindings.
            return false;
        default:
            return false;
    }
}

void UISystem::dropInputTargets()
{
    m_focusedElement = nullptr;
    m_pressedElement = nullptr;
    m_openDropdown   = nullptr;
    ++m_inputGeneration;
}

bool UISystem::handleMousePress(const glm::vec2& cursor, int screenWidth, int screenHeight)
{
    fitMenusToWindow(screenWidth, screenHeight);
    m_pressedElement = nullptr;
    const bool onDesignCanvas = activeOnDesignCanvas();
    m_pressedMapping = onDesignCanvas ? m_menuMapping : UIDesignMapping{};
    const glm::vec2 point = m_pressedMapping.toCanvas(cursor);

    if (m_openDropdown != nullptr && m_openDropdown->open)
    {
        UIDropdown* dropdown = m_openDropdown;
        m_openDropdown = nullptr;
        dropdown->pointerPress(point - m_openDropdownAbsPos);  // pick a row, or close
        return true;
    }

    glm::vec2 absPos(0.0f);
    UIElement* hit = activeCanvas().findInteractiveAt(
        point, onDesignCanvas ? kDesignCanvasWidth : screenWidth,
        onDesignCanvas ? kDesignCanvasHeight : screenHeight, absPos);
    if (hit == nullptr)
    {
        return false;
    }

    setFocusedElement(hit);
    if (!hit->isEnabled())
    {
        return true;
    }

    // Read before the press: the press may change screens and destroy `hit`.
    auto* dropdown = dynamic_cast<UIDropdown*>(hit);
    const std::uint32_t generation = m_inputGeneration;
    hit->pointerPress(point - absPos);
    if (generation != m_inputGeneration)
    {
        return true;
    }

    m_pressedElement = hit;
    m_pressedAbsPos  = absPos;
    if (dropdown != nullptr && dropdown->open)
    {
        m_openDropdown       = dropdown;
        m_openDropdownAbsPos = absPos;
    }
    return true;
}

void UISystem::closeOpenDropdown()
{
    if (m_openDropdown != nullptr)
    {
        m_openDropdown->open = false;
        m_openDropdown = nullptr;
    }
}

void UISystem::revealFocusedElement()
{
    for (UIScrollRows* rows : collectScrollRows(activeCanvas()))
    {
        if (rows->reveal(m_focusedElement))
        {
            closeOpenDropdown();
        }
    }
}

bool UISystem::handleMouseScroll(double yOffset)
{
    const int rows = -static_cast<int>(std::lround(yOffset));
    if (m_openDropdown != nullptr && m_openDropdown->open && m_openDropdown->scrollList(rows))
    {
        return true;
    }
    const std::vector<UIScrollRows*> scrollers = collectScrollRows(activeCanvas());
    for (UIScrollRows* scroller : scrollers)
    {
        if (scroller->scrollRows(rows))
        {
            closeOpenDropdown();
        }
    }
    return !scrollers.empty();
}

void UISystem::handleMouseMove(const glm::vec2& cursor)
{
    if (m_pressedElement != nullptr)
    {
        m_pressedElement->pointerDrag(m_pressedMapping.toCanvas(cursor) - m_pressedAbsPos);
    }
}

void UISystem::handleMouseRelease()
{
    m_pressedElement = nullptr;
}

} // namespace Vestige
