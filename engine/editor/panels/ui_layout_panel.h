// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ui_layout_panel.h
/// @brief Editor panel for inspecting + tweaking in-game UI canvases + theme.
///
/// Phase 9C closeout. Shows the element tree of a `UICanvas` passed in from
/// game code, exposes each element's position / size / anchor / visibility
/// via ImGui widgets, and offers a full live color-picker surface over the
/// active `UITheme` so theming changes propagate instantly across the menu
/// prefabs + HUD widgets.
///
/// **Out of scope for this panel (follow-up enhancements):**
/// - Drag-place widget palette (needs viewport mouse capture + live drag math)
/// - JSON canvas serialisation (needs per-element-type reflection)
/// Both land cleanly after the editor's ImGui viewport is factored out of
/// `editor.cpp` — currently the main viewport grabs all mouse events.
#pragma once

#include "editor/panels/i_panel.h"

#include <utility>

namespace Vestige
{

class UICanvas;
class UISystem;
struct UITheme;

/// @brief Editor panel for UI-layout inspection + live theme tweaking.
class UILayoutPanel : public IPanel
{
public:
    const char* displayName() const override { return "UI Layout"; }

    /// @brief Draws the panel contents inside its own ImGui window.
    /// @param canvas Target canvas to inspect (may be null — panel shows an
    ///               empty-state message in that case).
    /// @param theme  Active theme (mutable — color pickers write through).
    void draw(UICanvas* canvas, UITheme* theme);

    /// @brief Draws the panel on the running game's UI: its root canvas and
    ///        live theme (3D_E-1059). A null @a ui draws the empty state.
    void draw(UISystem* ui);

    /// @brief The canvas and theme @a ui exposes for this panel, both null
    ///        when @a ui is null.
    static std::pair<UICanvas*, UITheme*> runtimeTargets(UISystem* ui);

    /// @brief Whether the panel is currently visible.
    bool isOpen() const override { return m_open; }

    /// @brief Toggle panel visibility.
    void setOpen(bool open) override { m_open = open; }

private:
    bool m_open = false;
    int  m_selectedElement = -1;   ///< Index into the canvas's element list (−1 = none).
};

} // namespace Vestige
