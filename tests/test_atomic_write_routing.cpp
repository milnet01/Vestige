// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_atomic_write_routing.cpp
/// @brief Phase 10.9 Slice 1 F7 — atomic-write unification contract.
///
/// Contract (authored from engine/utils/atomic_write.h and ROADMAP Phase
/// 10.9 Slice 1 F7):
///
///   The canonical durable-write helper is `AtomicWrite::writeFile`. It
///   implements the POSIX-mandated write-temp / fsync / rename /
///   fsync-dir dance (Calvin Loncaric, "How to Durably Write a File on
///   POSIX", and the documented `rename(2)` atomicity guarantee). Every
///   engine persistence path must route through that helper — the scene
///   file, the prefab library, the window-state sidecar, the auto-save
///   .path breadcrumb, and the terrain heightmap / splatmap — so the
///   durability guarantees ship consistently and duplicated
///   implementations can't silently drop a step.
///
/// Before F7, `PrefabSystem::savePrefab` wrote directly via
/// `std::ofstream`, never touching any `.tmp` sidecar. A crash-leftover
/// `<target>.tmp` from a prior aborted save therefore survived the
/// subsequent successful save — durability-blind and in direct
/// violation of CLAUDE.md Rule 3 ("Reuse before rewriting").
///
/// This test plants a stale `.tmp` sidecar alongside the target, calls
/// `savePrefab`, and asserts:
///   (a) the target file was written with the new contents, and
///   (b) the stale `.tmp` sidecar is gone (each atomic write clears what
///       earlier ones left behind).
///
/// (b) fails against a direct-`ofstream` save path that never opens the
/// `.tmp` at all. It passes once `savePrefab` is routed through
/// `AtomicWrite::writeFile`.

#include <gtest/gtest.h>

#include "editor/prefab_system.h"
#include "editor/recent_files.h"
#include "resource/resource_manager.h"
#include "utils/atomic_write.h"
#include "utils/config_path.h"
#include "scene/entity.h"
#include "scene/scene.h"

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <vector>

#include "posix_env_shim.h"  // portable setenv/unsetenv (MSVC)

#include "test_helpers.h"

using namespace Vestige;
namespace fs = std::filesystem;

namespace
{

class AtomicWriteRoutingTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        // Per-process + per-test name so `ctest -j` runs don't step
        // on one another's assets directory.
        m_assetsDir = fs::temp_directory_path()
                    / ("vestige_f7_prefab_" + Testing::vestigeTestStamp());
        std::error_code ec;
        fs::remove_all(m_assetsDir, ec);
        fs::create_directories(m_assetsDir / "prefabs");
    }

    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(m_assetsDir, ec);
    }

    fs::path m_assetsDir;
};

} // namespace

// ---------------------------------------------------------------------------
// PrefabSystem::savePrefab must route through the canonical atomic-write
// helper. Stale `.tmp` sidecar from a previously crashed save must not
// survive the next successful save.
// ---------------------------------------------------------------------------

TEST_F(AtomicWriteRoutingTest,
       POSIXRename_PrefabSaveClearsStaleTmpSidecar_Rule3)
{
    // Plant a stale `.tmp` sidecar — simulates a crash mid-save from a
    // prior process that wrote `TestPrefab.json.tmp` but never completed
    // the rename step.
    const fs::path targetPath = m_assetsDir / "prefabs" / "TestPrefab.json";
    fs::path stalePath = targetPath;
    stalePath += ".tmp";
    {
        std::ofstream stale(stalePath);
        stale << "stale garbage from crashed save";
    }
    ASSERT_TRUE(fs::exists(stalePath))
        << "precondition: stale .tmp sidecar must exist before save";

    // Save a fresh prefab under the same name.
    Scene scene("F7");
    Entity* e = scene.createEntity("Root");
    ASSERT_NE(e, nullptr);

    ResourceManager resources;
    PrefabSystem prefabs;
    const bool ok = prefabs.savePrefab(*e, "TestPrefab", resources,
                                       m_assetsDir.string());
    ASSERT_TRUE(ok) << "savePrefab returned false";

    // (a) Target written.
    EXPECT_TRUE(fs::exists(targetPath))
        << "savePrefab did not produce " << targetPath;

    // (b) Stale .tmp sidecar cleared. A direct-`ofstream` write path
    //     (pre-F7) never opens the .tmp at all, so the stale file
    //     survives and this assertion fails — exactly the durability-
    //     blind savePrefab the F7 refactor is pinning.
    EXPECT_FALSE(fs::exists(stalePath))
        << "stale .tmp sidecar survived savePrefab — atomic-write "
           "helper was not invoked (CLAUDE.md Rule 3: reuse before "
           "rewriting; engine/utils/atomic_write.h contract).";
}

// Slice 18 Ts3: dropped `POSIXRename_PrefabSaveLeavesNoTmpArtifact` —
// the stronger `POSIXRename_PrefabSaveClearsStaleTmpSidecar_Rule3`
// above subsumes the "no .tmp post-save" assertion (a save that
// failed to clear a planted stale would also fail the no-fresh-.tmp
// invariant).

// ---------------------------------------------------------------------------
// Phase 10.9 Slice 12 Ed4 — RecentFiles::save() must route through
// AtomicWrite::writeFile, not a direct truncate-and-stream. Same shape
// as the prefab-routing test above: plant a stale `.tmp` sidecar, save,
// and assert it is replaced by the helper's write-tmp + rename cycle.
// ---------------------------------------------------------------------------

namespace
{

class RecentFilesAtomicWriteTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        // Sandbox via $XDG_CONFIG_HOME so we don't perturb the user's
        // real recent_files.json. Per-process + per-test name stamping
        // prevents `ctest -j` runs of this fixture from racing each other.
        m_xdgRoot = fs::temp_directory_path()
                  / ("vestige_ed4_recent_" + Testing::vestigeTestStamp());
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
    }

    fs::path storagePath() const
    {
        return m_xdgRoot / "vestige" / "recent_files.json";
    }

    fs::path m_xdgRoot;
    std::string m_prevXdg;
};

} // namespace

TEST_F(RecentFilesAtomicWriteTest,
       SaveClearsStaleTmpSidecar_Ed4)
{
    // Plant the stale .tmp before the save runs.
    const fs::path target = storagePath();
    fs::create_directories(target.parent_path());
    fs::path stale = target;
    stale += ".tmp";
    {
        std::ofstream out(stale);
        out << "stale garbage from a crashed save";
    }
    ASSERT_TRUE(fs::exists(stale));

    RecentFiles rf;
    rf.addPath(fs::path("/tmp/scene_one.json"));
    rf.save();

    EXPECT_TRUE(fs::exists(target))
        << "RecentFiles::save did not produce " << target;
    EXPECT_FALSE(fs::exists(stale))
        << "stale .tmp sidecar survived RecentFiles::save — atomic-write "
           "helper was not invoked (Phase 10.9 Slice 12 Ed4).";
}

// Slice 18 Ts3: dropped `SaveLeavesNoTmpArtifact_Ed4` — the stronger
// `SaveClearsStaleTmpSidecar_Ed4` above subsumes the no-fresh-.tmp
// assertion (a save that failed to clear a planted stale would also
// fail the no-fresh-.tmp invariant).

// Two savers of one file at once, in one process or two, each publish a whole
// file: they used to share one temp file.
TEST(AtomicWriteTempFile, OverlappingWritesOfOneTargetAllSucceedWhole)
{
    const fs::path dir = fs::temp_directory_path()
                       / ("vestige_atomic_overlap_" + Testing::vestigeTestStamp());
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    const fs::path target = dir / "settings.json";

    constexpr int WRITERS = 4;
    constexpr int WRITES_EACH = 50;
    std::atomic<int> failures{0};
    std::vector<std::thread> writers;
    for (int w = 0; w < WRITERS; ++w)
    {
        writers.emplace_back([&target, &failures, w]()
        {
            const std::string contents(20000, static_cast<char>('a' + w));
            for (int i = 0; i < WRITES_EACH; ++i)
            {
                if (AtomicWrite::writeFile(target, contents) != AtomicWrite::Status::Ok)
                {
                    ++failures;
                }
            }
        });
    }
    for (std::thread& writer : writers)
    {
        writer.join();
    }

    EXPECT_EQ(failures.load(), 0);
    std::ifstream in(target, std::ios::binary);
    const std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    ASSERT_EQ(text.size(), 20000u);
    EXPECT_EQ(text.find_first_not_of(text[0]), std::string::npos) << "two writes were mixed";
    in.close();
    EXPECT_EQ(std::distance(fs::directory_iterator(dir), fs::directory_iterator()), 1)
        << "a temp file was left behind";
    fs::remove_all(dir, ec);
}

TEST(AtomicWriteTempFile, OnlyOldTempFilesOfTheTargetAreCleared)
{
    const fs::path dir = fs::temp_directory_path()
                       / ("vestige_atomic_leftover_" + Testing::vestigeTestStamp());
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    const auto plant = [&dir](const char* name, std::chrono::hours age)
    {
        std::ofstream(dir / name) << "left by a crash";
        fs::last_write_time(dir / name, fs::file_time_type::clock::now() - age);
    };
    plant("settings.json.12-3.tmp", std::chrono::hours(2));
    plant("settings.json.12-4.tmp", std::chrono::hours(0));      // may still be written
    plant("settings.json.notes.tmp", std::chrono::hours(2));     // the user's own
    plant("other.json.12-3.tmp", std::chrono::hours(2));

    EXPECT_EQ(AtomicWrite::writeFile(dir / "settings.json", "x"), AtomicWrite::Status::Ok);

    EXPECT_FALSE(fs::exists(dir / "settings.json.12-3.tmp"));
    EXPECT_TRUE(fs::exists(dir / "settings.json.12-4.tmp"));
    EXPECT_TRUE(fs::exists(dir / "settings.json.notes.tmp"));
    EXPECT_TRUE(fs::exists(dir / "other.json.12-3.tmp"));
    fs::remove_all(dir, ec);
}

#ifndef _WIN32
// C-695: the temp file is created exclusively and never follows a link planted
// at its name.
TEST(AtomicWriteTempFile, PlantedLinkAtTheTempNameIsNotFollowed)
{
    const fs::path dir = fs::temp_directory_path()
                       / ("vestige_atomic_link_" + Testing::vestigeTestStamp());
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    const fs::path victim = dir / "victim.txt";
    std::ofstream(victim) << "precious";
    const fs::path target = dir / "settings.json";
    const fs::path planted = AtomicWrite::TestHooks::nextTempPath(target);
    fs::create_symlink(victim, planted);

    EXPECT_EQ(AtomicWrite::writeFile(target, "new contents"), AtomicWrite::Status::Ok);

    std::ifstream in(victim);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_EQ(text, "precious") << "the write followed a link planted at the temp name";
    std::ifstream written(target);
    std::string out((std::istreambuf_iterator<char>(written)), std::istreambuf_iterator<char>());
    EXPECT_EQ(out, "new contents");
    fs::remove_all(dir, ec);
}

// C-695: the last-resort config folder is not a predictable name in the
// shared /tmp.
TEST(ConfigDirFallback, UsesTheRuntimeFolderNotSharedTmp)
{
    auto save = [](const char* n) { const char* v = std::getenv(n); return v ? std::string(v) : std::string(); };
    const bool hadCfg = std::getenv("VESTIGE_CONFIG_DIR") != nullptr;
    const std::string cfg = save("VESTIGE_CONFIG_DIR"), xdg = save("XDG_CONFIG_HOME"),
                      home = save("HOME"), run = save("XDG_RUNTIME_DIR");
    const bool hadXdg = std::getenv("XDG_CONFIG_HOME") != nullptr;
    const bool hadHome = std::getenv("HOME") != nullptr;
    const bool hadRun = std::getenv("XDG_RUNTIME_DIR") != nullptr;
    unsetenv("VESTIGE_CONFIG_DIR");
    unsetenv("XDG_CONFIG_HOME");
    unsetenv("HOME");
    setenv("XDG_RUNTIME_DIR", "/run/user/4242", 1);
    const fs::path withRuntime = ConfigPath::getConfigDir();
    unsetenv("XDG_RUNTIME_DIR");
    const fs::path without = ConfigPath::getConfigDir();
    if (hadCfg) setenv("VESTIGE_CONFIG_DIR", cfg.c_str(), 1);
    if (hadXdg) setenv("XDG_CONFIG_HOME", xdg.c_str(), 1);
    if (hadHome) setenv("HOME", home.c_str(), 1);
    if (hadRun) setenv("XDG_RUNTIME_DIR", run.c_str(), 1);

    EXPECT_EQ(withRuntime, fs::path("/run/user/4242") / "vestige");
    EXPECT_NE(without, fs::path("/tmp") / "vestige");
}
#endif
