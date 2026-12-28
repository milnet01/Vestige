// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_default_hud.cpp
/// @brief Phase 10 slice 12.4 — `buildDefaultHud` prefab shape and
///        anchor correctness.

#include <gtest/gtest.h>

#include "ui/menu_prefabs.h"
#include "ui/ui_canvas.h"
#include "ui/ui_crosshair.h"
#include "ui/ui_fps_counter.h"
#include "ui/ui_label.h"
#include "ui/ui_notification_toast.h"
#include "ui/ui_panel.h"
#include "ui/ui_theme.h"
#include "systems/ui_system.h"

#include <memory>

using namespace Vestige;

// /test-audit 2026-05-17 Ts19-F1: every `DefaultHudPrefab` test below
// constructed the trio `UICanvas / UITheme / UISystem` and called
// `populate`. Centralised into a fixture so the build call lives in one
// `SetUp` instead of being re-invoked at the top of every test body.
class DefaultHudPrefabTest : public ::testing::Test
{
protected:
    UICanvas canvas;
    UITheme  theme = UITheme::defaultTheme();
    UISystem ui;

    void SetUp() override
    {
        // Matches the original `populate` helper — the `UISystem` ref is
        // required by the signature; the prefab doesn't currently wire
        // signals through it.
        buildDefaultHud(canvas, theme, /*textRenderer=*/nullptr, ui);
    }
};

// -- Element count / ordering --

TEST_F(DefaultHudPrefabTest, PopulatesFourRootElements)
{
    EXPECT_EQ(canvas.getElementCount(), 4u)
        << "HUD = crosshair + FPS + interaction anchor + notification stack";
}

TEST_F(DefaultHudPrefabTest, ElementOrderMatchesDesign)
{
    ASSERT_EQ(canvas.getElementCount(), 4u);
    EXPECT_NE(dynamic_cast<UICrosshair*>(canvas.getElementAt(0)), nullptr);
    EXPECT_NE(dynamic_cast<UIFpsCounter*>(canvas.getElementAt(1)), nullptr);
    EXPECT_NE(dynamic_cast<UIPanel*>(canvas.getElementAt(2)), nullptr)
        << "Interaction-prompt anchor is a transparent UIPanel";
    EXPECT_NE(dynamic_cast<UIPanel*>(canvas.getElementAt(3)), nullptr)
        << "Notification stack is a UIPanel container";
}

// -- Anchor correctness --

TEST_F(DefaultHudPrefabTest, CrosshairAnchorsAtCenter)
{
    auto* crosshair = dynamic_cast<UICrosshair*>(canvas.getElementAt(0));
    ASSERT_NE(crosshair, nullptr);
    EXPECT_EQ(crosshair->anchor, Anchor::CENTER);
    EXPECT_FLOAT_EQ(crosshair->armLength, theme.crosshairLength);
    EXPECT_FLOAT_EQ(crosshair->thickness, theme.crosshairThickness);
    EXPECT_EQ(crosshair->color, theme.crosshair);
}

TEST_F(DefaultHudPrefabTest, FpsCounterAnchorsTopLeftAndHiddenByDefault)
{
    auto* fps = dynamic_cast<UIFpsCounter*>(canvas.getElementAt(1));
    ASSERT_NE(fps, nullptr);
    EXPECT_EQ(fps->anchor, Anchor::TOP_LEFT);
    EXPECT_FALSE(fps->visible) << "FPS counter is debug-only; hidden by default.";
}

TEST_F(DefaultHudPrefabTest, InteractionPromptAnchorBottomCenter)
{
    auto* slot = dynamic_cast<UIPanel*>(canvas.getElementAt(2));
    ASSERT_NE(slot, nullptr);
    EXPECT_EQ(slot->anchor, Anchor::BOTTOM_CENTER);
    EXPECT_FLOAT_EQ(slot->backgroundColor.a, 0.0f)
        << "Anchor slot must be fully transparent — it's a layout holder.";
}

TEST_F(DefaultHudPrefabTest, NotificationStackAnchorsTopRightWithThreeSlots)
{
    auto* stack = dynamic_cast<UIPanel*>(canvas.getElementAt(3));
    ASSERT_NE(stack, nullptr);
    EXPECT_EQ(stack->anchor, Anchor::TOP_RIGHT);
    EXPECT_FLOAT_EQ(stack->backgroundColor.a, 0.0f)
        << "Stack container is an invisible holder; toasts paint themselves.";
    EXPECT_EQ(stack->getChildCount(), NotificationQueue::DEFAULT_CAPACITY);
}

// 3D_E-0843: an element's top-left sits at anchor point + position, so
// right- and bottom-anchored slots need negative offsets to stay on screen.
TEST_F(DefaultHudPrefabTest, PromptSlotAndNotificationStackLieInsideScreen)
{
    constexpr int kW = 1920;
    constexpr int kH = 1080;
    for (std::size_t index : {std::size_t{2}, std::size_t{3}})
    {
        auto* panel = dynamic_cast<UIPanel*>(canvas.getElementAt(index));
        ASSERT_NE(panel, nullptr);
        const glm::vec2 topLeft = panel->computeAbsolutePosition({0.0f, 0.0f}, kW, kH);
        const glm::vec2 bottomRight = topLeft + panel->size;
        EXPECT_GE(topLeft.x, 0.0f) << "element " << index;
        EXPECT_GE(topLeft.y, 0.0f) << "element " << index;
        EXPECT_LE(bottomRight.x, static_cast<float>(kW)) << "element " << index;
        EXPECT_LE(bottomRight.y, static_cast<float>(kH)) << "element " << index;
    }
}

// -- Accessibility walk over an unpopulated notification stack --

// Slice 18 Ts1 cleanup: renamed from `NotificationSlotsStartInvisible`
// — the body never reads slot alpha, just confirms `collectAccessible`
// doesn't crash on the prefab. Slot-alpha verification needs an
// observable the panel doesn't currently expose.
TEST_F(DefaultHudPrefabTest, NotificationCanvasWalkDoesNotCrashOnUnpopulatedHud)
{
    const std::vector<UIAccessibilitySnapshot> snaps = canvas.collectAccessible();
    (void)snaps;
}

// -- Clean canvas semantics --

TEST_F(DefaultHudPrefabTest, RebuildOnSameCanvasAppends)
{
    // Matches the existing menu_prefabs convention — caller clears the
    // canvas before rebuilding. Consistency with buildMainMenu. SetUp
    // already populated once; this rebuilds a second time on top.
    const size_t first = canvas.getElementCount();
    buildDefaultHud(canvas, theme, /*textRenderer=*/nullptr, ui);
    EXPECT_EQ(canvas.getElementCount(), first * 2);
}

// -- High-contrast palette survival --

TEST(DefaultHudPrefab, PicksUpHighContrastThemeColours)
{
    // Kept as TEST() rather than TEST_F: this case uses the high-contrast
    // theme variant instead of the fixture's default theme.
    UICanvas canvas;
    UITheme hcTheme = UITheme::defaultTheme().withHighContrast();
    UISystem ui;
    buildDefaultHud(canvas, hcTheme, /*textRenderer=*/nullptr, ui);

    auto* crosshair = dynamic_cast<UICrosshair*>(canvas.getElementAt(0));
    ASSERT_NE(crosshair, nullptr);
    EXPECT_EQ(crosshair->color, hcTheme.crosshair)
        << "High-contrast crosshair colour must survive the build.";
}

// -- UISystem notification queue wiring --

TEST(UISystemNotifications, QueueStartsEmpty)
{
    UISystem ui;
    EXPECT_TRUE(ui.getNotifications().empty());
}

TEST(UISystemNotifications, UpdateAdvancesQueue)
{
    UISystem ui;
    Notification n;
    n.title = "Saved";
    n.durationSeconds = 1.0f;
    ui.getNotifications().push(n);

    ASSERT_EQ(ui.getNotifications().size(), 1u);
    // Snap mode (transitionDuration = 0 by way of reduced-motion would be
    // simplest, but default theme has 0.14s; advance past total duration
    // to guarantee expiry in one tick regardless of fade length).
    ui.update(2.0f);
    EXPECT_TRUE(ui.getNotifications().empty());
}

TEST(UISystemNotifications, ScreenBuilderForPlayingIsDefaultHud)
{
    // `Playing` now has a built-in default builder — setting the root
    // screen should populate the canvas with 4 HUD elements without
    // the caller registering a custom builder.
    UISystem ui;
    ui.setRootScreen(GameScreen::Playing);
    EXPECT_EQ(ui.getCanvas().getElementCount(), 4u);
}

// 3D_E-1059: a pushed notification reaches the HUD's toast widgets.
TEST(UISystemNotifications, PushedNotificationShowsInTheHudToast)
{
    UISystem ui;
    ui.setRootScreen(GameScreen::Playing);

    Notification n;
    n.title = "Screenshot saved";
    n.durationSeconds = 4.0f;
    ui.getNotifications().push(n);
    ui.update(1.0f);

    UINotificationToast* first = nullptr;
    UINotificationToast* second = nullptr;
    auto* stack = dynamic_cast<UIPanel*>(ui.getCanvas().getElementAt(3));
    ASSERT_NE(stack, nullptr);
    first = dynamic_cast<UINotificationToast*>(stack->getChildAt(0));
    second = dynamic_cast<UINotificationToast*>(stack->getChildAt(1));
    ASSERT_NE(first, nullptr);
    ASSERT_NE(second, nullptr);
    EXPECT_GT(first->alpha, 0.0f) << "the toast stayed invisible";
    EXPECT_EQ(first->accessible().label, "Screenshot saved");
    EXPECT_FLOAT_EQ(second->alpha, 0.0f);

    ui.update(10.0f);  // past the duration: the queue empties
    EXPECT_FLOAT_EQ(first->alpha, 0.0f);
}

// 3D_E-1793: play mode without game screens (`--play`) shows notices too.
TEST(UISystemNotifications, ANoticeShowsWithoutGameScreens)
{
    UISystem ui;
    ui.setScreenBuilder(GameScreen::None, [](UICanvas& canvas, const UITheme& theme, TextRenderer*, UISystem&)
                        { buildNotificationStack(canvas, theme); });
    ui.setRootScreen(GameScreen::None);
    Notification n;
    n.title = "Sound output changed";
    n.durationSeconds = 4.0f;
    ui.getNotifications().push(n);
    ui.update(1.0f);

    ASSERT_EQ(ui.getCanvas().getElementCount(), 1u);
    auto* stack = dynamic_cast<UIPanel*>(ui.getCanvas().getElementAt(0));
    ASSERT_NE(stack, nullptr);
    auto* toast = dynamic_cast<UINotificationToast*>(stack->getChildAt(0));
    ASSERT_NE(toast, nullptr);
    EXPECT_GT(toast->alpha, 0.0f);
    EXPECT_FALSE(ui.wantsCaptureInput()) << "a notice must not take the player's input";
}

TEST(UISystemNotifications, ReducedMotionShowsAToastAtOnceWithoutAFade)
{
    UISystem ui;
    ui.setReducedMotion(true);
    ui.setRootScreen(GameScreen::Playing);
    Notification n;
    n.title = "Screenshot saved";
    n.durationSeconds = 4.0f;
    ui.getNotifications().push(n);
    ui.update(0.001f);

    auto* stack = dynamic_cast<UIPanel*>(ui.getCanvas().getElementAt(3));
    ASSERT_NE(stack, nullptr);
    auto* toast = dynamic_cast<UINotificationToast*>(stack->getChildAt(0));
    ASSERT_NE(toast, nullptr);
    EXPECT_FLOAT_EQ(toast->alpha, 1.0f);
    ui.update(3.9f);
    EXPECT_FLOAT_EQ(toast->alpha, 1.0f) << "the toast faded out under reduced motion";
}

// A pause screen replaces the HUD, and a modal covers it. A toast must not run
// out behind either: the player would never have seen it.
TEST(UISystemNotifications, ToastsWaitWhileAMenuCoversTheHud)
{
    for (const bool pause : {true, false})
    {
        SCOPED_TRACE(pause ? "pause screen" : "settings over the HUD");
        UISystem ui;
        ui.setRootScreen(GameScreen::Playing);
        Notification n;
        n.title = "Item collected";
        n.durationSeconds = 2.0f;
        ui.getNotifications().push(n);
        ui.update(0.5f);

        if (pause)
        {
            ui.applyIntent(GameScreenIntent::Pause);
            ui.update(5.0f);
            ui.applyIntent(GameScreenIntent::OpenSettings);  // and Settings over the pause
        }
        else
        {
            ui.pushModalScreen(GameScreen::Settings);
        }
        ui.update(5.0f);
        ASSERT_EQ(ui.getNotifications().size(), 1u) << "expired behind the menu";
        EXPECT_FLOAT_EQ(ui.getNotifications().active()[0].elapsedSeconds, 0.5f);

        ui.popModalScreen();
        if (pause)
        {
            ui.applyIntent(GameScreenIntent::Resume);
        }
        ui.update(0.5f);
        auto* stack = dynamic_cast<UIPanel*>(ui.getCanvas().getElementAt(3));
        ASSERT_NE(stack, nullptr);
        auto* toast = dynamic_cast<UINotificationToast*>(stack->getChildAt(0));
        ASSERT_NE(toast, nullptr);
        EXPECT_GT(toast->alpha, 0.0f) << "not shown after the menu closed";
        ui.update(5.0f);
        EXPECT_TRUE(ui.getNotifications().empty());
    }
}

// A game whose HUD has no toast slots draws active() itself, also over a menu.
// Leaving a paused game for the main menu does not hold the queue either.
TEST(UISystemNotifications, QueueAgesWhereNoToastsAreCovered)
{
    Notification n;
    n.title = "Item collected";
    n.durationSeconds = 2.0f;

    UISystem ownHud;
    ownHud.setScreenBuilder(GameScreen::Playing,
        [](UICanvas& canvas, const UITheme&, TextRenderer*, UISystem&)
        {
            canvas.addElement(std::make_unique<UIPanel>());
        });
    ownHud.setRootScreen(GameScreen::Playing);
    ownHud.applyIntent(GameScreenIntent::Pause);
    ownHud.getNotifications().push(n);
    ownHud.update(5.0f);
    EXPECT_TRUE(ownHud.getNotifications().empty()) << "held for a HUD with no toasts";

    UISystem quit;
    quit.setRootScreen(GameScreen::Playing);
    quit.applyIntent(GameScreenIntent::Pause);
    quit.applyIntent(GameScreenIntent::QuitToMain);
    quit.getNotifications().push(n);
    quit.update(5.0f);
    EXPECT_TRUE(quit.getNotifications().empty()) << "held after the game was left";
}

// The title and body sit one above the other inside the toast's box, at the
// smallest and the largest interface scale. Text long enough to wrap needs a
// font: test_ui_notification_toast_fit.cpp.
TEST(UISystemNotifications, ToastTextFitsItsBoxAtEveryInterfaceScale)
{
    for (const UIScalePreset preset : {UIScalePreset::X1_0, UIScalePreset::X2_0})
    {
        SCOPED_TRACE(scaleFactorOf(preset));
        UISystem ui;
        ui.setScalePreset(preset);
        ui.setRootScreen(GameScreen::Playing);
        Notification n;
        n.title = "Saved";
        n.body = "Autosave complete.";
        n.durationSeconds = 4.0f;
        ui.getNotifications().push(n);
        ui.update(0.5f);

        auto* stack = dynamic_cast<UIPanel*>(ui.getCanvas().getElementAt(3));
        ASSERT_NE(stack, nullptr);
        auto* toast = dynamic_cast<UINotificationToast*>(stack->getChildAt(0));
        ASSERT_NE(toast, nullptr);
        ASSERT_EQ(toast->getChildCount(), 2u);
        const auto* title = dynamic_cast<const UILabel*>(toast->getChildAt(0));
        const auto* body = dynamic_cast<const UILabel*>(toast->getChildAt(1));
        ASSERT_NE(title, nullptr);
        ASSERT_NE(body, nullptr);

        const float fontPx = 48.0f;  // the size the engine loads its UI font at
        EXPECT_FLOAT_EQ(title->scale * fontPx, ui.getTheme().typeBody);
        EXPECT_FLOAT_EQ(body->scale * fontPx, ui.getTheme().typeCaption);
        EXPECT_LE(title->position.y + title->scale * fontPx, body->position.y);
        EXPECT_LE(body->position.y + body->scale * fontPx, toast->size.y);
    }
}

TEST(UISystemHud, UpdateFeedsTheFrameRateReadout)
{
    UISystem ui;
    ui.setRootScreen(GameScreen::Playing);
    auto* fps = dynamic_cast<UIFpsCounter*>(ui.getCanvas().getElementAt(1));
    ASSERT_NE(fps, nullptr);
    ASSERT_FLOAT_EQ(fps->getSmoothedFps(), 0.0f);

    ui.update(1.0f / 60.0f);
    EXPECT_NEAR(fps->getSmoothedFps(), 60.0f, 0.01f);
}
