// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_input_bindings.cpp
/// @brief Phase 10 accessibility coverage for the remappable-controls
///        action-map data model and pure-function query path.

#include <gtest/gtest.h>

#include "gl_test_fixture.h"

#include "core/event_bus.h"
#include "core/first_person_controller.h"
#include "core/input_manager.h"
#include "core/logger.h"
#include "core/settings_apply.h"
#include "input/input_bindings.h"
#include "input/input_bindings_wire.h"
#include "test_helpers.h"

#include <nlohmann/json.hpp>

#include <type_traits>

#include <GLFW/glfw3.h>

using namespace Vestige;
using Vestige::Testing::countWarningsContaining;

namespace
{
// RAII guard: ensures glfwTerminate() runs even if an EXPECT_* in the
// middle aborts via ASSERT_* / GTEST_SKIP() / unwinding. Tests that
// need GLFW state instantiate this at the top of the body; if init
// fails the guard is constructed with `initOk == false` and the test
// skips cleanly.
//
// When the shared GL test environment already initialised GLFW, glfwInit()
// is a no-op and glfwTerminate() would destroy that environment's hidden
// context, crashing every GL test that runs afterwards. So terminate only
// what this scope started.
class GlfwScope
{
public:
    GlfwScope()
        : m_ownsGlfw(!Vestige::Test::GLTestEnvironment::wasInitialized())
        , m_initOk(glfwInit() == GLFW_TRUE)
    {
    }
    ~GlfwScope() { if (m_initOk && m_ownsGlfw) glfwTerminate(); }
    GlfwScope(const GlfwScope&)            = delete;
    GlfwScope& operator=(const GlfwScope&) = delete;
    bool ok() const { return m_initOk; }
private:
    bool m_ownsGlfw;
    bool m_initOk;
};

// Convenience: construct a small sample map with three actions so
// tests don't have to rebuild it every case.
InputActionMap sampleMap()
{
    InputActionMap m;

    InputAction jump;
    jump.id       = "Jump";
    jump.label    = "Jump";
    jump.category = "Gameplay";
    jump.primary  = InputBinding::scancode(GLFW_KEY_SPACE);
    jump.gamepad  = InputBinding::gamepad(GLFW_GAMEPAD_BUTTON_A);
    m.addAction(jump);

    InputAction fire;
    fire.id        = "Fire";
    fire.label     = "Fire Weapon";
    fire.category  = "Gameplay";
    fire.primary   = InputBinding::mouse(GLFW_MOUSE_BUTTON_LEFT);
    fire.secondary = InputBinding::scancode(GLFW_KEY_ENTER);
    fire.gamepad   = InputBinding::gamepad(GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER);
    m.addAction(fire);

    InputAction moveFwd;
    moveFwd.id       = "MoveForward";
    moveFwd.label    = "Move Forward";
    moveFwd.category = "Gameplay";
    moveFwd.primary  = InputBinding::scancode(GLFW_KEY_W);
    m.addAction(moveFwd);

    return m;
}
}

// -- InputBinding primitive --

TEST(InputBinding, IsBoundFalseForDefault)
{
    InputBinding b;
    EXPECT_FALSE(b.isBound());
}

TEST(InputBinding, FactoryHelpersProduceBoundInstances)
{
    EXPECT_TRUE(InputBinding::scancode(GLFW_KEY_W).isBound());
    EXPECT_TRUE(InputBinding::mouse(GLFW_MOUSE_BUTTON_LEFT).isBound());
    EXPECT_TRUE(InputBinding::gamepad(GLFW_GAMEPAD_BUTTON_A).isBound());
}

TEST(InputBinding, NoneFactoryIsUnbound)
{
    EXPECT_FALSE(InputBinding::none().isBound());
}

TEST(InputBinding, EqualityMatchesDeviceAndCode)
{
    EXPECT_EQ(InputBinding::scancode(GLFW_KEY_W), InputBinding::scancode(GLFW_KEY_W));
    EXPECT_NE(InputBinding::scancode(GLFW_KEY_W), InputBinding::scancode(GLFW_KEY_A));
    // Same code, different device is NOT equal.
    InputBinding kb{InputDevice::Keyboard, 32};
    InputBinding mb{InputDevice::Mouse,    32};
    EXPECT_NE(kb, mb);
}

// -- InputAction matches() --

TEST(InputAction, MatchesAnyOfTheThreeSlots)
{
    InputAction a;
    a.primary   = InputBinding::scancode(GLFW_KEY_SPACE);
    a.secondary = InputBinding::mouse(GLFW_MOUSE_BUTTON_MIDDLE);
    a.gamepad   = InputBinding::gamepad(GLFW_GAMEPAD_BUTTON_A);

    EXPECT_TRUE(a.matches(InputBinding::scancode(GLFW_KEY_SPACE)));
    EXPECT_TRUE(a.matches(InputBinding::mouse(GLFW_MOUSE_BUTTON_MIDDLE)));
    EXPECT_TRUE(a.matches(InputBinding::gamepad(GLFW_GAMEPAD_BUTTON_A)));
    EXPECT_FALSE(a.matches(InputBinding::scancode(GLFW_KEY_W)));
    EXPECT_FALSE(a.matches(InputBinding::none()));
}

// -- InputActionMap: registration / lookup --

TEST(InputActionMap, AddActionPreservesInsertionOrder)
{
    InputActionMap m = sampleMap();
    ASSERT_EQ(m.actions().size(), 3u);
    EXPECT_EQ(m.actions()[0].id, "Jump");
    EXPECT_EQ(m.actions()[1].id, "Fire");
    EXPECT_EQ(m.actions()[2].id, "MoveForward");
}

TEST(InputActionMap, FindActionByIdReturnsSameObject)
{
    InputActionMap m = sampleMap();
    const InputAction* a = m.findAction("Fire");
    ASSERT_NE(a, nullptr);
    EXPECT_EQ(a->label, "Fire Weapon");
    EXPECT_EQ(a->primary, InputBinding::mouse(GLFW_MOUSE_BUTTON_LEFT));
    EXPECT_EQ(m.findAction("Unknown"), nullptr);
}

TEST(InputActionMap, ReaddingSameIdReplacesTheAction)
{
    InputActionMap m;
    InputAction v1;
    v1.id = "Jump";
    v1.primary = InputBinding::scancode(GLFW_KEY_SPACE);
    m.addAction(v1);

    InputAction v2;
    v2.id = "Jump";
    v2.label = "Hop";
    v2.primary = InputBinding::scancode(GLFW_KEY_J);
    m.addAction(v2);

    ASSERT_EQ(m.actions().size(), 1u);
    EXPECT_EQ(m.findAction("Jump")->label, "Hop");
    EXPECT_EQ(m.findAction("Jump")->primary, InputBinding::scancode(GLFW_KEY_J));
}

// -- Reverse lookup / conflict detection --

TEST(InputActionMap, FindActionBoundToReturnsFirstMatch)
{
    InputActionMap m = sampleMap();
    const InputAction* a = m.findActionBoundTo(InputBinding::scancode(GLFW_KEY_SPACE));
    ASSERT_NE(a, nullptr);
    EXPECT_EQ(a->id, "Jump");

    EXPECT_EQ(m.findActionBoundTo(InputBinding::scancode(GLFW_KEY_Q)), nullptr);
    EXPECT_EQ(m.findActionBoundTo(InputBinding::none()), nullptr);
}

// 3D_E-0874 lane 02: the engine's F1/F2/F11/F12 hotkeys were listed as
// rebindable but dispatched by raw key code, so a rebind did nothing. The
// engine now asks the map which hotkey action a key fires.
TEST(InputActionMap, FindActionAmongFollowsARebind)
{
    InputActionMap m = sampleMap();
    const std::vector<std::string> hotkeys = {"Fire"};
    ASSERT_TRUE(m.setPrimary("Fire", InputBinding::scancode(GLFW_KEY_Q)));

    const InputAction* a = m.findActionAmong(hotkeys, InputBinding::scancode(GLFW_KEY_Q));
    ASSERT_NE(a, nullptr) << "the rebound key must fire the action";
    EXPECT_EQ(a->id, "Fire");
    EXPECT_EQ(m.findActionAmong(hotkeys, InputBinding::scancode(GLFW_KEY_SPACE)), nullptr)
        << "a key bound only to an action outside the list fires none of them";
}

TEST(InputActionMap, FindActionAmongIgnoresEarlierActionsOnTheSameKey)
{
    InputActionMap m = sampleMap();
    // Jump holds Space; bind Fire there too. findActionBoundTo would answer Jump.
    ASSERT_TRUE(m.setSecondary("Fire", InputBinding::scancode(GLFW_KEY_SPACE)));
    const InputAction* a = m.findActionAmong({"Fire"}, InputBinding::scancode(GLFW_KEY_SPACE));
    ASSERT_NE(a, nullptr);
    EXPECT_EQ(a->id, "Fire");
}

TEST(ButtonPressWatcher, AGamepadOrMouseButtonFiresOncePerPress_1562)
{
    InputActionMap m = sampleMap();
    const std::vector<std::string> ids = {"Fire"};
    InputBinding held = InputBinding::none();
    const auto isDown = [&held](const InputBinding& b) { return b == held; };
    ButtonPressWatcher watcher;
    EXPECT_TRUE(watcher.poll(m, ids, isDown).empty());

    held = InputBinding::gamepad(GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER);
    const auto presses = watcher.poll(m, ids, isDown);
    ASSERT_EQ(presses.size(), 1u) << "the gamepad button fired nothing";
    EXPECT_EQ(presses[0].actionId, "Fire");
    EXPECT_EQ(presses[0].device, InputDevice::Gamepad);
    EXPECT_TRUE(watcher.poll(m, ids, isDown).empty()) << "a held button repeats";

    held = InputBinding::mouse(GLFW_MOUSE_BUTTON_LEFT);
    ASSERT_EQ(watcher.poll(m, ids, isDown).size(), 1u);

    held = InputBinding::gamepad(GLFW_GAMEPAD_BUTTON_A);
    EXPECT_TRUE(watcher.poll(m, ids, isDown).empty()) << "Jump is not in the list";
    held = InputBinding::scancode(GLFW_KEY_ENTER);
    EXPECT_TRUE(watcher.poll(m, ids, isDown).empty()) << "keys come through key events";
}

TEST(ButtonPressWatcher, ThePressThatBoundTheButtonDoesNotFireIt_1562)
{
    InputActionMap m = sampleMap();
    const std::vector<std::string> ids = {"Fire"};
    const InputBinding button = InputBinding::gamepad(GLFW_GAMEPAD_BUTTON_X);
    bool isHeld = true;
    const auto isDown = [&](const InputBinding& b) { return isHeld && b == button; };
    ButtonPressWatcher watcher;
    watcher.poll(m, ids, isDown);
    ASSERT_TRUE(m.setGamepad("Fire", button));
    EXPECT_TRUE(watcher.poll(m, ids, isDown).empty());
    isHeld = false;
    watcher.poll(m, ids, isDown);
    isHeld = true;
    EXPECT_EQ(watcher.poll(m, ids, isDown).size(), 1u);
}

TEST(InputActionMap, ConflictDetectionReportsColliders)
{
    InputActionMap m = sampleMap();

    // Rebinding Fire.primary to Space would conflict with Jump.primary.
    auto cs = m.findConflicts(InputBinding::scancode(GLFW_KEY_SPACE), "Fire");
    ASSERT_EQ(cs.size(), 1u);
    EXPECT_EQ(cs[0], "Jump");
}

TEST(InputActionMap, ConflictDetectionExcludesSelf)
{
    // Rebinding Jump to its own existing key — self-conflict doesn't
    // surface, otherwise the UI would light up every time the user
    // opens the rebind dialog.
    InputActionMap m = sampleMap();
    auto cs = m.findConflicts(InputBinding::scancode(GLFW_KEY_SPACE), "Jump");
    EXPECT_TRUE(cs.empty());
}

TEST(InputActionMap, UnboundBindingProducesNoConflicts)
{
    InputActionMap m = sampleMap();
    auto cs = m.findConflicts(InputBinding::none());
    EXPECT_TRUE(cs.empty());
}

// -- Rebinding --

TEST(InputActionMap, SetPrimaryUpdatesInPlace)
{
    InputActionMap m = sampleMap();
    EXPECT_TRUE(m.setPrimary("Jump", InputBinding::scancode(GLFW_KEY_J)));
    EXPECT_EQ(m.findAction("Jump")->primary, InputBinding::scancode(GLFW_KEY_J));
}

TEST(InputActionMap, SetSecondaryUpdatesInPlace)
{
    InputActionMap m = sampleMap();
    EXPECT_TRUE(m.setSecondary("Jump", InputBinding::mouse(GLFW_MOUSE_BUTTON_RIGHT)));
    EXPECT_EQ(m.findAction("Jump")->secondary, InputBinding::mouse(GLFW_MOUSE_BUTTON_RIGHT));
}

TEST(InputActionMap, SetGamepadUpdatesInPlace)
{
    InputActionMap m = sampleMap();
    EXPECT_TRUE(m.setGamepad("Jump", InputBinding::gamepad(GLFW_GAMEPAD_BUTTON_Y)));
    EXPECT_EQ(m.findAction("Jump")->gamepad, InputBinding::gamepad(GLFW_GAMEPAD_BUTTON_Y));
}

TEST(InputActionMap, SettersReturnFalseForUnknownAction)
{
    InputActionMap m;
    EXPECT_FALSE(m.setPrimary("Unknown",   InputBinding::scancode(GLFW_KEY_W)));
    EXPECT_FALSE(m.setSecondary("Unknown", InputBinding::scancode(GLFW_KEY_W)));
    EXPECT_FALSE(m.setGamepad("Unknown",   InputBinding::gamepad(GLFW_GAMEPAD_BUTTON_A)));
}

TEST(InputActionMap, ClearSlotWipesTheTargetedSlot)
{
    InputActionMap m = sampleMap();
    EXPECT_TRUE(m.clearSlot("Fire", 1));
    EXPECT_FALSE(m.findAction("Fire")->secondary.isBound());
    // Primary + gamepad unaffected.
    EXPECT_TRUE(m.findAction("Fire")->primary.isBound());
    EXPECT_TRUE(m.findAction("Fire")->gamepad.isBound());
}

TEST(InputActionMap, ClearSlotRejectsInvalidSlotIndex)
{
    InputActionMap m = sampleMap();
    EXPECT_FALSE(m.clearSlot("Jump", 3));
    EXPECT_FALSE(m.clearSlot("Jump", -1));
}

// -- Reset to defaults --

TEST(InputActionMap, ResetToDefaultsRestoresEntireMap)
{
    InputActionMap m = sampleMap();
    m.setPrimary("Jump", InputBinding::scancode(GLFW_KEY_J));
    m.setPrimary("Fire", InputBinding::scancode(GLFW_KEY_F));

    m.resetToDefaults();

    EXPECT_EQ(m.findAction("Jump")->primary, InputBinding::scancode(GLFW_KEY_SPACE));
    EXPECT_EQ(m.findAction("Fire")->primary, InputBinding::mouse(GLFW_MOUSE_BUTTON_LEFT));
}

TEST(InputActionMap, ResetSingleActionLeavesOthersAlone)
{
    InputActionMap m = sampleMap();
    m.setPrimary("Jump", InputBinding::scancode(GLFW_KEY_J));
    m.setPrimary("Fire", InputBinding::scancode(GLFW_KEY_F));

    EXPECT_TRUE(m.resetActionToDefaults("Jump"));

    EXPECT_EQ(m.findAction("Jump")->primary, InputBinding::scancode(GLFW_KEY_SPACE));  // restored
    EXPECT_EQ(m.findAction("Fire")->primary, InputBinding::scancode(GLFW_KEY_F));      // user rebind kept
}

TEST(InputActionMap, ResetSingleActionUnknownIdReturnsFalse)
{
    InputActionMap m = sampleMap();
    EXPECT_FALSE(m.resetActionToDefaults("Unknown"));
}

// -- Display labels --
//
// Phase 10.9 Slice 9 I1 moved keyboard display from a static keycode→name
// table to a glfwGetKeyName + lazy-scancode-fallback path that requires
// live GLFW state. Headless tests below pin only the device-static labels
// (mouse + gamepad + em-dash); the GLFW-init-fenced keyboard display
// coverage lives in the I1 block at the end of this file.

TEST(BindingDisplayLabel, MouseNamesAreReadable)
{
    EXPECT_EQ(bindingDisplayLabel(InputBinding::mouse(GLFW_MOUSE_BUTTON_LEFT)),   "Left Mouse");
    EXPECT_EQ(bindingDisplayLabel(InputBinding::mouse(GLFW_MOUSE_BUTTON_RIGHT)),  "Right Mouse");
    EXPECT_EQ(bindingDisplayLabel(InputBinding::mouse(GLFW_MOUSE_BUTTON_MIDDLE)), "Middle Mouse");
}

TEST(BindingDisplayLabel, GamepadNamesUseXboxVocabulary)
{
    EXPECT_EQ(bindingDisplayLabel(InputBinding::gamepad(GLFW_GAMEPAD_BUTTON_A)),           "A");
    EXPECT_EQ(bindingDisplayLabel(InputBinding::gamepad(GLFW_GAMEPAD_BUTTON_LEFT_BUMPER)), "LB");
    EXPECT_EQ(bindingDisplayLabel(InputBinding::gamepad(GLFW_GAMEPAD_BUTTON_DPAD_UP)),     "D-Pad Up");
    EXPECT_EQ(bindingDisplayLabel(InputBinding::gamepad(GLFW_GAMEPAD_BUTTON_START)),       "Start");
}

TEST(BindingDisplayLabel, UnboundRendersEmDash)
{
    EXPECT_EQ(bindingDisplayLabel(InputBinding::none()), "\u2014");
}

// -- Pure-function query with injected binding checker --

TEST(IsActionDown, TrueWhenAnySlotIsDown)
{
    InputActionMap m = sampleMap();

    // Simulate: only Space (Jump primary) is down.
    auto isDown = [](const InputBinding& b) {
        return b == InputBinding::scancode(GLFW_KEY_SPACE);
    };

    EXPECT_TRUE(isActionDown(m, "Jump", isDown));
    EXPECT_FALSE(isActionDown(m, "Fire", isDown));
    EXPECT_FALSE(isActionDown(m, "MoveForward", isDown));
}

TEST(IsActionDown, AnyOfThreeSlotsIsSufficient)
{
    InputActionMap m = sampleMap();

    // Only the gamepad slot (Fire.gamepad = RB) is down.
    auto isDown = [](const InputBinding& b) {
        return b == InputBinding::gamepad(GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER);
    };
    EXPECT_TRUE(isActionDown(m, "Fire", isDown));
    EXPECT_FALSE(isActionDown(m, "Jump", isDown));
}

TEST(IsActionDown, FalseForUnknownAction)
{
    InputActionMap m = sampleMap();
    auto isDown = [](const InputBinding&) { return true; };
    EXPECT_FALSE(isActionDown(m, "Unknown", isDown));
}

TEST(IsActionDown, FalseWhenNoSlotsBound)
{
    InputActionMap m;
    InputAction a;
    a.id = "Orphan";
    m.addAction(a);

    auto isDown = [](const InputBinding&) { return true; };
    EXPECT_FALSE(isActionDown(m, "Orphan", isDown));
}

TEST(IsActionDown, HandlesNullBindingCheckerGracefully)
{
    InputActionMap m = sampleMap();
    std::function<bool(const InputBinding&)> nullChecker;
    EXPECT_FALSE(isActionDown(m, "Jump", nullChecker));
}

// ---------------------------------------------------------------------------
// AUDIT I5 — re-registering an action whose live bindings differ from the
// new defaults must surface a warning. This catches the silent-nuke flow
// where an addAction() call after Settings::load() clobbers user rebinds.
// ---------------------------------------------------------------------------

// countWarningsContaining now lives in test_helpers.h — see the file-
// level `using` at the top. The local copy here had silently dropped
// the LogLevel::Warning filter (audit 2026-05-17).

TEST(InputActionMap, ReRegisterDivergentBindingsWarns_I5)
{
    Logger::clearEntries();

    InputActionMap m;
    InputAction original;
    original.id      = "Jump";
    original.primary = InputBinding::scancode(GLFW_KEY_SPACE);
    m.addAction(original);

    // Simulate Settings::load — user rebound Jump to F.
    m.setPrimary("Jump", InputBinding::scancode(GLFW_KEY_F));

    // Game code re-registers Jump (silent-nuke path pre-I5).
    Logger::clearEntries();
    m.addAction(original);

    EXPECT_GE(countWarningsContaining("InputActionMap::addAction"), 1u);
    EXPECT_GE(countWarningsContaining("\"Jump\""), 1u);
    EXPECT_GE(countWarningsContaining("user rebinds"), 1u);

    // Live binding is whatever addAction supplied (this is the documented
    // behaviour) — the warning surfaces the regression so callers can fix
    // the registration order.
    const InputAction* live = m.findAction("Jump");
    ASSERT_NE(live, nullptr);
    EXPECT_EQ(live->primary, InputBinding::scancode(GLFW_KEY_SPACE));
}

TEST(InputActionMap, ReRegisterIdenticalBindingsIsSilent_I5)
{
    Logger::clearEntries();

    InputActionMap m;
    InputAction original;
    original.id      = "Pause";
    original.primary = InputBinding::scancode(GLFW_KEY_ESCAPE);
    m.addAction(original);

    // No user rebind — re-registering with the same defaults is a hot-reload
    // no-op that must NOT warn.
    Logger::clearEntries();
    m.addAction(original);

    EXPECT_EQ(countWarningsContaining("InputActionMap::addAction"), 0u);
}

TEST(InputActionMap, FirstRegistrationIsSilent_I5)
{
    Logger::clearEntries();

    InputActionMap m;
    InputAction action;
    action.id      = "Crouch";
    action.primary = InputBinding::scancode(GLFW_KEY_LEFT_CONTROL);
    m.addAction(action);

    EXPECT_EQ(countWarningsContaining("InputActionMap::addAction"), 0u);
}

// ---------------------------------------------------------------------------
// AUDIT I6 — bindingDisplayLabel covers numpad / Pause / ScrollLock / NumLock
// / extended-F / world / menu keys. Pre-I6 these all fell through to the
// "Key 320…" debug fallback in the rebind UI. Phase 10.9 Slice 9 I1 moved
// keyboard codes from keycodes to scancodes; the same coverage now requires
// live GLFW state because the lazy scancode→name table is populated via
// glfwGetKeyScancode. The fenced test below preserves the I6 surface.
// ---------------------------------------------------------------------------

TEST(InputActionMap, KeyboardDisplayCoversNumpadAndSystemKeys_I6)
{
    GlfwScope glfw;
    if (!glfw.ok())
    {
        GTEST_SKIP() << "GLFW init failed — display-label coverage runs at engine launch.";
    }
    auto labelOf = [](int kc) {
        const int sc = glfwGetKeyScancode(kc);
        return std::pair<int, std::string>(
            sc, sc < 0 ? std::string{} : bindingDisplayLabel(InputBinding::scancode(sc)));
    };
    int checked = 0;
    auto expectLabel = [&](int kc, const char* expected) {
        const auto [sc, label] = labelOf(kc);
        if (sc < 0) return;  // Some keys are platform-absent.
        ++checked;
        EXPECT_EQ(label, expected) << "keycode=" << kc << " scancode=" << sc;
    };
    expectLabel(GLFW_KEY_KP_0, "Numpad 0");
    expectLabel(GLFW_KEY_KP_9, "Numpad 9");
    expectLabel(GLFW_KEY_KP_ADD, "Numpad +");
    expectLabel(GLFW_KEY_KP_ENTER, "Numpad Enter");
    expectLabel(GLFW_KEY_KP_DECIMAL, "Numpad .");

    expectLabel(GLFW_KEY_PAUSE, "Pause");
    expectLabel(GLFW_KEY_PRINT_SCREEN, "Print Screen");
    expectLabel(GLFW_KEY_SCROLL_LOCK, "Scroll Lock");
    expectLabel(GLFW_KEY_NUM_LOCK, "Num Lock");
    expectLabel(GLFW_KEY_MENU, "Menu");

    expectLabel(GLFW_KEY_F13, "F13");
    expectLabel(GLFW_KEY_F25, "F25");

    expectLabel(GLFW_KEY_WORLD_1, "World 1");
    expectLabel(GLFW_KEY_WORLD_2, "World 2");

    // A platform with no scancode for any of these keys checked nothing;
    // say so instead of passing with zero assertions.
    if (checked == 0)
    {
        GTEST_SKIP() << "No listed key has a scancode on this platform.";
    }
}

// ---------------------------------------------------------------------------
// Phase 10.9 Slice 9 I2 — wire-format helpers relocated to engine/input/.
// These tests pin the round-trip in the new home so a future move back to
// settings.cpp would have to update both files.
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// Phase 10.9 Slice 9 I4 — findConflicts only returns same-device collisions.
// ---------------------------------------------------------------------------

TEST(InputActionMap, FindConflictsSameKeycodeDifferentDevicesNoConflict_I4)
{
    // Jump.gamepad bound to gamepad button 0; querying keyboard scan-code
    // 0 must not surface Jump as a conflict — the two are on different
    // hardware and physically can't collide.
    InputActionMap m;
    InputAction jump;
    jump.id      = "Jump";
    jump.gamepad = InputBinding::gamepad(0);
    m.addAction(jump);

    auto cs = m.findConflicts(InputBinding::scancode(0));
    EXPECT_TRUE(cs.empty());
}

TEST(InputActionMap, FindConflictsKeyboardConflictsOnlyWithKeyboardSlot_I4)
{
    // Crouch.primary on keyboard:C; Fire.gamepad on gamepad:C-equivalent
    // (deliberately same code value, different device). Querying
    // keyboard:C should surface only Crouch.
    InputActionMap m;
    InputAction crouch;
    crouch.id      = "Crouch";
    crouch.primary = InputBinding::scancode(67);  // arbitrary scan code
    m.addAction(crouch);

    InputAction fire;
    fire.id      = "Fire";
    fire.gamepad = InputBinding::gamepad(67);  // same code, different device
    m.addAction(fire);

    auto cs = m.findConflicts(InputBinding::scancode(67));
    ASSERT_EQ(cs.size(), 1u);
    EXPECT_EQ(cs[0], "Crouch");
}

TEST(InputActionMap, FindConflictsGamepadIgnoresKeyboardAndMouseSlots_I4)
{
    // Mirror of the prior test: querying gamepad:0 must skip a keyboard
    // slot bound at the same code value.
    InputActionMap m;
    InputAction crouch;
    crouch.id      = "Crouch";
    crouch.primary = InputBinding::scancode(0);  // keyboard scan code 0
    m.addAction(crouch);

    InputAction fire;
    fire.id      = "Fire";
    fire.gamepad = InputBinding::gamepad(0);
    m.addAction(fire);

    auto cs = m.findConflicts(InputBinding::gamepad(0));
    ASSERT_EQ(cs.size(), 1u);
    EXPECT_EQ(cs[0], "Fire");
}

TEST(InputBindingsWire, BindingRoundTripIsSymmetric_I2)
{
    InputBindingWire b;
    b.device   = "keyboard";
    b.scancode = 38;  // some scan code

    const nlohmann::json j = bindingToJson(b);
    EXPECT_EQ(j["device"],   "keyboard");
    EXPECT_EQ(j["scancode"], 38);

    const InputBindingWire b2 = bindingFromJson(j);
    EXPECT_EQ(b2, b);
}

TEST(InputBindingsWire, BindingFromJsonNoneClearsScancode_I2)
{
    // When device is "none", scancode collapses to -1 even if the
    // input JSON tries to record one. Pinned because the contract is
    // load-bearing: a deserialised "none" binding must compare equal
    // to InputBinding::none() regardless of which scancode the file
    // happened to carry.
    nlohmann::json j;
    j["device"]   = "none";
    j["scancode"] = 99;

    const InputBindingWire b = bindingFromJson(j);
    EXPECT_EQ(b.device, "none");
    EXPECT_EQ(b.scancode, -1);
}

TEST(InputBindingsWire, ActionBindingRoundTripIsSymmetric_I2)
{
    ActionBindingWire ab;
    ab.id              = "Jump";
    ab.primary.device  = "keyboard";
    ab.primary.scancode = 65;
    ab.secondary.device = "none";
    ab.gamepad.device   = "gamepad";
    ab.gamepad.scancode = 0;

    const nlohmann::json j = actionBindingToJson(ab);
    EXPECT_EQ(j["id"], "Jump");

    const ActionBindingWire ab2 = actionBindingFromJson(j);
    EXPECT_EQ(ab2, ab);
}

TEST(InputBindingsWire, ActionBindingFromJsonMissingFieldsTakeDefaults_I2)
{
    // An older settings file might lack the secondary or gamepad slot
    // entirely. The from-JSON helper must default-construct them rather
    // than throw or silently leave the slot in an undefined state.
    nlohmann::json j;
    j["id"]      = "Fire";
    j["primary"] = nlohmann::json{{"device", "mouse"}, {"scancode", 0}};

    const ActionBindingWire ab = actionBindingFromJson(j);
    EXPECT_EQ(ab.id, "Fire");
    EXPECT_EQ(ab.primary.device, "mouse");
    EXPECT_EQ(ab.secondary, InputBindingWire{});
    EXPECT_EQ(ab.gamepad, InputBindingWire{});
}

// ---------------------------------------------------------------------------
// Phase 10.9 Slice 9 I1 — `InputBinding::code` stores a GLFW scancode (physical
// key position) for keyboard bindings, not a GLFW keycode (layout-mapped).
// Pre-I1 a QWERTY user's saved settings.json had `code = GLFW_KEY_W = 87`;
// loaded on AZERTY, glfwGetKey polled "the key that produces 'W' on AZERTY"
// (physically the QWERTY-Z position) and WASD silently flipped. After I1 the
// binding is an OS-level physical-position id that survives layout swaps.
// ---------------------------------------------------------------------------

TEST(InputBinding, ScancodeFactoryProducesBoundKeyboardBinding_I1)
{
    InputBinding b = InputBinding::scancode(42);
    EXPECT_TRUE(b.isBound());
    EXPECT_EQ(b.device, InputDevice::Keyboard);
    EXPECT_EQ(b.code, 42);
}

TEST(InputBinding, ScancodeFactoryEqualityIsValueBased_I1)
{
    EXPECT_EQ(InputBinding::scancode(17), InputBinding::scancode(17));
    EXPECT_NE(InputBinding::scancode(17), InputBinding::scancode(31));
    // A keyboard scancode never collides with a mouse / gamepad button at
    // the same numeric value — device gate is the I4 contract, retained.
    EXPECT_NE(InputBinding::scancode(0), InputBinding::mouse(0));
    EXPECT_NE(InputBinding::scancode(0), InputBinding::gamepad(0));
}

TEST(InputBinding, ScancodeFactoryRejectsNegativeAsUnbound_I1)
{
    // A capture path that calls glfwGetKeyScancode on an unknown key gets
    // -1 back. The factory still returns a Keyboard-device binding but the
    // isBound() guard catches it so it never enters the action map.
    InputBinding b = InputBinding::scancode(-1);
    EXPECT_FALSE(b.isBound());
}

TEST(InputBindingsWire, ScancodeRoundTripPreservesPhysicalIdentity_I1)
{
    // The headline regression: a QWERTY-authored binding stores its
    // platform scancode (e.g. 17 for the W-position key on Linux X11);
    // the wire round-trip must preserve the integer exactly so an AZERTY
    // load reads the same physical-position id.
    InputBindingWire w;
    w.device   = "keyboard";
    w.scancode = 17;

    const nlohmann::json j = bindingToJson(w);
    const InputBindingWire w2 = bindingFromJson(j);

    EXPECT_EQ(w2.device, "keyboard");
    EXPECT_EQ(w2.scancode, 17);
    // The contract is a layout-independent integer round-trip — there is
    // no place in the wire path where a layout-aware translation could
    // sneak in.
    EXPECT_EQ(w2, w);
}

// glfwInit-dependent display tests: glfwGetKeyName / glfwGetKeyScancode
// require live GLFW state. Local dev (and CI hosts with a display) get
// the coverage; headless runners skip cleanly per project precedent for
// runtime-only verification (test_gpu_cloth_simulator.cpp doc).

TEST(BindingDisplayLabel, KeyboardScancodePrintableUsesGlfwKeyName_I1)
{
    GlfwScope glfw;
    if (!glfw.ok())
    {
        GTEST_SKIP() << "GLFW init failed — display-label coverage runs at engine launch.";
    }
    const int wScan = glfwGetKeyScancode(GLFW_KEY_W);
    if (wScan < 0)
    {
        GTEST_SKIP() << "GLFW_KEY_W has no scancode in this environment.";
    }
    const std::string label = bindingDisplayLabel(InputBinding::scancode(wScan));
    // Layout-aware: on QWERTY this is "W"; on AZERTY it'd be "Z" for the
    // same physical key. Either way the label is non-empty and not the
    // debug fallback, which is the contract that matters here.
    EXPECT_FALSE(label.empty());
    EXPECT_EQ(label.find("Key "), std::string::npos)
        << "Printable key should not fall through to the debug 'Key NN' label.";
}

TEST(BindingDisplayLabel, KeyboardScancodeNonPrintableUsesFallbackTable_I1)
{
    GlfwScope glfw;
    if (!glfw.ok())
    {
        GTEST_SKIP() << "GLFW init failed — display-label coverage runs at engine launch.";
    }
    // Non-printable keys (Space, Shift, F1, numpad, ...) — glfwGetKeyName
    // returns nullptr for these, so the lazy scancode→fallback table
    // must catch them. F1 is the canonical non-printable hotkey used by
    // the engine's default bindings (engine.cpp:321).
    const int f1Scan = glfwGetKeyScancode(GLFW_KEY_F1);
    if (f1Scan < 0)
    {
        GTEST_SKIP() << "GLFW_KEY_F1 has no scancode in this environment.";
    }
    EXPECT_EQ(bindingDisplayLabel(InputBinding::scancode(f1Scan)), "F1");

    const int spcScan = glfwGetKeyScancode(GLFW_KEY_SPACE);
    if (spcScan >= 0)
    {
        EXPECT_EQ(bindingDisplayLabel(InputBinding::scancode(spcScan)), "Space");
    }
}

// =================================================================
// Phase 10.9 Slice 9 I3 — GamepadAxis device + axisValue query
//
// Pre-I3 analog sticks couldn't be bound to actions at all; the only
// gamepad slot was a digital button. I3 adds `InputDevice::GamepadAxis`,
// a packed axis-index + sign in `code`, an axis-aware display label, the
// digital `isBindingDown` promotion at AXIS_DIGITAL_THRESHOLD, and the
// pure analog `axisValue` query. The tests below stay headless: they
// drive the pure-function paths (factory, pack/unpack, display, wire)
// and the axisValue probe-injected path so no GLFW joystick state is
// required.
// =================================================================

TEST(InputBinding, GamepadAxisFactoryProducesBoundBinding_I3)
{
    InputBinding b = InputBinding::gamepadAxis(GLFW_GAMEPAD_AXIS_LEFT_Y, -1);
    EXPECT_TRUE(b.isBound());
    EXPECT_EQ(b.device, InputDevice::GamepadAxis);
}

TEST(InputBinding, GamepadAxisPackUnpackRoundTrip_I3)
{
    // Positive half stores axis as-is; negative half sets bit 8.
    EXPECT_EQ(packGamepadAxis(GLFW_GAMEPAD_AXIS_LEFT_Y, +1), GLFW_GAMEPAD_AXIS_LEFT_Y);
    EXPECT_EQ(packGamepadAxis(GLFW_GAMEPAD_AXIS_LEFT_Y, -1), GLFW_GAMEPAD_AXIS_LEFT_Y | 0x100);

    // Round-trip via accessors.
    InputBinding pos = InputBinding::gamepadAxis(GLFW_GAMEPAD_AXIS_RIGHT_X, +1);
    EXPECT_EQ(unpackGamepadAxisIndex(pos.code), GLFW_GAMEPAD_AXIS_RIGHT_X);
    EXPECT_EQ(unpackGamepadAxisSign(pos.code), +1);

    InputBinding neg = InputBinding::gamepadAxis(GLFW_GAMEPAD_AXIS_RIGHT_X, -1);
    EXPECT_EQ(unpackGamepadAxisIndex(neg.code), GLFW_GAMEPAD_AXIS_RIGHT_X);
    EXPECT_EQ(unpackGamepadAxisSign(neg.code), -1);
}

TEST(InputBinding, GamepadAxisPositiveAndNegativeHalvesAreDistinctBindings_I3)
{
    // Two halves of the same physical axis are not the same binding —
    // the rebind UI must let a user assign "stick up" and "stick down"
    // to different actions.
    InputBinding up   = InputBinding::gamepadAxis(GLFW_GAMEPAD_AXIS_LEFT_Y, -1);
    InputBinding down = InputBinding::gamepadAxis(GLFW_GAMEPAD_AXIS_LEFT_Y, +1);
    EXPECT_NE(up, down);
    // ...and they're equally not equal to a same-numeric-code button.
    InputBinding btn{InputDevice::Gamepad, up.code};
    EXPECT_NE(up, btn);
}

TEST(BindingDisplayLabel, GamepadAxisStickShowsSignSuffix_I3)
{
    EXPECT_EQ(bindingDisplayLabel(InputBinding::gamepadAxis(GLFW_GAMEPAD_AXIS_LEFT_Y, -1)),
              "Left Stick Y -");
    EXPECT_EQ(bindingDisplayLabel(InputBinding::gamepadAxis(GLFW_GAMEPAD_AXIS_LEFT_Y, +1)),
              "Left Stick Y +");
    EXPECT_EQ(bindingDisplayLabel(InputBinding::gamepadAxis(GLFW_GAMEPAD_AXIS_RIGHT_X, +1)),
              "Right Stick X +");
}

TEST(BindingDisplayLabel, GamepadAxisTriggerSuppressesSignSuffix_I3)
{
    // Triggers are unidirectional — showing "+" or "-" would mislead the
    // user. The sign suffix is suppressed for trigger axes only.
    EXPECT_EQ(bindingDisplayLabel(InputBinding::gamepadAxis(GLFW_GAMEPAD_AXIS_LEFT_TRIGGER)),
              "Left Trigger");
    EXPECT_EQ(bindingDisplayLabel(InputBinding::gamepadAxis(GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER)),
              "Right Trigger");
}

TEST(InputBindingsWire, GamepadAxisRoundTripsAsGamepadAxisWireDevice_I3)
{
    // "gamepadaxis" is what settings files on disk hold, so it is spelled out
    // here for the write and for the read: a rename of either loses the
    // stick settings a user already has.
    const int stickUp = packGamepadAxis(GLFW_GAMEPAD_AXIS_LEFT_Y, -1);
    InputAction moveForward;
    moveForward.id      = "MoveForward";
    moveForward.gamepad = InputBinding::gamepadAxis(GLFW_GAMEPAD_AXIS_LEFT_Y, -1);
    InputActionMap saved;
    saved.addAction(moveForward);

    const std::vector<ActionBindingWire> wires = extractInputBindings(saved);
    ASSERT_EQ(wires.size(), 1u);
    const nlohmann::json out = actionBindingToJson(wires[0]);
    EXPECT_EQ(out["gamepad"]["device"].get<std::string>(), "gamepadaxis");
    EXPECT_EQ(out["gamepad"]["scancode"].get<int>(), stickUp);

    const nlohmann::json onDisk = {
        {"id", "MoveForward"},
        {"gamepad", {{"device", "gamepadaxis"}, {"scancode", stickUp}}},
    };
    moveForward.gamepad = InputBinding::none();
    InputActionMap loaded;
    loaded.addAction(moveForward);
    applyInputBindings({actionBindingFromJson(onDisk)}, loaded);
    const InputAction* action = loaded.findAction("MoveForward");
    ASSERT_NE(action, nullptr);
    EXPECT_EQ(action->gamepad.device, InputDevice::GamepadAxis);
    EXPECT_EQ(action->gamepad.code, stickUp);
}

TEST(AxisValue, ReturnsZeroWhenActionMissing_I3)
{
    InputActionMap m;
    auto probe = [](const InputBinding&) { return 1.0f; };
    EXPECT_FLOAT_EQ(axisValue(m, "Nope", probe), 0.0f);
}

TEST(AxisValue, ReturnsProbeMagnitudeAcrossSlots_I3)
{
    InputAction moveFwd;
    moveFwd.id      = "MoveForward";
    moveFwd.primary = InputBinding::scancode(123);
    moveFwd.gamepad = InputBinding::gamepadAxis(GLFW_GAMEPAD_AXIS_LEFT_Y, -1);

    InputActionMap m;
    m.addAction(moveFwd);

    // Stick deflected halfway up — keyboard idle. Action value = 0.5.
    auto probe = [](const InputBinding& b) {
        if (b.device == InputDevice::GamepadAxis) return 0.5f;
        return 0.0f;
    };
    EXPECT_FLOAT_EQ(axisValue(m, "MoveForward", probe), 0.5f);

    // Both slots partly deflected — the action takes the larger one (max),
    // not their sum (0.7) and not whichever slot is read first or last.
    auto probeStickLarger = [](const InputBinding& b) {
        if (b.device == InputDevice::GamepadAxis) return 0.4f;
        if (b.device == InputDevice::Keyboard)    return 0.3f;
        return 0.0f;
    };
    EXPECT_FLOAT_EQ(axisValue(m, "MoveForward", probeStickLarger), 0.4f);

    auto probeKeyLarger = [](const InputBinding& b) {
        if (b.device == InputDevice::GamepadAxis) return 0.3f;
        if (b.device == InputDevice::Keyboard)    return 0.4f;
        return 0.0f;
    };
    EXPECT_FLOAT_EQ(axisValue(m, "MoveForward", probeKeyLarger), 0.4f);
}

TEST(AxisValue, ClampsToZeroOneRange_I3)
{
    InputAction a;
    a.id      = "X";
    a.primary = InputBinding::scancode(1);

    InputActionMap m;
    m.addAction(a);

    // Misbehaving probe returns >1.0 — the public contract still clamps.
    auto probeOver = [](const InputBinding&) { return 5.0f; };
    EXPECT_FLOAT_EQ(axisValue(m, "X", probeOver), 1.0f);

    // Negative probe (shouldn't happen — sign already folded — but pin it).
    auto probeNeg = [](const InputBinding&) { return -0.5f; };
    EXPECT_FLOAT_EQ(axisValue(m, "X", probeNeg), 0.0f);
}

TEST(InputActionMap, FindConflictsAxisHalvesAreIndependentBindings_I3)
{
    // Slice 9 I4's same-device gate already covers cross-device. I3 adds
    // the sub-case: same axis index but opposite sign should NOT conflict.
    InputAction a;
    a.id        = "A";
    a.primary   = InputBinding::scancode(1);   // unrelated
    a.gamepad   = InputBinding::gamepadAxis(GLFW_GAMEPAD_AXIS_LEFT_Y, -1);

    InputActionMap m;
    m.addAction(a);

    // Negative half is taken by A. Probing the *positive* half on a fresh
    // candidate must not flag a conflict.
    auto conflicts = m.findConflicts(InputBinding::gamepadAxis(GLFW_GAMEPAD_AXIS_LEFT_Y, +1));
    EXPECT_TRUE(conflicts.empty());

    // Probing the same negative half DOES conflict.
    auto same = m.findConflicts(InputBinding::gamepadAxis(GLFW_GAMEPAD_AXIS_LEFT_Y, -1));
    ASSERT_EQ(same.size(), 1u);
    EXPECT_EQ(same.front(), "A");
}



// --- 3D_E-1139 (C-091): a wrongly typed binding field never throws ---

TEST(InputBindingsWire, WrongTypedFieldsFallBackWithoutThrowing)
{
    using nlohmann::json;
    InputBindingWire b;
    EXPECT_NO_THROW(b = bindingFromJson(json{{"device", 5}, {"scancode", 30}}));
    EXPECT_EQ(b, InputBindingWire{});  // unknown device: no binding

    EXPECT_NO_THROW(b = bindingFromJson(json{{"device", "keyboard"}, {"scancode", "x"}}));
    EXPECT_EQ(b.device, "keyboard");
    EXPECT_EQ(b.scancode, -1);

    EXPECT_NO_THROW(b = bindingFromJson(json{{"device", "keyboard"}, {"scancode", 1e20}}));
    EXPECT_EQ(b.scancode, -1);

    // The whole action still loads when one slot is bad.
    const json entry = {
        {"id", "Jump"},
        {"primary", {{"device", "keyboard"}, {"scancode", 57}}},
        {"secondary", {{"device", 7}, {"scancode", "y"}}},
    };
    ActionBindingWire ab;
    EXPECT_NO_THROW(ab = actionBindingFromJson(entry));
    EXPECT_EQ(ab.id, "Jump");
    EXPECT_EQ(ab.primary.scancode, 57);
    EXPECT_EQ(ab.secondary, InputBindingWire{});
}

// U-B03-18: a key GLFW reports as GLFW_KEY_UNKNOWN is tracked by scancode
// only, and GLFW sends it no release when focus goes. Losing focus must
// release it, or it stays held after an alt-tab.
TEST(InputManagerFocus, LosingFocusReleasesKeysTrackedByScancode)
{
    GlfwScope glfw;
    if (!glfw.ok())
    {
        GTEST_SKIP() << "GLFW unavailable";
    }
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow* window = glfwCreateWindow(64, 64, "focus", nullptr, nullptr);
    if (window == nullptr)
    {
        GTEST_SKIP() << "no window";
    }
    {
        EventBus bus;
        InputManager input(window, bus);
        // GLFW has no getter: setting a callback returns the previous one.
        GLFWkeyfun keyCallback = glfwSetKeyCallback(window, nullptr);
        glfwSetKeyCallback(window, keyCallback);
        ASSERT_NE(keyCallback, nullptr);

        constexpr int kScancode = 300;
        keyCallback(window, GLFW_KEY_UNKNOWN, kScancode, GLFW_PRESS, 0);
        ASSERT_TRUE(input.isBindingDown(InputBinding::scancode(kScancode)));

        // The hidden window has no focus, so this frame sees focus lost.
        ASSERT_EQ(glfwGetWindowAttrib(window, GLFW_FOCUSED), GLFW_FALSE);
        input.update();
        EXPECT_FALSE(input.isBindingDown(InputBinding::scancode(kScancode)));
    }
    glfwDestroyWindow(window);
}

// C-412: the controller may point at its own default action map, so it must
// not be copied or moved.
TEST(FirstPersonControllerType, IsNeitherCopyableNorMovable)
{
    EXPECT_FALSE(std::is_copy_constructible_v<FirstPersonController>);
    EXPECT_FALSE(std::is_copy_assignable_v<FirstPersonController>);
    EXPECT_FALSE(std::is_move_constructible_v<FirstPersonController>);
    EXPECT_FALSE(std::is_move_assignable_v<FirstPersonController>);
}
