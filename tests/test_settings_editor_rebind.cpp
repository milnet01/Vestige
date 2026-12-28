// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_settings_editor_rebind.cpp
/// @brief 3D_E-1591 — clicking a binding in the editor's Settings panel opens
///        the capture dialog, and the next input becomes the binding.

#include "imgui_panel_helpers.h"

#include "audio/audio_occlusion.h"
#include "core/settings.h"
#include "core/settings_editor.h"
#include "editor/panels/settings_editor_panel.h"
#include "input/input_bindings.h"

#include <GLFW/glfw3.h>
#include <gtest/gtest.h>
#include <imgui.h>
#include <imgui_internal.h>

#include <cstring>
#include <filesystem>
#include <string>

using namespace Vestige;

namespace
{

/// The Settings panel's child window whose name holds @a part.
ImGuiWindow* childWindow(const char* part)
{
    for (ImGuiWindow* window : ImGui::GetCurrentContext()->Windows)
    {
        if (std::strstr(window->Name, part) != nullptr)
        {
            return window;
        }
    }
    return nullptr;
}

} // namespace

TEST(SettingsEditorTypedLimits, OcclusionRays_1585)
{
    SettingsEditor editor{Settings{}, {}};
    SettingsEditorPanel panel;
    panel.initialize(&editor, nullptr, std::filesystem::path("unused-settings.json"));
    panel.open();
    Vestige::Test::PanelDriver driver([&]() { panel.draw(); }, ImVec2(800.0f, 1000.0f));
    driver.frames(2);
    ASSERT_TRUE(driver.click(childWindow("##settings_sidebar")->GetID("Audio")));
    ASSERT_TRUE(driver.type(childWindow("##settings_content")->GetID("Occlusion detail (rays)"),
                            "50000"));
    EXPECT_EQ(editor.pending().audio.occlusionRayCount, kMaxOcclusionRayCount);
}

// Typing 1920 must not set the window to 1, 19 and 192 on the way.
TEST(SettingsEditorPanel, TypedWidthAppliesOnlyWhenTheFieldIsLeft_1111)
{
    Settings settings;
    settings.display.windowWidth = 1280;
    SettingsEditor editor{settings, {}};
    SettingsEditorPanel panel;
    panel.initialize(&editor, nullptr, std::filesystem::path("unused-settings.json"));
    panel.open();
    Vestige::Test::PanelDriver driver([&]() { panel.draw(); }, ImVec2(800.0f, 700.0f));
    driver.frames(2);
    ASSERT_TRUE(driver.click(childWindow("##settings_content")->GetID("Width")));

    ImGuiIO& io = ImGui::GetIO();
    ASSERT_TRUE(io.WantTextInput) << "the width field did not take the keyboard";
    io.AddKeyEvent(ImGuiMod_Ctrl, true);
    driver.press(ImGuiKey_A);
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    for (const char digit : std::string("1920"))
    {
        io.AddInputCharacter(static_cast<unsigned int>(digit));
        driver.frames();
        EXPECT_EQ(editor.pending().display.windowWidth, 1280) << "applied while typing";
    }
    driver.press(ImGuiKey_Enter);
    EXPECT_EQ(editor.pending().display.windowWidth, 1920);
}

TEST(SettingsEditorRebind, ClickingABindingCapturesTheNextButton_1591)
{
    InputActionMap map;
    InputAction jump;
    jump.id = "jump";
    jump.label = "Jump";
    jump.primary = InputBinding::mouse(GLFW_MOUSE_BUTTON_LEFT);
    map.addAction(jump);
    SettingsEditor editor{Settings{}, {}};
    SettingsEditorPanel panel;
    panel.initialize(&editor, &map, std::filesystem::path("unused-settings.json"));
    panel.open();

    bool isDialogOpen = false;
    Vestige::Test::PanelDriver driver(
        [&]()
        {
            panel.draw();
            isDialogOpen = ImGui::GetTopMostPopupModal() != nullptr;
        },
        ImVec2(800.0f, 700.0f));
    driver.frames(2);
    ImGuiWindow* sidebar = childWindow("##settings_sidebar");
    ASSERT_NE(sidebar, nullptr);
    ASSERT_TRUE(driver.click(sidebar->GetID("Controls")));

    ImGuiWindow* content = childWindow("##settings_content");
    ASSERT_NE(content, nullptr);
    const ImGuiID table = content->GetID("##keybinds");
    const std::string cell = bindingDisplayLabel(jump.primary) + "##rebind_jump_p";
    ASSERT_TRUE(driver.click(ImHashStr(cell.c_str(), 0, table))) << "binding cell not found";
    ASSERT_TRUE(isDialogOpen) << "no dialog opened";

    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Middle, true);
    driver.frames();
    ImGui::GetIO().AddMouseButtonEvent(ImGuiMouseButton_Middle, false);
    driver.frames(3);
    EXPECT_EQ(map.findAction("jump")->primary, InputBinding::mouse(GLFW_MOUSE_BUTTON_MIDDLE));
    EXPECT_FALSE(isDialogOpen) << "the dialog stayed open";
    EXPECT_TRUE(editor.isDirty()) << "the new binding would not be saved";
}

TEST(SettingsEditorRebind, ResetPutsBackOneRowOnly_1561)
{
    InputActionMap map;
    for (const char* id : {"jump", "fire"})
    {
        InputAction action;
        action.id = id;
        action.label = id;
        action.primary = InputBinding::mouse(GLFW_MOUSE_BUTTON_LEFT);
        map.addAction(action);
    }
    const InputBinding changed = InputBinding::mouse(GLFW_MOUSE_BUTTON_RIGHT);
    map.setPrimary("jump", changed);
    map.setPrimary("fire", changed);
    SettingsEditor::ApplyTargets targets{};
    targets.inputMap = &map;
    SettingsEditor editor{Settings{}, targets};
    SettingsEditorPanel panel;
    panel.initialize(&editor, &map, std::filesystem::path("unused-settings.json"));
    panel.open();
    Vestige::Test::PanelDriver driver([&]() { panel.draw(); }, ImVec2(800.0f, 700.0f));
    driver.frames(2);
    ASSERT_TRUE(driver.click(childWindow("##settings_sidebar")->GetID("Controls")));

    const ImGuiID table = childWindow("##settings_content")->GetID("##keybinds");
    ASSERT_TRUE(driver.click(ImHashStr("Reset##reset_jump", 0, table))) << "no Reset on the row";
    EXPECT_EQ(map.findAction("jump")->primary, InputBinding::mouse(GLFW_MOUSE_BUTTON_LEFT));
    EXPECT_EQ(map.findAction("fire")->primary, changed) << "another row was reset too";
    EXPECT_TRUE(editor.isDirty()) << "the reset would not be saved";
}
