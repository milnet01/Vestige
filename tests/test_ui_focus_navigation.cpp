// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_ui_focus_navigation.cpp
/// @brief Phase 10.9 Slice 3 S4 — keyboard navigation + focus ring pins.
///
/// The footer label rendered by `menu_prefabs.cpp` advertises
/// "UP DOWN NAVIGATE / ENTER SELECT / ESC QUIT" but no handler is
/// wired — partially-sighted users and anyone running keyboard-only
/// cannot actually traverse the menu today. These tests exercise the
/// contract S4 introduces: Tab / arrow / Enter routing on
/// `UISystem`, `UIElement::focused` flag, modal-aware tab traversal,
/// and focus ring render-time opt-in for interactive widgets.
///
/// Key routing mapping (desktop convention):
///   * Tab       → focusNext()
///   * Shift+Tab → focusPrevious()
///   * Down, Right → focusNext()   (vertical menu convention)
///   * Up,   Left  → focusPrevious()
///   * Enter, Space → fires focused element's onClick signal
///
/// Modal trap: when a modal canvas is populated (post-`pushModalScreen`
/// or direct manipulation of `getModalCanvas`), tab order is pulled
/// from the modal canvas only — focus cannot escape to the root
/// canvas elements beneath it.

#include "systems/ui_system.h"
#include "ui/menu_gamepad.h"
#include "ui/ui_button.h"
#include "ui/ui_panel.h"
#include "ui/sprite_batch_renderer.h"

#include <GLFW/glfw3.h>
#include <gtest/gtest.h>

#include <memory>
#include <vector>

using namespace Vestige;

namespace
{

std::unique_ptr<UIButton> makeButton(const std::string& label, const UITheme& theme)
{
    auto btn = std::make_unique<UIButton>();
    btn->label = label;
    btn->theme = &theme;
    btn->interactive = true;
    return btn;
}

std::unique_ptr<UIPanel> makePanel()
{
    auto p = std::make_unique<UIPanel>();
    p->interactive = false;
    return p;
}

// /test-audit 2026-05-17 Ts19-F2: 12 of the focus-navigation tests
// below each constructed `UISystem sys;` on the stack with no fixture.
// Now sharing a single fixture so the construction lives in one place.
class UISystemFocusTest : public ::testing::Test
{
protected:
    UISystem sys;
};

} // namespace

// ---------------------------------------------------------------------------
// UIElement::focused field — simple default + mutability.
// ---------------------------------------------------------------------------

TEST(UIElementFocus, FocusedFieldDefaultsFalse_S4)
{
    UIButton btn;
    EXPECT_FALSE(btn.focused);
}

TEST(UIElementFocus, FocusedFieldIsMutable_S4)
{
    UIButton btn;
    btn.focused = true;
    EXPECT_TRUE(btn.focused);
}

// ---------------------------------------------------------------------------
// UISystem: default focus state.
// ---------------------------------------------------------------------------

TEST_F(UISystemFocusTest, DefaultHasNoFocus_S4)
{
    EXPECT_EQ(sys.getFocusedElement(), nullptr);
}

// ---------------------------------------------------------------------------
// Tab traversal over the root canvas.
// ---------------------------------------------------------------------------

TEST_F(UISystemFocusTest, TabAdvancesThroughInteractive_S4)
{
    auto b1 = makeButton("A", sys.getTheme());
    auto b2 = makeButton("B", sys.getTheme());
    auto b3 = makeButton("C", sys.getTheme());
    UIButton* p1 = b1.get();
    UIButton* p2 = b2.get();
    UIButton* p3 = b3.get();
    sys.getCanvas().addElement(std::move(b1));
    sys.getCanvas().addElement(std::move(b2));
    sys.getCanvas().addElement(std::move(b3));

    EXPECT_TRUE(sys.handleKey(GLFW_KEY_TAB, 0));
    EXPECT_EQ(sys.getFocusedElement(), p1);

    EXPECT_TRUE(sys.handleKey(GLFW_KEY_TAB, 0));
    EXPECT_EQ(sys.getFocusedElement(), p2);

    EXPECT_TRUE(sys.handleKey(GLFW_KEY_TAB, 0));
    EXPECT_EQ(sys.getFocusedElement(), p3);
}

TEST_F(UISystemFocusTest, TabWrapsAtEnd_S4)
{
    auto b1 = makeButton("A", sys.getTheme());
    auto b2 = makeButton("B", sys.getTheme());
    UIButton* p1 = b1.get();
    UIButton* p2 = b2.get();
    sys.getCanvas().addElement(std::move(b1));
    sys.getCanvas().addElement(std::move(b2));

    sys.handleKey(GLFW_KEY_TAB, 0);              // p1
    sys.handleKey(GLFW_KEY_TAB, 0);              // p2
    sys.handleKey(GLFW_KEY_TAB, 0);              // wrap to p1
    EXPECT_EQ(sys.getFocusedElement(), p1);
    (void)p2;
}

TEST_F(UISystemFocusTest, ShiftTabGoesBackward_S4)
{
    auto b1 = makeButton("A", sys.getTheme());
    auto b2 = makeButton("B", sys.getTheme());
    UIButton* p1 = b1.get();
    UIButton* p2 = b2.get();
    sys.getCanvas().addElement(std::move(b1));
    sys.getCanvas().addElement(std::move(b2));

    sys.handleKey(GLFW_KEY_TAB, 0);                          // p1
    sys.handleKey(GLFW_KEY_TAB, 0);                          // p2
    sys.handleKey(GLFW_KEY_TAB, GLFW_MOD_SHIFT);             // back to p1
    EXPECT_EQ(sys.getFocusedElement(), p1);

    // From first element, Shift+Tab wraps to the last.
    sys.handleKey(GLFW_KEY_TAB, GLFW_MOD_SHIFT);
    EXPECT_EQ(sys.getFocusedElement(), p2);
}

TEST_F(UISystemFocusTest, TabSkipsNonInteractive_S4)
{
    auto b1 = makeButton("A", sys.getTheme());
    auto panel = makePanel();
    auto b2 = makeButton("B", sys.getTheme());
    UIButton* p1 = b1.get();
    UIButton* p2 = b2.get();
    sys.getCanvas().addElement(std::move(b1));
    sys.getCanvas().addElement(std::move(panel));       // interactive=false
    sys.getCanvas().addElement(std::move(b2));

    sys.handleKey(GLFW_KEY_TAB, 0);
    EXPECT_EQ(sys.getFocusedElement(), p1);
    sys.handleKey(GLFW_KEY_TAB, 0);
    // The intervening non-interactive panel must be skipped.
    EXPECT_EQ(sys.getFocusedElement(), p2);
}

// ---------------------------------------------------------------------------
// Arrow keys mirror Tab.
// ---------------------------------------------------------------------------

TEST_F(UISystemFocusTest, ArrowDownIsTabForward_S4)
{
    auto b1 = makeButton("A", sys.getTheme());
    auto b2 = makeButton("B", sys.getTheme());
    UIButton* p1 = b1.get();
    UIButton* p2 = b2.get();
    sys.getCanvas().addElement(std::move(b1));
    sys.getCanvas().addElement(std::move(b2));

    EXPECT_TRUE(sys.handleKey(GLFW_KEY_DOWN, 0));
    EXPECT_EQ(sys.getFocusedElement(), p1);
    EXPECT_TRUE(sys.handleKey(GLFW_KEY_DOWN, 0));
    EXPECT_EQ(sys.getFocusedElement(), p2);
}

TEST_F(UISystemFocusTest, ArrowUpIsTabBack_S4)
{
    auto b1 = makeButton("A", sys.getTheme());
    auto b2 = makeButton("B", sys.getTheme());
    UIButton* p1 = b1.get();
    UIButton* p2 = b2.get();
    sys.getCanvas().addElement(std::move(b1));
    sys.getCanvas().addElement(std::move(b2));

    sys.handleKey(GLFW_KEY_DOWN, 0);
    sys.handleKey(GLFW_KEY_DOWN, 0);
    EXPECT_EQ(sys.getFocusedElement(), p2);
    EXPECT_TRUE(sys.handleKey(GLFW_KEY_UP, 0));
    EXPECT_EQ(sys.getFocusedElement(), p1);
}

// ---------------------------------------------------------------------------
// Enter / Space fires onClick on the focused button.
// ---------------------------------------------------------------------------

TEST_F(UISystemFocusTest, EnterFiresFocusedButtonOnClick_S4)
{
    auto btn = makeButton("OK", sys.getTheme());
    UIButton* p = btn.get();
    int clickCount = 0;
    p->onClick.connect([&]() { ++clickCount; });
    sys.getCanvas().addElement(std::move(btn));

    sys.handleKey(GLFW_KEY_TAB, 0);
    EXPECT_EQ(sys.getFocusedElement(), p);

    EXPECT_TRUE(sys.handleKey(GLFW_KEY_ENTER, 0));
    EXPECT_EQ(clickCount, 1);
}

TEST_F(UISystemFocusTest, SpaceFiresFocusedButtonOnClick_S4)
{
    auto btn = makeButton("Confirm", sys.getTheme());
    UIButton* p = btn.get();
    int clickCount = 0;
    p->onClick.connect([&]() { ++clickCount; });
    sys.getCanvas().addElement(std::move(btn));

    sys.handleKey(GLFW_KEY_TAB, 0);
    EXPECT_TRUE(sys.handleKey(GLFW_KEY_SPACE, 0));
    EXPECT_EQ(clickCount, 1);
}

TEST_F(UISystemFocusTest, EnterWithNoFocusDoesNothing_S4)
{
    auto btn = makeButton("OK", sys.getTheme());
    UIButton* p = btn.get();
    int clickCount = 0;
    p->onClick.connect([&]() { ++clickCount; });
    sys.getCanvas().addElement(std::move(btn));

    // No Tab first — no focus.
    EXPECT_FALSE(sys.handleKey(GLFW_KEY_ENTER, 0));
    EXPECT_EQ(clickCount, 0);
    (void)p;
}

// ---------------------------------------------------------------------------
// Setting focus clears the old element's flag and sets the new one's.
// ---------------------------------------------------------------------------

TEST_F(UISystemFocusTest, AdvancingFocusUpdatesFocusedFlag_S4)
{
    auto b1 = makeButton("A", sys.getTheme());
    auto b2 = makeButton("B", sys.getTheme());
    UIButton* p1 = b1.get();
    UIButton* p2 = b2.get();
    sys.getCanvas().addElement(std::move(b1));
    sys.getCanvas().addElement(std::move(b2));

    sys.handleKey(GLFW_KEY_TAB, 0);
    EXPECT_TRUE(p1->focused);
    EXPECT_FALSE(p2->focused);

    sys.handleKey(GLFW_KEY_TAB, 0);
    EXPECT_FALSE(p1->focused);
    EXPECT_TRUE(p2->focused);
}

// ---------------------------------------------------------------------------
// Modal canvas traps focus.
// ---------------------------------------------------------------------------

TEST_F(UISystemFocusTest, ModalCanvasTrapsFocus_S4)
{

    // Root canvas has two buttons.
    auto rootA = makeButton("RootA", sys.getTheme());
    auto rootB = makeButton("RootB", sys.getTheme());
    UIButton* rootAp = rootA.get();
    sys.getCanvas().addElement(std::move(rootA));
    sys.getCanvas().addElement(std::move(rootB));

    // Modal has a single button. Tab must stay on the modal.
    auto modalA = makeButton("ModalA", sys.getTheme());
    UIButton* modalAp = modalA.get();
    sys.getModalCanvas().addElement(std::move(modalA));

    // Several tab presses — focus never escapes to the root canvas.
    for (int i = 0; i < 5; ++i)
    {
        sys.handleKey(GLFW_KEY_TAB, 0);
        EXPECT_EQ(sys.getFocusedElement(), modalAp);
        EXPECT_FALSE(rootAp->focused);
    }
    (void)rootAp;
}

// ---------------------------------------------------------------------------
// Key routing: non-navigation keys return false so game code still
// receives them.
// ---------------------------------------------------------------------------

TEST_F(UISystemFocusTest, HandleKeyReturnsFalseForUnhandledKey_S4)
{
    auto btn = makeButton("A", sys.getTheme());
    sys.getCanvas().addElement(std::move(btn));

    EXPECT_FALSE(sys.handleKey(GLFW_KEY_A, 0));
    EXPECT_FALSE(sys.handleKey(GLFW_KEY_F5, 0));
}

// ---------------------------------------------------------------------------
// 3D_E-0745 — a screen change must not leave focus on a destroyed element.
// ---------------------------------------------------------------------------

TEST_F(UISystemFocusTest, RootScreenChangeDropsFocusOnTheOldCanvas)
{
    UITheme theme = UITheme::defaultTheme();
    auto btn = makeButton("A", theme);
    UIElement* raw = btn.get();
    sys.getCanvas().addElement(std::move(btn));
    sys.setFocusedElement(raw);
    ASSERT_EQ(sys.getFocusedElement(), raw);

    sys.setRootScreen(GameScreen::None);  // clears the canvas, destroying `raw`
    EXPECT_EQ(sys.getFocusedElement(), nullptr)
        << "focus still points at an element the screen change destroyed";
}

TEST_F(UISystemFocusTest, ModalPopDropsFocusOnTheModalCanvas)
{
    UITheme theme = UITheme::defaultTheme();
    sys.pushModalScreen(GameScreen::None);
    auto btn = makeButton("B", theme);
    UIElement* raw = btn.get();
    sys.getModalCanvas().addElement(std::move(btn));
    sys.setFocusedElement(raw);

    sys.popModalScreen();  // clears the modal canvas
    EXPECT_EQ(sys.getFocusedElement(), nullptr)
        << "focus still points into the popped modal";
}

// 3D_E-0874 — shutdown() is a clear site like the others: the modal canvas
// goes with the root canvas, and nothing keeps pointing into either.
TEST_F(UISystemFocusTest, ShutdownClearsTheModalCanvasAndDropsFocus_0874)
{
    UITheme theme = UITheme::defaultTheme();
    sys.pushModalScreen(GameScreen::None);
    auto btn = makeButton("C", theme);
    UIElement* raw = btn.get();
    sys.getModalCanvas().addElement(std::move(btn));
    sys.setFocusedElement(raw);
    ASSERT_EQ(sys.getFocusedElement(), raw);

    sys.shutdown();
    EXPECT_EQ(sys.getModalCanvas().getElementCount(), 0u)
        << "the modal canvas outlived shutdown";
    EXPECT_EQ(sys.getFocusedElement(), nullptr)
        << "focus still points at an element after shutdown";
}

// ---------------------------------------------------------------------------
// The gamepad
// ---------------------------------------------------------------------------

TEST_F(UISystemFocusTest, TheGamepadMovesTheFocusAndPressesTheButton_1628)
{
    auto first = makeButton("First", sys.getTheme());
    auto second = makeButton("Second", sys.getTheme());
    UIButton* const secondButton = second.get();
    int pressed = 0;
    secondButton->onClick.connect([&pressed]() { ++pressed; });
    sys.getCanvas().addElement(std::move(first));
    sys.getCanvas().addElement(std::move(second));

    MenuGamepad gamepad;
    int down = GLFW_GAMEPAD_BUTTON_A;  // held since before the menu opened
    const auto step = [&]()
    {
        std::vector<int> keys;
        for (const MenuGamepad::Press& press : gamepad.poll([&down](const InputBinding& binding)
             {
                 return binding == InputBinding::gamepad(down);
             }, 1.0f / 60.0f, true))
        {
            sys.handleKey(press.key, 0);
            keys.push_back(press.key);
        }
        return keys;
    };
    EXPECT_TRUE(step().empty());
    for (int press = 0; press < 2; ++press)
    {
        down = GLFW_GAMEPAD_BUTTON_DPAD_DOWN;
        step();
        step();  // held: still one press
        down = -1;
        step();
    }
    EXPECT_EQ(sys.getFocusedElement(), secondButton);
    down = GLFW_GAMEPAD_BUTTON_A;
    step();
    EXPECT_EQ(pressed, 1);
    down = GLFW_GAMEPAD_BUTTON_B;
    EXPECT_EQ(step(), std::vector<int>{GLFW_KEY_ESCAPE});

    EXPECT_TRUE(MenuGamepad::isMenuButton(GLFW_GAMEPAD_BUTTON_A));
    EXPECT_FALSE(MenuGamepad::isMenuButton(GLFW_GAMEPAD_BUTTON_X));
}

// 3D_E-1628 — a held D-pad moves on by itself after a short delay, like a held key.
TEST(MenuGamepad, AHeldDpadRepeatsAfterADelay_1628)
{
    constexpr float FRAME = 1.0f / 60.0f;
    MenuGamepad gamepad;
    int down = GLFW_GAMEPAD_BUTTON_DPAD_DOWN;
    int repeats = 0;
    const auto hold = [&](float seconds, bool isMenuOpen)
    {
        const int before = repeats;
        for (float t = 0.0f; t < seconds; t += FRAME)
        {
            for (const MenuGamepad::Press& press : gamepad.poll([&down](const InputBinding& binding)
                 {
                     return binding == InputBinding::gamepad(down);
                 }, FRAME, isMenuOpen))
            {
                repeats += press.isRepeat ? 1 : 0;
            }
        }
        return repeats - before;
    };

    EXPECT_EQ(hold(1.0f, false), 0) << "no menu is open";
    EXPECT_EQ(hold(1.0f, true), 0) << "held since before the menu opened";
    down = -1;
    hold(FRAME, true);

    down = GLFW_GAMEPAD_BUTTON_DPAD_DOWN;
    EXPECT_EQ(hold(MenuGamepad::REPEAT_DELAY - 0.05f, true), 0) << "a short press moved twice";
    const int inASecond = hold(1.0f, true);
    EXPECT_GE(inASecond, 6);
    EXPECT_LE(inASecond, 10);
    down = -1;
    EXPECT_EQ(hold(1.0f, true), 0) << "it was let go";

    down = GLFW_GAMEPAD_BUTTON_A;
    EXPECT_EQ(hold(1.0f, true), 0) << "a held A pressed the button again";
}
