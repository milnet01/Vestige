// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_review_b5_l1.cpp
/// @brief Regression tests for review 2026-12-03 batch 5, lane L1: editor
///        camera presets, grouping, autosave slots, recent files, prefabs.
#include "editor/editor.h"
#include "editor/editor_camera.h"
#include "editor/entity_actions.h"
#include "editor/entity_factory.h"
#include "editor/file_menu.h"
#include "editor/prefab_system.h"
#include "editor/recent_files.h"
#include "editor/selection.h"
#include "editor/commands/editor_command.h"
#include "renderer/camera.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "utils/config_path.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#ifndef _WIN32
#include <unistd.h>
#endif

#include "test_helpers.h"
#include "posix_env_shim.h"  // portable setenv/unsetenv (MSVC)

using namespace Vestige;
namespace fs = std::filesystem;

namespace
{

/// Points VESTIGE_CONFIG_DIR at a fresh temp folder for one test.
class ConfigDirScope
{
public:
    ConfigDirScope()
        : m_dir(fs::temp_directory_path()
                / ("vestige_review_b5_l1_" + Testing::vestigeTestStamp()))
    {
        std::error_code ec;
        fs::remove_all(m_dir, ec);
        fs::create_directories(m_dir);
        const char* prev = std::getenv("VESTIGE_CONFIG_DIR");
        m_hadPrev = prev != nullptr;
        m_prev = prev ? prev : "";
        setenv("VESTIGE_CONFIG_DIR", m_dir.string().c_str(), 1);
    }

    ~ConfigDirScope()
    {
        if (m_hadPrev)
        {
            setenv("VESTIGE_CONFIG_DIR", m_prev.c_str(), 1);
        }
        else
        {
            unsetenv("VESTIGE_CONFIG_DIR");
        }
        std::error_code ec;
        fs::remove_all(m_dir, ec);
    }

    const fs::path& dir() const { return m_dir; }

private:
    fs::path m_dir;
    bool m_hadPrev = false;
    std::string m_prev;
};

void touch(const fs::path& path)
{
    std::ofstream out(path);
    out << "x";
}

/// Angle of the camera around its focus point in the XZ plane, degrees.
float orbitAngle(const EditorCamera& cam)
{
    const glm::vec3 d = cam.getPosition() - cam.getFocusPoint();
    return glm::degrees(std::atan2(d.z, d.x));
}

} // namespace

// ---------------------------------------------------------------------------
// Editor camera presets (C-215, C-422)
// ---------------------------------------------------------------------------

TEST(ReviewB5Camera, RightViewPutsTheCameraOnPlusX_C215)
{
    EditorCamera cam;
    cam.setRightView();
    cam.update(10.0f);  // settle fully

    const glm::vec3 offset = cam.getPosition() - cam.getFocusPoint();
    EXPECT_GT(offset.x, 0.99f * cam.getDistance())
        << "Right View must sit on +X looking at -X";
    EXPECT_NEAR(offset.z, 0.0f, 0.01f * cam.getDistance());
}

TEST(ReviewB5Camera, PresetTakesTheShortWayRound_C422)
{
    // Orbit yaw -170 (FPS yaw 10): Front View (yaw 90) is 100 degrees away
    // going down, 260 going up. One small step must move the short way.
    EditorCamera cam;
    Camera fps(glm::vec3(0.0f, 0.0f, 5.0f), 10.0f, 0.0f);
    cam.syncFromCamera(fps);

    const float before = orbitAngle(cam);
    cam.setFrontView();
    cam.update(0.01f);
    float moved = orbitAngle(cam) - before;
    while (moved > 180.0f) moved -= 360.0f;
    while (moved <= -180.0f) moved += 360.0f;

    EXPECT_LT(moved, 0.0f) << "the preset turned the long way round";
    EXPECT_GT(moved, -20.0f);
}

// ---------------------------------------------------------------------------
// Grouping (C-216, C-421)
// ---------------------------------------------------------------------------

TEST(ReviewB5Group, SelectedChildStaysUnderSelectedParent_C216)
{
    Scene scene("Test");
    Entity* parent = scene.createEntity("Parent");
    Entity* child = scene.createEntity("Child");
    Entity* other = scene.createEntity("Other");
    const uint32_t parentId = parent->getId();
    const uint32_t childId = child->getId();
    ASSERT_TRUE(scene.reparentEntity(childId, parentId));

    Selection selection;
    auto cmd = EntityActions::buildGroupCommand(
        scene, selection, {parentId, childId, other->getId()});
    ASSERT_NE(cmd, nullptr);
    cmd->execute();

    Entity* childAfter = scene.findEntityById(childId);
    ASSERT_NE(childAfter, nullptr);
    ASSERT_NE(childAfter->getParent(), nullptr);
    EXPECT_EQ(childAfter->getParent()->getId(), parentId)
        << "grouping pulled the child out of its selected parent";
}

TEST(ReviewB5Group, MenuGroupKeepsSelectedChildUnderParent_C216)
{
    Scene scene("Test");
    Entity* parent = scene.createEntity("Parent");
    Entity* child = scene.createEntity("Child");
    Entity* other = scene.createEntity("Other");
    const uint32_t parentId = parent->getId();
    const uint32_t childId = child->getId();
    ASSERT_TRUE(scene.reparentEntity(childId, parentId));

    Selection selection;
    selection.select(parentId);
    selection.addToSelection(childId);
    selection.addToSelection(other->getId());
    ASSERT_NE(EntityActions::groupEntities(scene, selection), nullptr);

    Entity* childAfter = scene.findEntityById(childId);
    ASSERT_NE(childAfter, nullptr);
    ASSERT_NE(childAfter->getParent(), nullptr);
    EXPECT_EQ(childAfter->getParent()->getId(), parentId);
}

TEST(ReviewB5Group, NoCommandWhenFewerThanTwoStillExist_C421)
{
    Scene scene("Test");
    Entity* a = scene.createEntity("A");
    const uint32_t staleId = 987654u;  // e.g. an undone duplicate still selected
    ASSERT_EQ(scene.findEntityById(staleId), nullptr);

    Selection selection;
    EXPECT_EQ(EntityActions::buildGroupCommand(scene, selection, {a->getId(), staleId}),
              nullptr)
        << "a group of one would reach the history as 'Group 0 entities'";
}

// ---------------------------------------------------------------------------
// Autosave (C-217, C-218)
// ---------------------------------------------------------------------------

TEST(ReviewB5AutoSave, QuitRemovesThisEditorsAutosave_C217)
{
    ConfigDirScope config;
    FileMenu menu;
    // This session's autosave, written while the scene was dirty.
    const fs::path autosave = config.dir() / "autosave.scene";
    touch(autosave);

    menu.requestQuit();  // clean now (Don't Save marks clean, then quits)
    EXPECT_TRUE(menu.shouldQuit());
    EXPECT_FALSE(fs::exists(autosave))
        << "the next start would offer this autosave as a crash recovery";
}

TEST(ReviewB5AutoSave, QuitKeepsAnUnansweredRecovery_C217)
{
    ConfigDirScope config;
    const fs::path autosave = config.dir() / "autosave.scene";
    touch(autosave);  // left by a crash, found at start

    FileMenu menu;
    menu.requestQuit();
    EXPECT_TRUE(menu.shouldQuit());
    EXPECT_TRUE(fs::exists(autosave)) << "unrecovered work must not be thrown away";
}

TEST(ReviewB5AutoSave, TwoEditorsGetDifferentAutosaves_C218)
{
    ConfigDirScope config;
    fs::path firstPath;
    {
        FileMenu::AutoSaveSlot first = FileMenu::AutoSaveSlot::claim(config.dir());
        FileMenu::AutoSaveSlot second = FileMenu::AutoSaveSlot::claim(config.dir());
        firstPath = first.scenePath();
        EXPECT_EQ(firstPath, config.dir() / "autosave.scene");
        EXPECT_FALSE(second.scenePath().empty());
        EXPECT_NE(second.scenePath(), firstPath)
            << "two running editors would overwrite each other's autosave";
    }
    // Both released (as on exit or a crash): the next editor gets slot 0
    // back and so recovers its autosave.
    FileMenu::AutoSaveSlot again = FileMenu::AutoSaveSlot::claim(config.dir());
    EXPECT_EQ(again.scenePath(), firstPath);
}

// ---------------------------------------------------------------------------
// Recent files (C-227, C-440)
// ---------------------------------------------------------------------------

TEST(ReviewB5RecentFiles, AnUncheckableEntryDoesNotStopLoading_C227)
{
    ConfigDirScope config;
    const fs::path good = config.dir() / "good.scene";
    touch(good);
    const std::string tooLong = (config.dir() / std::string(5000, 'a')).string();

    nlohmann::json data;
    data["recent_files"] = nlohmann::json::array({tooLong, good.string()});
    {
        std::ofstream out(config.dir() / "recent_files.json");
        out << data.dump();
    }

    RecentFiles recent;
    ASSERT_NO_THROW(recent.load());
    ASSERT_EQ(recent.getPaths().size(), 1u);
    EXPECT_EQ(recent.getPaths()[0], good);
}

#ifndef _WIN32
TEST(ReviewB5RecentFiles, RemovePathSurvivesADeletedWorkingDirectory_C440)
{
    ConfigDirScope config;
    const fs::path original = fs::current_path();
    const fs::path gone = config.dir() / "cwd_gone";
    fs::create_directories(gone);
    fs::current_path(gone);
    std::error_code ec;
    fs::remove(gone, ec);

    RecentFiles recent;
    bool threw = false;
    try
    {
        recent.removePath("relative.scene");
    }
    catch (const std::exception&)
    {
        threw = true;
    }
    fs::current_path(original);
    EXPECT_FALSE(threw) << "the throw would escape the ImGui frame";
}
#endif

// ---------------------------------------------------------------------------
// Prefabs (C-437, C-438, C-439)
// ---------------------------------------------------------------------------

#ifndef _WIN32
TEST(ReviewB5Prefab, AnUnreadableFolderListsNothing_C437)
{
    if (::geteuid() == 0)
    {
        GTEST_SKIP() << "root reads any folder";
    }
    ConfigDirScope scratch;
    const fs::path prefabs = scratch.dir() / "prefabs";
    fs::create_directories(prefabs);
    touch(prefabs / "a.json");
    fs::permissions(prefabs, fs::perms::none);

    PrefabSystem system;
    std::vector<std::string> listed;
    EXPECT_NO_THROW(listed = system.listPrefabs(scratch.dir().string()));
    EXPECT_TRUE(listed.empty());

    fs::permissions(prefabs, fs::perms::owner_all);
}
#endif

TEST(ReviewB5Prefab, SanitizerRenamesDeviceNamesAndControlCharacters_C438)
{
    EXPECT_EQ(PrefabSystem::sanitizeFileName("CON"), "CON_");
    EXPECT_EQ(PrefabSystem::sanitizeFileName("nul"), "nul_");
    EXPECT_EQ(PrefabSystem::sanitizeFileName("com1.backup"), "com1_.backup");
    EXPECT_EQ(PrefabSystem::sanitizeFileName("LPT9"), "LPT9_");
    EXPECT_EQ(PrefabSystem::sanitizeFileName("a\x01" "b\tc"), "a_b_c");
    // Ordinary names are untouched.
    EXPECT_EQ(PrefabSystem::sanitizeFileName("Console"), "Console");
    EXPECT_EQ(PrefabSystem::sanitizeFileName("COM10"), "COM10");
}

TEST(ReviewB5Prefab, SaveDoesNotReplaceAnExistingPrefab_C439)
{
    ConfigDirScope scratch;
    Scene scene("Prefabs");
    Entity* first = scene.createEntity("First");
    Entity* second = scene.createEntity("Second");
    ResourceManager resources;
    PrefabSystem system;

    std::string savedFirst;
    std::string savedSecond;
    ASSERT_TRUE(system.savePrefab(*first, "a/b", resources, scratch.dir().string(),
                                  false, &savedFirst));
    ASSERT_TRUE(system.savePrefab(*second, "a_b", resources, scratch.dir().string(),
                                  false, &savedSecond));

    EXPECT_EQ(savedFirst, "a_b");
    EXPECT_NE(savedSecond, savedFirst) << "the second save replaced the first prefab";
    EXPECT_EQ(system.listPrefabs(scratch.dir().string()).size(), 2u);

    // An explicit overwrite still replaces.
    std::string savedThird;
    ASSERT_TRUE(system.savePrefab(*second, "a_b", resources, scratch.dir().string(),
                                  true, &savedThird));
    EXPECT_EQ(savedThird, "a_b");
    EXPECT_EQ(system.listPrefabs(scratch.dir().string()).size(), 2u);
}

// ---------------------------------------------------------------------------
// Editor config folder (C-214) and particle presets (R-09-6)
// ---------------------------------------------------------------------------

TEST(ReviewB5Editor, ConfigFolderFollowsConfigPath_C214)
{
    ConfigDirScope config;
    EXPECT_EQ(fs::path(Editor::editorConfigDir()), config.dir());
    EXPECT_EQ(fs::path(Editor::editorConfigDir()), ConfigPath::getConfigDir());
}

TEST(ReviewB5Factory, UnknownPresetSpawnsNothing_R096)
{
    Scene scene("Presets");
    EXPECT_EQ(EntityFactory::createParticlePreset(scene, glm::vec3(0.0f), "torhc"), nullptr)
        << "a mistyped preset id must not quietly spawn a torch";

    for (const ParticlePresetInfo& preset : EntityFactory::particlePresets())
    {
        Entity* e = EntityFactory::createParticlePreset(scene, glm::vec3(0.0f), preset.id);
        ASSERT_NE(e, nullptr) << preset.id;
        EXPECT_EQ(e->getName(), preset.label);
    }
}
