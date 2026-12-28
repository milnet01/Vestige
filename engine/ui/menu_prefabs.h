// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file menu_prefabs.h
/// @brief Factory functions that populate `UICanvas` instances with the
///        three menu layouts from the `vestige-ui-hud-inworld` Claude Design
///        hand-off.
///
/// Each builder takes a fresh `UICanvas`, the active theme, and the engine's
/// text renderer; populates the canvas with positioned widgets matching the
/// design's React layouts. The overloads that take a `UISystem` also connect
/// the buttons to it; without one the caller connects them.
///
/// The Settings builder makes the chrome only: header, category sidebar,
/// content frame and footer. The engine's own pages (Display, Audio, Controls,
/// Accessibility) go into that frame from `wireSettingsScreen`
/// (ui/graphics_settings_page.h), which the engine calls at start-up.
#pragma once

#include "ui/ui_canvas.h"
#include "ui/ui_theme.h"

#include <array>
#include <functional>
#include <string>
#include <vector>

namespace Vestige
{

class TextRenderer;
class UISystem;

/// @brief Builds the main-menu canvas (cold-start screen).
///
/// Layout: top chrome rule, "VESTIGE" wordmark + 5-item button list on the
/// left, continue card on the right, footer with keyboard shortcut hints.
/// Buttons are: New Walkthrough / Continue / Templates / Settings / Quit.
/// Wire the per-button onClick signals after this function returns.
void buildMainMenu(UICanvas& canvas,
                    const UITheme& theme,
                    TextRenderer* textRenderer);

/// @brief Phase 10 slice 12.2 overload. Builds the layout **and** wires
///        each menu button's `onClick` signal to the matching
///        `UISystem::applyIntent(...)` transition so the menu is
///        interactive as soon as it's constructed:
///        New Walkthrough → `NewWalkthrough`, Continue → `Continue`,
///        Settings → `OpenSettings`, Quit → `QuitToDesktop`.
///        Templates has no intent (per-game concern) and stays inert.
void buildMainMenu(UICanvas& canvas,
                    const UITheme& theme,
                    TextRenderer* textRenderer,
                    UISystem& uiSystem);

/// @brief Builds the pause-menu canvas (in-game overlay).
///
/// Layout: centred 720-px-wide panel with corner brackets, "PAUSED" caption,
/// "The walk is held." headline, and 7 buttons (Resume / Save / Save As /
/// Load / Settings / Quit to Main / Quit to Desktop). The pause scrim and
/// pause-bars decoration are drawn by the engine render pass — this builder
/// only populates the panel and its buttons.
void buildPauseMenu(UICanvas& canvas,
                     const UITheme& theme,
                     TextRenderer* textRenderer);

/// @brief Phase 10 slice 12.2 overload. Builds the layout **and** wires
///        each pause button's `onClick` signal to `UISystem::applyIntent`:
///        Resume → `Resume`, Settings → `OpenSettings`, Quit to Main →
///        `QuitToMain`, Quit to Desktop → `QuitToDesktop`. Save / Save As /
///        Load are disabled until a save system exists.
void buildPauseMenu(UICanvas& canvas,
                     const UITheme& theme,
                     TextRenderer* textRenderer,
                     UISystem& uiSystem);

/// @brief Builds the settings-menu chrome (modal full-bleed panel).
///
/// Every part's place comes from `SettingsPageLayout::frameFor`.
///
/// Layout: header with "Settings" title + ESC close button,
/// category sidebar (Display / Audio / Controls / Gameplay /
/// Accessibility) and content area on the right, footer with
/// Restore Defaults / Revert / Apply buttons + dirty indicator.
///
/// **Per-category controls are not added here.** `wireSettingsScreen` adds the
/// engine's own pages; a game with its own settings screen appends its widgets
/// to the canvas after this function returns, and keeps the same framing.
/// Nothing in this overload reacts.
void buildSettingsMenu(UICanvas& canvas,
                        const UITheme& theme,
                        TextRenderer* textRenderer);

/// @brief Phase 10 slice 12.2 overload. Builds the chrome **and** wires
///        the header `ESC CLOSE` button's `onClick` signal to
///        `UISystem::applyIntent(CloseSettings)`. Restore Defaults /
///        Revert / Apply stay inert: pass `SettingsMenuActions` to the
///        overload below to make them work.
void buildSettingsMenu(UICanvas& canvas,
                        const UITheme& theme,
                        TextRenderer* textRenderer,
                        UISystem& uiSystem);

/// @brief One category in the Settings sidebar.
struct SettingsCategoryInfo
{
    const char* key;            ///< String-table key of its name.
    bool        hasEnginePage;  ///< The engine has options of its own to show there.
};

/// @brief Every Settings category, in sidebar order. The static sidebar lists
///        them all; the player's screen (`wireSettingsScreen`) lists those
///        with a page. The engine has no gameplay options of its own
///        (3D_E-0782).
inline constexpr std::array<SettingsCategoryInfo, 5> kSettingsCategories = {{
    {"ui.settings.category.display",       true},
    {"ui.settings.category.audio",         true},
    {"ui.settings.category.controls",      true},
    {"ui.settings.category.gameplay",      false},
    {"ui.settings.category.accessibility", true},
}};

/// @brief String-table keys of the Settings footer.
namespace SettingsFooterKey
{
inline constexpr const char* kSaved           = "ui.settings.saved";
inline constexpr const char* kUnsaved         = "ui.settings.unsaved";
inline constexpr const char* kSaveFailed      = "ui.settings.save_failed";
inline constexpr const char* kApply           = "ui.settings.apply";
inline constexpr const char* kRevert          = "ui.settings.revert";
inline constexpr const char* kRestoreDefaults = "ui.settings.restore_defaults";
inline constexpr std::array<const char*, 6> kAll = {
    kSaved, kUnsaved, kSaveFailed, kApply, kRevert, kRestoreDefaults,
};
} // namespace SettingsFooterKey

/// @brief 3D_E-0035 — what the Settings footer buttons do.
struct SettingsMenuActions
{
    std::function<void()> apply;            ///< Save the pending settings.
    std::function<void()> revert;           ///< Drop the unsaved changes.
    std::function<void()> restoreDefaults;  ///< Reset the page's options.
    std::function<bool()> isDirty;          ///< True while there are unsaved changes.
    std::function<bool()> saveFailed;       ///< True when the last Apply could not be saved.

    /// 3D_E-0759: the sidebar's categories, as string-table keys, top to
    /// bottom. Non-empty: each is a focusable button that highlights itself
    /// and calls `selectCategory` with its index. Empty: the static
    /// five-label sidebar with Display highlighted.
    std::vector<std::string> categories;
    std::function<void(int)> selectCategory;  ///< A category was clicked or activated.
    int activeCategory = 0;                   ///< The category highlighted when built.
};

/// @brief 3D_E-0035 overload: the chrome with working footer buttons. Apply
///        and Revert are enabled, and the status reads `ui.settings.unsaved`,
///        only while `actions.isDirty()` is true; this updates each frame.
///        While `actions.saveFailed()` is true as well, the status says so
///        instead, in larger, brighter text.
///        With `actions.categories` set, the sidebar lists those categories
///        and switches between them (3D_E-0759).
void buildSettingsMenu(UICanvas& canvas,
                        const UITheme& theme,
                        TextRenderer* textRenderer,
                        UISystem& uiSystem,
                        const SettingsMenuActions& actions);

/// @brief Phase 10 slice 12.4 — builds the default HUD composition for
///        first-person walkthrough gameplay.
///
/// The canvas is populated with four root elements, in this order:
///   -# `UICrosshair` at `CENTER`, sized to `UITheme::crosshairLength` /
///      `crosshairThickness`, coloured with `theme.crosshair`.
///   -# `UIFpsCounter` at `TOP_LEFT`, **hidden by default** — game code
///      toggles `visible` from a debug flag.
///   -# `UIPanel` at `BOTTOM_CENTER` (4 body-lines above the bottom edge),
///      a transparent anchor container game code attaches interaction
///      prompts to. No visual fill — `backgroundColor.a = 0`.
///   -# `UIPanel` at `TOP_RIGHT` holding three `UINotificationToast`
///      children, pre-sized and stacked vertically. Toasts start
///      invisible (`alpha = 0`); the notification queue drives them.
///
/// Game-specific overlays (health bar, inventory, minimap) layer on
/// top — this prefab provides the walkthrough baseline that every
/// Vestige game shares.
///
/// @note Calling this on a non-empty canvas appends elements rather than
///       replacing them — caller is responsible for `canvas.clear()`
///       when rebuilding.
void buildDefaultHud(UICanvas& canvas,
                      const UITheme& theme,
                      TextRenderer* textRenderer,
                      UISystem& uiSystem);

/// @brief The notification stack of `buildDefaultHud` by itself, for a screen
///        that shows nothing else.
void buildNotificationStack(UICanvas& canvas, const UITheme& theme);

} // namespace Vestige
