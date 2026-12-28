// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_dialog_layout.cpp
/// @brief 3D_E-1795: in each window tested here, every button shows its whole
///        label, inside the window and over no other button, at normal text
///        and at twice that size. test_unsaved_work.cpp has the File menu's.
#include "dialog_driver.h"

#include "core/settings_editor.h"
#include "editor/command_history.h"
#include "editor/panels/first_run_wizard.h"
#include "editor/panels/import_dialog.h"
#include "editor/panels/settings_editor_panel.h"
#include "editor/panels/update_dialog.h"
#include "editor/panels/welcome_panel.h"
#include "editor/selection.h"
#include "editor/tools/path_tool.h"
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
#include <utility>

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

namespace
{

void pressKey(DialogDriver& driver, ImGuiKey key)
{
    ImGui::GetIO().AddKeyEvent(key, true);
    driver.frames(2);
    ImGui::GetIO().AddKeyEvent(key, false);
    driver.frames(2);
}

}  // namespace

// The first Escape gives up the typed number, as in any field; only the next
// one closes the box.
TEST(DialogKeys, EscapeWhileTypingKeepsTheBoxOpen_1795)
{
    ImportDialog dialog;
    dialog.chooseFile("crate.glb");
    Selection selection;
    DialogDriver driver(1.0f, [&]() { dialog.draw(nullptr, nullptr, selection, nullptr); });
    driver.frames(4);
    const ImGuiWindow* box = ImGui::GetTopMostPopupModal();
    ASSERT_NE(box, nullptr);

    ImGuiContext& context = *ImGui::GetCurrentContext();
    context.NavNextActivateId = ImGui::FindWindowByName(box->Name)->GetID("Import Scale");
    context.NavNextActivateFlags = ImGuiActivateFlags_PreferInput;
    driver.frames(3);
    ASSERT_TRUE(ImGui::GetIO().WantTextInput) << "the field takes no text";
    ImGui::GetIO().AddInputCharactersUTF8("5");
    driver.frames(2);

    pressKey(driver, ImGuiKey_Escape);
    EXPECT_EQ(ImGui::GetTopMostPopupModal(), box) << "the box closed with the field";
    EXPECT_FALSE(ImGui::GetIO().WantTextInput);
    pressKey(driver, ImGuiKey_Escape);
    EXPECT_EQ(ImGui::GetTopMostPopupModal(), nullptr);
}

// Escape is no answer: the next start asks again. Enter gives the marked one.
TEST(DialogKeys, EscapeLeavesTheUpdateQuestionUnanswered_1795)
{
    UpdateSettings saved;
    int saves = 0;
    UpdateDialog::Hooks hooks;
    hooks.loadPreferences = [&]() { return saved; };
    hooks.savePreferences = [&](const UpdateSettings& updates)
    {
        saved = updates;
        ++saves;
    };
    UpdateDialog dialog;
    dialog.initialize(std::move(hooks), Update::Version{}, Update::InstallKind::None);
    DialogDriver driver(1.0f, [&]() { dialog.draw(); });

    dialog.askAboutAutomaticChecks();
    driver.frames(4);
    ASSERT_NE(ImGui::GetTopMostPopupModal(), nullptr);
    pressKey(driver, ImGuiKey_Escape);
    EXPECT_EQ(ImGui::GetTopMostPopupModal(), nullptr);
    EXPECT_FALSE(dialog.isBusy());
    EXPECT_EQ(saves, 0) << "Escape recorded an answer";
    EXPECT_EQ(saved.mode, UpdateCheckMode::Ask);

    dialog.askAboutAutomaticChecks();
    driver.frames(4);
    pressKey(driver, ImGuiKey_Enter);
    EXPECT_FALSE(dialog.isBusy());
    EXPECT_EQ(saves, 1);
    EXPECT_EQ(saved.mode, UpdateCheckMode::Off);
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
        ImGui::SetWindowSize("Settings", ImVec2(width, 700.0f));
        panel.draw();
    });
    driver.expectButtonsShown("Settings", {"Restore All Defaults", "Revert", "Apply"});
}

// A save that failed adds lines above the buttons; Apply is how to try again.
TEST_P(DialogLayout, SettingsAfterAFailedSave_1795)
{
    // A file where the settings folder should be, so the save cannot work.
    const std::filesystem::path folder = std::filesystem::temp_directory_path()
        / ("vestige_settings_blocked_" + Testing::vestigeTestStamp());
    std::filesystem::create_directories(folder);
    const std::filesystem::path blocked = folder / "file";
    std::ofstream(blocked) << "a file";
    SettingsEditor editor{Settings{}, {}};
    editor.mutate([](Settings& settings) { settings.display.windowWidth = 1600; });
    SettingsEditorPanel panel;
    panel.initialize(&editor, nullptr, blocked / "settings.json");
    panel.open();
    const float width = 300.0f * GetParam();
    DialogDriver driver(GetParam(), [&]()
    {
        ImGui::SetWindowSize("Settings", ImVec2(width, 700.0f));
        panel.draw();
    });
    driver.click("Settings", "Apply");
    ASSERT_TRUE(editor.isDirty()) << "the save worked, so there is no error to show";
    driver.expectButtonsShown("Settings", {"Restore All Defaults", "Revert", "Apply"});
    std::error_code ec;
    std::filesystem::remove_all(folder, ec);
}

TEST_P(DialogLayout, WelcomeCloseIsBesideOrBelowTheCheckbox_1795)
{
    WelcomePanel panel;
    panel.open();
    DialogDriver driver(GetParam(), [&]()
    {
        // Tall enough to need no scrolling.
        ImGui::SetWindowSize("Welcome to Vestige", ImVec2(260.0f * GetParam(), 4000.0f));
        panel.draw();
    });
    driver.expectButtonsShown("Welcome to Vestige", {"Don't show on startup", "Close"});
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

// Boxes that size themselves stop growing at the edge of the screen.
TEST_P(DialogLayout, SelfSizedBoxesInANarrowWindow_1795)
{
    RoofTool roof;
    RoomTool room;
    PathTool path;
    roof.activate();
    room.activateDimensionMode();
    path.activate();
    path.processClick(glm::vec3(0.0f));
    path.processClick(glm::vec3(3.0f, 0.0f, 0.0f));
    ImportDialog import;
    import.chooseFile("crate.glb");
    Selection selection;
    Scene scene("Tools");
    ResourceManager resources;
    CommandHistory history;
    bool isImport = false;
    DialogDriver driver(GetParam(), [&]()
    {
        if (isImport)
        {
            import.draw(nullptr, nullptr, selection, nullptr);
            return;
        }
        roof.drawConfigPanel();
        room.drawDimensionDialog(scene, resources, history);
        path.drawConfigPanel();
    });
    ImGui::GetIO().DisplaySize = ImVec2(250.0f, 900.0f);
    driver.expectButtonsShown("Roof Tool", {"Place", "Cancel"});
    driver.expectButtonsShown("Room Tool", {"Create", "Place by Click", "Cancel"});
    driver.expectButtonsShown("Path Tool", {"Finish Path", "Undo Last Point", "Cancel"});
    isImport = true;
    driver.expectButtonsShown("Import Settings", {"Import", "Cancel"});
}

TEST_P(DialogLayout, UpdateOffer_1795)
{
    Update::CheckResult found;
    found.status = Update::CheckResult::Status::Available;
    UpdateDialog dialog;
    dialog.onCheckDone(found);
    DialogDriver driver(GetParam(), [&]()
    {
        // Narrower than it opens; the user can drag its edge.
        ImGui::SetWindowSize("Update Available", ImVec2(300.0f * GetParam(), 700.0f));
        dialog.draw();
    });
    driver.expectButtonsShown("Update Available",
                              {"Later", "Skip this version", "Open download page"});
}
