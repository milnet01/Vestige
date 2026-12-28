// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ui_system.h
/// @brief Domain system for in-game UI and HUD rendering.
#pragma once

#include "core/i_system.h"
#include "ui/game_screen.h"
#include "ui/sprite_batch_renderer.h"
#include "ui/ui_canvas.h"
#include "ui/ui_design_canvas.h"
#include "ui/ui_notification_toast.h"
#include "ui/ui_signal.h"
#include "ui/ui_theme.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <functional>
#include <initializer_list>
#include <string>
#include <unordered_map>
#include <vector>

namespace Vestige
{

class TextRenderer;
class UIDropdown;

/// @brief Manages in-game UI rendering (separate from ImGui editor).
///
/// Owns the SpriteBatchRenderer for batched 2D quad drawing and a UICanvas
/// for element hierarchy. Renders as a 2D overlay after the 3D scene in
/// PLAY mode. The editor (EDIT mode) uses ImGui instead.
class UISystem : public ISystem
{
public:
    UISystem() = default;

    // -- ISystem interface --
    const std::string& getSystemName() const override { return m_name; }
    bool initialize(Engine& engine) override;
    void shutdown() override;
    void update(float deltaTime) override;
    bool runsInRealTime() const override { return true; }

    /// @brief UI runs in the Render phase so screen-stack / canvas /
    ///        ImGui-frame state is prepared after every domain-system
    ///        update has settled — anything else trying to read or
    ///        mutate UI state during its own update sees a stable view
    ///        from the previous frame, not a half-applied one
    ///        (Phase 10.9 Slice 11 Sy1).
    UpdatePhase getUpdatePhase() const override { return UpdatePhase::Render; }

    // -- Accessors --
    SpriteBatchRenderer& getSpriteBatchRenderer() { return m_spriteBatch; }
    const SpriteBatchRenderer& getSpriteBatchRenderer() const { return m_spriteBatch; }
    UICanvas& getCanvas() { return m_canvas; }
    const UICanvas& getCanvas() const { return m_canvas; }

    /// @brief Labels that hang in the 3D world, such as interaction prompts.
    ///        Drawn under the screens' canvases, and kept when a screen
    ///        changes (getCanvas() is emptied then). Costs nothing while
    ///        every element in it is hidden. Elements live until shutdown().
    UICanvas& getWorldCanvas() { return m_worldCanvas; }

    /// @brief The text renderer the UI draws with; null when there is none.
    TextRenderer* getTextRenderer() const { return m_textRenderer; }

    /// @brief Renders the UI overlay. Called from the engine render loop.
    /// @param screenWidth Viewport width.
    /// @param screenHeight Viewport height.
    void renderUI(int screenWidth, int screenHeight);

    /// @brief Whether the UI wants to capture input.
    ///
    /// Returns true if **either**:
    /// (a) `setModalCapture(true)` is in effect (e.g. a pause menu is open), or
    /// (b) the cursor is over an interactive UI element (set via
    ///     `updateMouseHit()`).
    ///
    /// Game input handlers should consult this each frame and skip movement /
    /// look / fire bindings when it returns true so a click on a UI button
    /// does not also trigger a fire action.
    bool wantsCaptureInput() const { return m_modalCapture || m_cursorOverInteractive; }

    /// @brief Pins input capture on for modal UI (pause menu, dialog, etc.).
    /// @param modal true to suppress all game input until cleared.
    void setModalCapture(bool modal) { m_modalCapture = modal; }

    /// @brief True when modal capture is currently active.
    bool isModalCapture() const { return m_modalCapture; }

    /// @brief Updates the "cursor over interactive element" cache.
    /// Call once per frame from the engine input loop with the current cursor.
    /// @param cursor Screen-space cursor position (pixels).
    /// @param screenWidth Viewport width.
    /// @param screenHeight Viewport height.
    void updateMouseHit(const glm::vec2& cursor, int screenWidth, int screenHeight);

    /// @brief Returns the active theme (mutable so game code can override per-field).
    ///
    /// Note: a subsequent call to `setScalePreset` / `setHighContrastMode` /
    /// `setBaseTheme` rebuilds the active theme from the stored base, which
    /// discards per-field overrides applied through this accessor. To keep
    /// overrides across accessibility toggles, bake them into the base
    /// theme via `setBaseTheme`.
    UITheme& getTheme() { return m_theme; }
    const UITheme& getTheme() const { return m_theme; }

    /// @brief The theme the root screen was built with: `getTheme()`, or its
    ///        enlarged copy while a menu is shown in a window smaller than the
    ///        design canvas (`UIDesignMapping::textEnlargement`).
    UITheme& getRootTheme() { return themeFor(m_rootScreen); }

    /// @brief Returns the stored base theme — the unscaled, non-high-contrast
    ///        palette that every accessibility transform composes on top of.
    const UITheme& getBaseTheme() const { return m_baseTheme; }

    /// @brief Replaces the base theme. Rebuilds the active theme immediately
    ///        so current scale / high-contrast selections stay applied.
    void setBaseTheme(const UITheme& base);

    /// @brief Applies a UI scale preset (Phase 10 accessibility).
    ///
    /// 1.0× / 1.25× / 1.5× / 2.0× of every pixel-size field on the theme.
    /// Partially-sighted users should select 1.5× (the minimum recommended
    /// in Phase 10) or 2.0×.
    void setScalePreset(UIScalePreset preset);

    /// @brief Returns the currently selected scale preset.
    UIScalePreset getScalePreset() const { return m_scalePreset; }

    /// @brief Toggles high-contrast UI mode (Phase 10 accessibility).
    ///
    /// Swaps the palette for a pure-black-on-white register with saturated
    /// accent colours. Sizing stays under scale-preset control so users can
    /// combine high-contrast + 2.0× if needed. A change rebuilds the open
    /// screens on the next `update`.
    void setHighContrastMode(bool enabled);

    /// @brief True when high-contrast mode is currently applied.
    bool isHighContrastMode() const { return m_highContrast; }

    /// @brief Toggles reduced-motion UI mode (Phase 10 photosensitivity
    ///        safe mode).
    ///
    /// Zeros `transitionDuration` on the active theme so UI transitions
    /// snap instead of easing. Composes with `setScalePreset` and
    /// `setHighContrastMode` so users can run any combination of the
    /// three accessibility toggles simultaneously.
    void setReducedMotion(bool enabled);

    /// @brief True when reduced-motion mode is currently applied.
    bool isReducedMotion() const { return m_reducedMotion; }

    /// @brief Phase 10 slice 13.3: apply the three accessibility
    ///        toggles in one rebuild.
    ///
    /// `setScalePreset`, `setHighContrastMode`, and `setReducedMotion`
    /// each call `rebuildTheme()` individually — convenient for the
    /// editor's live toggles but wasteful when the Settings apply path
    /// wants to push all three values at once (fresh load, Apply, or
    /// Restore Defaults). This batch setter updates the three fields
    /// then runs `rebuildTheme()` exactly once.
    ///
    /// Equivalent to calling the three individual setters; use it when
    /// you have all three values up front.
    void applyAccessibilityBatch(UIScalePreset scale,
                                  bool highContrast,
                                  bool reducedMotion);

    // -- Phase 10 slice 12.2: game-screen state machine + modal stack --

    /// @brief Injects the text renderer used by screen builders.
    ///
    /// Builders populate the canvas with labels that need a `TextRenderer`
    /// to rasterize. Engine wires this to `Renderer::getTextRenderer()`
    /// during initialize. Tests may leave it null — builders tolerate
    /// null by skipping glyph rendering.
    void setTextRenderer(TextRenderer* textRenderer) { m_textRenderer = textRenderer; }

    /// @brief Builder callback type. Receives the target canvas + theme +
    ///        text renderer + back-reference to this UISystem (so the
    ///        prefab can wire button onClick signals to `applyIntent`).
    ///        Ownership of widgets stays with the canvas.
    using ScreenBuilder = std::function<void(UICanvas&, const UITheme&,
                                             TextRenderer*, UISystem&)>;

    /// @brief Register a custom builder for a given screen. Overrides the
    ///        default prefab (e.g. game code can swap `buildPauseMenu` for
    ///        a studio-branded pause screen without touching engine code).
    ///        Pass an empty `ScreenBuilder{}` to clear a previous override.
    void setScreenBuilder(GameScreen screen, ScreenBuilder builder);

    /// @brief Sets the root screen. Clears any stacked modals and rebuilds
    ///        the canvas via the registered prefab factory. Passing
    ///        `GameScreen::None` clears the canvas — used by the editor /
    ///        headless harnesses that drive widgets directly.
    void setRootScreen(GameScreen screen);

    /// @brief Pushes a modal screen on top of the root (Settings, confirm
    ///        dialog). The modal canvas is built and rendered on top of
    ///        the root canvas. Modal capture is enabled automatically.
    void pushModalScreen(GameScreen screen);

    /// @brief Pops the top modal. If the stack is empty, this is a no-op.
    ///        When the last modal is popped, modal capture clears. The
    ///        keyboard focus goes back to the control that had it when the
    ///        modal opened.
    void popModalScreen();

    /// @brief Returns the current root screen. Defaults to `GameScreen::None`.
    GameScreen getRootScreen() const { return m_rootScreen; }

    /// @brief Returns the top-of-stack modal screen, or `GameScreen::None`
    ///        if no modal is active.
    GameScreen getTopModalScreen() const
    {
        return m_modalStack.empty() ? GameScreen::None : m_modalStack.back();
    }

    /// @brief Returns the effective current screen — top modal if any,
    ///        otherwise the root.
    GameScreen getCurrentScreen() const
    {
        return m_modalStack.empty() ? m_rootScreen : m_modalStack.back();
    }

    /// @brief True while a menu covers the game: the main or pause menu, or
    ///        any modal. No caption is drawn then. Reaching the main menu drops
    ///        them.
    bool isMenuOpen() const;

    /// @brief Applies an intent via the pure state machine, then reconciles
    ///        the canvas to match. This is the call site game code should
    ///        use — buttons, hotkeys, engine events all funnel through it.
    ///
    /// Routing:
    /// - `OpenSettings` from a non-modal screen → pushes `Settings` modal.
    /// - `CloseSettings` while a modal is on top → pops the modal
    ///   (preserves the root, matching the design's "return to previous").
    /// - Any other state change → replaces the root screen.
    /// - No-op intents (rejected by the pure function) return silently.
    void applyIntent(GameScreenIntent intent);

    /// @brief Access to the modal canvas, for introspection and tests.
    UICanvas& getModalCanvas() { return m_modalCanvas; }
    const UICanvas& getModalCanvas() const { return m_modalCanvas; }

    /// @brief The notifications over a menu, for introspection and tests.
    UICanvas& getMenuToastCanvas() { return m_menuToasts; }

    // -- Phase 10.9 Slice 3 S4: keyboard navigation + focus ring --

    /// @brief Returns the currently keyboard-focused element, or nullptr.
    ///
    /// The pointer lifetime matches the element's lifetime in the
    /// canvas; callers should not dereference after clearing the
    /// canvas or popping a modal that owned the element. Typical
    /// consumers read this in the render or input pass and do not
    /// retain it.
    UIElement* getFocusedElement() const { return m_focusedElement; }

    /// @brief The element holding the current mouse press, or null (3D_E-0746).
    UIElement* getPressedElement() const { return m_pressedElement; }

    /// @brief Sets keyboard focus explicitly.
    ///
    /// Clears the previous focused element's `focused` flag and sets
    /// the new one's, and closes the open dropdown list of any other
    /// element. Passing `nullptr` clears focus. The caller is
    /// responsible for ensuring @a el belongs to either `getCanvas()`
    /// or `getModalCanvas()` — no reachability check is performed.
    void setFocusedElement(UIElement* el);

    /// @brief 3D_E-0024 — marks the open screens' text stale; the next
    ///        `update` rebuilds the root screen and the top modal with their
    ///        current builders, emitting `onScreenRebuilt` and no
    ///        screen-change signal. A screen with no builder is left as it is.
    ///        Called by the
    ///        `LanguageChangedEvent` handler, which is published synchronously
    ///        inside `setLanguage` — rebuilding there could clear a canvas a
    ///        click callback is iterating.
    void markTextStale() { m_textStale = true; }

    /// @brief Consumes a GLFW key event for keyboard UI navigation.
    ///
    /// Routing (desktop convention):
    ///   * `GLFW_KEY_TAB`                    → next element (wraps).
    ///   * `GLFW_KEY_TAB` + `GLFW_MOD_SHIFT` → previous (wraps).
    ///   * `GLFW_KEY_DOWN`, `GLFW_KEY_RIGHT` → next.
    ///   * `GLFW_KEY_UP`,   `GLFW_KEY_LEFT`  → previous.
    ///   * `GLFW_KEY_ENTER`, `GLFW_KEY_KP_ENTER`, `GLFW_KEY_SPACE`
    ///     → fires the focused element's `onClick` (if any).
    ///
    /// While a dropdown's list is open, the arrow keys move its highlight,
    /// Enter / Space picks the highlighted option, and `GLFW_KEY_ESCAPE`
    /// closes the list without picking (else Escape is not consumed). The
    /// list closes when the focus leaves its dropdown.
    ///
    /// Tab order is built by walking the active canvas (modal if any
    /// interactive element sits in the modal canvas, else the root)
    /// in insertion order, descending into children, skipping
    /// invisible subtrees and non-interactive elements, and the focus
    /// steps over disabled ones. Modal-active
    /// traversal is trapped to the modal canvas — root elements are
    /// unreachable until the modal closes.
    ///
    /// Returns true iff the key was consumed by the UI (so the game
    /// input handler skips its own binding for that key). Keys the
    /// UI doesn't care about (letters, F-keys, etc.) return false.
    ///
    /// @param isRepeat The key is held down: the arrows and Tab go on, and
    ///        Enter / Space is consumed and does nothing more.
    bool handleKey(int key, int mods, bool isRepeat = false);

    /// @brief 3D_E-0746 — a left mouse press at @a cursor (screen pixels).
    ///
    /// An open dropdown list takes the press first: a press on one of its
    /// rows picks it, a press anywhere else only closes it. Otherwise the
    /// topmost interactive element under the cursor takes it — from the
    /// modal canvas while a modal is open, never the root canvas under it.
    /// The element becomes the keyboard focus; a disabled one does nothing
    /// else. Returns true iff the UI consumed the press.
    bool handleMousePress(const glm::vec2& cursor, int screenWidth, int screenHeight);

    /// @brief The mouse wheel turned by @a yOffset notches (positive: away
    ///        from the user). Scrolls an open dropdown list that is longer than
    ///        it shows, else the rows of the open screen, one row a
    ///        notch, wheel-up towards the first row. Returns true iff a
    ///        scrolling element is showing, so the wheel is the UI's.
    bool handleMouseScroll(double yOffset);

    /// @brief The mouse moved: continues a drag on the pressed element.
    void handleMouseMove(const glm::vec2& cursor);

    /// @brief The left button was released: ends any drag.
    void handleMouseRelease();

    // -- Phase 10 slice 12.4: notification queue --

    /// @brief Transient notification queue driving the top-right toast
    ///        stack, on the HUD (`buildDefaultHud`) and over the main, pause
    ///        and settings menus. Game events push into
    ///        this queue (`getNotifications().push(...)`) and `UISystem::update`
    ///        advances it each frame using the active theme's
    ///        `transitionDuration` as the fade-in / fade-out ramp. The queue
    ///        does not age while a modal of the game's own covers a HUD that
    ///        shows toasts, so none expires unseen. A game whose HUD has no
    ///        toast slots and draws `active()` itself leaves that to the engine
    ///        while `getCurrentScreen()` is one of those three menus.
    NotificationQueue& getNotifications() { return m_notifications; }
    const NotificationQueue& getNotifications() const { return m_notifications; }

    // Signals — game code hooks without subclassing.
    Signal<GameScreen> onRootScreenChanged;
    Signal<GameScreen> onModalPushed;
    Signal<GameScreen> onModalPopped;
    /// An open screen was built again in place, for a new language, scale,
    /// contrast or window size. Elements added to its canvas outside its
    /// builder are gone; a game that adds some puts them back here.
    Signal<GameScreen> onScreenRebuilt;

private:
    /// @brief Returns the registered builder for @a screen, falling back to
    ///        the built-in default (menu_prefabs::build*). Returns an empty
    ///        function if the screen has no default (e.g. `None`, `Exiting`).
    ScreenBuilder resolveBuilder(GameScreen screen) const;

    /// @brief Fills @a canvas with @a screen's elements, if it has a builder.
    void buildScreen(GameScreen screen, UICanvas& canvas);

    /// @brief The theme @a screen is built with and drawn from.
    UITheme& themeFor(GameScreen screen);

    /// @brief The canvas that takes input: the modal's, or the root's when no
    ///        modal has elements.
    UICanvas& activeCanvas()
    {
        return m_modalCanvas.getElementCount() > 0 ? m_modalCanvas : m_canvas;
    }

    /// @brief True when `activeCanvas()` is laid out on the design canvas.
    bool activeOnDesignCanvas() const
    {
        return usesDesignCanvas(m_modalCanvas.getElementCount() > 0 ? getTopModalScreen()
                                                                    : m_rootScreen);
    }

    /// @brief Rebuilds the open menus when the window's size calls for another
    ///        text enlargement than they were built with.
    void fitMenusToWindow(int windowWidth, int windowHeight);

    /// @brief Dispatches to the built-in `menu_prefabs` default for the
    ///        given screen. Centralised so `setScreenBuilder(…, empty)`
    ///        falls back cleanly.
    static ScreenBuilder defaultBuilderFor(GameScreen screen);

    /// @brief True on a menu that the engine lays out itself (main menu, pause,
    ///        settings): the toasts show over it, on `m_menuToasts`.
    bool menuShowsToasts() const;

    /// @brief True while a modal of the game's own covers the HUD's toasts.
    bool dialogHidesToasts();

    /// @brief Feeds the frame time to every frame-rate readout on the root
    ///        canvas, shown or not, so one that is switched on is up to date.
    void tickFpsCounters(float deltaTime);

    /// @brief Rebuilds the root canvas and the top modal's in place, each when
    ///        asked for and it has a builder. The keyboard focus and the
    ///        scrolled rows stay where they were; a focused row that showed
    ///        still shows, though fewer may fit. Emits `onScreenRebuilt`.
    void rebuildScreens(bool rebuildRoot, bool rebuildModal);

private:
    /// @brief Recomputes `m_theme` from `m_baseTheme` with the current
    ///        scale preset, high-contrast, and reduced-motion flags
    ///        applied, and `m_menuTheme` from it. Idempotent.
    void rebuildTheme();

    /// @brief Recomputes `m_menuTheme` from `m_theme` and `m_menuMapping`.
    void rebuildMenuTheme();

    static inline const std::string m_name = "UI";
    SpriteBatchRenderer m_spriteBatch;
    UICanvas m_canvas;
    UICanvas m_worldCanvas;
    Engine* m_engine = nullptr;
    UITheme m_baseTheme = UITheme::defaultTheme();
    UITheme m_theme     = UITheme::defaultTheme();
    int m_windowWidth  = 0;              ///< The window last seen; 0 before the first.
    int m_windowHeight = 0;
    UIDesignMapping m_menuMapping;       ///< The design canvas in the window last seen.
    float   m_menuEnlargement = 1.0f;    ///< What `m_menuTheme` is enlarged by.
    UITheme m_menuTheme = UITheme::defaultTheme();  ///< The menus' theme unless that is 1.
    UIScalePreset m_scalePreset = UIScalePreset::X1_0;
    bool m_highContrast          = false;
    bool m_reducedMotion         = false;
    bool m_modalCapture          = false;
    bool m_cursorOverInteractive = false;

    // Phase 10 slice 12.2 — screen state machine + modal stack.
    TextRenderer*                             m_textRenderer = nullptr;
    GameScreen                                m_rootScreen   = GameScreen::None;
    UICanvas                                  m_modalCanvas;
    std::vector<GameScreen>                   m_modalStack;
    // For each modal, which control had the focus when it opened: its number in
    // the tab order of the screen below, which may be rebuilt meanwhile; -1: none.
    std::vector<int>                          m_focusUnderModals;
    std::unordered_map<GameScreen, ScreenBuilder> m_screenBuilders;

    // Phase 10 slice 12.4 — transient notification queue (toast stack).
    NotificationQueue m_notifications;
    // The toast slots drawn over the menus, on the design canvas like them.
    UICanvas m_menuToasts;

    // Phase 10.9 Slice 3 S4 — currently keyboard-focused element.
    // Non-owning; points into m_canvas / m_modalCanvas.
    UIElement* m_focusedElement = nullptr;

    // 3D_E-0746 — the element holding the mouse press (a slider being
    // dragged) and the dropdown whose list is open. Non-owning, like
    // m_focusedElement, and dropped with it whenever a canvas is cleared.
    UIElement*  m_pressedElement = nullptr;
    glm::vec2   m_pressedAbsPos{0.0f};
    UIDesignMapping m_pressedMapping;  ///< Maps the drag's cursor onto the pressed canvas.
    UIDropdown* m_openDropdown   = nullptr;
    glm::vec2   m_openDropdownAbsPos{0.0f};
    // Bumped by dropInputTargets(): a click whose handler changed screens
    // has destroyed the element it was dispatched to.
    std::uint32_t m_inputGeneration = 0;

    /// @brief Forgets every pointer into the canvases; called before a clear.
    void dropInputTargets();

    /// @brief Closes the open dropdown list, if any. Its list is drawn where
    ///        the dropdown was when it opened, so it cannot follow a scroll.
    void closeOpenDropdown();

    /// @brief Scrolls the focused element's row into view, if it sits in a
    ///        scrolled-out row.
    void revealFocusedElement();

    /// @brief Makes the next `update` rebuild the open screens, if any: a
    ///        screen's layout and colours are fixed from the theme when built.
    void markOpenScreensStale();

    /// @brief Each stores its setting and marks the open screens stale when it
    ///        changed. The caller rebuilds the theme.
    void changeScalePreset(UIScalePreset preset);
    void changeHighContrast(bool enabled);

    // 3D_E-0024 — set by markTextStale() and by a change of scale or contrast;
    // update() then rebuilds the open screens.
    bool          m_textStale   = false;
    std::uint32_t m_languageSub = 0;  ///< LanguageChangedEvent subscription (0 = none).
};

/// @brief One canvas for `renderUICanvasLayers`.
struct UICanvasLayer
{
    UICanvasLayer(UICanvas* layerCanvas, bool designCanvas = false)
        : canvas(layerCanvas), onDesignCanvas(designCanvas)
    {
    }

    UICanvas* canvas;
    bool      onDesignCanvas;  ///< Laid out on the 1920x1080 design canvas, not in window pixels.
};

/// @brief Draws each canvas as one layer — its sprites, then its text — in
///        the order given, so a later canvas covers an earlier one's text as
///        well as its panels (3D_E-0749). Null entries are skipped. Text is
///        batched per layer when @a text is initialised.
void renderUICanvasLayers(std::initializer_list<UICanvasLayer> layers,
                          SpriteBatchRenderer& batch, TextRenderer* text,
                          int screenWidth, int screenHeight);

} // namespace Vestige
