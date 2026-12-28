// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_file_menu.cpp
/// @brief Unit tests for FileMenu, RecentFiles, and auto-save.
#include "core/logger.h"
#include "editor/file_menu.h"
#include "editor/recent_files.h"
#include "editor/command_history.h"
#include "scene/scene.h"
#include "editor/selection.h"
#include "editor/scene_serializer.h"
#include "environment/foliage_manager.h"
#include "environment/terrain.h"
#include "gl_test_fixture.h"
#include "resource/resource_manager.h"
#include "utils/atomic_write.h"

#include <nlohmann/json.hpp>
#include <gtest/gtest.h>

#include <filesystem>
#include <chrono>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>

#include "test_helpers.h"
#include "posix_env_shim.h"  // portable setenv/unsetenv (MSVC)

using namespace Vestige;
namespace fs = std::filesystem;

// ---------------------------------------------------------------------------
// Test fixture — no GPU context needed (FileMenu logic is pure state)
// ---------------------------------------------------------------------------

class FileMenuTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        // Unique per-process: see rationale in test_scene_serializer.cpp.
        m_testDir = fs::temp_directory_path()
                  / ("vestige_test_file_menu_" + Testing::vestigeTestStamp());
        fs::create_directories(m_testDir);
    }

    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(m_testDir, ec);
    }

    /// @brief Helper: writes a minimal valid scene file.
    void writeMinimalSceneFile(const fs::path& path)
    {
        nlohmann::json j;
        j["vestige_scene"]["format_version"] = SceneSerializer::CURRENT_FORMAT_VERSION;
        j["vestige_scene"]["name"] = "TestScene";
        j["vestige_scene"]["engine_version"] = SceneSerializer::ENGINE_VERSION;
        j["entities"] = nlohmann::json::array();

        fs::create_directories(path.parent_path());
        std::ofstream out(path);
        out << j.dump(4);
        out.close();
    }

    fs::path m_testDir;
};

// ---------------------------------------------------------------------------
// Dirty state
// ---------------------------------------------------------------------------

TEST_F(FileMenuTest, StartsClean)
{
    FileMenu menu;
    EXPECT_FALSE(menu.isDirty());
}

// Phase 10.9 Slice 12 Ed7: FileMenu's dirty signal is now a thin
// wrapper around CommandHistory's isDirty / markUnsavedChange / markSaved.
// Tests below wire a CommandHistory the way production does
// (Editor::initialize calls FileMenu::setCommandHistory at startup),
// so the dirty contract is exercised end-to-end. Without a wired
// CommandHistory, FileMenu::isDirty stays false — the production
// path never hits that branch, but the StartsClean test explicitly
// pins that fallback behaviour for any caller that constructs a
// FileMenu without immediately wiring history.

// Slice 18 Ts4: dropped `MarkDirtySetsFlag` — `MarkCleanClearsFlag`
// below subsumes it (the body markDirty's then asserts isDirty before
// the clean step).

TEST_F(FileMenuTest, MarkCleanClearsFlag)
{
    FileMenu menu;
    CommandHistory history;
    menu.setCommandHistory(&history);
    menu.markDirty();
    EXPECT_TRUE(menu.isDirty());

    menu.markClean();
    EXPECT_FALSE(menu.isDirty());
}

TEST_F(FileMenuTest, MultipleMarkDirtyIdempotent)
{
    FileMenu menu;
    CommandHistory history;
    menu.setCommandHistory(&history);
    menu.markDirty();
    menu.markDirty();
    menu.markDirty();
    EXPECT_TRUE(menu.isDirty());

    menu.markClean();
    EXPECT_FALSE(menu.isDirty());
}

// ---------------------------------------------------------------------------
// Scene path
// ---------------------------------------------------------------------------

TEST_F(FileMenuTest, StartsWithEmptyPath)
{
    FileMenu menu;
    EXPECT_TRUE(menu.getCurrentScenePath().empty());
}

// 3D_E-1067 (C-029): a replacement scene must not keep the old file's path,
// or the next Save writes the new scene over it.
TEST_F(FileMenuTest, ClearSceneIdentityForgetsTheOpenFile)
{
    FileMenu menu;
    menu.setCurrentScenePath(m_testDir / "previous.scene");
    ASSERT_FALSE(menu.getCurrentScenePath().empty());
    menu.clearSceneIdentity();
    EXPECT_TRUE(menu.getCurrentScenePath().empty());
}

// 3D_E-1108: a replacement scene (wizard, template) starts without the
// previous scene's foliage.
TEST_F(FileMenuTest, ClearSceneIdentityDropsThePreviousFoliage_1108)
{
    FoliageManager foliage;
    TreeInstance tree;
    tree.position = glm::vec3(1.0f, 0.0f, 1.0f);
    foliage.placeTree(tree, 0.0f);
    std::vector<AABB> trunks;
    foliage.appendTreeTrunkColliders(trunks, 0.3f, 6.0f);
    ASSERT_EQ(trunks.size(), 1u);

    FileMenu menu;
    menu.setFoliageManager(&foliage);
    menu.clearSceneIdentity();

    trunks.clear();
    foliage.appendTreeTrunkColliders(trunks, 0.3f, 6.0f);
    EXPECT_TRUE(trunks.empty());
}

// ---------------------------------------------------------------------------
// Quit state
// ---------------------------------------------------------------------------

TEST_F(FileMenuTest, ShouldQuitDefaultFalse)
{
    FileMenu menu;
    EXPECT_FALSE(menu.shouldQuit());
}

TEST_F(FileMenuTest, RequestQuitWhenClean)
{
    FileMenu menu;
    // No window set, so requestQuit won't try to call glfwSetWindowShouldClose
    menu.requestQuit();
    EXPECT_TRUE(menu.shouldQuit());
}

TEST_F(FileMenuTest, RequestQuitWhenDirtyDoesNotQuit)
{
    FileMenu menu;
    CommandHistory history;
    menu.setCommandHistory(&history);
    menu.markDirty();

    // No window set — requestQuit shows modal but doesn't set shouldQuit
    menu.requestQuit();
    EXPECT_FALSE(menu.shouldQuit());
}

TEST_F(FileMenuTest, RequestQuitWhenDirtyIgnoresDuplicate)
{
    FileMenu menu;
    CommandHistory history;
    menu.setCommandHistory(&history);
    menu.markDirty();

    menu.requestQuit();
    EXPECT_FALSE(menu.shouldQuit());

    // Second call should be ignored (already pending). Clean the scene first:
    // without the guard, a clean scene would quit at once (finding T-71).
    menu.markClean();
    menu.requestQuit();
    EXPECT_FALSE(menu.shouldQuit());
}

// ---------------------------------------------------------------------------
// Window title construction
// ---------------------------------------------------------------------------

TEST_F(FileMenuTest, UpdateWindowTitleNoWindowDoesNotCrash)
{
    FileMenu menu;
    // No window set — should just return without crashing
    EXPECT_NO_THROW(menu.updateWindowTitle("Test"));
}

// ---------------------------------------------------------------------------
// Autosave writes the whole scene (3D_E-0851)
// ---------------------------------------------------------------------------

namespace
{

/// @brief Counts files in @a dir whose name starts with @a prefix.
int countFilesWithPrefix(const fs::path& dir, const std::string& prefix)
{
    int n = 0;
    for (const auto& e : fs::directory_iterator(dir))
    {
        if (e.path().filename().string().rfind(prefix, 0) == 0)
        {
            ++n;
        }
    }
    return n;
}

MusicSceneSettings makeMusic()
{
    MusicSceneSettings music;
    MusicLayerEntry entry;
    entry.layer = MusicLayer::Ambient;
    entry.clipPath = "audio/test_ambient.ogg";
    music.layers.push_back(entry);
    music.loopAll = false;
    return music;
}

}  // namespace

class AutoSaveGlTest : public ::Vestige::Test::GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        m_dir = fs::temp_directory_path()
              / ("vestige_test_autosave_" + Testing::vestigeTestStamp());
        fs::create_directories(m_dir);
    }

    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(m_dir, ec);
    }

    fs::path m_dir;
};

// 3D_E-1107: an autosave that fails to recover is kept, not deleted; it may
// be the only copy of the unsaved work.
TEST(AutoSaveRecovery, FailedRecoveryKeepsTheFile_1107)
{
    const fs::path dir = fs::temp_directory_path()
                       / ("vestige_test_failed_recovery_" + Testing::vestigeTestStamp());
    fs::create_directories(dir);
    const fs::path autosave = dir / "autosave.scene";
    {
        std::ofstream out(autosave);
        out << "{\"unsaved\": \"work\"}";
    }

    const fs::path kept = FileMenu::keepAutoSaveCopy(autosave);

    EXPECT_TRUE(fs::exists(autosave)) << "only the caller may remove the original";
    ASSERT_FALSE(kept.empty());
    ASSERT_TRUE(fs::exists(kept));
    std::ifstream in(kept);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_EQ(text, "{\"unsaved\": \"work\"}");

    std::error_code ec;
    fs::remove_all(dir, ec);
}

TEST_F(AutoSaveGlTest, RecoversTerrainAndMusicAndKeepsOneSetOfSideFiles_0851)
{
    Scene scene("Crashed");
    scene.createEntity("Survivor");
    ResourceManager resources;
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(TerrainConfig{}));
    terrain.setRawHeight(4, 4, 7.5f);
    const MusicSceneSettings music = makeMusic();
    const fs::path path = m_dir / "autosave.scene";

    // Two autosaves in a row: the second must not leave the first's files.
    const auto t0 = std::chrono::steady_clock::now();
    ASSERT_TRUE(FileMenu::writeAutoSave(scene, path, resources, nullptr, &terrain, &music).success);
    const auto t1 = std::chrono::steady_clock::now();
    ASSERT_TRUE(FileMenu::writeAutoSave(scene, path, resources, nullptr, &terrain, &music).success);
    std::cout << "[autosave] terrain write (" << terrain.getWidth() << "x"
              << terrain.getDepth() << "): "
              << std::chrono::duration<double, std::milli>(t1 - t0).count() << " ms\n";

    EXPECT_EQ(countFilesWithPrefix(m_dir, "autosave.heightmap."), 1);
    EXPECT_EQ(countFilesWithPrefix(m_dir, "autosave.splatmap."), 1);

    // Recovery: the same loadScene call the recovery dialog makes.
    Scene restored("Empty");
    Terrain restoredTerrain;
    MusicSceneSettings restoredMusic;
    SceneSerializerResult loaded = SceneSerializer::loadScene(
        restored, path, resources, nullptr, &restoredTerrain, &restoredMusic);
    ASSERT_TRUE(loaded.success) << loaded.errorMessage;
    EXPECT_NE(restored.findEntity("Survivor"), nullptr);
    ASSERT_TRUE(restoredTerrain.isInitialized());
    EXPECT_FLOAT_EQ(restoredTerrain.getRawHeight(4, 4), 7.5f);
    ASSERT_EQ(restoredMusic.layers.size(), 1u);
    EXPECT_EQ(restoredMusic.layers[0].clipPath, "audio/test_ambient.ogg");
    EXPECT_FALSE(restoredMusic.loopAll);
}

TEST_F(AutoSaveGlTest, DroppingTheTerrainRemovesItsOldSideFiles_0851)
{
    Scene scene("Crashed");
    ResourceManager resources;
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(TerrainConfig{}));
    const fs::path path = m_dir / "autosave.scene";
    ASSERT_TRUE(FileMenu::writeAutoSave(scene, path, resources, nullptr, &terrain, nullptr).success);
    ASSERT_EQ(countFilesWithPrefix(m_dir, "autosave.heightmap."), 1);

    // The scene no longer has terrain (File New, say).
    ASSERT_TRUE(FileMenu::writeAutoSave(scene, path, resources, nullptr, nullptr, nullptr).success);

    EXPECT_EQ(countFilesWithPrefix(m_dir, "autosave.heightmap."), 0);
    EXPECT_EQ(countFilesWithPrefix(m_dir, "autosave.splatmap."), 0);
}

// 3D_E-1536: until the folder is flushed a power cut can bring the old scene
// file back, so the terrain files it names stay until a save that is durable.
TEST_F(AutoSaveGlTest, ASaveThatIsNotDurableKeepsTheOldTerrain_1536)
{
    Scene scene("World");
    ResourceManager resources;
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(TerrainConfig{}));
    const fs::path path = m_dir / "world.scene";
    const auto save = [&](const Terrain* ground)
    {
        const SceneSerializerResult result =
            FileMenu::writeAutoSave(scene, path, resources, nullptr, ground, nullptr);
        EXPECT_TRUE(result.success) << result.errorMessage;
        return result.isDurable;
    };
    const auto failFolderFlush = [](int writesBefore)
    {
        AtomicWrite::TestHooks::forceNextWriteFailure(AtomicWrite::Status::DirFsyncFailed,
                                                      writesBefore);
    };
    ASSERT_TRUE(save(&terrain));

    failFolderFlush(2);  // the heights and the splatmap are written first
    EXPECT_FALSE(save(&terrain));
    EXPECT_EQ(countFilesWithPrefix(m_dir, "world.heightmap."), 2);
    EXPECT_EQ(countFilesWithPrefix(m_dir, "world.splatmap."), 2);
    failFolderFlush(0);
    EXPECT_FALSE(save(nullptr));
    EXPECT_EQ(countFilesWithPrefix(m_dir, "world.heightmap."), 2) << "a scene without terrain";

    EXPECT_TRUE(save(&terrain));
    EXPECT_EQ(countFilesWithPrefix(m_dir, "world.heightmap."), 1);
    EXPECT_EQ(countFilesWithPrefix(m_dir, "world.splatmap."), 1);
}

// 3D_E-1536: a drive that never confirms a flush must not fill up. The files of
// the scene file just replaced stay, which a power cut could bring back.
TEST_F(AutoSaveGlTest, SavesThatAreNeverDurableDoNotPileUp_1536)
{
    Scene scene("World");
    ResourceManager resources;
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(TerrainConfig{}));
    const fs::path path = m_dir / "world.scene";
    const auto filesNamed = [&]()
    {
        nlohmann::json j;
        std::ifstream(path) >> j;
        return std::pair{m_dir / j["terrain"]["heightmap_file"].get<std::string>(),
                         m_dir / j["terrain"]["splatmap_file"].get<std::string>()};
    };
    ASSERT_TRUE(SceneSerializer::saveScene(scene, path, resources, nullptr, &terrain).success);
    for (int i = 0; i < 5; ++i)
    {
        const auto before = filesNamed();
        AtomicWrite::TestHooks::forceNextWriteFailure(AtomicWrite::Status::DirFsyncFailed, 2);
        const SceneSerializerResult result =
            SceneSerializer::saveScene(scene, path, resources, nullptr, &terrain);
        ASSERT_TRUE(result.success);
        ASSERT_FALSE(result.isDurable);

        const auto now = filesNamed();
        ASSERT_NE(now.first, before.first);
        for (const fs::path& file : {before.first, before.second, now.first, now.second})
        {
            EXPECT_TRUE(fs::exists(file)) << file << " after save " << i;
        }
        EXPECT_EQ(countFilesWithPrefix(m_dir, "world.heightmap."), 2) << "after save " << i;
        EXPECT_EQ(countFilesWithPrefix(m_dir, "world.splatmap."), 2) << "after save " << i;
    }
}

TEST_F(AutoSaveGlTest, RemoveAutoSaveFilesTakesTheSideFilesToo_0851)
{
    Scene scene("Crashed");
    ResourceManager resources;
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(TerrainConfig{}));
    const fs::path path = m_dir / "autosave.scene";
    ASSERT_TRUE(FileMenu::writeAutoSave(scene, path, resources, nullptr, &terrain, nullptr).success);
    std::ofstream(m_dir / "autosave.path") << "/some/where.scene";
    std::ofstream(m_dir / "keepme.heightmap.1-1.r32") << "x";  // another scene's file

    FileMenu::removeAutoSaveFiles(path);

    EXPECT_FALSE(fs::exists(path));
    EXPECT_FALSE(fs::exists(m_dir / "autosave.path"));
    EXPECT_EQ(countFilesWithPrefix(m_dir, "autosave."), 0);
    EXPECT_TRUE(fs::exists(m_dir / "keepme.heightmap.1-1.r32"));
}

TEST_F(AutoSaveGlTest, FailedAutoSaveLeavesThePreviousOneUsable_0851)
{
    Scene scene("Crashed");
    scene.createEntity("First");
    ResourceManager resources;
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(TerrainConfig{}));
    const fs::path path = m_dir / "autosave.scene";
    ASSERT_TRUE(FileMenu::writeAutoSave(scene, path, resources, nullptr, &terrain, nullptr).success);

    // Block the next heightmap write by occupying its name is not possible
    // (the epoch is unique), so make the directory read-only instead.
    fs::permissions(m_dir, fs::perms::owner_read | fs::perms::owner_exec);
    const bool failed = !FileMenu::writeAutoSave(scene, path, resources, nullptr, &terrain, nullptr).success;
    fs::permissions(m_dir, fs::perms::owner_all);
    if (!failed)
    {
        GTEST_SKIP() << "directory permissions not enforced here (running as root?)";
    }

    Scene restored("Empty");
    Terrain restoredTerrain;
    SceneSerializerResult loaded = SceneSerializer::loadScene(
        restored, path, resources, nullptr, &restoredTerrain, nullptr);
    ASSERT_TRUE(loaded.success) << loaded.errorMessage;
    EXPECT_NE(restored.findEntity("First"), nullptr);
    EXPECT_TRUE(restoredTerrain.isInitialized());
}

// ---------------------------------------------------------------------------
// RecentFiles tests
// ---------------------------------------------------------------------------

class RecentFilesTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        // Unique per-process: see rationale in test_scene_serializer.cpp.
        m_testDir = fs::temp_directory_path()
                  / ("vestige_test_recent_" + Testing::vestigeTestStamp());
        fs::create_directories(m_testDir);

        // Phase 10.9 Slice 18 follow-up: `RecentFiles::addPath` calls
        // `save()` automatically (recent_files.cpp:135), so any test
        // that addPaths persists to disk. Without sandboxing
        // XDG_CONFIG_HOME, that disk write lands in the user's real
        // `~/.config/vestige/recent_files.json` and pollutes the
        // editor's recent-scenes list with test temp paths. Mirror
        // the pattern from `test_atomic_write_routing.cpp`'s
        // RecentFilesAtomicWriteTest.
        m_xdgRoot = fs::temp_directory_path()
                  / ("vestige_recent_xdg_" + Testing::vestigeTestStamp());
        std::error_code ec;
        fs::remove_all(m_xdgRoot, ec);
        fs::create_directories(m_xdgRoot);

        const char* prev = std::getenv("XDG_CONFIG_HOME");
        m_prevXdg = prev ? prev : "";
        // .string() — fs::path::c_str() is const wchar_t* on Windows; setenv needs char*.
        setenv("XDG_CONFIG_HOME", m_xdgRoot.string().c_str(), 1);
        // Cross-platform config redirect (XDG_CONFIG_HOME is POSIX-only; Windows
        // uses %LOCALAPPDATA%). Matches the POSIX getConfigDir() = <xdg>/vestige.
        setenv("VESTIGE_CONFIG_DIR", (m_xdgRoot / "vestige").string().c_str(), 1);
    }

    void TearDown() override
    {
        unsetenv("VESTIGE_CONFIG_DIR");
        if (m_prevXdg.empty())
        {
            unsetenv("XDG_CONFIG_HOME");
        }
        else
        {
            setenv("XDG_CONFIG_HOME", m_prevXdg.c_str(), 1);
        }
        std::error_code ec;
        fs::remove_all(m_xdgRoot, ec);
        fs::remove_all(m_testDir, ec);
    }

    /// @brief Creates a dummy file at the given path.
    void createDummyFile(const fs::path& path)
    {
        std::ofstream out(path);
        out << "dummy";
    }

    fs::path m_testDir;
    fs::path m_xdgRoot;
    std::string m_prevXdg;
};

TEST_F(RecentFilesTest, StartsEmpty)
{
    RecentFiles rf;
    EXPECT_TRUE(rf.getPaths().empty());
}

TEST_F(RecentFilesTest, AddPathInsertsAtFront)
{
    RecentFiles rf;

    fs::path a = m_testDir / "a.scene";
    fs::path b = m_testDir / "b.scene";
    createDummyFile(a);
    createDummyFile(b);

    rf.addPath(a);
    rf.addPath(b);

    ASSERT_EQ(rf.getPaths().size(), 2u);
    EXPECT_EQ(rf.getPaths()[0], fs::absolute(b));
    EXPECT_EQ(rf.getPaths()[1], fs::absolute(a));
}

TEST_F(RecentFilesTest, AddDuplicateMovesToFront)
{
    RecentFiles rf;

    fs::path a = m_testDir / "a.scene";
    fs::path b = m_testDir / "b.scene";
    createDummyFile(a);
    createDummyFile(b);

    rf.addPath(a);
    rf.addPath(b);
    rf.addPath(a);  // Move 'a' back to front

    ASSERT_EQ(rf.getPaths().size(), 2u);
    EXPECT_EQ(rf.getPaths()[0], fs::absolute(a));
    EXPECT_EQ(rf.getPaths()[1], fs::absolute(b));
}

TEST_F(RecentFilesTest, RemovePathWorks)
{
    RecentFiles rf;

    fs::path a = m_testDir / "a.scene";
    createDummyFile(a);

    rf.addPath(a);
    EXPECT_EQ(rf.getPaths().size(), 1u);

    rf.removePath(a);
    EXPECT_TRUE(rf.getPaths().empty());
}

TEST_F(RecentFilesTest, ClearRemovesAll)
{
    RecentFiles rf;

    fs::path a = m_testDir / "a.scene";
    fs::path b = m_testDir / "b.scene";
    createDummyFile(a);
    createDummyFile(b);

    rf.addPath(a);
    rf.addPath(b);
    EXPECT_EQ(rf.getPaths().size(), 2u);

    rf.clear();
    EXPECT_TRUE(rf.getPaths().empty());
}

TEST_F(RecentFilesTest, EnforcesMaxEntries)
{
    RecentFiles rf;

    // Create more files than MAX_ENTRIES
    for (size_t i = 0; i < RecentFiles::MAX_ENTRIES + 5; ++i)
    {
        fs::path p = m_testDir / ("scene_" + std::to_string(i) + ".scene");
        createDummyFile(p);
        rf.addPath(p);
    }

    EXPECT_EQ(rf.getPaths().size(), RecentFiles::MAX_ENTRIES);
}

TEST_F(RecentFilesTest, GetConfigDirReturnsValidPath)
{
    fs::path configDir = RecentFiles::getConfigDir();
    EXPECT_FALSE(configDir.empty());
    // Should end with "vestige"
    EXPECT_EQ(configDir.filename(), "vestige");
}

// ---------------------------------------------------------------------------
// Telling the user about a damaged scene (3D_E-1097, 3D_E-1098, 3D_E-1143)
// ---------------------------------------------------------------------------

TEST(FileMenuLoadProblem, SaysWhatHappened_1097_1143)
{
    SceneSerializerResult result;
    result.success = true;
    EXPECT_EQ(FileMenu::describeLoadProblem("/scenes/garden.scene", result), "");

    result.warningCount = 3;
    const std::string damaged = FileMenu::describeLoadProblem("/scenes/garden.scene", result);
    EXPECT_NE(damaged.find("garden.scene"), std::string::npos);
    EXPECT_NE(damaged.find("3 values or parts of it could not be used. They were set to a "
                           "default or left out."), std::string::npos) << damaged;
    EXPECT_NE(damaged.find("Saving over the file makes that permanent."), std::string::npos);

    result.warningCount = 1;
    const std::string one = FileMenu::describeLoadProblem("/scenes/garden.scene", result);
    EXPECT_NE(one.find("1 value or part of it could not be used. It was set to a default or "
                       "left out."), std::string::npos) << one;

    result.success = false;
    result.errorMessage = "JSON parse error";
    const std::string failed = FileMenu::describeLoadProblem("/scenes/garden.scene", result);
    EXPECT_NE(failed.find("could not be opened"), std::string::npos);
    EXPECT_NE(failed.find("JSON parse error"), std::string::npos);
}

TEST_F(RecentFilesTest, ReportLoadShowsADialogOnlyForAProblem_1097_1143)
{
    FileMenu menu;
    SceneSerializerResult result;
    result.success = true;
    menu.reportLoad("a.scene", result);
    EXPECT_FALSE(menu.hasLoadProblemToShow());
    result.warningCount = 1;
    menu.reportLoad("a.scene", result);
    EXPECT_TRUE(menu.hasLoadProblemToShow());
}

// ---------------------------------------------------------------------------
// Background autosave (3D_E-1187)
// ---------------------------------------------------------------------------

namespace
{

/// A menu with a scene heavy enough that its autosave takes a while to write.
struct HeavyAutoSave
{
    HeavyAutoSave()
    {
        std::vector<FoliageInstanceRef> grass(30000);
        for (size_t i = 0; i < grass.size(); ++i)
        {
            grass[i].chunkKey = FoliageManager::packChunkKey(0, 0);
            grass[i].typeId = 0;
            grass[i].instance.position = glm::vec3(static_cast<float>(i) * 0.0005f, 0.0f, 1.0f);
        }
        foliage.restoreFoliage(grass);
        menu.setResourceManager(&resources);
        menu.setFoliageManager(&foliage);
    }

    ResourceManager resources;
    FoliageManager foliage;
    Scene scene{"Heavy"};
    FileMenu menu;
};

} // namespace

// Quitting on purpose removes the autosave. If the write were still running it
// would put the file back, and the next start would offer a false recovery.
TEST_F(RecentFilesTest, QuittingDuringAnAutosaveLeavesNoFile_1187)
{
    HeavyAutoSave heavy;
    heavy.menu.performAutoSave(heavy.scene);
    heavy.menu.requestQuit();
    EXPECT_FALSE(heavy.menu.isAutoSaving());
    EXPECT_FALSE(fs::exists(RecentFiles::getConfigDir() / "autosave.scene"));
    EXPECT_FALSE(fs::exists(RecentFiles::getConfigDir() / "autosave.path"));
}

// Two autosaves in a row, and closing the menu, each wait for the write before
// them: the file left behind is whole and is the later one. Two writes at once
// would share the file's temporary copy.
TEST_F(RecentFilesTest, SecondAutosaveWaitsAndTheLaterSceneWins_1187)
{
    const fs::path file = RecentFiles::getConfigDir() / "autosave.scene";
    const LogLevel levelBefore = Logger::getLevel();
    Logger::setLevel(LogLevel::Debug);
    Logger::clearEntries();
    {
        HeavyAutoSave heavy;
        heavy.menu.performAutoSave(heavy.scene);
        heavy.scene.createEntity("Later");
        heavy.menu.performAutoSave(heavy.scene);
    }
    Logger::setLevel(levelBefore);
    std::string order;
    for (const LogEntry& entry : Logger::getEntries())
    {
        order += entry.message == "Auto-save: started" ? "start " : "";
        order += entry.message.rfind("Auto-saved to", 0) == 0 ? "written " : "";
    }
    EXPECT_EQ(order, "start written start written ");
    Scene loaded;
    ResourceManager resources;
    FoliageManager foliage;
    const SceneSerializerResult result =
        SceneSerializer::loadScene(loaded, file, resources, &foliage);
    ASSERT_TRUE(result.success) << result.errorMessage;
    EXPECT_NE(loaded.findEntity("Later"), nullptr);
    EXPECT_EQ(foliage.getTotalFoliageCount(), 30000);
}
