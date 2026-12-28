// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_unsaved_work.cpp
/// @brief Review 2026-12-23: ways the editor could lose a user's work
///        (3D_E-1456, 1457, 1459, 1460, 1461, 1462, 1472, 1475), the layout
///        of the dialogs that decide about it (3D_E-1795), and the copy kept
///        of work the user did not save.
#include "editor/command_history.h"
#include "core/i_system.h"
#include "core/logger.h"
#include "core/system_registry.h"
#include "core/world_clock.h"
#include "editor/file_menu.h"
#include "editor/imgui_key_filter.h"
#include "editor/panels/inspector_panel.h"
#include "editor/panels/template_dialog.h"
#include "editor/panels/update_dialog.h"
#include "editor/prefab_system.h"
#include "editor/recent_files.h"
#include "editor/scene_serializer.h"
#include "editor/selection.h"
#include "environment/terrain.h"
#include "gl_test_fixture.h"
#include "renderer/material.h"
#include "renderer/texture.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/particle_emitter.h"
#include "scene/scene.h"
#include "systems/audio_system.h"
#include "systems/terrain_system.h"
#include "systems/ui_system.h"
#include "utils/atomic_write.h"
#include "utils/component_serializer_registry.h"
#include "utils/entity_serializer.h"
#include "utils/material_library.h"

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>

#include "dialog_driver.h"
#include "imgui_panel_helpers.h"
#include "posix_env_shim.h"  // portable setenv/unsetenv (MSVC)
#include "test_helpers.h"

#include <gtest/gtest.h>
#include <imgui.h>
#include <imgui_internal.h>  // ClearActiveID
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

using namespace Vestige;
using Vestige::Test::GLTestFixture;
namespace fs = std::filesystem;
using json = nlohmann::json;

namespace
{

/// A config folder of this test's own, so the autosave and the recent list are
/// not the user's, and a folder for its files.
struct ScopedConfig
{
    ScopedConfig()
        : root(fs::temp_directory_path()
               / ("vestige_unsaved_work_" + Testing::vestigeTestStamp()))
    {
        std::error_code ec;
        fs::remove_all(root, ec);
        fs::create_directories(root / "vestige");
        const char* previous = std::getenv("XDG_CONFIG_HOME");
        previousXdg = previous ? previous : "";
        setenv("XDG_CONFIG_HOME", root.string().c_str(), 1);
        setenv("VESTIGE_CONFIG_DIR", (root / "vestige").string().c_str(), 1);
    }

    ~ScopedConfig()
    {
        unsetenv("VESTIGE_CONFIG_DIR");
        if (previousXdg.empty())
        {
            unsetenv("XDG_CONFIG_HOME");
        }
        else
        {
            setenv("XDG_CONFIG_HOME", previousXdg.c_str(), 1);
        }
        std::error_code ec;
        fs::remove_all(root, ec);
    }

    ScopedConfig(const ScopedConfig&) = delete;
    ScopedConfig& operator=(const ScopedConfig&) = delete;

    fs::path autoSave() const { return RecentFiles::getConfigDir() / "autosave.scene"; }

    fs::path root;
    std::string previousXdg;
};

void writeText(const fs::path& path, const std::string& text)
{
    fs::create_directories(path.parent_path());
    std::ofstream out(path, std::ios::binary);
    out << text;
}

std::string readText(const fs::path& path)
{
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

/// A scene file holding one entity named @a entityName.
void writeScene(const fs::path& path, const std::string& entityName)
{
    Scene scene("Saved");
    scene.createEntity(entityName);
    ResourceManager resources;
    ASSERT_TRUE(SceneSerializer::saveScene(scene, path, resources).success);
}

/// A File menu wired as the editor wires it, for a scene with no terrain.
struct Editing
{
    Editing()
    {
        menu.setCommandHistory(&history);
        menu.setResourceManager(&resources);
    }

    CommandHistory history;
    ResourceManager resources;
    Selection selection;
    Scene scene{"Working"};
    FileMenu menu;
};

/// An ImGui context with a font, for frames run headless.
struct ScopedImGui
{
    ScopedImGui()
    {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(640.0f, 480.0f);
        io.DeltaTime = 1.0f / 60.0f;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.Fonts->AddFontDefault();
    }
    ~ScopedImGui() { ImGui::DestroyContext(); }
    ScopedImGui(const ScopedImGui&) = delete;
    ScopedImGui& operator=(const ScopedImGui&) = delete;
};

constexpr const char* OFFERED = "{\"unsaved\": \"work\"}";

}  // namespace

// ---------------------------------------------------------------------------
// 3D_E-1456: a crash-recovery offer survives until it is answered
// ---------------------------------------------------------------------------

TEST(RecoveryOffer, NewOpenSaveAndQuitKeepTheFile_1456)
{
    const ScopedConfig config;
    writeText(config.autoSave(), OFFERED);
    writeScene(config.root / "other.scene", "Other");
    auto first = std::make_unique<Editing>();
    Editing& editing = *first;
    ASSERT_TRUE(editing.menu.hasRecoveryOffer());

    const auto expectKept = [&](const char* after)
    {
        EXPECT_EQ(readText(config.autoSave()), OFFERED) << "after " << after;
        EXPECT_TRUE(editing.menu.hasRecoveryOffer()) << "after " << after;
    };

    editing.menu.newScene(&editing.scene, editing.selection);
    expectKept("New");
    editing.menu.openSceneFile(&editing.scene, editing.selection, config.root / "other.scene");
    expectKept("Open");
    editing.menu.saveScene(&editing.scene);
    expectKept("Save");
    editing.menu.saveSceneTo(&editing.scene, editing.selection, config.root / "as");
    expectKept("Save As");
    editing.menu.requestQuit();
    EXPECT_TRUE(editing.menu.shouldQuit());
    expectKept("Quit");

    // A later start still offers it.
    first.reset();
    EXPECT_TRUE(Editing().menu.hasRecoveryOffer());
}

namespace
{

/// Writes when the scene in @a path says it was saved; an empty time takes it out.
void setSavedTime(const fs::path& path, const std::string& time)
{
    json scene = json::parse(readText(path));
    scene["vestige_scene"].erase("modified");
    if (!time.empty())
    {
        scene["vestige_scene"]["modified"] = time;
    }
    writeText(path, scene.dump());
}

}  // namespace

// 3D_E-1536: an autosave can outlive a save of the same scene. It is offered
// unless that scene file holds the later work, and the dialog says which is older.
TEST(RecoveryOffer, OnlyAnAutosaveOlderThanItsSceneIsNotOffered_1536)
{
    const std::string early = "2026-12-28T10:00:00Z";
    const std::string late = "2026-12-28T10:00:01Z";
    struct Case
    {
        std::string autoSave;
        std::string saved;
        bool isSceneNamed;
        int autoSaveFileAge;  ///< Hours its file is older than the scene's.
        bool isOffered;
        std::string says;
    };
    const Case cases[] = {
        {early, late, true, -1, false, ""},
        {late, early, true, 1, true, "The auto-save is the newer one."},
        {early, late, false, 0, true, "The auto-save is OLDER."},
        {early, early, true, 1, true, "The auto-save is probably OLDER"},
        {early, early, true, -1, true, "The saved scene is probably older"},
        {early, early, true, 0, true, "Which is older cannot be told."},
        {"", late, true, 1, true, "The auto-save is probably OLDER"},
        {"yesterday", late, true, 1, true, "The auto-save is probably OLDER"},
    };
    for (const Case& c : cases)
    {
        SCOPED_TRACE("auto-saved '" + c.autoSave + "', saved '" + c.saved + "', named "
                     + std::to_string(c.isSceneNamed) + ", age "
                     + std::to_string(c.autoSaveFileAge));
        const ScopedConfig config;
        const fs::path garden = config.root / "garden.scene";
        {
            Editing before;
            before.menu.saveSceneTo(&before.scene, before.selection, garden);  // now a recent one
        }
        fs::copy_file(garden, config.autoSave());
        setSavedTime(garden, c.saved);
        setSavedTime(config.autoSave(), c.autoSave);
        const auto now = fs::file_time_type::clock::now();
        fs::last_write_time(garden, now);
        fs::last_write_time(config.autoSave(), now - std::chrono::hours(c.autoSaveFileAge));
        if (c.isSceneNamed)
        {
            writeText(config.root / "vestige" / "autosave.path", garden.string());
        }

        Editing editing;
        EXPECT_EQ(editing.menu.hasRecoveryOffer(), c.isOffered);
        EXPECT_TRUE(fs::exists(config.autoSave())) << "looking at it does not delete it";
        if (c.isOffered)
        {
            EXPECT_NE(editing.menu.getRecoveryText().find(c.says), std::string::npos)
                << editing.menu.getRecoveryText();
            EXPECT_NE(editing.menu.getRecoveryText().find("garden.scene"), std::string::npos);
        }
    }

    const ScopedConfig config;
    writeScene(config.autoSave(), "Pond");
    writeText(config.root / "vestige" / "autosave.path", (config.root / "gone.scene").string());
    EXPECT_TRUE(Editing().menu.hasRecoveryOffer()) << "the scene file is gone";
}

// 3D_E-1536: on a drive that never confirms a flush the autosave outlives the
// session. Its work was saved, under a name it did not have then, so the next
// start does not offer it as if the editor had crashed.
TEST(RecoveryOffer, WorkSavedAfterTheAutosaveIsNotOffered_1536)
{
    const ScopedConfig config;
    {
        Editing editing;
        editing.menu.performAutoSave(editing.scene);
        while (editing.menu.isAutoSaving())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        setSavedTime(config.autoSave(), "2026-12-28T10:00:00Z");
        AtomicWrite::TestHooks::forceNextWriteFailure(AtomicWrite::Status::DirFsyncFailed);
        editing.menu.saveSceneTo(&editing.scene, editing.selection, config.root / "pond");
        editing.menu.requestQuit();
        ASSERT_TRUE(editing.menu.shouldQuit());
    }
    ASSERT_TRUE(fs::exists(config.autoSave()));
    EXPECT_FALSE(Editing().menu.hasRecoveryOffer());

    // A power cut brings back what was there before: no pond.scene.
    fs::rename(config.root / "pond.scene", config.root / "lost");
    EXPECT_TRUE(Editing().menu.hasRecoveryOffer());
}

TEST(RecoveryOffer, AutoSaveDoesNotWriteOverTheFile_1456)
{
    const ScopedConfig config;
    writeText(config.autoSave(), OFFERED);
    {
        Editing editing;
        editing.scene.createEntity("Newer");
        editing.menu.performAutoSave(editing.scene);
    }  // closing the menu waits for a write, had one started
    EXPECT_EQ(readText(config.autoSave()), OFFERED);
}

TEST(RecoveryOffer, DiscardAnswersIt_1456)
{
    const ScopedConfig config;
    writeText(config.autoSave(), OFFERED);
    Editing editing;
    editing.menu.discardAutoSave();
    EXPECT_FALSE(editing.menu.hasRecoveryOffer());
    EXPECT_FALSE(fs::exists(config.autoSave()));
}

TEST(RecoveryOffer, FileShortcutsWaitForTheAnswer_1456)
{
    const ScopedConfig config;
    writeText(config.autoSave(), OFFERED);
    Editing editing;
    editing.scene.createEntity("Keep");
    const ScopedImGui imgui;

    const auto frame = [&]()
    {
        ImGui::NewFrame();
        editing.menu.processShortcuts(&editing.scene, editing.selection);
        ImGui::Render();
    };
    const auto pressCtrlN = [&]()
    {
        ImGuiIO& io = ImGui::GetIO();
        frame();  // the shortcut's route is claimed a frame ahead
        io.AddKeyEvent(ImGuiMod_Ctrl, true);
        io.AddKeyEvent(ImGuiKey_N, true);
        frame();
        io.AddKeyEvent(ImGuiKey_N, false);
        io.AddKeyEvent(ImGuiMod_Ctrl, false);
        frame();
        frame();
    };

    pressCtrlN();
    EXPECT_NE(editing.scene.findEntity("Keep"), nullptr);

    // Once answered the same keys work, so the frames above did press them.
    editing.menu.discardAutoSave();
    pressCtrlN();
    EXPECT_EQ(editing.scene.findEntity("Keep"), nullptr);
}

// 3D_E-1797: Play mode asks for the shortcut by itself, with no panel drawn.
TEST(QuitShortcut, IsSeenOnceWithNoPanelOnScreen_1797)
{
    const ScopedImGui imgui;
    int seen = 0;
    const auto frame = [&]()
    {
        ImGui::NewFrame();
        seen += FileMenu::isQuitShortcutPressed() ? 1 : 0;
        ImGui::Render();
    };
    frame();
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Q, true);
    frame();
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Q, false);
    frame();
    EXPECT_EQ(seen, 0) << "Q alone is the player's";
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Q, true);
    for (int i = 0; i < 5; ++i)
    {
        frame();
    }
    EXPECT_EQ(seen, 1);
}

TEST(RecoveryOffer, AnotherDialogWaitsInsteadOfReplacingIt_1456)
{
    const ScopedConfig config;
    writeText(config.autoSave(), OFFERED);
    Editing editing;
    SceneSerializerResult failed;
    failed.errorMessage = "broken";
    editing.menu.reportLoad("broken.scene", failed);
    UpdateDialog update;
    const ScopedImGui imgui;

    bool offerOpen = false;
    for (int i = 0; i < 4; ++i)
    {
        if (i == 2)
        {
            update.askAboutAutomaticChecks();
        }
        ImGui::NewFrame();
        update.draw();
        editing.menu.drawDialogs(&editing.scene, editing.selection);
        offerOpen = ImGui::IsPopupOpen("Recover Auto-Save");
        ImGui::Render();
        EXPECT_TRUE(offerOpen) << "frame " << i;
    }
    EXPECT_TRUE(editing.menu.hasLoadProblemToShow()) << "it is still waiting its turn";
}

// ---------------------------------------------------------------------------
// 3D_E-1242: a number still being typed is part of the scene
// ---------------------------------------------------------------------------

namespace
{

/// A saved scene whose one entity is on show in the inspector, with 7 typed
/// over its X position (3) and the field not left.
struct TypingAPosition
{
    TypingAPosition()
        : driver([this]()
          {
              // The editor's order: shortcuts, then panels, then dialogs.
              editing.menu.processShortcuts(&editing.scene, editing.selection);
              ImGui::SetNextWindowSize(ImVec2(500.0f, 900.0f));
              ImGui::Begin("inspector");
              inspector.draw(&editing.scene, editing.selection);
              ImGui::End();
              editing.menu.drawDialogs(&editing.scene, editing.selection);
              const ImGuiWindow* modal = ImGui::GetTopMostPopupModal();
              openDialog = modal ? modal->Name : "";
          })
    {
        inspector.setCommandHistory(&editing.history);
        entity = editing.scene.createEntity("Pillar");
        entity->transform.position.x = 3.0f;
        editing.selection.select(entity->getId());
        editing.menu.saveSceneTo(&editing.scene, editing.selection, file);
        typeOverX();
    }

    void typeOverX()
    {
        driver.frames(2);
        const ImGuiID row = Vestige::Test::PanelDriver::idIn("inspector", "Position");
        ASSERT_TRUE(driver.find(ImHashStr("##X", 0, row)).has_value());
        ImGuiIO& io = ImGui::GetIO();
        io.AddKeyEvent(ImGuiMod_Ctrl, true);  // Ctrl+click turns the field into a text box
        io.AddMouseButtonEvent(0, true);
        driver.frames();
        io.AddMouseButtonEvent(0, false);
        io.AddKeyEvent(ImGuiMod_Ctrl, false);
        driver.frames(30);
        io.AddInputCharactersUTF8("7");
        driver.frames(2);
        ASSERT_TRUE(io.WantTextInput);
        ASSERT_FALSE(editing.menu.isDirty()) << "the number is not stored yet";
    }

    void pressCtrlAnd(ImGuiKey key)
    {
        ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
        driver.press(key);
        ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, false);
        driver.frames(3);
    }

    const ScopedConfig config;
    const fs::path file = config.root / "garden.scene";
    Editing editing;
    InspectorPanel inspector;
    Entity* entity = nullptr;
    std::string openDialog;
    Vestige::Test::PanelDriver driver;
};

}  // namespace

TEST(TypedNumber, CtrlSSavesIt_1242)
{
    TypingAPosition typing;
    typing.pressCtrlAnd(ImGuiKey_S);

    EXPECT_FLOAT_EQ(typing.entity->transform.position.x, 7.0f);
    EXPECT_FALSE(typing.editing.menu.isDirty());
    Scene saved("Saved");
    ResourceManager resources;
    ASSERT_TRUE(SceneSerializer::loadScene(saved, typing.file, resources).success);
    ASSERT_NE(saved.findEntity("Pillar"), nullptr);
    EXPECT_FLOAT_EQ(saved.findEntity("Pillar")->transform.position.x, 7.0f)
        << "the file lacks the typed number";
}

TEST(TypedNumber, ClosingTheWindowAsksToSaveIt_1242)
{
    TypingAPosition typing;
    typing.editing.menu.requestQuit();  // between frames, as Engine::run() does
    typing.driver.frames(4);

    EXPECT_FALSE(typing.editing.menu.shouldQuit()) << "it quit without asking";
    EXPECT_EQ(typing.openDialog, "Unsaved Changes");
    EXPECT_FLOAT_EQ(typing.entity->transform.position.x, 7.0f);
}

TEST(TypedNumber, NewOpenAndQuitAskToSaveIt_1242)
{
    for (const ImGuiKey key : {ImGuiKey_N, ImGuiKey_O, ImGuiKey_Q})
    {
        SCOPED_TRACE(ImGui::GetKeyName(key));
        TypingAPosition typing;
        typing.pressCtrlAnd(key);
        EXPECT_EQ(typing.openDialog, "Unsaved Changes");
        EXPECT_NE(typing.editing.scene.findEntity("Pillar"), nullptr);
        EXPECT_FALSE(typing.editing.menu.shouldQuit());
    }
}

// ---------------------------------------------------------------------------
// 3D_E-1529: recovering never removes the only copy
// ---------------------------------------------------------------------------

namespace
{

/// An autosave whose one entity reads and whose other entry does not.
void writeDamagedAutoSave(const ScopedConfig& config)
{
    writeScene(config.autoSave(), "Recovered");
    json scene = json::parse(readText(config.autoSave()));
    scene["entities"].push_back(5);
    writeText(config.autoSave(), scene.dump());
    writeText(config.root / "vestige" / "autosave.path", "garden.scene");
}

/// Makes the copy fail, as a full disk would: a folder under a side file's name
/// cannot be copied as a file.
void blockTheCopy(const ScopedConfig& config)
{
    fs::create_directories(config.root / "vestige" / "autosave.heightmap.1.r32");
}

}  // namespace

TEST(RecoverAutoSave, TheFileStaysUntilTheSceneIsSaved_1529)
{
    const ScopedConfig config;
    writeScene(config.autoSave(), "Recovered");
    Editing editing;
    editing.menu.recoverAutoSave(&editing.scene, editing.selection);
    ASSERT_NE(editing.scene.findEntity("Recovered"), nullptr);
    EXPECT_FALSE(editing.menu.hasRecoveryOffer());
    EXPECT_FALSE(editing.menu.hasLoadProblemToShow());
    EXPECT_TRUE(fs::exists(config.autoSave()));

    editing.menu.saveSceneTo(&editing.scene, editing.selection, config.root / "saved");
    EXPECT_FALSE(fs::exists(config.autoSave()));
}

TEST(RecoverAutoSave, UnreadPartsAreCopiedAndTheDialogSaysWhere_1529)
{
    const ScopedConfig config;
    for (const char* folder : {"autosave.failed", "autosave.failed-2"})
    {
        SCOPED_TRACE(folder);
        writeDamagedAutoSave(config);
        const std::string whole = readText(config.autoSave());
        Editing editing;
        editing.menu.recoverAutoSave(&editing.scene, editing.selection);

        const fs::path kept = config.root / "vestige" / folder / "autosave.scene";
        EXPECT_EQ(readText(kept), whole);
        EXPECT_EQ(readText(kept.parent_path() / "autosave.path"), "garden.scene");
        EXPECT_NE(editing.menu.getLoadProblem().find(kept.string()), std::string::npos)
            << editing.menu.getLoadProblem();
        EXPECT_TRUE(fs::exists(config.autoSave()));
    }
}

TEST(RecoverAutoSave, AnUnreadableFileIsCopiedAndNotOfferedAgain_1529)
{
    const ScopedConfig config;
    writeText(config.autoSave(), OFFERED);
    Editing editing;
    editing.menu.recoverAutoSave(&editing.scene, editing.selection);

    const fs::path kept = config.root / "vestige" / "autosave.failed" / "autosave.scene";
    EXPECT_EQ(readText(kept), OFFERED);
    EXPECT_NE(editing.menu.getLoadProblem().find(kept.string()), std::string::npos);
    EXPECT_FALSE(fs::exists(config.autoSave()));
}

TEST(RecoverAutoSave, WithoutACopyNothingReplacesTheFile_1529)
{
    for (const bool readable : {true, false})
    {
        SCOPED_TRACE(readable ? "parts were read" : "nothing was read");
        const ScopedConfig config;
        if (readable)
        {
            writeDamagedAutoSave(config);
        }
        else
        {
            writeText(config.autoSave(), OFFERED);
        }
        blockTheCopy(config);
        const std::string whole = readText(config.autoSave());
        {
            Editing editing;
            editing.menu.recoverAutoSave(&editing.scene, editing.selection);
            EXPECT_NE(editing.menu.getLoadProblem().find("Auto-save is off"), std::string::npos);
            editing.menu.performAutoSave(editing.scene);
            editing.menu.saveSceneTo(&editing.scene, editing.selection, config.root / "saved");
            editing.menu.newScene(&editing.scene, editing.selection);
        }
        EXPECT_EQ(readText(config.autoSave()), whole);
        EXPECT_FALSE(fs::exists(config.root / "vestige" / "autosave.failed"));
        EXPECT_TRUE(Editing().menu.hasRecoveryOffer());
    }
}

// ---------------------------------------------------------------------------
// 3D_E-1530: Save As asks before it replaces another scene
// ---------------------------------------------------------------------------

TEST(SaveAs, AsksBeforeReplacingAnotherScene_1530)
{
    const ScopedConfig config;
    const fs::path other = config.root / "other.scene";
    writeScene(other, "Theirs");
    const std::string before = readText(other);
    Editing editing;
    editing.scene.createEntity("Mine");

    // The browser returns the name as typed, without the extension.
    editing.menu.chooseSavePath(&editing.scene, editing.selection, config.root / "other");
    EXPECT_EQ(editing.menu.getReplacePath(), other);
    EXPECT_EQ(readText(other), before);

    editing.menu.cancelReplace();
    EXPECT_TRUE(editing.menu.getReplacePath().empty());
    EXPECT_EQ(readText(other), before);

    editing.menu.chooseSavePath(&editing.scene, editing.selection, other);
    editing.menu.confirmReplace(&editing.scene, editing.selection);
    EXPECT_NE(readText(other).find("Mine"), std::string::npos);
    EXPECT_EQ(editing.menu.getCurrentScenePath(), other);

    // Its own file and a new name are saved at once.
    editing.menu.chooseSavePath(&editing.scene, editing.selection, other);
    EXPECT_TRUE(editing.menu.getReplacePath().empty());
    editing.menu.chooseSavePath(&editing.scene, editing.selection, config.root / "fresh");
    EXPECT_TRUE(editing.menu.getReplacePath().empty());
    EXPECT_TRUE(fs::exists(config.root / "fresh.scene"));
}

// ---------------------------------------------------------------------------
// 3D_E-1460: a failed update after "Don't Save"
// ---------------------------------------------------------------------------

TEST(UnsavedBeforeUpdate, DontSaveStaysDirtyUntilTheExit_1460)
{
    const ScopedConfig config;
    Editing editing;
    editing.menu.markDirty();
    bool ran = false;
    editing.menu.runAfterUnsavedCheck([&ran]() { ran = true; });  // the update then fails
    editing.menu.discardUnsavedChanges(&editing.scene, editing.selection);

    EXPECT_TRUE(ran);
    EXPECT_TRUE(editing.menu.isDirty());

    // An update that installs quits without asking a second time.
    editing.menu.quitForUpdate();
    EXPECT_TRUE(editing.menu.shouldQuit());
}

// ---------------------------------------------------------------------------
// 3D_E-1461: a scene knows its file
// ---------------------------------------------------------------------------

TEST(SceneSourcePath, FollowsSaveAsAndNew_1461)
{
    const ScopedConfig config;
    Editing editing;
    editing.scene.setSourcePath("old.scene");

    editing.menu.saveSceneTo(&editing.scene, editing.selection, config.root / "copy");
    EXPECT_EQ(editing.scene.getSourcePath(), (config.root / "copy.scene").string());

    editing.menu.newScene(&editing.scene, editing.selection);
    EXPECT_EQ(editing.scene.getSourcePath(), "");
}

TEST(SceneSourcePath, IsTheRealFileAfterARecovery_1461)
{
    const ScopedConfig config;
    writeScene(config.autoSave(), "Recovered");
    const fs::path original = config.root / "garden.scene";
    writeText(config.root / "vestige" / "autosave.path", original.string());
    Editing editing;

    editing.menu.recoverAutoSave(&editing.scene, editing.selection);

    ASSERT_NE(editing.scene.findEntity("Recovered"), nullptr);
    EXPECT_EQ(editing.scene.getSourcePath(), original.string());
}

// ---------------------------------------------------------------------------
// 3D_E-1462: the Play copy is of the finished meadow
// ---------------------------------------------------------------------------

// Engine::initialize needs a window and the whole asset tree, so the order is
// read from its source.
TEST(PlayFromStart, SceneIsCopiedAfterTheMeadowIsFinished_1462)
{
    const std::string source = readText(
        fs::path(VESTIGE_ROOT_CMAKELISTS).parent_path() / "engine" / "core" / "engine.cpp");
    const size_t begin = source.find("bool Engine::initialize");
    const size_t end = source.find("void Engine::addDefaultInputActions");
    ASSERT_NE(begin, std::string::npos);
    ASSERT_NE(end, std::string::npos);
    const std::string body = source.substr(begin, end - begin);

    const size_t finished = body.find("finalizeMeadowTerrain();");
    const size_t copied = body.find("captureIfPlaying();");
    ASSERT_NE(finished, std::string::npos);
    ASSERT_NE(copied, std::string::npos);
    EXPECT_GT(copied, finished);
}

// ---------------------------------------------------------------------------
// 3D_E-1457: a damaged prefab or material preset is refused
// ---------------------------------------------------------------------------

// 3D_E-1089: one wrongly typed field does not cost the user the prefab.
TEST(DamagedFile, PrefabWithAWrongTypeLoadsWithoutThatField_1089)
{
    const ScopedConfig config;
    const fs::path file = config.root / "typo.json";
    writeText(file, R"({"name":7,"root":{"name":"Top","visible":"no",
                        "children":[{"name":5},{"name":"Second"}]}})");
    Scene scene("Working");
    ResourceManager resources;
    PrefabSystem prefabs;
    Logger::clearEntries();

    Entity* loaded = nullptr;
    int replacedValues = 0;
    EXPECT_NO_THROW(loaded = prefabs.loadPrefab(file.string(), scene, resources, &replacedValues));

    ASSERT_NE(loaded, nullptr);
    EXPECT_EQ(replacedValues, 3) << "the prefab's own name, \"visible\" and a child's name";
    EXPECT_TRUE(loaded->isVisible());
    ASSERT_EQ(loaded->getChildren().size(), 2u);
    EXPECT_EQ(loaded->getChildren()[0]->getName(), "Entity");
    EXPECT_EQ(loaded->getChildren()[1]->getName(), "Second");
    const auto entries = Logger::getEntries();
    for (const char* field : {"\"visible\"", "\"name\""})
    {
        EXPECT_TRUE(std::any_of(entries.begin(), entries.end(), [field](const LogEntry& entry)
        {
            return entry.level == LogLevel::Warning
                && entry.message.find(field) != std::string::npos;
        })) << "no warning names " << field;
    }
}

TEST(DamagedFile, PrefabThatCannotBeReadLeavesTheSceneAlone_1457)
{
    EntitySerializer::ensureBuiltinsRegistered();
    ComponentSerializerRegistry::instance().registerEntry({
        "Test1457Throws",
        [](const Entity&, const ResourceManager&) { return json(); },
        [](const json&, Entity&, ResourceManager&) { throw std::runtime_error("unreadable"); }});
    const ScopedConfig config;
    const fs::path file = config.root / "bad.json";
    writeText(file, R"({"name":"Bad","root":{"name":"Top",
                        "children":[{"name":"Child","components":{"Test1457Throws":{}}}]}})");
    Scene scene("Working");
    scene.createEntity("Keep");
    ResourceManager resources;
    PrefabSystem prefabs;

    Entity* loaded = nullptr;
    EXPECT_NO_THROW(loaded = prefabs.loadPrefab(file.string(), scene, resources));

    EXPECT_EQ(loaded, nullptr);
    EXPECT_EQ(scene.getRoot()->getChildren().size(), 1u);
    EXPECT_EQ(scene.findEntity("Top"), nullptr);
}

TEST(DamagedFile, PrefabWithANumberTooLargeIsRefused_1535)
{
    const ScopedConfig config;
    const fs::path file = config.root / "huge.json";
    writeText(file, R"({"name":"Huge","root":{"name":"Top","position":[1e999,0,0]}})");
    Scene scene("Working");
    ResourceManager resources;
    PrefabSystem prefabs;

    Entity* loaded = nullptr;
    EXPECT_NO_THROW(loaded = prefabs.loadPrefab(file.string(), scene, resources));

    EXPECT_EQ(loaded, nullptr);
    EXPECT_TRUE(scene.getRoot()->getChildren().empty());
}

// A name can come from a file whose name is in an old 8-bit code page. JSON
// holds only UTF-8, so the bad bytes are replaced and the save goes on.
constexpr const char* NOT_UTF8 = "caf\xE9";

TEST(DamagedName, PrefabSaves_1535)
{
    const ScopedConfig config;
    Scene scene("Working");
    Entity* entity = scene.createEntity(NOT_UTF8);
    ResourceManager resources;
    PrefabSystem prefabs;

    bool saved = false;
    EXPECT_NO_THROW(saved = prefabs.savePrefab(*entity, "Cafe", resources,
                                               config.root.string()));

    EXPECT_TRUE(saved);
    EXPECT_NE(prefabs.loadPrefab((config.root / "prefabs" / "Cafe.json").string(), scene,
                                 resources), nullptr);
}

TEST(DamagedName, MaterialPresetSaves_1535)
{
    const ScopedConfig config;
    ResourceManager resources;
    Material material;
    material.name = NOT_UTF8;

    bool saved = false;
    EXPECT_NO_THROW(saved = MaterialLibrary::saveMaterial("cafe", material, resources,
                                                          config.root.string()));

    EXPECT_TRUE(saved);
    EXPECT_TRUE(MaterialLibrary::loadMaterial("cafe", material, resources,
                                              config.root.string()));
}

#ifndef _WIN32  // Windows has no file name that is not text
TEST(DamagedName, RecentFilesKeepTheOtherScenes_1535)
{
    const ScopedConfig config;
    const fs::path plain = config.root / "plain.scene";
    writeText(plain, "x");
    writeText(config.root / NOT_UTF8, "x");

    RecentFiles recent;
    recent.addPath(plain);
    EXPECT_NO_THROW(recent.addPath(config.root / NOT_UTF8));

    RecentFiles reloaded;
    reloaded.load();
    ASSERT_EQ(reloaded.getPaths().size(), 1u);
    EXPECT_EQ(reloaded.getPaths()[0], plain);
}
#endif

TEST(DamagedFile, PresetWithAWrongTypeLoadsWithoutThatField_1089)
{
    const ScopedConfig config;
    writeText(config.root / "materials" / "bad.json",
              R"({"type":"PBR","albedo":[0.9,0.9,0.9],"metallic":"x"})");
    ResourceManager resources;
    Material material;
    material.setMetallic(0.7f);

    int replacedValues = 0;
    EXPECT_TRUE(MaterialLibrary::loadMaterial("bad", material, resources, config.root.string(),
                                              &replacedValues));

    EXPECT_EQ(replacedValues, 1);
    EXPECT_EQ(material.getAlbedo(), glm::vec3(0.9f));
    EXPECT_FLOAT_EQ(material.getMetallic(), 0.0f);
}

TEST(DamagedFile, PresetThatHoldsNoMaterialLeavesTheMaterialAlone_1457)
{
    const ScopedConfig config;
    writeText(config.root / "materials" / "list.json", "[]");
    ResourceManager resources;
    Material material;
    material.setAlbedo(glm::vec3(0.1f, 0.2f, 0.3f));

    EXPECT_FALSE(MaterialLibrary::loadMaterial("list", material, resources, config.root.string()));

    EXPECT_EQ(material.getAlbedo(), glm::vec3(0.1f, 0.2f, 0.3f));
}

TEST(DamagedFile, UnreadableMaterialsFolderListsNoPresets_1141)
{
    const ScopedConfig config;
    writeText(config.root / "materials", "a file where the folder should be");

    std::vector<std::string> presets = {"stale"};
    EXPECT_NO_THROW(presets = MaterialLibrary::listPresets(config.root.string()));
    EXPECT_TRUE(presets.empty());
}

TEST(DamagedFile, UntexturedPresetClearsTheTextures_1457)
{
    const ScopedConfig config;
    writeText(config.root / "materials" / "plain.json", R"({"type":"PBR"})");
    ResourceManager resources;
    Material material;
    material.setDiffuseTexture(std::make_shared<Texture>());
    material.setNormalMap(std::make_shared<Texture>());

    ASSERT_TRUE(MaterialLibrary::loadMaterial("plain", material, resources,
                                              config.root.string()));

    EXPECT_EQ(material.getDiffuseTexture(), nullptr);
    EXPECT_EQ(material.getNormalMap(), nullptr);
}

// ---------------------------------------------------------------------------
// 3D_E-1459: negative and huge emitter sizes
// ---------------------------------------------------------------------------

TEST(ParticleShapeSizes, AreKeptInRangeOnLoad_1459)
{
    ResourceManager resources;
    for (const char* shape : {"sphere", "cone", "box"})
    {
        json emitter = {{"shape", shape},
                        {"shapeRadius", -3.0},
                        {"shapeConeAngle", 1e30},
                        {"shapeBoxSize", {-2.0, 1e38, 1.0}},
                        {"emissionRate", 100.0},
                        {"maxParticles", 50}};
        const json entityJson = {{"name", "Emitter"},
                                 {"components", {{"ParticleEmitter", emitter}}}};
        Scene scene("Loaded");
        Entity* entity = EntitySerializer::deserializeEntity(entityJson, scene, resources);
        ASSERT_NE(entity, nullptr);
        auto* comp = entity->getComponent<ParticleEmitterComponent>();
        ASSERT_NE(comp, nullptr);

        const ParticleEmitterConfig& cfg = comp->getConfig();
        EXPECT_EQ(cfg.shapeRadius, 0.0f);
        EXPECT_EQ(cfg.shapeConeAngle, 180.0f);
        EXPECT_EQ(cfg.shapeBoxSize,
                  glm::vec3(0.0f, ParticleEmitterConfig::MAX_SHAPE_SIZE, 1.0f));

        entity->update(0.1f);
        const ParticleData& data = comp->getData();
        ASSERT_GT(data.count, 0) << shape;
        for (int i = 0; i < data.count; ++i)
        {
            const size_t u = static_cast<size_t>(i);
            for (int axis = 0; axis < 3; ++axis)
            {
                EXPECT_TRUE(std::isfinite(data.positions[u][axis])) << shape;
                EXPECT_TRUE(std::isfinite(data.velocities[u][axis])) << shape;
            }
        }
    }
}

// ---------------------------------------------------------------------------
// 3D_E-1472 and 3D_E-1475 (textures and terrain need a GL context)
// ---------------------------------------------------------------------------

namespace
{

class UnsavedWorkGlTest : public GLTestFixture {};

MusicSceneSettings ambientMusic()
{
    MusicSceneSettings music;
    MusicLayerEntry entry;
    entry.layer = MusicLayer::Ambient;
    entry.clipPath = "audio/test_ambient.ogg";
    music.layers.push_back(entry);
    return music;
}

/// Saves to @a path a scene with a terrain (one raised point) and music.
void writeLandscape(const fs::path& path)
{
    Scene scene("Landscape");
    ResourceManager resources;
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(TerrainConfig{}));
    terrain.setRawHeight(4, 4, 0.75f);
    const MusicSceneSettings music = ambientMusic();
    ASSERT_TRUE(SceneSerializer::saveScene(scene, path, resources, nullptr, &terrain,
                                           &music).success);
}

void expectLandscape(const fs::path& path)
{
    Scene scene("Check");
    ResourceManager resources;
    Terrain terrain;
    MusicSceneSettings music;
    ASSERT_TRUE(SceneSerializer::loadScene(scene, path, resources, nullptr, &terrain,
                                           &music).success);
    ASSERT_TRUE(terrain.isInitialized());
    EXPECT_FLOAT_EQ(terrain.getRawHeight(4, 4), 0.75f);
    ASSERT_EQ(music.layers.size(), 1u);
    EXPECT_EQ(music.layers[0].clipPath, "audio/test_ambient.ogg");
}

}  // namespace

// The command line's route: Engine::initialize loads the file, tells the File
// menu, then the terrain system starts.
TEST_F(UnsavedWorkGlTest, StartupSceneKeepsItsTerrainAndMusic_1475)
{
    const ScopedConfig config;
    const fs::path path = config.root / "land.scene";
    writeLandscape(path);
    Editing editing;
    TerrainSystem system;
    editing.menu.setTerrain(&system.getTerrain());

    MusicSceneSettings music;
    ASSERT_TRUE(SceneSerializer::loadScene(editing.scene, path, editing.resources, nullptr,
                                           &system.getTerrain(), &music).success);
    editing.menu.sceneOpened(editing.scene, path, music);
    system.keepLoadedField();
    system.buildStartupField();

    EXPECT_EQ(editing.menu.getCurrentScenePath(), path);
    editing.menu.saveScene(&editing.scene);
    expectLandscape(path);
}

TEST_F(UnsavedWorkGlTest, OpenedSceneKeepsItsTerrainAndMusic_1475)
{
    const ScopedConfig config;
    const fs::path path = config.root / "land.scene";
    writeLandscape(path);
    Editing editing;
    Terrain terrain;
    editing.menu.setTerrain(&terrain);

    editing.menu.openSceneFile(&editing.scene, editing.selection, path);
    editing.menu.saveScene(&editing.scene);

    expectLandscape(path);
}

TEST_F(UnsavedWorkGlTest, StartupSceneWithoutTerrainHasNone_1475)
{
    const ScopedConfig config;
    const fs::path path = config.root / "bare.scene";
    writeScene(path, "Only");
    Scene scene("Start");
    ResourceManager resources;
    TerrainSystem system;
    ASSERT_TRUE(SceneSerializer::loadScene(scene, path, resources, nullptr,
                                           &system.getTerrain()).success);
    system.keepLoadedField();
    system.buildStartupField();
    EXPECT_FALSE(system.getTerrain().isInitialized());
}

TEST_F(UnsavedWorkGlTest, MissingModelAndTextureAreCounted_1472)
{
    const ScopedConfig config;
    const fs::path path = config.root / "moved.scene";
    json scene;
    scene["vestige_scene"] = {{"format_version", SceneSerializer::CURRENT_FORMAT_VERSION},
                              {"name", "Moved"}};
    const json renderer = {{"mesh", "no_such_folder/model.obj"},
                           {"material", {{"diffuseTexture", "no_such_folder/wood.png"}}}};
    scene["entities"] = json::array(
        {{{"name", "Crate"}, {"components", {{"MeshRenderer", renderer}}}}});
    writeText(path, scene.dump());
    Scene loaded("Loaded");
    ResourceManager resources;

    const SceneSerializerResult result = SceneSerializer::loadScene(loaded, path, resources);

    ASSERT_TRUE(result.success) << result.errorMessage;
    EXPECT_EQ(result.missingAssetCount, 2);
    EXPECT_NE(FileMenu::describeLoadProblem(path, result).find("2 models or textures"),
              std::string::npos);
}

// ---------------------------------------------------------------------------
// 3D_E-1478: a failed autosave keeps its landscape
// ---------------------------------------------------------------------------

TEST_F(UnsavedWorkGlTest, KeptAutosaveStillLoadsItsTerrain_1478)
{
    const ScopedConfig config;
    const fs::path path = config.root / "autosave.scene";
    ResourceManager resources;
    Scene scene("Crashed");
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(TerrainConfig{}));
    terrain.setRawHeight(4, 4, 0.75f);
    ASSERT_TRUE(FileMenu::writeAutoSave(scene, path, resources, nullptr, &terrain,
                                        nullptr).success);

    const fs::path kept = FileMenu::keepAutoSaveCopy(path);
    ASSERT_FALSE(kept.empty());
    // The next autosave and the delete after it must not reach the kept files.
    terrain.setRawHeight(4, 4, 0.25f);
    ASSERT_TRUE(FileMenu::writeAutoSave(scene, path, resources, nullptr, &terrain,
                                        nullptr).success);
    FileMenu::removeAutoSaveFiles(path);

    Scene loaded("Kept");
    Terrain restored;
    ASSERT_TRUE(SceneSerializer::loadScene(loaded, kept, resources, nullptr,
                                           &restored).success);
    ASSERT_TRUE(restored.isInitialized());
    EXPECT_FLOAT_EQ(restored.getRawHeight(4, 4), 0.75f);
}

// ---------------------------------------------------------------------------
// 3D_E-1476: the pause menu stops the world
// ---------------------------------------------------------------------------

TEST(PausedWorld, BodiesAndEntitiesStopAndGoOn_1476)
{
    PhysicsWorld physics;
    ASSERT_TRUE(physics.initialize());
    const JPH::BodyID ball =
        physics.createDynamicBody(new JPH::SphereShape(0.25f), glm::vec3(0, 10, 0));
    Scene scene("World");
    auto* emitter =
        scene.createEntity("Smoke")->addComponent<ParticleEmitterComponent>();
    emitter->getConfig().emissionRate = 100.0f;
    WorldClock clock;
    const float frame = 1.0f / 60.0f;
    const auto run = [&](GameScreen shown)
    {
        for (int i = 0; i < 30; ++i)
        {
            const float worldDelta = clock.tick(frame, shown, physics);
            scene.update(worldDelta);
            physics.update(worldDelta);
        }
    };

    run(GameScreen::Paused);
    EXPECT_FLOAT_EQ(physics.getBodyPosition(ball).y, 10.0f);
    EXPECT_EQ(emitter->getData().count, 0);

    run(GameScreen::Playing);
    EXPECT_LT(physics.getBodyPosition(ball).y, 10.0f);
    EXPECT_GT(emitter->getData().count, 0);
    physics.shutdown();
}

TEST(PausedWorld, ResumingLeavesAnEditorPausePaused_1476)
{
    PhysicsWorld physics;
    WorldClock clock;
    physics.setPaused(true);  // Edit mode

    clock.tick(0.1f, GameScreen::Paused, physics);
    clock.tick(0.1f, GameScreen::Playing, physics);
    EXPECT_TRUE(physics.isPaused());

    clock.tick(0.1f, GameScreen::Paused, physics);
    physics.setPaused(false);  // Play pressed behind the menu
    EXPECT_TRUE(physics.isPaused());

    // No game screens (the editor): nothing is suspended.
    EXPECT_FLOAT_EQ(clock.tick(0.1f, GameScreen::None, physics), 0.1f);
    EXPECT_FALSE(physics.isPaused());
}

namespace
{

/// Records the time step the registry hands it.
class TimedSystem : public ISystem
{
public:
    const std::string& getSystemName() const override { return m_name; }
    bool initialize(Engine&) override { return true; }
    void shutdown() override {}
    void update(float deltaTime) override { last = deltaTime; }

    float last = -1.0f;

private:
    std::string m_name = "Timed";
};

class RealTimeSystem : public TimedSystem
{
public:
    bool runsInRealTime() const override { return true; }
};

}  // namespace

TEST(PausedWorld, OnlyRealTimeSystemsGetTheFrameTime_1476)
{
    SystemRegistry registry;
    auto* world = registry.registerSystem<TimedSystem>();
    auto* menu = registry.registerSystem<RealTimeSystem>();
    world->setActive(true);
    menu->setActive(true);

    registry.updateAll(0.0f, 0.5f);

    EXPECT_EQ(world->last, 0.0f);
    EXPECT_EQ(menu->last, 0.5f);
    EXPECT_TRUE(UISystem().runsInRealTime());
    EXPECT_TRUE(AudioSystem().runsInRealTime());
}

// ---------------------------------------------------------------------------
// 3D_E-1477: a text box or popup keeps its keys
// ---------------------------------------------------------------------------

TEST(ViewKeys, ATextFieldOrPopupKeepsThem_1477)
{
    const ScopedImGui imgui;
    char name[16] = "";
    const auto frame = [&](bool focusText, bool openPopup)
    {
        ImGui::NewFrame();
        ImGui::Begin("Hierarchy");
        if (openPopup)
        {
            ImGui::OpenPopup("menu");
        }
        if (ImGui::BeginPopup("menu"))
        {
            ImGui::TextUnformatted("item");
            ImGui::EndPopup();
        }
        if (focusText)
        {
            ImGui::SetKeyboardFocusHere();
        }
        ImGui::InputText("name", name, sizeof(name));
        ImGui::End();
        ImGui::Render();
    };

    frame(false, false);
    frame(false, false);
    EXPECT_FALSE(imguiTakesViewKey(GLFW_KEY_ESCAPE)) << "nothing has it: it toggles Play";
    EXPECT_FALSE(imguiTakesViewKey(GLFW_KEY_F));

    for (int i = 0; i < 4; ++i)
    {
        frame(i == 0, false);
    }
    for (const int key : {GLFW_KEY_ESCAPE, GLFW_KEY_F, GLFW_KEY_KP_1, GLFW_KEY_KP_3,
                          GLFW_KEY_KP_7})
    {
        EXPECT_TRUE(imguiTakesViewKey(key)) << key;
    }
    EXPECT_FALSE(imguiTakesViewKey(GLFW_KEY_F3));

    ImGui::ClearActiveID();
    frame(false, true);
    frame(false, false);
    EXPECT_TRUE(imguiTakesViewKey(GLFW_KEY_ESCAPE)) << "Escape closes the popup first";
}

// ---------------------------------------------------------------------------
// 3D_E-1795: no button of a file dialog lies over another, at normal text or
// at twice that size
// ---------------------------------------------------------------------------

namespace
{

class FileDialogs : public ::testing::TestWithParam<float>
{
protected:
    ScopedConfig config;
};

}  // namespace

INSTANTIATE_TEST_SUITE_P(TextSizes, FileDialogs, ::testing::Values(1.0f, 2.0f),
                         [](const auto& info) { return info.param > 1.5f ? "Large" : "Normal"; });

TEST_P(FileDialogs, CancelKeepsTheProgramTheSceneAndTheAutosave_1795)
{
    Editing editing;
    editing.menu.setCurrentScenePath(config.root / "garden.scene");
    editing.scene.createEntity("Unsaved");
    editing.menu.markDirty();
    writeText(config.autoSave(), OFFERED);
    Vestige::Test::DialogDriver driver(GetParam(), [&]()
    { editing.menu.drawDialogs(&editing.scene, editing.selection); });

    editing.menu.requestQuit();
    driver.expectButtonsShown("Unsaved Changes", {"Don't Save", "Cancel", "Save", "Save As..."});
    driver.click("Unsaved Changes", "Cancel");
    EXPECT_FALSE(editing.menu.shouldQuit()) << "Cancel quit the editor";
    EXPECT_TRUE(editing.menu.isDirty());
    EXPECT_NE(editing.scene.findEntity("Unsaved"), nullptr);
    EXPECT_EQ(readText(config.autoSave()), OFFERED) << "Cancel removed the autosave";

    // The box really closed, and Don't Save still does what it says.
    editing.menu.requestQuit();
    driver.click("Unsaved Changes", "Don't Save");
    EXPECT_TRUE(editing.menu.shouldQuit());
}

// The window's X while Save As is open asks about the unsaved work once Save As
// is closed, and that question must still lead to the quit.
TEST_P(FileDialogs, ClosingTheWindowDuringSaveAsStillAsks_1795)
{
    Editing editing;
    editing.menu.markDirty();
    Vestige::Test::DialogDriver driver(GetParam(), [&]()
    { editing.menu.drawDialogs(&editing.scene, editing.selection); });
    editing.menu.saveScene(&editing.scene);  // it has no file, so Save As opens
    driver.frames(3);
    const ImGuiWindow* browser = ImGui::GetTopMostPopupModal();
    ASSERT_NE(browser, nullptr);
    editing.menu.requestQuit();
    driver.click(browser->Name, "cancel");
    driver.click("Unsaved Changes", "Don't Save");
    EXPECT_TRUE(editing.menu.shouldQuit()) << "Don't Save did nothing";
}

// Cancel is marked as the selected button from the start, also in a box that
// the mouse opened. Enter presses it, and so does Escape.
TEST_P(FileDialogs, KeysNeverLoseWorkOrAFile_1795)
{
    const fs::path garden = config.root / "garden.scene";
    writeScene(garden, "Old");
    Editing editing;
    writeText(config.autoSave(), OFFERED);  // now, or it would be offered for recovery
    Vestige::Test::DialogDriver driver(GetParam(), [&]()
    {
        ImGui::SetNextWindowSize(ImVec2(700.0f, 700.0f));
        ImGui::Begin("File menu");
        editing.menu.drawMenuItems(&editing.scene, editing.selection);
        ImGui::End();
        editing.menu.drawDialogs(&editing.scene, editing.selection);
    });
    const auto expectCancelMarked = [&driver](const char* box)
    {
        driver.frames(4);
        const ImGuiContext& g = *ImGui::GetCurrentContext();
        ImGuiWindow* window = ImGui::FindWindowByName(box);
        ASSERT_NE(window, nullptr);
        EXPECT_EQ(g.NavId, window->GetID("Cancel")) << box;
        EXPECT_TRUE(g.NavCursorVisible) << box << ": no button is marked";
    };

    editing.scene.createEntity("Unsaved");
    editing.menu.markDirty();
    for (const ImGuiKey key : {ImGuiKey_Enter, ImGuiKey_Escape})
    {
        SCOPED_TRACE(ImGui::GetKeyName(key));
        const auto press = [&]()
        {
            ImGui::GetIO().AddKeyEvent(key, true);
            driver.frames(2);
            ImGui::GetIO().AddKeyEvent(key, false);
            driver.frames(2);
        };

        driver.click("File menu", "New Scene");
        expectCancelMarked("Unsaved Changes");
        press();
        EXPECT_NE(editing.scene.findEntity("Unsaved"), nullptr) << "the scene is gone";
        EXPECT_TRUE(editing.menu.isDirty());
        EXPECT_EQ(readText(config.autoSave()), OFFERED) << "the autosave is gone";
        ASSERT_EQ(ImGui::GetTopMostPopupModal(), nullptr) << "the key pressed no button";

        editing.menu.chooseSavePath(&editing.scene, editing.selection, garden);
        expectCancelMarked("Replace Scene");
        press();
        EXPECT_EQ(readText(garden).find("Unsaved"), std::string::npos) << "the file was replaced";
        ASSERT_EQ(ImGui::GetTopMostPopupModal(), nullptr) << "the key pressed no button";
    }
}

// Escape closes Open and Save As as their cancel button does; while a name is
// being typed it only ends the typing.
TEST_P(FileDialogs, EscapeClosesOpenAndSaveAs_1821)
{
    Editing editing;
    Vestige::Test::DialogDriver driver(GetParam(), [&]()
    {
        ImGui::SetNextWindowSize(ImVec2(700.0f, 700.0f));
        ImGui::Begin("File menu");
        editing.menu.drawMenuItems(&editing.scene, editing.selection);
        ImGui::End();
        editing.menu.drawDialogs(&editing.scene, editing.selection);
    });
    const auto pressEscape = [&driver]()
    {
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, true);
        driver.frames(2);
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, false);
        driver.frames(3);
    };

    driver.click("File menu", "Open Scene...");
    driver.frames(3);
    ASSERT_NE(ImGui::GetTopMostPopupModal(), nullptr);
    pressEscape();
    EXPECT_EQ(ImGui::GetTopMostPopupModal(), nullptr) << "Open stayed";

    editing.menu.markDirty();
    editing.menu.requestQuit();
    driver.click("Unsaved Changes", "Save As...");
    driver.frames(3);
    ImGuiWindow* browser = ImGui::GetTopMostPopupModal();
    ASSERT_NE(browser, nullptr);
    ASSERT_STRNE(browser->Name, "Unsaved Changes");
    for (int i = 0; i < 20 && !ImGui::GetIO().WantTextInput; ++i)  // Tab to the name field
    {
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Tab, true);
        driver.frames(2);
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Tab, false);
        driver.frames(2);
    }
    ASSERT_TRUE(ImGui::GetIO().WantTextInput) << "no name field to type in";
    pressEscape();
    EXPECT_NE(ImGui::GetTopMostPopupModal(), nullptr) << "the box closed with the typing";
    pressEscape();
    EXPECT_EQ(ImGui::GetTopMostPopupModal(), nullptr) << "Save As stayed";
    EXPECT_FALSE(editing.menu.shouldQuit());

    // The quit was given up with Save As, so the next one asks again.
    editing.menu.requestQuit();
    driver.click("Unsaved Changes", "Don't Save");
    EXPECT_TRUE(editing.menu.shouldQuit());
}

// What lies on top of the browser goes first: the New Folder box and the list
// of file types.
TEST_P(FileDialogs, EscapeInAListOrTheNewFolderBoxKeepsSaveAs_1821)
{
    Editing editing;
    Vestige::Test::DialogDriver driver(GetParam(), [&]()
    { editing.menu.drawDialogs(&editing.scene, editing.selection); });
    const auto pressEscape = [&driver]()
    {
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, true);
        driver.frames(2);
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Escape, false);
        driver.frames(3);
    };
    const auto isListOrBoxOpen = []()
    {
        const auto& popups = ImGui::GetCurrentContext()->OpenPopupStack;
        return !popups.empty() && popups.back().Window != nullptr
            && (popups.back().Window->Flags & ImGuiWindowFlags_Modal) == 0;
    };
    editing.menu.saveScene(&editing.scene);  // it has no file, so Save As opens
    driver.frames(3);
    ASSERT_NE(ImGui::GetTopMostPopupModal(), nullptr);
    const std::string browser = ImGui::GetTopMostPopupModal()->Name;

    for (const char* opener : {"+", "##type_filters"})
    {
        SCOPED_TRACE(opener);
        driver.click(browser.c_str(), opener);
        driver.frames(3);
        ASSERT_TRUE(isListOrBoxOpen());
        pressEscape();
        ASSERT_FALSE(isListOrBoxOpen()) << "Escape did not close what is on top";
        ASSERT_NE(ImGui::GetTopMostPopupModal(), nullptr) << "Save As closed with it";
    }

    // Typing a folder's name: the first Escape ends that, the second the box.
    driver.click(browser.c_str(), "+");
    driver.frames(3);
    ASSERT_TRUE(isListOrBoxOpen());
    ImGui::ActivateItemByID(ImGui::GetCurrentContext()->OpenPopupStack.back().Window->GetID("name"));
    driver.frames(3);
    ASSERT_TRUE(ImGui::GetIO().WantTextInput);
    pressEscape();
    EXPECT_TRUE(isListOrBoxOpen()) << "the box closed with the typing";
    pressEscape();
    EXPECT_FALSE(isListOrBoxOpen());
    ASSERT_NE(ImGui::GetTopMostPopupModal(), nullptr) << "Save As closed with the box";
    pressEscape();
    EXPECT_EQ(ImGui::GetTopMostPopupModal(), nullptr) << "Save As stayed";
}

TEST_P(FileDialogs, SceneProblemWrapsInAVeryNarrowWindow_1821)
{
    Editing editing;
    Vestige::Test::DialogDriver driver(GetParam(), [&]()
    { editing.menu.drawDialogs(&editing.scene, editing.selection); });
    ImGui::GetIO().DisplaySize = ImVec2(300.0f, 900.0f);
    SceneSerializerResult failed;
    for (int i = 0; i < 100; ++i)
    {
        failed.errorMessage += "to ";
    }
    editing.menu.reportLoad("broken.scene", failed);
    driver.frames(5);
    const ImGuiWindow* box = ImGui::FindWindowByName("Scene Problem");
    ASSERT_NE(box, nullptr);
    EXPECT_LE(box->ContentSize.x, box->SizeFull.x - box->WindowPadding.x * 2.0f)
        << "the text runs past the edge of the box";
}

// Save and Save As come last, so a narrow window would hide them first.
TEST_P(FileDialogs, ButtonsShowInANarrowWindow_1795)
{
    Editing editing;
    editing.menu.setCurrentScenePath(config.root / "garden.scene");
    editing.menu.markDirty();
    Vestige::Test::DialogDriver driver(GetParam(), [&]()
    { editing.menu.drawDialogs(&editing.scene, editing.selection); });
    ImGui::GetIO().DisplaySize = ImVec2(480.0f, 700.0f);
    editing.menu.requestQuit();
    driver.expectButtonsShown("Unsaved Changes", {"Don't Save", "Cancel", "Save", "Save As..."});
}

TEST_P(FileDialogs, ReplaceAndRecoverShowInANarrowWindow_1795)
{
    writeScene(config.root / "other.scene", "Other");
    for (const bool isRecovery : {false, true})
    {
        if (isRecovery)
        {
            writeText(config.autoSave(), OFFERED);
        }
        Editing editing;
        Vestige::Test::DialogDriver driver(GetParam(), [&]()
        { editing.menu.drawDialogs(&editing.scene, editing.selection); });
        ImGui::GetIO().DisplaySize = ImVec2(250.0f, 900.0f);
        if (isRecovery)
        {
            driver.expectButtonsShown("Recover Auto-Save", {"Recover", "Discard"});
        }
        else
        {
            editing.menu.chooseSavePath(&editing.scene, editing.selection,
                                        config.root / "other.scene");
            driver.expectButtonsShown("Replace Scene", {"Replace", "Cancel"});
        }
    }
}

TEST_P(FileDialogs, RecoverHasRoomToSayWhichIsOlder_1536)
{
    const fs::path other = config.root / "other.scene";
    writeScene(other, "Other");
    fs::copy_file(other, config.autoSave());
    fs::last_write_time(config.autoSave(), fs::last_write_time(other) - std::chrono::hours(1));
    writeText(config.root / "vestige" / "autosave.path", other.string());
    Editing editing;
    ASSERT_NE(editing.menu.getRecoveryText().find("OLDER"), std::string::npos);
    Vestige::Test::DialogDriver driver(GetParam(), [&]()
    { editing.menu.drawDialogs(&editing.scene, editing.selection); });
    driver.expectButtonsShown("Recover Auto-Save", {"Recover", "Discard"});
}

TEST_P(FileDialogs, ButtonsOfAnUntitledScene_1795)
{
    Editing editing;
    editing.menu.markDirty();
    Vestige::Test::DialogDriver driver(GetParam(), [&]()
    { editing.menu.drawDialogs(&editing.scene, editing.selection); });
    editing.menu.requestQuit();
    driver.expectButtonsShown("Unsaved Changes", {"Don't Save", "Cancel", "Save As..."});
}

TEST_P(FileDialogs, ButtonsOfReplaceRecoverAndSceneProblem_1795)
{
    writeScene(config.root / "other.scene", "Other");
    {
        Editing editing;
        Vestige::Test::DialogDriver driver(GetParam(), [&]()
        { editing.menu.drawDialogs(&editing.scene, editing.selection); });
        editing.menu.chooseSavePath(&editing.scene, editing.selection, config.root / "other.scene");
        driver.expectButtonsShown("Replace Scene", {"Replace", "Cancel"});
        driver.click("Replace Scene", "Cancel");
        SceneSerializerResult failed;
        failed.errorMessage = "broken";
        editing.menu.reportLoad("broken.scene", failed);
        driver.expectButtonsShown("Scene Problem", {"OK"});
        driver.click("Scene Problem", "OK");
        SceneSerializerResult damaged;
        damaged.success = true;
        damaged.warningCount = 12;
        damaged.missingAssetCount = 12;
        editing.menu.reportLoad("damaged.scene", damaged);
        driver.expectButtonsShown("Scene Problem", {"OK"});
    }
    writeText(config.autoSave(), OFFERED);
    Editing editing;
    Vestige::Test::DialogDriver driver(GetParam(), [&]()
    { editing.menu.drawDialogs(&editing.scene, editing.selection); });
    driver.expectButtonsShown("Recover Auto-Save", {"Recover", "Discard"});
}

// Each button, clicked in the middle of where it is drawn, does what it says.
TEST_P(FileDialogs, EachButtonDoesWhatItsLabelSays_1795)
{
    const fs::path garden = config.root / "garden.scene";
    writeScene(garden, "Old");
    {
        Editing editing;
        Vestige::Test::DialogDriver driver(GetParam(), [&]()
        { editing.menu.drawDialogs(&editing.scene, editing.selection); });
        editing.menu.setCurrentScenePath(garden);
        editing.scene.createEntity("New");

        editing.menu.markDirty();
        editing.menu.requestQuit();
        driver.click("Unsaved Changes", "Save");
        EXPECT_TRUE(editing.menu.shouldQuit()) << "Save goes on to quit";
        EXPECT_FALSE(editing.menu.isDirty());
        EXPECT_NE(readText(garden).find("\"New\""), std::string::npos) << "Save did not save";
    }
    {
        Editing editing;
        Vestige::Test::DialogDriver driver(GetParam(), [&]()
        { editing.menu.drawDialogs(&editing.scene, editing.selection); });
        editing.menu.setCurrentScenePath(garden);
        editing.menu.markDirty();
        editing.menu.requestQuit();
        driver.click("Unsaved Changes", "Save As...");
        driver.frames(2);
        const ImGuiWindow* open = ImGui::GetTopMostPopupModal();
        ASSERT_NE(open, nullptr) << "Save As opened nothing";
        EXPECT_NE(std::string(open->Name).find("Save Scene As"), std::string::npos) << open->Name;
        EXPECT_FALSE(editing.menu.shouldQuit());
        EXPECT_TRUE(editing.menu.isDirty());
    }
    {
        Editing editing;
        Vestige::Test::DialogDriver driver(GetParam(), [&]()
        { editing.menu.drawDialogs(&editing.scene, editing.selection); });
        editing.scene.createEntity("Replacement");
        editing.menu.chooseSavePath(&editing.scene, editing.selection, garden);
        driver.click("Replace Scene", "Cancel");
        EXPECT_EQ(readText(garden).find("Replacement"), std::string::npos) << "Cancel replaced it";
        editing.menu.chooseSavePath(&editing.scene, editing.selection, garden);
        driver.click("Replace Scene", "Replace");
        EXPECT_NE(readText(garden).find("Replacement"), std::string::npos);
    }
    for (const bool recover : {true, false})
    {
        writeScene(config.autoSave(), "Recovered");
        Editing editing;
        ASSERT_TRUE(editing.menu.hasRecoveryOffer());
        Vestige::Test::DialogDriver driver(GetParam(), [&]()
        { editing.menu.drawDialogs(&editing.scene, editing.selection); });
        driver.click("Recover Auto-Save", recover ? "Recover" : "Discard");
        EXPECT_FALSE(editing.menu.hasRecoveryOffer());
        EXPECT_EQ(editing.scene.findEntity("Recovered") != nullptr, recover);
        EXPECT_EQ(fs::exists(config.autoSave()), recover);
    }
}

TEST_P(FileDialogs, TemplateWarningLeavesCancelOnTheWindow_1795)
{
    Editing editing;
    editing.menu.markDirty();
    TemplateDialog dialog;
    bool isAsked = true;
    Vestige::Test::DialogDriver driver(GetParam(), [&]()
    {
        if (std::exchange(isAsked, false))
        {
            dialog.open();  // needs a frame, as the menu item has
        }
        dialog.draw(&editing.scene, &editing.resources, nullptr, editing.selection, editing.menu);
    });
    driver.expectButtonsShown("New from Template", {"Create", "Cancel"});
    driver.click("New from Template", "Create");  // asks for a second click
    ASSERT_TRUE(dialog.isOpen());
    driver.expectButtonsShown("New from Template", {"Create", "Cancel"});
    driver.click("New from Template", "Cancel");
    EXPECT_FALSE(dialog.isOpen());
}

// ---------------------------------------------------------------------------
// The copy kept of work the user did not save
// ---------------------------------------------------------------------------

namespace
{

/// What each kept copy holds.
std::vector<std::string> keptCopies(const ScopedConfig& config)
{
    std::vector<std::string> copies;
    for (const auto& entry : fs::directory_iterator(config.autoSave().parent_path()))
    {
        const std::string name = entry.path().filename().string();
        if (name.find("-discarded") != std::string::npos && entry.path().extension() == ".scene")
        {
            copies.push_back(readText(entry.path()));
        }
    }
    return copies;
}

bool isKept(const ScopedConfig& config, const std::string& entity)
{
    const std::vector<std::string> copies = keptCopies(config);
    return std::any_of(copies.begin(), copies.end(), [&entity](const std::string& copy)
                       { return copy.find('"' + entity + '"') != std::string::npos; });
}

/// Draws the File menu, open, and its boxes.
Vestige::Test::DialogDriver fileMenuDriver(Editing& editing)
{
    return Vestige::Test::DialogDriver(1.0f, [&editing]()
    {
        ImGui::SetNextWindowSize(ImVec2(400.0f, 400.0f));
        ImGui::Begin("File menu");
        editing.menu.drawMenuItems(&editing.scene, editing.selection);
        ImGui::End();
        editing.menu.drawDialogs(&editing.scene, editing.selection);
    });
}

/// The user's garden.scene, opened, changed, and given up on the way out.
fs::path discardGarden(const ScopedConfig& config, const char* added)
{
    const fs::path garden = config.root / "garden.scene";
    writeScene(garden, "Old");
    Editing editing;
    editing.menu.openSceneFile(&editing.scene, editing.selection, garden);
    editing.scene.setName("garden");  // as Save As names it
    editing.scene.createEntity(added);
    editing.menu.markDirty();
    editing.menu.requestQuit();
    editing.menu.discardUnsavedChanges(&editing.scene, editing.selection);
    EXPECT_TRUE(editing.menu.shouldQuit());
    return garden;
}

}  // namespace

TEST(DiscardedWork, OpensAgainWithoutTouchingTheUsersFile)
{
    const ScopedConfig config;
    const fs::path garden = discardGarden(config, "Pond");
    const std::string saved = readText(garden);

    Editing editing;  // a later start
    EXPECT_FALSE(editing.menu.hasRecoveryOffer()) << "it is not a crash";
    ASSERT_TRUE(editing.menu.hasDiscardedWork());
    editing.menu.openDiscardedWork(&editing.scene, editing.selection);
    EXPECT_NE(editing.scene.findEntity("Old"), nullptr);
    EXPECT_NE(editing.scene.findEntity("Pond"), nullptr);
    EXPECT_TRUE(editing.menu.isDirty());
    EXPECT_TRUE(editing.menu.getCurrentScenePath().empty());
    EXPECT_TRUE(editing.scene.getSourcePath().empty());
    // Crash recovery matches a scene without a file to a recent one by name.
    EXPECT_NE(editing.scene.getName(), "garden");

    editing.menu.saveScene(&editing.scene);  // asks for a name
    EXPECT_EQ(readText(garden), saved);
    EXPECT_TRUE(editing.menu.hasDiscardedWork()) << "nothing is saved yet";

    editing.menu.saveSceneTo(&editing.scene, editing.selection, config.root / "pond");
    EXPECT_FALSE(editing.menu.hasDiscardedWork());
    EXPECT_EQ(readText(garden), saved);
}

TEST(DiscardedWork, OnlySavingTheOpenedCopyRemovesIt)
{
    const ScopedConfig config;
    const fs::path garden = discardGarden(config, "Pond");
    Editing editing;
    editing.menu.newScene(&editing.scene, editing.selection);
    EXPECT_TRUE(editing.menu.hasDiscardedWork()) << "after New";
    editing.menu.openSceneFile(&editing.scene, editing.selection, garden);
    editing.menu.performAutoSave(editing.scene);
    editing.menu.saveScene(&editing.scene);
    EXPECT_TRUE(isKept(config, "Pond")) << "after saving another scene";
    editing.menu.saveSceneTo(&editing.scene, editing.selection, config.root / "other");
    EXPECT_TRUE(isKept(config, "Pond")) << "after saving another scene under a new name";

    editing.menu.openDiscardedWork(&editing.scene, editing.selection);
    editing.menu.saveSceneTo(&editing.scene, editing.selection, config.root / "pond");
    EXPECT_FALSE(isKept(config, "Pond")) << "it is saved now";
    editing.menu.requestQuit();
    EXPECT_TRUE(editing.menu.shouldQuit());
}

// A copy that was opened, changed and given up again is replaced by the newer.
TEST(DiscardedWork, NewerDiscardedWorkReplacesIt)
{
    const ScopedConfig config;
    discardGarden(config, "Pond");
    Editing editing;
    editing.menu.openDiscardedWork(&editing.scene, editing.selection);
    editing.scene.createEntity("Bench");
    editing.menu.markDirty();
    editing.menu.requestQuit();
    editing.menu.discardUnsavedChanges(&editing.scene, editing.selection);
    ASSERT_TRUE(editing.menu.shouldQuit());
    EXPECT_EQ(keptCopies(config).size(), 1u);
    EXPECT_TRUE(isKept(config, "Pond"));
    EXPECT_TRUE(isKept(config, "Bench"));
}

// Don't Save only allows the scene to be replaced. When it is not, nothing was
// given up, and the older copy must still be there.
TEST(DiscardedWork, StaysWhenTheSceneIsNotReplacedAfterAll)
{
    const ScopedConfig config;
    discardGarden(config, "Pond");
    const std::vector<std::string> before = keptCopies(config);
    ASSERT_EQ(before.size(), 1u);
    const fs::path damaged = config.root / "damaged.scene";
    writeText(damaged, "no scene");
    const fs::path gone = config.root / "gone.scene";
    writeScene(gone, "Gone");

    Editing editing;
    editing.menu.openSceneFile(&editing.scene, editing.selection, gone);  // now a recent one
    fs::remove(gone);
    editing.scene.createEntity("Bench");
    editing.menu.markDirty();
    auto driver = fileMenuDriver(editing);

    driver.click("File menu", "Open Scene...");
    driver.click("Unsaved Changes", "Don't Save");
    driver.frames(2);
    const ImGuiWindow* browser = ImGui::GetTopMostPopupModal();
    ASSERT_NE(browser, nullptr);
    driver.click(browser->Name, "cancel");
    EXPECT_EQ(keptCopies(config), before) << "after a cancelled Open";

    editing.menu.openSceneFile(&editing.scene, editing.selection, damaged);
    EXPECT_EQ(keptCopies(config), before) << "after a file that does not load";
    driver.click("Scene Problem", "OK");

    driver.click("File menu", "Recent Scenes");
    driver.click("###Menu_00", "gone.scene");
    driver.click("Unsaved Changes", "Don't Save");
    EXPECT_EQ(keptCopies(config), before) << "after a recent file that is gone";
    EXPECT_NE(editing.scene.findEntity("Bench"), nullptr);
    EXPECT_TRUE(editing.menu.isDirty());
}

// A full disk, or no autosave slot: the user hears of it before the work goes.
TEST(DiscardedWork, WorkThatCannotBeKeptIsAskedAboutAgain)
{
    const ScopedConfig config;
    discardGarden(config, "Pond");
    const fs::path folder = config.autoSave().parent_path();
    std::vector<FileMenu::AutoSaveSlot> otherEditors;
    for (int i = 0; i < FileMenu::AutoSaveSlot::MAX_SLOTS; ++i)
    {
        otherEditors.push_back(FileMenu::AutoSaveSlot::claim(folder));
    }
    Editing editing;
    editing.scene.createEntity("Bench");
    editing.menu.markDirty();
    auto driver = fileMenuDriver(editing);

    driver.click("File menu", "New Scene");
    driver.click("Unsaved Changes", "Don't Save");
    EXPECT_NE(editing.scene.findEntity("Bench"), nullptr) << "the work is gone, and no copy is kept";
    driver.frames(4);
    ImGuiWindow* box = ImGui::GetTopMostPopupModal();
    ASSERT_NE(box, nullptr) << "nothing was said";
    EXPECT_EQ(ImGui::GetCurrentContext()->NavId, box->GetID("Cancel"));
    EXPECT_TRUE(ImGui::GetCurrentContext()->NavCursorVisible);
    driver.expectButtonsShown("Work Not Kept", {"Cancel", "Discard Anyway"});
    const auto discard = driver.buttonRect("Work Not Kept", "Discard Anyway");
    ASSERT_TRUE(discard.has_value());
    EXPECT_FALSE(discard->Contains(ImGui::GetIO().MousePos))
        << "a second click on Don't Save would lose the work";
    driver.click("Work Not Kept", "Cancel");
    EXPECT_EQ(ImGui::GetTopMostPopupModal(), nullptr);
    EXPECT_NE(editing.scene.findEntity("Bench"), nullptr);
    EXPECT_TRUE(editing.menu.isDirty());

    editing.menu.requestQuit();
    driver.click("Unsaved Changes", "Don't Save");
    EXPECT_FALSE(editing.menu.shouldQuit()) << "it quit without a word";
    driver.click("Work Not Kept", "Discard Anyway");
    EXPECT_TRUE(editing.menu.shouldQuit());
    EXPECT_TRUE(isKept(config, "Pond")) << "the older copy is not touched";
}

// The same when the older copy is what the user asked to open.
TEST(DiscardedWork, OpeningTheCopyAsksWhenTheOpenWorkCannotBeKept)
{
    const ScopedConfig config;
    discardGarden(config, "Pond");
    const fs::path folder = config.autoSave().parent_path();
    Editing editing;
    editing.scene.createEntity("Bench");
    editing.menu.markDirty();
    auto driver = fileMenuDriver(editing);

    fs::permissions(folder, fs::perms::owner_read | fs::perms::owner_exec);
    const bool isLocked = !std::ofstream(folder / "probe").is_open();
    if (isLocked)
    {
        driver.click("File menu", "Open Last Discarded Work");
        driver.click("Unsaved Changes", "Don't Save");
        EXPECT_NE(editing.scene.findEntity("Bench"), nullptr) << "the work is gone";
        driver.click("Work Not Kept", "Discard Anyway");
        EXPECT_EQ(editing.scene.findEntity("Bench"), nullptr);
        EXPECT_NE(editing.scene.findEntity("Pond"), nullptr);
    }
    fs::permissions(folder, fs::perms::owner_all);
    if (!isLocked)
    {
        GTEST_SKIP() << "directory permissions not enforced here (running as root?)";
    }
}

// Work given up in a second editor is in that editor's slot, which a later
// start, alone, does not take.
TEST(DiscardedWork, ASecondEditorsWorkIsOfferedOnceItHasClosed)
{
    const ScopedConfig config;
    const fs::path folder = config.autoSave().parent_path();
    discardGarden(config, "Shed");
    for (const auto& entry : fs::directory_iterator(folder))
    {
        if (entry.path().extension() == ".scene")
        {
            fs::last_write_time(entry.path(),
                                fs::file_time_type::clock::now() - std::chrono::hours(1));
        }
    }
    {
        const auto firstEditor = FileMenu::AutoSaveSlot::claim(folder);
        discardGarden(config, "Pond");
    }

    {
        const auto firstEditor = FileMenu::AutoSaveSlot::claim(folder);
        const auto secondEditor = FileMenu::AutoSaveSlot::claim(folder);
        Editing third;
        EXPECT_FALSE(third.menu.hasDiscardedWork()) << "both are still running";
    }
    Editing editing;
    editing.menu.openDiscardedWork(&editing.scene, editing.selection);
    EXPECT_NE(editing.scene.findEntity("Pond"), nullptr) << "the newest is in the other slot";
    editing.menu.saveSceneTo(&editing.scene, editing.selection, config.root / "pond");
    EXPECT_FALSE(isKept(config, "Pond"));
    EXPECT_TRUE(isKept(config, "Shed"));
}

// The menu asks about the open work first, and neither answer may cost the
// older work it was asked to open.
TEST(DiscardedWork, TheMenuOpensTheOlderWorkWhateverIsAnswered)
{
    for (const char* answer : {"Don't Save", "Save"})
    {
        SCOPED_TRACE(answer);
        const ScopedConfig config;
        const fs::path garden = discardGarden(config, "Pond");
        Editing editing;
        editing.menu.openSceneFile(&editing.scene, editing.selection, garden);
        editing.scene.createEntity("Bench");
        editing.menu.markDirty();

        auto driver = fileMenuDriver(editing);
        driver.click("File menu", "Open Last Discarded Work");
        ASSERT_EQ(editing.scene.findEntity("Pond"), nullptr) << "it must ask first";
        driver.click("Unsaved Changes", answer);

        EXPECT_NE(editing.scene.findEntity("Pond"), nullptr);
        EXPECT_EQ(editing.scene.findEntity("Bench"), nullptr);
        const bool isSaved = std::string(answer) == "Save";
        EXPECT_EQ(readText(garden).find("Bench") != std::string::npos, isSaved);

        // The work given up just now is kept, and so is the opened copy until
        // it is saved.
        EXPECT_EQ(isKept(config, "Bench"), !isSaved);
        EXPECT_TRUE(isKept(config, "Pond"));
    }
}

TEST(DiscardedWork, APartlyReadCopyIsSetAsideWhole)
{
    const ScopedConfig config;
    discardGarden(config, "Pond");
    const fs::path copy = config.root / "vestige" / "autosave-discarded.scene";
    json scene = json::parse(readText(copy));
    scene["entities"].push_back(5);
    writeText(copy, scene.dump());
    const std::string whole = readText(copy);

    Editing editing;
    editing.menu.openDiscardedWork(&editing.scene, editing.selection);
    EXPECT_NE(editing.scene.findEntity("Pond"), nullptr);
    editing.menu.saveSceneTo(&editing.scene, editing.selection, config.root / "pond");
    const fs::path kept =
        config.root / "vestige" / "autosave-discarded.failed" / "autosave-discarded.scene";
    EXPECT_EQ(readText(kept), whole);
    EXPECT_NE(editing.menu.getLoadProblem().find(kept.string()), std::string::npos)
        << editing.menu.getLoadProblem();
}

// Restarting into an update ends this program, edits made since Don't Save
// included. They are kept first, and only when the restart happens.
TEST(UpdateRestart, WorkSinceDontSaveIsKeptBeforeIt)
{
    struct FakeInstaller : Update::IInstaller
    {
        std::string apply(std::string_view, const std::string&) override { return {}; }
        std::string relaunch() override
        {
            ++relaunches;
            wasKept = isKept(*config, "Bench");
            return error;
        }
        const ScopedConfig* config = nullptr;
        std::string error;
        int relaunches = 0;
        bool wasKept = false;
    };
    const ScopedConfig config;
    Editing editing;
    editing.scene.createEntity("Bench");
    editing.menu.markDirty();
    UpdateDialog::Hooks hooks;
    hooks.giveUpWork = [&editing](std::function<bool()> restart)
    { editing.menu.giveUpWork(&editing.scene, std::move(restart)); };
    hooks.requestExit = [&editing]() { editing.menu.quitForUpdate(); };
    UpdateDialog dialog;
    dialog.initialize(std::move(hooks), Update::Version{}, Update::InstallKind::None);
    FakeInstaller installer;
    installer.config = &config;

    installer.error = "it did not start";
    dialog.onInstallDone("", &installer);
    EXPECT_TRUE(installer.wasKept) << "the restart would have lost the work";
    EXPECT_FALSE(isKept(config, "Bench")) << "the work is still open";
    EXPECT_FALSE(editing.menu.shouldQuit());

    installer.error.clear();
    dialog.onInstallDone("", &installer);
    EXPECT_EQ(installer.relaunches, 2);
    EXPECT_TRUE(installer.wasKept);
    EXPECT_TRUE(isKept(config, "Bench"));
    EXPECT_TRUE(editing.menu.shouldQuit());
}

// A copy that cannot be read at all is set aside once, and not offered again.
TEST(DiscardedWork, AnUnreadableCopyIsSetAsideOnce)
{
    const ScopedConfig config;
    discardGarden(config, "Pond");
    const fs::path folder = config.autoSave().parent_path();
    writeText(folder / "autosave-discarded.scene", "no scene");
    Editing editing;
    editing.scene.createEntity("Bench");
    editing.menu.openDiscardedWork(&editing.scene, editing.selection);
    EXPECT_NE(editing.scene.findEntity("Bench"), nullptr);
    EXPECT_EQ(readText(folder / "autosave-discarded.failed" / "autosave-discarded.scene"),
              "no scene");
    EXPECT_FALSE(editing.menu.hasDiscardedWork());
}

// 3D_E-1536: a power cut can undo a save whose folder was not flushed. The
// autosave and the copy the work came from stay until a save that is durable.
TEST(DiscardedWork, StaysWithTheAutosaveUntilASaveIsDurable_1536)
{
    const ScopedConfig config;
    discardGarden(config, "Pond");
    Editing editing;
    editing.menu.openDiscardedWork(&editing.scene, editing.selection);
    const auto autoSave = [&]()
    {
        editing.menu.performAutoSave(editing.scene);
        while (editing.menu.isAutoSaving())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        ASSERT_TRUE(fs::exists(config.autoSave()));
    };
    const auto failFolderFlush = []()
    {
        AtomicWrite::TestHooks::forceNextWriteFailure(AtomicWrite::Status::DirFsyncFailed);
    };
    autoSave();

    failFolderFlush();
    editing.menu.saveSceneTo(&editing.scene, editing.selection, config.root / "pond");
    EXPECT_FALSE(editing.menu.isDirty()) << "it is saved";
    EXPECT_TRUE(fs::exists(config.autoSave()));
    EXPECT_TRUE(isKept(config, "Pond"));
    editing.menu.requestQuit();
    EXPECT_TRUE(editing.menu.shouldQuit());
    EXPECT_TRUE(fs::exists(config.autoSave())) << "Quit removed it";

    editing.menu.saveScene(&editing.scene);
    EXPECT_FALSE(fs::exists(config.autoSave()));
    EXPECT_FALSE(isKept(config, "Pond"));

    // A discarded copy that is not durable replaces nothing either.
    for (const char* added : {"Bench", "Gate"})
    {
        editing.scene.createEntity(added);
        editing.menu.markDirty();
        autoSave();
        if (added == std::string("Gate"))
        {
            failFolderFlush();
        }
        editing.menu.newScene(&editing.scene, editing.selection);
        ASSERT_EQ(editing.scene.findEntity(added), nullptr);
    }
    EXPECT_TRUE(isKept(config, "Bench"));
    EXPECT_TRUE(isKept(config, "Gate"));
    EXPECT_TRUE(fs::exists(config.autoSave()));
}

// 3D_E-1536: on a drive that never confirms a flush, the new copy and the one
// before it stay, and no more.
TEST(DiscardedWork, CopiesThatAreNeverDurableDoNotPileUp_1536)
{
    const ScopedConfig config;
    Editing editing;
    for (int i = 0; i < 5; ++i)
    {
        editing.scene.createEntity("Work" + std::to_string(i));
        editing.menu.markDirty();
        AtomicWrite::TestHooks::forceNextWriteFailure(AtomicWrite::Status::DirFsyncFailed);
        editing.menu.newScene(&editing.scene, editing.selection);
        ASSERT_EQ(editing.scene.findEntity("Work" + std::to_string(i)), nullptr);
        EXPECT_TRUE(isKept(config, "Work" + std::to_string(i)));
        if (i > 0)
        {
            EXPECT_TRUE(isKept(config, "Work" + std::to_string(i - 1)));
            EXPECT_EQ(keptCopies(config).size(), 2u) << "after " << i;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(20));  // two file times apart
    }
}

// 3D_E-1536: a discarded copy that is not durable keeps the autosave, but not
// when the scene to open fails to open: the copy goes, and the work is still here.
TEST(DiscardedWork, AFailedOpenLeavesNoAutosaveAfterQuit_1536)
{
    const ScopedConfig config;
    writeText(config.root / "broken.scene", "no scene");
    Editing editing;
    editing.scene.createEntity("Pond");
    editing.menu.markDirty();
    AtomicWrite::TestHooks::forceNextWriteFailure(AtomicWrite::Status::DirFsyncFailed);
    editing.menu.openSceneFile(&editing.scene, editing.selection, config.root / "broken.scene");
    ASSERT_NE(editing.scene.findEntity("Pond"), nullptr);
    ASSERT_TRUE(keptCopies(config).empty());

    writeText(config.autoSave(), OFFERED);  // the next autosave
    editing.menu.requestQuit();
    editing.menu.discardUnsavedChanges(&editing.scene, editing.selection);
    ASSERT_TRUE(editing.menu.shouldQuit());
    EXPECT_TRUE(isKept(config, "Pond"));
    EXPECT_FALSE(fs::exists(config.autoSave()));
}

// Create over unsaved work gives it up too, after its own warning.
TEST_F(UnsavedWorkGlTest, ATemplateOverUnsavedWorkKeepsACopy)
{
    const ScopedConfig config;
    Editing editing;
    editing.scene.createEntity("Pond");
    editing.menu.markDirty();
    TemplateDialog dialog;
    bool isAsked = true;
    Vestige::Test::DialogDriver driver(1.0f, [&]()
    {
        if (std::exchange(isAsked, false))
        {
            dialog.open();
        }
        dialog.draw(&editing.scene, &editing.resources, nullptr, editing.selection, editing.menu);
    });
    driver.click("New from Template", "Create");
    EXPECT_FALSE(editing.menu.hasDiscardedWork()) << "nothing is given up yet";
    driver.click("New from Template", "Create");
    ASSERT_EQ(editing.scene.findEntity("Pond"), nullptr) << "the template did not replace it";
    editing.menu.openDiscardedWork(&editing.scene, editing.selection);
    EXPECT_NE(editing.scene.findEntity("Pond"), nullptr);
}
