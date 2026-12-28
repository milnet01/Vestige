// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_dialog_layout.cpp
/// @brief 3D_E-1795: in every dialog and tool window each button shows its
///        whole label, inside the window and over no other button, at normal
///        text and at twice that size.
#include "dialog_driver.h"

#include "core/settings_editor.h"
#include "editor/command_history.h"
#include "editor/dialog_layout.h"
#include "editor/panels/first_run_wizard.h"
#include "editor/panels/import_dialog.h"
#include "editor/panels/settings_editor_panel.h"
#include "editor/panels/update_dialog.h"
#include "editor/panels/welcome_panel.h"
#include "editor/selection.h"
#include "editor/tools/roof_tool.h"
#include "editor/tools/room_tool.h"
#include "editor/tools/stair_tool.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "test_helpers.h"

#include <gtest/gtest.h>
#include <imgui.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

using namespace Vestige;
using Vestige::Test::DialogDriver;

namespace
{

class DialogLayout : public ::testing::TestWithParam<float>
{
};

}  // namespace

INSTANTIATE_TEST_SUITE_P(TextSizes, DialogLayout, ::testing::Values(1.0f, 2.0f),
                         [](const auto& info) { return info.param > 1.5f ? "Large" : "Normal"; });

TEST_P(DialogLayout, Import_1795)
{
    ImportDialog dialog;
    dialog.chooseFile("crate.glb");
    Selection selection;
    DialogDriver driver(GetParam(), [&]() { dialog.draw(nullptr, nullptr, selection, nullptr); });
    driver.expectButtonsShown("Import Settings", {"Import", "Cancel"});
}

// 3D_E-1800: a model outside the assets folder, or one that does not load, is
// answered in the box; before, only the log told.
TEST(ImportDialogProblems, TheBoxSaysWhyNothingWasImported_1800)
{
    namespace fs = std::filesystem;
    const fs::path root = fs::temp_directory_path()
        / ("vestige_import_" + Testing::vestigeTestStamp());
    fs::create_directories(root / "assets");
    std::ofstream(root / "outside.obj") << "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
    std::ofstream(root / "assets" / "broken.glb") << "not a model";

    Scene scene("Import");
    ResourceManager resources;
    resources.setSandboxRoots({fs::weakly_canonical(root / "assets")});
    Selection selection;
    ImportDialog dialog;
    DialogDriver driver(1.0f, [&]() { dialog.draw(&scene, &resources, selection, nullptr); });

    dialog.chooseFile(root / "outside.obj");
    driver.frames(4);
    EXPECT_NE(dialog.getProblem().find(fs::weakly_canonical(root / "assets").string()),
              std::string::npos) << "says: " << dialog.getProblem();
    driver.expectButtonsShown("Import Settings", {"Import", "Cancel"});
    driver.click("Import Settings", "Cancel");

    dialog.chooseFile(root / "assets" / "broken.glb");
    driver.frames(4);
    EXPECT_EQ(dialog.getProblem(), "") << "an inside file is not refused beforehand";
    driver.click("Import Settings", "Import");
    EXPECT_NE(dialog.getProblem(), "");
    EXPECT_NE(ImGui::GetTopMostPopupModal(), nullptr) << "the box closed and took the message";
    EXPECT_TRUE(scene.getRoot()->getChildren().empty());

    std::error_code ec;
    fs::remove_all(root, ec);
}

TEST_P(DialogLayout, Settings_1795)
{
    SettingsEditor editor{Settings{}, {}};
    SettingsEditorPanel panel;
    panel.initialize(&editor, nullptr, std::filesystem::path("unused-settings.json"));
    panel.open();
    DialogDriver driver(GetParam(), [&]() { panel.draw(); });
    driver.expectButtonsShown("Settings", {"Restore All Defaults", "Revert", "Apply"});
}

TEST_P(DialogLayout, NarrowSettings_1795)
{
    SettingsEditor editor{Settings{}, {}};
    SettingsEditorPanel panel;
    panel.initialize(&editor, nullptr, std::filesystem::path("unused-settings.json"));
    panel.open();
    const float width = 300.0f * GetParam();
    DialogDriver driver(GetParam(), [&]()
    {
        ImGui::SetNextWindowSize(ImVec2(width, 700.0f));
        panel.draw();
    });
    driver.expectButtonsShown("Settings", {"Restore All Defaults", "Revert", "Apply"});
}

TEST_P(DialogLayout, WelcomeCloseIsBesideOrBelowTheCheckbox_1795)
{
    WelcomePanel panel;
    panel.open();
    DialogDriver driver(GetParam(), [&]()
    {
        ImGui::SetNextWindowSize(ImVec2(320.0f * GetParam(), 940.0f));
        panel.draw();
    });
    driver.frames(4);
    const auto checkbox = driver.buttonRect("Welcome to Vestige", "Don't show on startup");
    const auto close = driver.buttonRect("Welcome to Vestige", "Close");
    ASSERT_TRUE(checkbox.has_value());
    ASSERT_TRUE(close.has_value());
    EXPECT_FALSE(checkbox->Overlaps(*close));
}

TEST_P(DialogLayout, FirstRunWizard_1795)
{
    OnboardingSettings onboarding;
    FirstRunWizard wizard;
    wizard.initialize(&onboarding);
    DialogDriver driver(GetParam(), [&]() { wizard.draw(); });
    driver.frames(3);
    const char* window = ImGui::GetCurrentContext()->NavWindow->Name;
    driver.expectButtonsShown(window, {"Skip for now"});
    driver.click(window, "Pick a template...");
    ASSERT_EQ(wizard.currentStep(), FirstRunWizardStep::TemplatePicker);
    driver.expectButtonsShown(window, {"Create", "Back"});
}

TEST_P(DialogLayout, UpdateQuestion_1795)
{
    UpdateDialog dialog;
    dialog.askAboutAutomaticChecks();
    DialogDriver driver(GetParam(), [&]() { dialog.draw(); });
    driver.expectButtonsShown("Check for Updates?", {"Yes, check automatically", "No"});
}

TEST_P(DialogLayout, BuildingTools_1795)
{
    RoofTool roof;
    StairTool stair;
    RoomTool room;
    roof.activate();
    stair.activate();
    room.activateDimensionMode();
    Scene scene("Tools");
    ResourceManager resources;
    CommandHistory history;
    DialogDriver driver(GetParam(), [&]()
    {
        roof.drawConfigPanel();
        stair.drawConfigPanel();
        room.drawDimensionDialog(scene, resources, history);
    });
    driver.expectButtonsShown("Roof Tool", {"Place", "Cancel"});
    driver.expectButtonsShown("Stair Tool", {"Place", "Cancel"});
    driver.expectButtonsShown("Room Tool", {"Create", "Place by Click", "Cancel"});
}

// The update offer's row, whose window needs a release to show: a button
// that has no room goes to the next line.
TEST_P(DialogLayout, ARowBreaksWhereTheWindowEnds_1795)
{
    const std::vector<std::string> labels = {"Later", "Skip this version", "Open download page"};
    DialogDriver driver(GetParam(), [&]()
    {
        ImGui::SetNextWindowSize(ImVec2(400.0f, 500.0f));
        ImGui::Begin("Row");
        for (size_t i = 0; i < labels.size(); ++i)
        {
            if (i > 0)
            {
                sameLineIfFits(fittedButtonWidth(labels[i].c_str()));
            }
            fittedButton(labels[i].c_str());
        }
        ImGui::End();
    });
    driver.expectButtonsShown("Row", labels);
}
