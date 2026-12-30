// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_update_carry.cpp
/// @brief After a Windows update the user's own files reach the new folder and
///        the old one stays until the update helper is done with it (3D_E-1537,
///        3D_E-1538). Plain folders, so it runs on every platform.

#include <gtest/gtest.h>

#include "core/logger.h"
#include "update/setup_session.h"
#include "update/stop_signal.h"
#include "update/update_carry.h"
#include "update/update_cleanup.h"
#include "update/update_folders.h"
#include "utils/atomic_write.h"
#include "utils/sha256.h"

#include "test_helpers.h"
#include "wine_check.h"

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

namespace Vestige::Update::Test
{
namespace
{

using namespace std::chrono_literals;

const fs::path HEBREW_NAME = fs::u8path(u8"assets/models/דגם.glb");

class UpdateCarryTest : public ::testing::Test
{
protected:
    fs::path m_root;
    fs::path m_install;  ///< The new version.
    fs::path m_old;      ///< The version the update replaced.
    StopSignal m_stop;

    void SetUp() override
    {
        m_root = fs::temp_directory_path()
               / ("vestige_update_carry_" + ::Vestige::Testing::vestigeTestStamp());
        fs::remove_all(m_root);
        m_install = m_root / "vestige";
        m_old = m_root / "vestige.old";
        write(m_install / "vestige.exe", "new program");
        write(m_install / "assets/shaders/scene.vert", "new shader");
        write(m_old / "vestige.exe", "old program");
        write(m_old / "dropped.dll", "a library the new version does not use");
        write(m_old / "assets/shaders/scene.vert", "old shader");
        write(m_old / "assets/shaders/dropped.vert", "a shader the new version does not use");
    }
    void TearDown() override
    {
        std::error_code ec;
        for (const auto& entry : fs::recursive_directory_iterator(m_root, ec))
        {
            if (!entry.is_symlink())
            {
                fs::permissions(entry.path(), fs::perms::owner_all, fs::perm_options::add, ec);
            }
        }
        fs::remove_all(m_root, ec);
    }

    static std::string read(const fs::path& p)
    {
        std::ifstream in(p, std::ios::binary);
        std::stringstream s;
        s << in.rdbuf();
        return s.str();
    }
    static void write(const fs::path& p, const std::string& text)
    {
        fs::create_directories(p.parent_path());
        std::ofstream(p, std::ios::binary) << text;
    }
    /// Lists what the old folder holds now as shipped.
    void writeManifest() const
    {
        std::string text;
        for (const auto& entry : fs::recursive_directory_iterator(m_old))
        {
            if (entry.is_regular_file())
            {
                const std::string content = read(entry.path());
                text += sha256Hex(content.data(), content.size()) + "  "
                      + entry.path().lexically_relative(m_old).generic_u8string() + "\n";
            }
        }
        write(m_old / RELEASE_MANIFEST_NAME, text);
    }
    /// The whole job, with a watch short enough for a test.
    void finishUpdate()
    {
        cleanupAfterUpdate(InstallKind::WindowsZip, m_install, m_stop, 1ms);
    }
    static std::ptrdiff_t entriesIn(const fs::path& folder)
    {
        std::error_code ec;
        return std::distance(fs::directory_iterator(folder, ec), fs::directory_iterator{});
    }
    static std::map<fs::path, std::string> contentsOf(const fs::path& folder)
    {
        std::map<fs::path, std::string> contents;
        for (const auto& entry : fs::recursive_directory_iterator(folder))
        {
            if (entry.is_regular_file())
            {
                contents[entry.path().lexically_relative(folder)] = read(entry.path());
            }
        }
        return contents;
    }
};

// 3D_E-1537
TEST_F(UpdateCarryTest, AddedFilesAreCarriedFromAVersionWithoutAManifest)
{
    write(m_old / "assets/prefabs/chair.json", "my chair");
    write(m_old / "assets/textures/mine.png", "my texture");
    write(m_old / HEBREW_NAME, "my model");

    finishUpdate();

    EXPECT_EQ(read(m_install / "assets/prefabs/chair.json"), "my chair");
    EXPECT_EQ(read(m_install / "assets/textures/mine.png"), "my texture");
    EXPECT_EQ(read(m_install / HEBREW_NAME), "my model");
    EXPECT_EQ(read(m_install / "vestige.exe"), "new program");
    EXPECT_EQ(read(m_install / "assets/shaders/scene.vert"), "new shader");
    // Nothing says that the user did not add or change these.
    EXPECT_EQ(read(m_install / "dropped.dll"), "a library the new version does not use");
    EXPECT_EQ(read(m_install / "your-files-from-1/assets/shaders/scene.vert"), "old shader");
    EXPECT_FALSE(fs::exists(m_old));
}

// The new version's manifest tells what an old folder without one holds of it.
TEST_F(UpdateCarryTest, WithoutAManifestOnlyWhatTheNewVersionShipsIsNotCarried)
{
    const std::string shader = "new shader";
    write(m_install / RELEASE_MANIFEST_NAME, sha256Hex(shader.data(), shader.size())
                                                 + "  assets/shaders/scene.vert\n");
    write(m_old / "assets/shaders/scene.vert", shader);
    fs::remove(m_install / "assets/shaders/scene.vert");
    finishUpdate();
    EXPECT_FALSE(fs::exists(m_install / "assets/shaders/scene.vert"));
    EXPECT_FALSE(fs::exists(m_old));
}

// Going back file by file leaves a held file in the old folder and the manifest in
// the other one, so the next version ships a file of that name.
TEST_F(UpdateCarryTest, AChangedShippedFileLeftAloneInAnOldFolderIsKept)
{
    fs::remove_all(m_old);
    write(m_root / "vestige.old-kept-1/assets/shaders/scene.vert", "my shader");
    write(m_root / "vestige.old-kept-1/my tool.exe", "my own program");
    ASSERT_TRUE(noteAsVestiges(m_root / "vestige.old-kept-1"));
    finishUpdate();
    EXPECT_EQ(read(m_install / "your-files-from-1/assets/shaders/scene.vert"), "my shader");
    EXPECT_EQ(read(m_install / "my tool.exe"), "my own program");
    EXPECT_FALSE(fs::exists(m_root / "vestige.old-kept-1"));
}

TEST_F(UpdateCarryTest, FoldersNotProvenToBeVestigesAreLeftAlone)
{
    fs::remove_all(m_old);
    write(m_old / "tool.exe", "another program");
    write(m_old / "settings.txt", "its settings");
    write(m_root / "vestige.old-kept-1/letters.txt", "the user's");
    write(m_root / "vestige.old-kept-1" / RELEASE_MANIFEST_NAME, "another program's list");
    write(m_root / "vestige.old-done-1/photo.jpg", "the user's");
    write(m_root / "vestige.old-done-1" / VESTIGE_FOLDER_NOTE_NAME, "my notes on Vestige");
    const auto before = contentsOf(m_root);
    Logger::clearEntries();
    finishUpdate();
    EXPECT_EQ(contentsOf(m_root), before);
    int named = 0;
    for (const LogEntry& entry : Logger::getEntries())
    {
        named += entry.message.find("vestige.old") != std::string::npos ? 1 : 0;
    }
    EXPECT_EQ(named, 2) << "the user is told of the two that could hold files of theirs";
}

TEST_F(UpdateCarryTest, AFileOfTheUsersWithTheNotesNameIsCarried)
{
    writeManifest();
    write(m_old / VESTIGE_FOLDER_NOTE_NAME, "my notes on Vestige");
    finishUpdate();
    EXPECT_EQ(read(m_install / VESTIGE_FOLDER_NOTE_NAME), "my notes on Vestige");
    EXPECT_FALSE(fs::exists(m_old));
}

// 3D_E-1537
TEST_F(UpdateCarryTest, AddedFilesAreCarriedFromAVersionWithAManifest)
{
    writeManifest();
    write(m_old / "assets/prefabs/chair.json", "my chair");
    write(m_old / "assets/textures/mine.png", "my texture");
    write(m_old / HEBREW_NAME, "my model");

    finishUpdate();

    EXPECT_EQ(read(m_install / "assets/prefabs/chair.json"), "my chair");
    EXPECT_EQ(read(m_install / "assets/textures/mine.png"), "my texture");
    EXPECT_EQ(read(m_install / HEBREW_NAME), "my model");
    // Files the old version shipped are not the user's.
    EXPECT_FALSE(fs::exists(m_install / "dropped.dll"));
    EXPECT_FALSE(fs::exists(m_install / "assets/shaders/dropped.vert"));
    EXPECT_FALSE(fs::exists(m_install / RELEASE_MANIFEST_NAME));
    EXPECT_FALSE(fs::exists(m_install / "your-files-from-1"));
    EXPECT_FALSE(fs::exists(m_old));
}

TEST_F(UpdateCarryTest, AShippedFileTheUserChangedIsKeptBesideTheNewOne)
{
    writeManifest();
    write(m_old / "assets/shaders/scene.vert", "my shader");

    finishUpdate();

    EXPECT_EQ(read(m_install / "assets/shaders/scene.vert"), "new shader");
    EXPECT_EQ(read(m_install / "your-files-from-1/assets/shaders/scene.vert"), "my shader");
    EXPECT_FALSE(fs::exists(m_old));
}

TEST_F(UpdateCarryTest, ANameTheNewVersionShipsIsNotOverwritten)
{
    for (const char* name : {"assets/prefabs/chair.json", "assets/materials/chair.json"})
    {
        write(m_old / name, "my chair");
        write(m_install / name, "shipped chair");
    }
    write(m_old / "assets/prefabs/same.json", "the same");
    write(m_install / "assets/prefabs/same.json", "the same");

    finishUpdate();

    for (const char* name : {"assets/prefabs/chair.json", "assets/materials/chair.json"})
    {
        EXPECT_EQ(read(m_install / name), "shipped chair");
        EXPECT_EQ(read(m_install / "your-files-from-1" / name), "my chair");
    }
    EXPECT_FALSE(fs::exists(m_install / "your-files-from-1/assets/prefabs/same.json"));
}

TEST_F(UpdateCarryTest, AFileIsKeptWhereTheNewVersionHasAFolderOfThatName)
{
    write(m_old / "assets/mine", "my file");
    write(m_install / "assets/mine/shipped.txt", "shipped");

    finishUpdate();

    EXPECT_EQ(read(m_install / "your-files-from-1/assets/mine"), "my file");
    EXPECT_EQ(read(m_install / "assets/mine/shipped.txt"), "shipped");
}

TEST_F(UpdateCarryTest, AFailedCopyIsReported)
{
    write(m_old / "assets/prefabs/chair.json", "my chair");
    // A file where the folder for unfinished copies has to go.
    write(m_root / "blocked", "");

    std::vector<CarrySource> sources{{m_old, planCarry(m_old, m_install, m_stop)}};
    ASSERT_TRUE(sources[0].plan.complete);
    carryUserFiles(sources, m_install, m_root / "blocked", m_stop);

    EXPECT_FALSE(sources[0].hasArrived);
    EXPECT_FALSE(fs::exists(m_install / "assets/prefabs/chair.json"));
}

TEST_F(UpdateCarryTest, AFileThatCannotBeCopiedKeepsTheOldFolder)
{
    const fs::path locked = m_old / "assets/prefabs/locked.json";
    write(locked, "my locked prefab");
    write(m_old / "assets/prefabs/chair.json", "my chair");
    fs::permissions(locked, fs::perms::none);
    if (std::ifstream(locked).good())
    {
        GTEST_SKIP() << "this system or user can read a file with no permissions";
    }

    finishUpdate();

    EXPECT_EQ(read(m_install / "assets/prefabs/chair.json"), "my chair");
    ASSERT_TRUE(fs::exists(locked)) << "the only copy was deleted";

    // The next start tries again.
    fs::permissions(locked, fs::perms::owner_read);
    finishUpdate();
    EXPECT_EQ(read(m_install / "assets/prefabs/locked.json"), "my locked prefab");
    EXPECT_FALSE(fs::exists(m_old));
}

TEST_F(UpdateCarryTest, StoppedHalfWayTheNextStartFinishesTheJob)
{
    writeManifest();
    write(m_old / "assets/prefabs/a.json", "first");
    write(m_old / "assets/prefabs/b.json", "second");
    const auto before = contentsOf(m_old);

    // One file done, one half written, then the program is killed.
    std::vector<CarrySource> sources{{m_old, planCarry(m_old, m_install, m_stop)}};
    std::vector<fs::path>& files = sources[0].plan.userFiles;
    ASSERT_EQ(files.size(), 2u);
    files.resize(1);
    ASSERT_EQ(files[0], fs::path("assets/prefabs/a.json"));
    carryUserFiles(sources, m_install, m_root / "vestige.update-carry-1", m_stop);
    write(m_root / "vestige.update-carry-1/unfinished", "sec");
    fs::last_write_time(m_root / "vestige.update-carry-1",
                        fs::file_time_type::clock::now() - 48h);
    EXPECT_EQ(contentsOf(m_old), before) << "the old folder must stay whole";

    {
        UpdateCleanup cleanup(InstallKind::WindowsZip, m_install, {}, {}, 1ms);
        // The old folder first: a listing made while it is being renamed can
        // miss both of its names.
        for (int i = 0; i < 1000 && (fs::exists(m_old) || entriesIn(m_root) != 1); ++i)
        {
            std::this_thread::sleep_for(10ms);
        }
    }

    EXPECT_EQ(read(m_install / "assets/prefabs/a.json"), "first");
    EXPECT_EQ(read(m_install / "assets/prefabs/b.json"), "second");
    EXPECT_FALSE(fs::exists(m_install / "your-files-from-1")) << "a file was carried twice";
    EXPECT_FALSE(fs::exists(m_old));
    EXPECT_EQ(entriesIn(m_root), 1) << "something was left beside the install";
}

TEST_F(UpdateCarryTest, AStopKeepsTheOldFolderWhole)
{
    write(m_old / "assets/prefabs/chair.json", "my chair");
    const auto before = contentsOf(m_old);
    m_stop.request();
    finishUpdate();
    EXPECT_EQ(contentsOf(m_old), before);
}

// 3D_E-1538: the helper watches the new version for 20 s and goes back to the
// old folder if it fails, so that folder must still be there and whole.
TEST_F(UpdateCarryTest, TheOldFolderStaysWholeWhileTheHelperMayGoBackToIt)
{
    EXPECT_GE(UPDATE_WATCH_TIME, 40s);
    write(m_old / "assets/prefabs/chair.json", "my chair");
    const auto before = contentsOf(m_old);

    std::chrono::steady_clock::time_point stopping;
    {
        UpdateCleanup cleanup(InstallKind::WindowsZip, m_install, {});
        for (int i = 0; i < 1000 && !fs::exists(m_install / "assets/prefabs/chair.json"); ++i)
        {
            std::this_thread::sleep_for(10ms);
        }
        std::this_thread::sleep_for(500ms);  // time to delete it, were it going to
        stopping = std::chrono::steady_clock::now();
    }
    EXPECT_LT(std::chrono::steady_clock::now() - stopping, 5s) << "closing the program waited";
    EXPECT_EQ(read(m_install / "assets/prefabs/chair.json"), "my chair");
    ASSERT_TRUE(fs::exists(m_old));
    EXPECT_EQ(contentsOf(m_old), before);
}

TEST_F(UpdateCarryTest, AReadOnlyFileIsCarriedAndTheOldFolderStillDeleted)
{
    write(m_old / "assets/prefabs/chair.json", "my chair");
    fs::permissions(m_old / "assets/prefabs/chair.json", fs::perms::owner_read);
    fs::permissions(m_old / "assets/prefabs", fs::perms::owner_read | fs::perms::owner_exec);
    finishUpdate();
    EXPECT_EQ(read(m_install / "assets/prefabs/chair.json"), "my chair");
    EXPECT_FALSE(fs::exists(m_old));
    EXPECT_FALSE(fs::exists(m_root / "vestige.old-done-1"));
}

TEST_F(UpdateCarryTest, FoldersTheHelperMovedAsideAreCarriedToo)
{
    write(m_old / "assets/prefabs/chair.json", "newer chair");
    write(m_root / "vestige.old-kept-1/assets/prefabs/chair.json", "older chair");
    write(m_root / "vestige.old-kept-1/assets/prefabs/lamp.json", "my lamp");
    fs::last_write_time(m_root / "vestige.old-kept-1/assets/prefabs/chair.json",
                        fs::file_time_type::clock::now() - 1h);
    ASSERT_TRUE(noteAsVestiges(m_root / "vestige.old-kept-1"));
    write(m_root / "vestige.old-photos/me.jpg", "not Vestige's");

    finishUpdate();

    EXPECT_EQ(read(m_install / "assets/prefabs/chair.json"), "newer chair");
    EXPECT_EQ(read(m_install / "your-files-from-1/assets/prefabs/chair.json"), "older chair");
    EXPECT_EQ(read(m_install / "assets/prefabs/lamp.json"), "my lamp");
    EXPECT_FALSE(fs::exists(m_root / "vestige.old-kept-1"));
    EXPECT_TRUE(fs::exists(m_root / "vestige.old-photos/me.jpg"));
}

// Worked on in a version that was then set aside, and an older one came back.
TEST_F(UpdateCarryTest, TheFileChangedLastTakesThePath)
{
    write(m_old / "assets/prefabs/chair.json", "older chair");
    write(m_root / "vestige.old-kept-1/assets/prefabs/chair.json", "newer chair");
    ASSERT_TRUE(noteAsVestiges(m_root / "vestige.old-kept-1"));
    fs::last_write_time(m_old / "assets/prefabs/chair.json",
                        fs::file_time_type::clock::now() - 1h);
    finishUpdate();
    EXPECT_EQ(read(m_install / "assets/prefabs/chair.json"), "newer chair");
    EXPECT_EQ(read(m_install / "your-files-from-1/assets/prefabs/chair.json"), "older chair");
}

// Setup's helper copies without a window; the Console says it at the next start.
TEST_F(UpdateCarryTest, AFileThatWasKeptBesideBeforeTheStartIsReportedOnce)
{
    const auto warnings = []
    {
        int count = 0;
        for (const LogEntry& entry : Logger::getEntries())
        {
            count += entry.level == LogLevel::Warning
                             && entry.message.find("your-files-from-1") != std::string::npos
                         ? 1
                         : 0;
        }
        return count;
    };
    writeManifest();
    write(m_old / "assets/shaders/scene.vert", "my shader");
    std::vector<CarrySource> sources{{m_old, planCarry(m_old, m_install, m_stop)}};
    carryUserFiles(sources, m_install, m_root / "temp", m_stop);

    Logger::clearEntries();
    finishUpdate();
    EXPECT_EQ(warnings(), 1);
    finishUpdate();
    EXPECT_EQ(warnings(), 1);
}

// The update helper goes back file by file, and a file held open stays behind.
TEST_F(UpdateCarryTest, AFileThatIsAllAnOldFolderHoldsIsCarried)
{
    fs::remove_all(m_old);
    write(m_old / "assets/prefabs/chair.json", "my chair");
    ASSERT_TRUE(noteAsVestiges(m_old));
    finishUpdate();
    EXPECT_EQ(read(m_install / "assets/prefabs/chair.json"), "my chair");
    EXPECT_FALSE(fs::exists(m_old));
}

// Its original is deleted next, and a power cut could still empty the copy.
TEST_F(UpdateCarryTest, ACopyThatIsNotOnTheDiskDoesNotCount)
{
    writeManifest();
    write(m_old / "assets/prefabs/chair.json", "my chair");
    AtomicWrite::TestHooks::forceNextFlushFailure();
    finishUpdate();
    AtomicWrite::TestHooks::clearForcedFailure();
    EXPECT_FALSE(fs::exists(m_install / "assets/prefabs/chair.json"));
    EXPECT_EQ(read(m_old / "assets/prefabs/chair.json"), "my chair");
}

TEST_F(UpdateCarryTest, ADeleteCutShortIsFinishedNotCarried)
{
    fs::remove_all(m_old);
    write(m_root / "vestige.old-done-1/assets/shaders/dropped.vert", "shipped once");
    ASSERT_TRUE(noteAsVestiges(m_root / "vestige.old-done-1"));
    finishUpdate();
    EXPECT_FALSE(fs::exists(m_root / "vestige.old-done-1"));
    EXPECT_FALSE(fs::exists(m_install / "assets/shaders/dropped.vert"));
}

TEST_F(UpdateCarryTest, OnlyAWindowsInstallIsTouched)
{
    write(m_old / "assets/prefabs/chair.json", "my chair");
    for (const InstallKind kind : {InstallKind::None, InstallKind::AppImage, InstallKind::Tarball})
    {
        cleanupAfterUpdate(kind, m_install, m_stop, 1ms);
        EXPECT_TRUE(fs::exists(m_old));
        EXPECT_FALSE(fs::exists(m_install / "assets/prefabs/chair.json"));
    }
}

// 3D_E-S0803: the .msi's helper leaves the old folder too.
TEST_F(UpdateCarryTest, AnMsiInstallIsTidiedAsAZipIs)
{
    write(m_old / "assets/prefabs/chair.json", "my chair");
    cleanupAfterUpdate(InstallKind::WindowsMsi, m_install, m_stop, 1ms);
    EXPECT_FALSE(fs::exists(m_old));
    EXPECT_EQ(read(m_install / "assets/prefabs/chair.json"), "my chair");
}

TEST_F(UpdateCarryTest, ALinkIsNeverFollowed)
{
    write(m_root / "library/big.glb", "the user's own library");
    std::error_code ec;
    fs::create_directory_symlink(m_root / "library", m_old / "assets/linked", ec);
    if (ec)
    {
        GTEST_SKIP() << "this account may not make links: " << ec.message();
    }

    const CarryPlan plan = planCarry(m_old, m_install, m_stop);
    EXPECT_EQ(plan.links, std::vector<fs::path>{fs::path("assets/linked")});
    for (const fs::path& file : plan.userFiles)
    {
        EXPECT_NE(file.filename(), "big.glb");
    }
    std::vector<CarrySource> sources{{m_old, plan}};
    carryUserFiles(sources, m_install, m_root / "temp", m_stop);
    EXPECT_FALSE(fs::exists(fs::symlink_status(m_install / "assets/linked")))
        << "a link in the new folder while the helper may still delete that folder";

    finishUpdate();
    EXPECT_FALSE(fs::exists(m_old));
    EXPECT_EQ(read(m_root / "library/big.glb"), "the user's own library");
    EXPECT_TRUE(fs::is_symlink(m_install / "assets/linked"));
}

TEST_F(UpdateCarryTest, ALinkWhosePlaceIsTakenIsKeptBeside)
{
    write(m_root / "library/big.glb", "the user's own library");
    std::error_code ec;
    fs::create_directory_symlink(m_root / "library", m_old / "assets/linked", ec);
    if (ec)
    {
        GTEST_SKIP() << "this account may not make links: " << ec.message();
    }
    write(m_install / "assets/linked", "a file of the new version");
    finishUpdate();
    EXPECT_FALSE(fs::exists(m_old));
    EXPECT_TRUE(fs::is_symlink(m_install / "your-files-from-1/assets/linked"));
    EXPECT_EQ(read(m_root / "library/big.glb"), "the user's own library");
}

// The files go all the same: they would bring back what the user has since deleted.
TEST_F(UpdateCarryTest, ALinkThatCannotBeMovedStaysAloneUntilItCan)
{
    write(m_root / "library/big.glb", "the user's own library");
    writeManifest();
    std::error_code ec;
    fs::create_directory_symlink(m_root / "library", m_old / "assets/linked", ec);
    fs::permissions(m_install / "assets", fs::perms::owner_read | fs::perms::owner_exec);
    if (ec || std::ofstream(m_install / "assets/probe").is_open())
    {
        GTEST_SKIP() << "this system or user can write to a read-only folder, or make no link";
    }
    Logger::clearEntries();
    finishUpdate();
    EXPECT_TRUE(fs::is_symlink(m_old / "assets/linked"));
    EXPECT_FALSE(fs::exists(m_old / "vestige.exe"));
    bool isTargetLogged = false;
    for (const LogEntry& entry : Logger::getEntries())
    {
        isTargetLogged = isTargetLogged
                         || entry.message.find((m_root / "library").string()) != std::string::npos;
    }
    EXPECT_TRUE(isTargetLogged);

    fs::permissions(m_install / "assets", fs::perms::owner_all);
    finishUpdate();
    EXPECT_TRUE(fs::is_symlink(m_install / "assets/linked"));
    EXPECT_FALSE(fs::exists(m_old));
    EXPECT_EQ(read(m_root / "library/big.glb"), "the user's own library");
}

/// The update helper went back to the old version file by file, because another program
/// held a file open. What could not go back is in the old folder, with the helper's note.
class CleanupAfterGoingBackTest : public UpdateCarryTest
{
protected:
    const fs::path m_shader = "assets/shaders/scene.vert";

    void SetUp() override
    {
        UpdateCarryTest::SetUp();
        writeManifest();
        fs::remove_all(m_install);
        fs::rename(m_old, m_install);
        write(m_old / VESTIGE_FOLDER_NOTE_NAME,
              "Vestige's update made this folder and may delete it.");
    }
    void leaveInOld(const fs::path& relative, const std::string& newVersions)
    {
        fs::create_directories((m_old / relative).parent_path());
        fs::rename(m_install / relative, m_old / relative);
        write(m_install / relative, newVersions);
    }
};

TEST_F(CleanupAfterGoingBackTest, WhatCouldNotGoBackIsPutBack)
{
    leaveInOld(m_shader, "new shader");
    finishUpdate();
    EXPECT_EQ(read(m_install / m_shader), "old shader");
    EXPECT_EQ(read(m_install / "your-files-from-1" / m_shader), "new shader");
    EXPECT_FALSE(fs::exists(m_old));
    EXPECT_EQ(entriesIn(m_root), 1);
}

TEST_F(CleanupAfterGoingBackTest, TheManifestIsPutBackToo)
{
    const std::string manifest = read(m_install / RELEASE_MANIFEST_NAME);
    leaveInOld(RELEASE_MANIFEST_NAME, std::string(64, 'a') + "  vestige.exe\n");
    leaveInOld(m_shader, "new shader");
    finishUpdate();
    EXPECT_EQ(read(m_install / RELEASE_MANIFEST_NAME), manifest);
    EXPECT_EQ(read(m_install / m_shader), "old shader");
    EXPECT_FALSE(fs::exists(m_old));
}

TEST_F(CleanupAfterGoingBackTest, WhatCannotBePutBackYetIsKept)
{
    leaveInOld(m_shader, "new shader");
    fs::remove(m_install / m_shader);
    write(m_install / m_shader / "in the way.txt", "a folder has the name");
    finishUpdate();
    EXPECT_EQ(read(m_old / m_shader), "old shader");
    EXPECT_TRUE(isVestigeFolder(m_old));

    fs::remove_all(m_install / m_shader);
    finishUpdate();  // the next start
    EXPECT_EQ(read(m_install / m_shader), "old shader");
    EXPECT_FALSE(fs::exists(m_old));
}

// Vestige may end before its first frame for want of the file, so before the clean-up.
TEST_F(CleanupAfterGoingBackTest, AStartPutsItBackFirst)
{
    leaveInOld(m_shader, "new shader");
    int logs = 0;
    putBackAtStart(InstallKind::Tarball, m_install, [&logs] { ++logs; });
    EXPECT_EQ(read(m_install / m_shader), "new shader");
    putBackAtStart(InstallKind::WindowsZip, m_install, [&logs] { ++logs; });
    EXPECT_EQ(read(m_install / m_shader), "old shader");
    EXPECT_EQ(logs, 1);

    // What the user makes of it before the old folder is deleted stays in use.
    write(m_install / m_shader, "my shader");
    finishUpdate();
    EXPECT_EQ(read(m_install / m_shader), "my shader");
    EXPECT_FALSE(fs::exists(m_old));
}

// The power went between moving one away and the other in.
TEST_F(CleanupAfterGoingBackTest, AStartPutsAMissingFileBack)
{
    leaveInOld(m_shader, "new shader");
    fs::remove(m_install / m_shader);
    putBackAtStart(InstallKind::WindowsZip, m_install);
    EXPECT_EQ(read(m_install / m_shader), "old shader");
}

TEST_F(CleanupAfterGoingBackTest, AnErrorInItDoesNotStopTheStart)
{
    leaveInOld(m_shader, "new shader");
    EXPECT_NO_THROW(putBackAtStart(InstallKind::WindowsZip, m_install,
                                   [] { throw std::runtime_error("no log"); }));
    EXPECT_EQ(read(m_old / m_shader), "old shader");
}

TEST_F(CleanupAfterGoingBackTest, AStartWaitsForASetupAtWork)
{
    const fs::path app = m_root / "app";
    fs::rename(m_install, app);
    fs::rename(m_old, m_root / "app.old");
    write(m_root / "app.old" / m_shader, "old shader");
    write(app / m_shader, "new shader");
    ASSERT_TRUE(writeSetAsideMark(m_root, SetAsideMark::EarlierVersion, callingProgram()));
    putBackAtStart(InstallKind::WindowsZip, app);
    EXPECT_EQ(read(app / m_shader), "new shader");
    ASSERT_TRUE(clearSetAsideMark(m_root, 0ms));
    putBackAtStart(InstallKind::WindowsZip, app);
    EXPECT_EQ(read(app / m_shader), "old shader");
}

TEST(UpdateAtStart, MainPutsFilesBackBeforeItLooksForTheAssets)
{
    std::ifstream in(fs::path(VESTIGE_SOURCE_ROOT) / "app/main.cpp");
    std::stringstream source;
    source << in.rdbuf();
    const std::string text = source.str();
    ASSERT_NE(text.find("putBackAtStart("), std::string::npos);
    EXPECT_LT(text.find("putBackAtStart("), text.find("resolveAssetPath("));
}

// Its place held the new version's, so theirs was not in use.
TEST_F(CleanupAfterGoingBackTest, AShippedFileTheUserChangedIsInUseAgain)
{
    write(m_install / m_shader, "my shader");
    leaveInOld(m_shader, "new shader");
    finishUpdate();
    EXPECT_EQ(read(m_install / m_shader), "my shader");
    EXPECT_EQ(read(m_install / "your-files-from-1" / m_shader), "new shader");
    EXPECT_FALSE(fs::exists(m_old));
}

// While its place is held it waits: a copy beside would be all that is left of it.
TEST_F(CleanupAfterGoingBackTest, AChangedFileThatCannotBePutBackYetWaits)
{
    write(m_install / m_shader, "my shader");
    leaveInOld(m_shader, "new shader");
    fs::remove(m_install / m_shader);
    write(m_install / m_shader / "in the way.txt", "a folder has the name");
    finishUpdate();
    EXPECT_EQ(read(m_old / m_shader), "my shader");
    EXPECT_FALSE(fs::exists(m_install / "your-files-from-1"));
}

// The helper leaves the manifest where the note's name is taken.
TEST_F(CleanupAfterGoingBackTest, AFileOfTheUsersWithTheNotesNameComesBack)
{
    write(m_old / VESTIGE_FOLDER_NOTE_NAME, "my notes");
    fs::copy_file(m_install / RELEASE_MANIFEST_NAME, m_old / RELEASE_MANIFEST_NAME);
    finishUpdate();
    EXPECT_EQ(read(m_install / VESTIGE_FOLDER_NOTE_NAME), "my notes");
    EXPECT_FALSE(fs::exists(m_old));
}

TEST_F(CleanupAfterGoingBackTest, NothingIsPutIntoAnotherVersion)
{
    leaveInOld(RELEASE_MANIFEST_NAME, std::string(64, 'a') + "  vestige.exe\n");
    leaveInOld(m_shader, "newer shader");
    write(m_install / "vestige.exe", "newer program");
    finishUpdate();
    EXPECT_EQ(read(m_install / m_shader), "newer shader");
    EXPECT_FALSE(fs::exists(m_install / "your-files-from-1"));
}

// The Windows installers' mark is beside `app` until they are finished.
class CleanupBesideAMarkTest : public UpdateCarryTest
{
protected:
    fs::path m_app;

    void SetUp() override
    {
        UpdateCarryTest::SetUp();
        m_app = m_root / "app";
        write(m_app / "vestige.exe", "new program");
        write(m_app / RELEASE_MANIFEST_NAME, std::string(64, 'a') + "  vestige.exe\n"
                                                 + std::string(64, 'b') + "  assets/last.png\n");
        write(m_root / "app.old/vestige.exe", "old program");
        write(m_root / "app.old/assets/prefabs/chair.json", "my chair");
        ASSERT_TRUE(writeSetAsideMark(m_root, SetAsideMark::EarlierVersion));
    }
};

TEST_F(CleanupBesideAMarkTest, AHalfMadeInstallIsLeftAlone)
{
    cleanupAfterUpdate(InstallKind::WindowsZip, m_app, m_stop, 1ms);
    EXPECT_EQ(readSetAsideMark(m_root), SetAsideMark::EarlierVersion);
    EXPECT_TRUE(fs::exists(m_root / "app.old/vestige.exe"));
}

// A refused setup deletes the mark beside a half-made copy.
TEST_F(CleanupBesideAMarkTest, AHalfMadeInstallIsLeftAloneWithoutTheMarkToo)
{
    ASSERT_TRUE(clearSetAsideMark(m_root, 0ms));
    cleanupAfterUpdate(InstallKind::WindowsZip, m_app, m_stop, 1ms);
    EXPECT_TRUE(fs::exists(m_root / "app.old/vestige.exe"));

    fs::remove(m_app / RELEASE_MANIFEST_NAME);
    cleanupAfterUpdate(InstallKind::WindowsZip, m_app, m_stop, 1ms);
    EXPECT_TRUE(fs::exists(m_root / "app.old/vestige.exe"));
}

TEST_F(CleanupBesideAMarkTest, AFileOfTheUsersWithTheMarksNameIsLeftAlone)
{
    write(m_app / "assets/last.png", "the last file");
    write(m_root / SET_ASIDE_MARKER_NAME, "my notes");
    cleanupAfterUpdate(InstallKind::WindowsZip, m_app, m_stop, 1ms);
    EXPECT_EQ(read(m_root / SET_ASIDE_MARKER_NAME), "my notes");
    EXPECT_FALSE(fs::exists(m_root / "app.old")) << "the clean-up itself goes on";
}

#ifdef _WIN32
TEST_F(CleanupBesideAMarkTest, TheFoldersNameMayBeInCapitals)
{
    cleanupAfterUpdate(InstallKind::WindowsZip, m_root / "APP", m_stop, 1ms);
    EXPECT_TRUE(fs::exists(m_root / "app.old/vestige.exe")) << "app is half-made";
}
#endif

// The files are all there, but the installer may still fail and go back.
TEST_F(CleanupBesideAMarkTest, NothingIsTouchedWhileTheInstallerStillRuns)
{
    write(m_app / "assets/last.png", "the last file");
    ASSERT_TRUE(isStillRunning(callingProgram()));
    // Tests that Linux starts on Wine have no such program there.
    if (!Vestige::Testing::runsOnWine())
    {
        ASSERT_TRUE(isStillRunning(callerOfCallingProgram()));
        EXPECT_NE(callerOfCallingProgram(), callingProgram());
    }
    ASSERT_TRUE(writeSetAsideMark(m_root, SetAsideMark::EarlierVersion, callingProgram()));
    cleanupAfterUpdate(InstallKind::WindowsZip, m_app, m_stop, 1ms);
    EXPECT_EQ(readSetAsideMark(m_root), SetAsideMark::EarlierVersion);
    EXPECT_TRUE(fs::exists(m_root / "app.old/vestige.exe"));

    // One that is gone, whose number another program has now.
    ASSERT_TRUE(writeSetAsideMark(m_root, SetAsideMark::EarlierVersion,
                                  callingProgram() + ".tmp"));
    cleanupAfterUpdate(InstallKind::WindowsZip, m_app, m_stop, 1ms);
    EXPECT_FALSE(fs::exists(m_root / "app.old"));
}

TEST_F(CleanupBesideAMarkTest, AWholeInstallLosesItsNote)
{
    write(m_app / "assets/last.png", "the last file");
    ASSERT_TRUE(noteAsVestiges(m_app));
    cleanupAfterUpdate(InstallKind::WindowsZip, m_app, m_stop, 1ms);
    EXPECT_FALSE(fs::exists(m_app / VESTIGE_FOLDER_NOTE_NAME));
}

TEST_F(CleanupBesideAMarkTest, AWholeInstallIsFinished)
{
    write(m_app / "assets/last.png", "the last file");
    cleanupAfterUpdate(InstallKind::WindowsZip, m_app, m_stop, 1ms);
    EXPECT_EQ(readSetAsideMark(m_root), SetAsideMark::None);
    EXPECT_EQ(read(m_app / "assets/prefabs/chair.json"), "my chair");
    EXPECT_FALSE(fs::exists(m_root / "app.old"));
}

// tests/test_release_manifest.py runs the script on this same release and
// expects the same list.
TEST_F(UpdateCarryTest, TheListTheReleaseScriptWritesIsRead)
{
    const fs::path expected =
        fs::path(VESTIGE_SOURCE_ROOT) / "tests/fixtures/release_manifest/expected.txt";
    ASSERT_TRUE(fs::exists(expected));
    fs::remove_all(m_old);
    write(m_old / RELEASE_MANIFEST_NAME, read(expected));
    write(m_old / "vestige.exe", "program");
    write(m_old / "assets/shaders/scene.vert", "void main() {}\n");
    write(m_old / HEBREW_NAME, "model");
    write(m_old / "assets/empty.txt", "");

    CarryPlan plan = planCarry(m_old, m_install, m_stop);
    EXPECT_TRUE(plan.complete);
    EXPECT_TRUE(plan.userFiles.empty()) << "a shipped file was taken for the user's: "
                                        << plan.userFiles.front().u8string();

    write(m_old / HEBREW_NAME, "my model");
    plan = planCarry(m_old, m_install, m_stop);
    EXPECT_EQ(plan.userFiles, std::vector<fs::path>{HEBREW_NAME});
}

// The helper is PowerShell and runs only on Windows
// (scripts/wintest_update_swap.sh); this pins the one line that lost files.
TEST(UpdateSwapScript, NeverDeletesAPreviousVersion)
{
    std::ifstream in(fs::path(VESTIGE_SOURCE_ROOT) / "engine/update/update_installer.cpp");
    std::stringstream source;
    source << in.rdbuf();
    ASSERT_NE(source.str().find("Rename-Item -LiteralPath $old"), std::string::npos);
    EXPECT_EQ(source.str().find("Remove-Item -LiteralPath $old"), std::string::npos);
}

// Only this text proves the folder is Vestige's.
TEST_F(UpdateCarryTest, TheNoteTheSwapScriptWritesIsKnown)
{
    std::ifstream in(fs::path(VESTIGE_SOURCE_ROOT) / "engine/update/update_installer.cpp");
    std::stringstream source;
    source << in.rdbuf();
    const std::string text = source.str();
    // The one it writes, and the other one it takes for Vestige's.
    for (const std::string before : {"$noteText = \"", "@($noteText, \""})
    {
        const std::size_t at = text.find(before);
        ASSERT_NE(at, std::string::npos) << before;
        const std::size_t start = at + before.size();
        const fs::path note = m_root / "noted" / VESTIGE_FOLDER_NOTE_NAME;
        write(note, text.substr(start, text.find('"', start) - start));
        EXPECT_TRUE(isVestigesNote(note)) << read(note);
        EXPECT_EQ(isLeftByGoingBack(note.parent_path()), before[0] == '$') << read(note);
    }
}

// Vestige's setup refuses while it is there, and a new version is still on trial.
TEST(UpdateSwapScript, KeepsItsFolderUntilTheWatchIsOver)
{
    std::ifstream in(fs::path(VESTIGE_SOURCE_ROOT) / "engine/update/update_installer.cpp");
    std::stringstream source;
    source << in.rdbuf();
    const std::string text = source.str();
    const std::size_t swapped = text.find("Move-Item -LiteralPath $Staged");
    const std::size_t watched = text.find("throw 'new build exited with an error'", swapped);
    ASSERT_NE(watched, std::string::npos);
    EXPECT_GT(text.find("Drop-Staging", swapped), watched);
}

}  // namespace
}  // namespace Vestige::Update::Test
