// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_settings_pages.cpp
/// @brief 3D_E-0759 — the Audio, Controls and Accessibility Settings pages
///        edit the right fields, show pending() each frame, and the sidebar
///        switches pages; Restore defaults resets only the page on show.

#include "core/settings.h"
#include "core/settings_apply.h"
#include "core/settings_editor.h"
#include "localization/localization_service.h"
#include "systems/ui_system.h"
#include "ui/accessibility_settings_page.h"
#include "ui/audio_settings_page.h"
#include "ui/controls_settings_page.h"
#include "ui/graphics_settings_page.h"
#include "ui/settings_page_layout.h"
#include "ui/ui_button.h"
#include "ui/ui_canvas.h"
#include "ui/ui_checkbox.h"
#include "ui/ui_dropdown.h"
#include "ui/ui_frame_hook.h"
#include "ui/ui_label.h"
#include "ui/ui_scroll_rows.h"
#include "ui/ui_slider.h"
#include "ui/ui_theme.h"

#include <GLFW/glfw3.h>
#include <gtest/gtest.h>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace Vestige;

namespace
{

// Runs every frame hook directly under @a root, as a frame would.
void runFrameHooks(UIElement* root)
{
    for (std::size_t i = 0; i < root->getChildCount(); ++i)
    {
        if (const auto* hook = dynamic_cast<const UIFrameHook*>(root->getChildAt(i)))
        {
            hook->runNow();
        }
    }
}

template <typename Page, Page (*Build)(UICanvas&, const UITheme&, TextRenderer*, SettingsEditor&)>
struct Fixture
{
    UICanvas canvas;
    UITheme theme = UITheme::defaultTheme();
    SettingsEditor editor{Settings{}, {}};
    Page page = Build(canvas, theme, nullptr, editor);

    const Settings& pending() const { return editor.pending(); }
};

using AudioFixture = Fixture<AudioSettingsPage, &buildAudioSettingsPage>;
using ControlsFixture = Fixture<ControlsSettingsPage, &buildControlsSettingsPage>;
using AccessibilityFixture = Fixture<AccessibilitySettingsPage, &buildAccessibilitySettingsPage>;

// The elements Tab visits in order, starting from no focus, until it wraps.
std::vector<UIElement*> tabOrder(UISystem& ui)
{
    ui.setFocusedElement(nullptr);
    std::vector<UIElement*> order;
    for (int i = 0; i < 500; ++i)
    {
        ui.handleKey(GLFW_KEY_TAB, 0);
        UIElement* focused = ui.getFocusedElement();
        if (focused == nullptr || (!order.empty() && focused == order.front()))
        {
            break;
        }
        order.push_back(focused);
    }
    return order;
}

// The sidebar button whose accessible label is category @a key's text.
UIButton* findCategoryButton(UISystem& ui, const char* key)
{
    const std::string label(tr(key));
    for (UIElement* el : tabOrder(ui))
    {
        auto* button = dynamic_cast<UIButton*>(el);
        if (button != nullptr && button->accessible().label == label)
        {
            return button;
        }
    }
    return nullptr;
}

// Footer buttons sit directly on the canvas. Not by Tab: it steps over a
// disabled Apply or Revert.
UIButton* findFooterButton(UISystem& ui, const char* key)
{
    const std::string label(tr(key));
    for (std::size_t i = 0; i < ui.getModalCanvas().getElementCount(); ++i)
    {
        auto* button = dynamic_cast<UIButton*>(ui.getModalCanvas().getElementAt(i));
        if (button != nullptr && button->label == label)
        {
            return button;
        }
    }
    return nullptr;
}

template <typename T>
std::size_t countOf(const std::vector<UIElement*>& elements)
{
    return static_cast<std::size_t>(std::count_if(elements.begin(), elements.end(),
        [](UIElement* el) { return dynamic_cast<T*>(el) != nullptr; }));
}

struct ScreenFixture
{
    SettingsEditor editor{Settings{}, {}};
    UISystem ui;

    ScreenFixture()
    {
        wireSettingsScreen(ui, editor, std::filesystem::path("unused-settings.json"));
        ui.pushModalScreen(GameScreen::Settings);
    }

    void select(const char* categoryKey)
    {
        UIButton* button = findCategoryButton(ui, categoryKey);
        ASSERT_NE(button, nullptr) << categoryKey;
        ui.setFocusedElement(button);
        ui.handleKey(GLFW_KEY_ENTER, 0);
    }
};

} // namespace

// -- Audio -------------------------------------------------------------------

TEST(AudioSettingsPage, VolumeSlidersWriteTheirBus)
{
    for (std::size_t bus = 0; bus < 6; ++bus)
    {
        AudioFixture f;
        runFrameHooks(f.page.root);
        const float before = f.pending().audio.busGains[bus];
        f.page.volumes[bus]->adjust(-1);
        EXPECT_NEAR(f.pending().audio.busGains[bus], before - 0.05f, 1e-5f) << bus;
        for (std::size_t other = 0; other < 6; ++other)
        {
            if (other != bus)
            {
                EXPECT_FLOAT_EQ(f.pending().audio.busGains[other],
                                AudioSettings{}.busGains[other]) << bus << "/" << other;
            }
        }
    }
}

TEST(AudioSettingsPage, HeadphoneCheckboxWritesHrtf)
{
    AudioFixture f;
    runFrameHooks(f.page.root);
    ASSERT_TRUE(f.page.headphone3d->checked);
    f.page.headphone3d->activate();
    EXPECT_FALSE(f.pending().audio.hrtfEnabled);
}

TEST(AudioSettingsPage, FrameHookShowsPending)
{
    AudioFixture f;
    f.editor.mutate([](Settings& s)
    {
        s.audio.busGains[1] = 0.25f;
        s.audio.hrtfEnabled = false;
    });
    runFrameHooks(f.page.root);
    EXPECT_FLOAT_EQ(f.page.volumes[1]->value, 0.25f);
    EXPECT_FALSE(f.page.headphone3d->checked);
}

// -- Controls ----------------------------------------------------------------

TEST(ControlsSettingsPage, ControlsWriteTheirFields)
{
    ControlsFixture f;
    runFrameHooks(f.page.root);
    f.page.mouseSensitivity->adjust(+1);
    f.page.invertMouse->activate();
    f.page.invertGamepad->activate();
    f.page.leftStickDeadZone->adjust(+1);
    f.page.rightStickDeadZone->adjust(-1);
    const ControlsSettings& c = f.pending().controls;
    EXPECT_NEAR(c.mouseSensitivity, 1.1f, 1e-5f);
    EXPECT_TRUE(c.invertY);
    EXPECT_TRUE(c.gamepadInvertY);
    EXPECT_NEAR(c.gamepadDeadzoneLeft, 0.20f, 1e-5f);
    EXPECT_NEAR(c.gamepadDeadzoneRight, 0.05f, 1e-5f);
}

TEST(ControlsSettingsPage, FrameHookShowsPending)
{
    ControlsFixture f;
    f.editor.mutate([](Settings& s)
    {
        s.controls.mouseSensitivity = 3.5f;
        s.controls.invertY = true;
        s.controls.gamepadInvertY = true;
        s.controls.gamepadDeadzoneLeft = 0.4f;
        s.controls.gamepadDeadzoneRight = 0.6f;
    });
    runFrameHooks(f.page.root);
    EXPECT_FLOAT_EQ(f.page.mouseSensitivity->value, 3.5f);
    EXPECT_TRUE(f.page.invertMouse->checked);
    EXPECT_TRUE(f.page.invertGamepad->checked);
    EXPECT_FLOAT_EQ(f.page.leftStickDeadZone->value, 0.4f);
    EXPECT_FLOAT_EQ(f.page.rightStickDeadZone->value, 0.6f);
}

// -- Accessibility -----------------------------------------------------------

TEST(AccessibilitySettingsPage, DropdownsWriteTheStoredStrings)
{
    AccessibilityFixture f;
    f.page.interfaceScale->choose(3);
    f.page.subtitleSize->choose(3);
    f.page.narratorStyle->choose(0);
    f.page.colourVisionFilter->choose(1);
    const AccessibilitySettings& a = f.pending().accessibility;
    EXPECT_EQ(a.uiScalePreset, "1.5x");
    EXPECT_EQ(a.subtitleSize, "xl");
    EXPECT_EQ(a.subtitleNarratorStyle, "italic");
    EXPECT_EQ(a.colorVisionFilter, "protanopia");
}

// A size chosen here must not be the end of following the screen.
TEST(AccessibilitySettingsPage, TheInterfaceScaleShowsAndOffersAutomatic_1814)
{
    AccessibilityFixture f;
    runFrameHooks(f.page.root);
    EXPECT_EQ(f.page.interfaceScale->selectedIndex, 0);
    f.page.interfaceScale->choose(1);
    EXPECT_EQ(f.pending().accessibility.uiScalePreset, "1.0x");
    runFrameHooks(f.page.root);
    EXPECT_EQ(f.page.interfaceScale->selectedIndex, 1);
    f.page.interfaceScale->choose(0);
    EXPECT_EQ(f.pending().accessibility.uiScalePreset, "auto");
}

TEST(AccessibilitySettingsPage, CheckboxesWriteTheirFields)
{
    AccessibilityFixture f;
    runFrameHooks(f.page.root);
    for (UICheckbox* box : {f.page.highContrast, f.page.reducedMotion, f.page.subtitles,
                            f.page.photosensitiveSafe, f.page.fog, f.page.volumetricFog,
                            f.page.godRays, f.page.dynamicLighting, f.page.freezeLighting})
    {
        box->activate();
    }
    const AccessibilitySettings& a = f.pending().accessibility;
    const AccessibilitySettings defaults;
    EXPECT_NE(a.highContrast, defaults.highContrast);
    EXPECT_NE(a.reducedMotion, defaults.reducedMotion);
    EXPECT_NE(a.subtitlesEnabled, defaults.subtitlesEnabled);
    EXPECT_NE(a.photosensitiveSafety.enabled, defaults.photosensitiveSafety.enabled);
    EXPECT_NE(a.postProcess.fogEnabled, defaults.postProcess.fogEnabled);
    EXPECT_NE(a.postProcess.volumetricFogEnabled, defaults.postProcess.volumetricFogEnabled);
    EXPECT_NE(a.postProcess.godRaysEnabled, defaults.postProcess.godRaysEnabled);
    EXPECT_NE(a.postProcess.dynamicGiEnabled, defaults.postProcess.dynamicGiEnabled);
    EXPECT_NE(a.postProcess.reduceMotionGi, defaults.postProcess.reduceMotionGi);
    // Not on the page: the unshipped effects stay as they were.
    EXPECT_EQ(a.postProcess.depthOfFieldEnabled, defaults.postProcess.depthOfFieldEnabled);
    EXPECT_EQ(a.postProcess.motionBlurEnabled, defaults.postProcess.motionBlurEnabled);
}

TEST(AccessibilitySettingsPage, FogIntensitySliderWritesTheScale)
{
    AccessibilityFixture f;
    runFrameHooks(f.page.root);
    f.page.fogIntensity->adjust(-1);
    EXPECT_NEAR(f.pending().accessibility.postProcess.fogIntensityScale, 0.95f, 1e-5f);
}

TEST(AccessibilitySettingsPage, FrameHookShowsPending)
{
    AccessibilityFixture f;
    f.editor.mutate([](Settings& s)
    {
        s.accessibility.uiScalePreset = "2.0x";
        s.accessibility.subtitleSize = "small";
        s.accessibility.subtitleNarratorStyle = "italic";
        s.accessibility.colorVisionFilter = "tritanopia";
        s.accessibility.highContrast = true;
        s.accessibility.postProcess.fogIntensityScale = 0.3f;
        s.accessibility.postProcess.reduceMotionGi = true;
    });
    runFrameHooks(f.page.root);
    EXPECT_EQ(f.page.interfaceScale->selectedIndex, 4);
    EXPECT_EQ(f.page.subtitleSize->selectedIndex, 0);
    EXPECT_EQ(f.page.narratorStyle->selectedIndex, 0);
    EXPECT_EQ(f.page.colourVisionFilter->selectedIndex, 3);
    EXPECT_TRUE(f.page.highContrast->checked);
    EXPECT_FLOAT_EQ(f.page.fogIntensity->value, 0.3f);
    EXPECT_TRUE(f.page.freezeLighting->checked);
}

TEST(AccessibilitySettingsPage, LastRowStaysAboveTheFooterRule)
{
    AccessibilityFixture f;
    const float footerRuleY = SettingsPageLayout::frameFor(f.theme).footerRuleY;
    // The page has more rows than fit, so scroll the last one into view.
    auto* rows = dynamic_cast<UIScrollRows*>(f.page.root);
    ASSERT_NE(rows, nullptr);
    const UIElement* last = f.page.safePreset;
    rows->reveal(last);
    const float scrolled = static_cast<float>(rows->firstRow()) * rows->rowStep;
    EXPECT_LT(last->position.y + last->size.y - scrolled, footerRuleY);
}

// 3D_E-1059: saving Settings pushes a toast.
TEST(SettingsScreen, ApplyPushesASavedToast)
{
    const std::filesystem::path path = std::filesystem::temp_directory_path()
        / ("vestige_apply_toast_" + std::to_string(::testing::UnitTest::GetInstance()->random_seed())
           + ".json");
    SettingsEditor editor{Settings{}, {}};
    UISystem ui;
    wireSettingsScreen(ui, editor, path);
    ui.pushModalScreen(GameScreen::Settings);
    editor.mutate([](Settings& s) { s.accessibility.reducedMotion = !s.accessibility.reducedMotion; });
    ASSERT_TRUE(ui.getNotifications().empty());

    UIButton* apply = findFooterButton(ui, "ui.settings.apply");
    ASSERT_NE(apply, nullptr);
    apply->disabled = false;
    apply->activate();
    std::filesystem::remove(path);

    EXPECT_FALSE(editor.isDirty());
    EXPECT_EQ(ui.getNotifications().size(), 1u);
}

// What the footer's status line reads after a frame. Labels sit directly on the
// canvas, and the status is the one showing a status key's text.
const UILabel* footerStatus(UISystem& ui)
{
    UICanvas& canvas = ui.getModalCanvas();
    for (std::size_t i = 0; i < canvas.getElementCount(); ++i)
    {
        if (const auto* hook = dynamic_cast<const UIFrameHook*>(canvas.getElementAt(i)))
        {
            hook->runNow();
        }
    }
    for (std::size_t i = 0; i < canvas.getElementCount(); ++i)
    {
        const auto* label = dynamic_cast<const UILabel*>(canvas.getElementAt(i));
        for (const char* key : {"ui.settings.saved", "ui.settings.unsaved",
                                "ui.settings.save_failed"})
        {
            if (label != nullptr && label->text == std::string(tr(key)))
            {
                return label;
            }
        }
    }
    return nullptr;
}

// A save that cannot be written must say so: without it the player believes
// the choice was kept.
TEST(SettingsScreen, FailedApplySaysSoInTheFooter)
{
    // A path inside a regular file can never be written.
    const std::filesystem::path blocker = std::filesystem::temp_directory_path()
        / ("vestige_apply_blocked_"
           + std::to_string(::testing::UnitTest::GetInstance()->random_seed()));
    std::ofstream(blocker) << "not a folder";
    SettingsEditor editor{Settings{}, {}};
    UISystem ui;
    wireSettingsScreen(ui, editor, blocker / "settings.json");
    ui.pushModalScreen(GameScreen::Settings);
    editor.mutate([](Settings& s) { s.accessibility.highContrast = true; });

    const UILabel* status = footerStatus(ui);
    ASSERT_NE(status, nullptr);
    EXPECT_EQ(status->text, tr("ui.settings.unsaved"));
    const float quietScale = status->scale;

    findFooterButton(ui, "ui.settings.apply")->activate();
    status = footerStatus(ui);
    ASSERT_NE(status, nullptr);
    EXPECT_EQ(status->text, tr("ui.settings.save_failed"));
    EXPECT_GT(status->scale, quietScale);
    EXPECT_TRUE(editor.isDirty());
    EXPECT_TRUE(ui.getNotifications().empty()) << "a failed save claimed success";

    findFooterButton(ui, "ui.settings.revert")->activate();
    status = footerStatus(ui);
    ASSERT_NE(status, nullptr);
    EXPECT_EQ(status->text, tr("ui.settings.saved"));
    std::filesystem::remove(blocker);
}

// The failure notice belongs to one attempt. Once nothing is unsaved, however
// that came about, a new edit reads as unsaved and not as a failed save.
TEST(SettingsScreen, AnEditAfterARecoveredFailureIsOnlyUnsaved)
{
    const std::filesystem::path blocker = std::filesystem::temp_directory_path()
        / ("vestige_apply_recovered_"
           + std::to_string(::testing::UnitTest::GetInstance()->random_seed()));
    std::ofstream(blocker) << "not a folder";
    SettingsEditor editor{Settings{}, {}};
    UISystem ui;
    wireSettingsScreen(ui, editor, blocker / "settings.json");
    ui.pushModalScreen(GameScreen::Settings);
    editor.mutate([](Settings& s) { s.accessibility.highContrast = true; });
    findFooterButton(ui, "ui.settings.apply")->activate();
    const UILabel* status = footerStatus(ui);
    ASSERT_NE(status, nullptr);
    ASSERT_EQ(status->text, tr("ui.settings.save_failed"));

    editor.revert();  // as the in-editor panel does it, not this screen's button
    status = footerStatus(ui);
    ASSERT_NE(status, nullptr);
    EXPECT_EQ(status->text, tr("ui.settings.saved"));
    editor.mutate([](Settings& s) { s.accessibility.highContrast = true; });
    status = footerStatus(ui);
    ASSERT_NE(status, nullptr);
    EXPECT_EQ(status->text, tr("ui.settings.unsaved"));
    std::filesystem::remove(blocker);
}

// After this screen's own Apply or Revert, a close drops only what came later.
TEST(SettingsScreen, CloseAfterApplyOrRevertGoesToTheSavedValue)
{
    const std::filesystem::path path = std::filesystem::temp_directory_path()
        / ("vestige_apply_then_close_"
           + std::to_string(::testing::UnitTest::GetInstance()->random_seed()) + ".json");
    for (const bool apply : {true, false})
    {
        SCOPED_TRACE(apply ? "Apply" : "Revert");
        SettingsEditor editor{Settings{}, {}};
        UISystem ui;
        wireSettingsScreen(ui, editor, path);
        const float original = editor.applied().controls.mouseSensitivity;
        // Pending from before the screen opened, so a close that went back to
        // the opening state would show.
        editor.mutate([](Settings& s) { s.controls.mouseSensitivity = 2.0f; });
        ui.pushModalScreen(GameScreen::Settings);
        editor.mutate([](Settings& s) { s.controls.mouseSensitivity = 3.0f; });
        footerStatus(ui);  // a frame, which enables the buttons
        findFooterButton(ui, apply ? "ui.settings.apply" : "ui.settings.revert")->activate();
        editor.mutate([](Settings& s) { s.controls.mouseSensitivity = 4.0f; });
        ui.popModalScreen();

        EXPECT_FLOAT_EQ(editor.pending().controls.mouseSensitivity, apply ? 3.0f : original);
        EXPECT_FALSE(editor.isDirty());
    }
    std::filesystem::remove(path);
}

// -- Large interface scales (3D_E-0874, lane-21 settings_page_layout.h) --------

// A dropdown draws theme.dropdownHeight tall, which grows with the interface
// scale. The row below must start under it.
TEST(SettingsPageLayout, RowsDoNotOverlapAtDoubleScale)
{
    UICanvas canvas;
    const UITheme theme = UITheme::defaultTheme().withScale(2.0f);
    SettingsEditor editor{Settings{}, {}};
    const AccessibilitySettingsPage page =
        buildAccessibilitySettingsPage(canvas, theme, nullptr, editor);

    // Two dropdowns on neighbouring rows.
    const float upperBottom = page.subtitleSize->position.y + theme.dropdownHeight;
    EXPECT_GE(page.narratorStyle->position.y, upperBottom);
}

// The y at which a press in the control column lands on @a control, or a
// negative number when no press reaches it.
float pressableTop(UISystem& ui, const UIElement* control)
{
    for (float y = 0.0f; y < 1080.0f; y += 2.0f)
    {
        glm::vec2 absPos{0.0f};
        if (ui.getModalCanvas().findInteractiveAt({control->position.x + 4.0f, y},
                                                  1920, 1080, absPos) == control)
        {
            return absPos.y;
        }
    }
    return -1.0f;
}

// More rows than fit: walking down with the keyboard brings each control
// into the page, above the footer rule.
TEST(SettingsScreen, EveryAccessibilityRowIsReachableAtDoubleScale)
{
    ScreenFixture f;
    f.ui.setScalePreset(UIScalePreset::X2_0);
    f.ui.update(0.0f);  // a scale change rebuilds the open screens
    f.select("ui.settings.category.accessibility");

    const float footerRuleY = SettingsPageLayout::frameFor(f.ui.getTheme()).footerRuleY;
    const float controlHeight = f.ui.getTheme().dropdownHeight;

    std::vector<UIElement*> controls;
    for (UIElement* el : tabOrder(f.ui))
    {
        if (dynamic_cast<UIButton*>(el) == nullptr)  // skip sidebar and footer
        {
            controls.push_back(el);
        }
    }
    ASSERT_EQ(controls.size(), 14u);

    f.ui.setFocusedElement(nullptr);
    for (int i = 0; i < 500 && f.ui.getFocusedElement() != controls.front(); ++i)
    {
        f.ui.handleKey(GLFW_KEY_TAB, 0);
    }
    for (std::size_t i = 0; i < controls.size(); ++i)
    {
        ASSERT_EQ(f.ui.getFocusedElement(), controls[i]);
        const float top = pressableTop(f.ui, controls[i]);
        EXPECT_GE(top, 0.0f) << "control " << i << " cannot be pressed";
        EXPECT_LE(top + controlHeight, footerRuleY) << "control " << i;
        f.ui.handleKey(GLFW_KEY_TAB, 0);
    }
}

TEST(SettingsScreen, WheelScrollsRowsThatDoNotFit)
{
    ScreenFixture f;
    f.ui.setScalePreset(UIScalePreset::X2_0);
    f.ui.update(0.0f);
    f.select("ui.settings.category.accessibility");

    std::vector<UIElement*> controls;
    for (UIElement* el : tabOrder(f.ui))
    {
        if (dynamic_cast<UIButton*>(el) == nullptr)
        {
            controls.push_back(el);
        }
    }
    ASSERT_EQ(controls.size(), 14u);
    f.ui.setFocusedElement(nullptr);
    f.ui.handleMouseScroll(100.0);  // walking the tab order left the last row showing

    const float firstTop = pressableTop(f.ui, controls.front());
    EXPECT_GE(firstTop, 0.0f);
    EXPECT_LT(pressableTop(f.ui, controls.back()), 0.0f);  // below the view
    const float secondTop = pressableTop(f.ui, controls[1]);
    // Two dropdowns on neighbouring rows give the distance between rows.
    const float rowStep = controls[5]->position.y - controls[4]->position.y;

    // One notch towards the user: the first row leaves, the second moves up a row.
    EXPECT_TRUE(f.ui.handleMouseScroll(-1.0));
    EXPECT_LT(pressableTop(f.ui, controls.front()), 0.0f);
    EXPECT_FLOAT_EQ(pressableTop(f.ui, controls[1]), secondTop - rowStep);

    // Far past the end stops with the last row showing; back up restores the top.
    f.ui.handleMouseScroll(-100.0);
    EXPECT_GE(pressableTop(f.ui, controls.back()), 0.0f);
    f.ui.handleMouseScroll(100.0);
    EXPECT_FLOAT_EQ(pressableTop(f.ui, controls.front()), firstTop);
}

// The rows of the page on show.
static UIScrollRows* showingRows(UISystem& ui)
{
    for (std::size_t i = 0; i < ui.getModalCanvas().getElementCount(); ++i)
    {
        auto* rows = dynamic_cast<UIScrollRows*>(ui.getModalCanvas().getElementAt(i));
        if (rows != nullptr && rows->visible)
        {
            return rows;
        }
    }
    return nullptr;
}

// A new interface scale rebuilds the screen it is chosen on.
TEST(SettingsScreen, TheInterfaceScaleGoesOnByKeyboardAfterItsRebuild_1621)
{
    UISystem ui;
    UISystemAccessibilityApplySink sink(ui);
    SettingsEditor::ApplyTargets targets;
    targets.uiAccessibility = &sink;
    Settings start;
    start.accessibility.uiScalePreset = "1.0x";
    SettingsEditor editor(start, targets);
    wireSettingsScreen(ui, editor, std::filesystem::path("unused-settings.json"));
    ui.pushModalScreen(GameScreen::Settings);
    ui.setFocusedElement(findCategoryButton(ui, "ui.settings.category.accessibility"));
    ui.handleKey(GLFW_KEY_ENTER, 0);

    const std::vector<UIElement*> order = tabOrder(ui);
    const auto scale = std::find_if(order.begin(), order.end(), [](UIElement* el)
        { return dynamic_cast<UIDropdown*>(el) != nullptr; });
    ASSERT_NE(scale, order.end());
    ui.setFocusedElement(*scale);

    for (const char* expected : {"1.25x", "1.5x"})
    {
        ASSERT_NE(showingRows(ui), nullptr);
        runFrameHooks(showingRows(ui));
        ui.handleKey(GLFW_KEY_RIGHT, 0);
        EXPECT_EQ(editor.pending().accessibility.uiScalePreset, expected);
        ui.update(0.0f);
        ASSERT_NE(ui.getFocusedElement(), nullptr) << "the focus was lost at " << expected;
        EXPECT_TRUE(ui.getFocusedElement()->focused);
    }
}

TEST(SettingsScreen, ARebuildKeepsTheScrolledRows_1621)
{
    ScreenFixture f;
    f.ui.setScalePreset(UIScalePreset::X2_0);
    f.ui.update(0.0f);
    f.select("ui.settings.category.accessibility");
    f.ui.setFocusedElement(nullptr);
    f.ui.handleMouseScroll(100.0);
    f.ui.handleMouseScroll(-3.0);
    ASSERT_EQ(showingRows(f.ui)->firstRow(), 3);

    f.ui.markTextStale();
    f.ui.update(0.0f);
    EXPECT_EQ(showingRows(f.ui)->firstRow(), 3);
}

// The wheel moves the list and not the focus, so the focus can be on a row out
// of view. A rebuild must not take the player back to it.
TEST(SettingsScreen, ARebuildDoesNotScrollBackToAFocusOutOfView_1621)
{
    ScreenFixture f;
    f.ui.setScalePreset(UIScalePreset::X2_0);
    f.ui.update(0.0f);
    f.select("ui.settings.category.accessibility");
    const std::vector<UIElement*> order = tabOrder(f.ui);
    const auto firstControl = std::find_if(order.begin(), order.end(), [](UIElement* el)
        { return dynamic_cast<UIDropdown*>(el) != nullptr; });
    ASSERT_NE(firstControl, order.end());
    f.ui.setFocusedElement(*firstControl);
    f.ui.handleMouseScroll(100.0);
    f.ui.handleMouseScroll(-3.0);
    ASSERT_EQ(showingRows(f.ui)->firstRow(), 3);
    ASSERT_NE(f.ui.getFocusedElement(), nullptr);

    f.ui.markTextStale();
    f.ui.update(0.0f);
    EXPECT_EQ(showingRows(f.ui)->firstRow(), 3);
    EXPECT_NE(f.ui.getFocusedElement(), nullptr);
}

// Fewer rows fit at a larger scale: the one in use stays in view.
TEST(SettingsScreen, AFocusedRowThatShowedStillShowsAfterARebuild_1621)
{
    ScreenFixture f;
    f.select("ui.settings.category.accessibility");
    UIElement* last = nullptr;
    for (UIElement* el : tabOrder(f.ui))
    {
        last = dynamic_cast<UIButton*>(el) == nullptr ? el : last;
    }
    ASSERT_NE(last, nullptr);
    f.ui.handleMouseScroll(-100.0);
    f.ui.setFocusedElement(last);
    ASSERT_TRUE(showingRows(f.ui)->shows(last));

    f.ui.setScalePreset(UIScalePreset::X2_0);
    f.ui.update(0.0f);
    ASSERT_NE(f.ui.getFocusedElement(), nullptr);
    EXPECT_TRUE(showingRows(f.ui)->shows(f.ui.getFocusedElement()));
}

// At the default scale the Display page fits, so nothing moves.
TEST(SettingsScreen, WheelMovesNothingWhenEveryRowFits)
{
    ScreenFixture f;
    f.select("ui.settings.category.display");
    const std::vector<UIElement*> order = tabOrder(f.ui);
    f.ui.setFocusedElement(nullptr);
    UIElement* lastControl = nullptr;
    for (UIElement* el : order)
    {
        if (dynamic_cast<UIButton*>(el) == nullptr)
        {
            lastControl = el;
        }
    }
    ASSERT_NE(lastControl, nullptr);
    const float before = pressableTop(f.ui, lastControl);
    EXPECT_GE(before, 0.0f);
    f.ui.handleMouseScroll(-3.0);
    EXPECT_FLOAT_EQ(pressableTop(f.ui, lastControl), before);
}

// -- The sidebar ---------------------------------------------------------------

TEST(SettingsScreen, OpensOnDisplay)
{
    ScreenFixture f;
    const auto order = tabOrder(f.ui);
    EXPECT_GT(countOf<UIDropdown>(order), 0u);  // the Display page's dropdowns
    EXPECT_EQ(countOf<UICheckbox>(order), 4u);  // AO, bloom, volumetrics, vsync
}

TEST(SettingsScreen, SidebarListsFourCategoriesWithoutGameplay)
{
    ScreenFixture f;
    for (const char* key : {"ui.settings.category.display", "ui.settings.category.audio",
                            "ui.settings.category.controls",
                            "ui.settings.category.accessibility"})
    {
        EXPECT_NE(findCategoryButton(f.ui, key), nullptr) << key;
    }
    EXPECT_EQ(findCategoryButton(f.ui, "ui.settings.category.gameplay"), nullptr);
}

TEST(SettingsScreen, SelectingAudioShowsOnlyTheAudioPage)
{
    ScreenFixture f;
    f.select("ui.settings.category.audio");
    const auto order = tabOrder(f.ui);
    EXPECT_EQ(countOf<UISlider>(order), 6u);    // the six volumes
    EXPECT_EQ(countOf<UICheckbox>(order), 1u);  // headphone 3D sound
    EXPECT_EQ(countOf<UIDropdown>(order), 0u);  // nothing from Display

    // Hit-testing skips the hidden Display page too: its render-scale
    // slider sat at row 1 of the control column, where audio's Music is.
    glm::vec2 absPos{0.0f};
    UIElement* hit = f.ui.getModalCanvas().findInteractiveAt({1100.0f, 300.0f}, 1920, 1080, absPos);
    ASSERT_NE(hit, nullptr);
    EXPECT_NE(std::find(order.begin(), order.end(), hit), order.end());
}

TEST(SettingsScreen, EachCategoryShowsItsOwnControls)
{
    ScreenFixture f;
    f.select("ui.settings.category.controls");
    auto order = tabOrder(f.ui);
    EXPECT_EQ(countOf<UISlider>(order), 3u);
    EXPECT_EQ(countOf<UICheckbox>(order), 2u);
    EXPECT_EQ(countOf<UIDropdown>(order), 0u);

    f.select("ui.settings.category.accessibility");
    order = tabOrder(f.ui);
    EXPECT_EQ(countOf<UISlider>(order), 1u);
    EXPECT_EQ(countOf<UICheckbox>(order), 9u);
    EXPECT_EQ(countOf<UIDropdown>(order), 4u);

    f.select("ui.settings.category.display");
    order = tabOrder(f.ui);
    EXPECT_EQ(countOf<UICheckbox>(order), 4u);
    EXPECT_EQ(countOf<UIDropdown>(order), 8u);  // with the language row
}

// 3D_E-0784: Display added its rows bottom first, so Tab walked them upwards.
TEST(SettingsScreen, DisplayTabWalksTopToBottom)
{
    ScreenFixture f;
    std::vector<float> rowY;
    for (UIElement* el : tabOrder(f.ui))
    {
        if (dynamic_cast<UIButton*>(el) == nullptr)  // skip sidebar and footer
        {
            rowY.push_back(el->position.y);
        }
    }
    ASSERT_EQ(rowY.size(), 13u);  // the Display page's thirteen rows
    EXPECT_TRUE(std::is_sorted(rowY.begin(), rowY.end()))
        << "first row visited at y " << rowY.front() << ", last at y " << rowY.back();
}

TEST(SettingsScreen, ReopeningStartsOnDisplay)
{
    ScreenFixture f;
    f.select("ui.settings.category.audio");
    f.ui.popModalScreen();
    f.ui.pushModalScreen(GameScreen::Settings);
    EXPECT_EQ(countOf<UIDropdown>(tabOrder(f.ui)), 8u);
}

TEST(SettingsScreen, RestoreDefaultsResetsOnlyTheActivePage)
{
    ScreenFixture f;
    f.editor.mutate([](Settings& s)
    {
        s.display.graphics.bloom = false;
        s.audio.busGains[0] = 0.2f;
        s.controls.mouseSensitivity = 4.0f;
        s.controls.bindings.push_back(ActionBindingWire{});
        s.accessibility.highContrast = true;
    });

    f.select("ui.settings.category.audio");
    UIButton* restore = findFooterButton(f.ui, "ui.settings.restore_defaults");
    ASSERT_NE(restore, nullptr);
    restore->activate();
    EXPECT_FLOAT_EQ(f.editor.pending().audio.busGains[0], AudioSettings{}.busGains[0]);
    EXPECT_FALSE(f.editor.pending().display.graphics.bloom);
    EXPECT_FLOAT_EQ(f.editor.pending().controls.mouseSensitivity, 4.0f);
    EXPECT_TRUE(f.editor.pending().accessibility.highContrast);

    f.select("ui.settings.category.controls");
    restore->activate();
    EXPECT_FLOAT_EQ(f.editor.pending().controls.mouseSensitivity, 1.0f);
    EXPECT_EQ(f.editor.pending().controls.bindings.size(), 1u);  // bindings kept
    EXPECT_FALSE(f.editor.pending().display.graphics.bloom);
    EXPECT_TRUE(f.editor.pending().accessibility.highContrast);

    f.select("ui.settings.category.accessibility");
    restore->activate();
    EXPECT_FALSE(f.editor.pending().accessibility.highContrast);
    EXPECT_FALSE(f.editor.pending().display.graphics.bloom);

    f.select("ui.settings.category.display");
    restore->activate();
    EXPECT_TRUE(f.editor.pending().display.graphics.bloom);
}
