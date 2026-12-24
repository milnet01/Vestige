// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ui_element.h
/// @brief Base class for all in-game UI elements.
#pragma once

#include "ui/ui_accessible.h"
#include "ui/ui_signal.h"

#include <glm/glm.hpp>

#include <memory>
#include <string>
#include <vector>

namespace Vestige
{

class SpriteBatchRenderer;

/// @brief Anchor positions for UI elements relative to their parent or screen.
enum class Anchor
{
    TOP_LEFT,
    TOP_CENTER,
    TOP_RIGHT,
    CENTER_LEFT,
    CENTER,
    CENTER_RIGHT,
    BOTTOM_LEFT,
    BOTTOM_CENTER,
    BOTTOM_RIGHT
};

/// @brief Base class for UI elements (labels, images, panels).
///
/// Each element has a position (relative to its anchor), size, anchor point,
/// visibility, and interactivity. Elements can have children for hierarchy.
class UIElement
{
public:
    UIElement() = default;
    virtual ~UIElement() = default;

    // Non-copyable
    UIElement(const UIElement&) = delete;
    UIElement& operator=(const UIElement&) = delete;

    /// @brief Renders this element using the sprite batch.
    /// @param batch The sprite batch renderer.
    /// @param parentOffset Accumulated offset from parent elements.
    /// @param screenWidth Viewport width.
    /// @param screenHeight Viewport height.
    virtual void render(SpriteBatchRenderer& batch, const glm::vec2& parentOffset,
                        int screenWidth, int screenHeight) = 0;

    /// @brief Tests if a screen-space point is within this element's bounds.
    /// @param point Screen-space point (pixels).
    /// @param parentOffset Accumulated offset from parent elements.
    /// @param screenWidth Viewport width.
    /// @param screenHeight Viewport height.
    /// @return True if the point hits this element.
    virtual bool hitTest(const glm::vec2& point, const glm::vec2& parentOffset,
                         int screenWidth, int screenHeight) const;

    /// @brief Computes the absolute screen position from anchor and offset.
    /// @param parentOffset Accumulated parent offset.
    /// @param screenWidth Viewport width.
    /// @param screenHeight Viewport height.
    /// @return Absolute screen position (top-left corner).
    glm::vec2 computeAbsolutePosition(const glm::vec2& parentOffset,
                                       int screenWidth, int screenHeight) const;

    /// @brief Adds a child element.
    /// @param child The child element (ownership transferred).
    void addChild(std::unique_ptr<UIElement> child);

    /// @brief Removes all children.
    void clearChildren();

    /// @brief Gets the number of children.
    size_t getChildCount() const { return m_children.size(); }

    /// @brief Returns the child at the given index, or nullptr if out of range.
    ///
    /// Phase 10.9 S4 introduced this accessor so `UISystem` can walk
    /// arbitrary element subtrees for keyboard-focus tab-order
    /// collection without needing friend access to `m_children`.
    UIElement*       getChildAt(size_t index);
    const UIElement* getChildAt(size_t index) const;

    /// @brief Mutable accessor for the element's accessibility metadata
    ///        (role + label + description + hint + value).
    ///
    /// Widgets set `role` in their constructor; callers set context-
    /// specific strings when wiring the widget into a menu. Kept as
    /// `public` rather than a separate getter/setter pair because the
    /// struct itself is small and stringly-typed, so a callsite like
    /// `btn->accessible().label = "Play Game"` is clearer than
    /// `btn->setAccessibleLabel("Play Game")`.
    UIAccessibleInfo& accessible() { return m_accessible; }
    const UIAccessibleInfo& accessible() const { return m_accessible; }

    /// @brief Appends this element (and its children) to @a out, skipping
    ///        the entire subtree if `visible` is false and skipping self
    ///        if the element has neither a role nor a label.
    ///
    /// Used by a future TTS bridge / accessibility inspector to walk the
    /// element tree. The default implementation is role-agnostic;
    /// widgets can override it to compute `value` (e.g. a slider's
    /// current percent) lazily rather than maintaining a mirror of
    /// their own state.
    virtual void collectAccessible(std::vector<UIAccessibilitySnapshot>& out) const;

    /// @brief False when the element ignores activation (a disabled button).
    ///        Keyboard and mouse both consult it (3D_E-0746).
    virtual bool isEnabled() const { return true; }

    /// @brief Keyboard (Enter / Space) or mouse activation. Fires `onClick`;
    ///        a checkbox toggles first.
    virtual void activate() { onClick.emit(); }

    /// @brief A mouse press landed on this element. @a local is the press
    ///        point relative to the element's top-left. Default activates.
    virtual void pointerPress(const glm::vec2& local);

    /// @brief The mouse moved while this element holds the press (a slider
    ///        drag). Default ignores it.
    virtual void pointerDrag(const glm::vec2& local);

    /// @brief Left (@a direction < 0) or Right (> 0) while focused. Returns
    ///        true when the element used the key — a slider or dropdown does,
    ///        even clamped at an end — so focus stays (3D_E-0035). Default
    ///        false: the key moves focus.
    virtual bool adjust(int direction) { (void)direction; return false; }

    /// @brief The topmost visible, interactive element under @a point in this
    ///        subtree, or null. Later children draw over earlier ones, so they
    ///        are tried first. @a outAbsPos receives the hit element's top-left.
    virtual UIElement* findInteractiveAt(const glm::vec2& point,
                                         const glm::vec2& parentOffset,
                                         int screenWidth, int screenHeight,
                                         glm::vec2& outAbsPos);

    // -- Properties --
    glm::vec2 position = {0.0f, 0.0f};  ///< Position relative to anchor
    glm::vec2 size = {100.0f, 30.0f};   ///< Width and height in pixels
    Anchor anchor = Anchor::TOP_LEFT;    ///< Anchor point on screen/parent
    bool visible = true;                 ///< Whether this element is rendered
    bool interactive = false;            ///< Whether this element receives input

    /// @brief Keyboard-focus flag (Phase 10.9 S4).
    ///
    /// Driven by `UISystem::handleKey` as the user Tab / arrow-walks
    /// the interactive elements. Widgets consult it at render time to
    /// draw the focus ring outlined by `UITheme::focusRingThickness` /
    /// `focusRingOffset`. Parallel to `interactive` / `visible` — not a
    /// getter/setter pair because widgets may also set it directly
    /// (e.g. a modal that wants to seed focus on its primary action).
    bool focused = false;

    // -- Signals --
    Signal<> onClick;   ///< Fired when clicked
    Signal<> onHover;   ///< For "the mouse entered"; nothing in the engine fires it yet

protected:
    std::vector<std::unique_ptr<UIElement>> m_children;
    UIAccessibleInfo m_accessible;
};

} // namespace Vestige
