// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_acoustics_index_load.cpp
/// @brief AX3 B4 — runtime baked-probe index loader. Covers `loadAcousticsIndex`:
///        parse + IR-path resolution against the `<stem>_acoustics/` sidecar dir,
///        graceful empties (no path / unbaked / malformed), path-separator
///        rejection, and that the shared nearest-probe lookup picks the closest
///        baked probe. No audio device or physics.

#include "systems/reverb_system.h"

#include "audio/acoustic_baker.h"
#include "audio/acoustic_probe_component.h"
#include "core/engine.h"
#include "scene/scene.h"

#include <nlohmann/json.hpp>

#include <glm/glm.hpp>

#include <gtest/gtest.h>

#include "test_helpers.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace Vestige;
namespace fs = std::filesystem;

namespace
{

/// Fresh, empty temp dir for one test, unique to this process and test, and
/// removed when it goes out of scope.
Testing::ScopedTempDir uniqueDir(const char* leaf)
{
    return Testing::ScopedTempDir("ax3_b4_" + std::string(leaf));
}

/// Write `index` as `acoustics_index.json` under `<stem>_acoustics/` next to a
/// (never-created) scene.json at `sceneJsonPath`; return that scene path — the
/// exact string a loaded `Scene` reports via `getSourcePath()`.
std::string writeIndexBeside(const fs::path& sceneJsonPath, const nlohmann::json& index)
{
    const fs::path sidecar =
        sceneJsonPath.parent_path() / (sceneJsonPath.stem().string() + "_acoustics");
    fs::create_directories(sidecar);
    std::ofstream(sidecar / "acoustics_index.json", std::ios::binary) << index.dump(2);
    return sceneJsonPath.string();
}

} // namespace

TEST(AcousticsIndexLoad, AnIndexInALinkedFolderIsNotRead)
{
    const Testing::ScopedTempDir dirScope = uniqueDir("linked");
    const fs::path& dir = dirScope.path();
    fs::create_directories(dir / "real");
    fs::create_directories(dir / "pack");
    const nlohmann::json idx = nlohmann::json::parse(
        R"({"version":2,"probes":[{"id":1,"position":[1,2,3],"ir":"probe_1.wav"}]})");
    ASSERT_EQ(loadAcousticsIndex(writeIndexBeside(dir / "real" / "room.json", idx)).size(), 1u);

    std::error_code noLink;
    fs::create_directory_symlink(dir / "real" / "room_acoustics",
                                 dir / "pack" / "room_acoustics", noLink);
    if (noLink) GTEST_SKIP() << "cannot make a link here: " << noLink.message();
    EXPECT_TRUE(loadAcousticsIndex((dir / "pack" / "room.json").string()).empty());
}

TEST(AcousticsIndexLoad, ParsesProbesAndResolvesIrPaths)
{
    const Testing::ScopedTempDir dirScope = uniqueDir("parse");
    const fs::path& dir   = dirScope.path();
    const fs::path scene = dir / "temple.json";

    nlohmann::json idx;
    idx["version"]    = 1;
    idx["sampleRate"] = 48000;
    idx["probes"]     = nlohmann::json::array({
        { { "id", 1 }, { "position", { 1.0, 2.0, 3.0 } },
          { "influenceRadius", 5.0 }, { "ir", "probe_1.wav" } },
        { { "id", 2 }, { "position", { -4.0, 0.0, 0.5 } },
          { "influenceRadius", 8.0 }, { "ir", "probe_2.wav" } },
    });

    const auto probes = loadAcousticsIndex(writeIndexBeside(scene, idx));
    ASSERT_EQ(probes.size(), 2u);

    EXPECT_EQ(probes[0].id, 1u);
    EXPECT_FLOAT_EQ(probes[0].position.x, 1.0f);
    EXPECT_FLOAT_EQ(probes[0].position.y, 2.0f);
    EXPECT_FLOAT_EQ(probes[0].position.z, 3.0f);
    EXPECT_FLOAT_EQ(probes[0].influenceRadius, 5.0f);

    // The IR filename resolves against the `<stem>_acoustics/` sidecar dir.
    EXPECT_EQ(fs::path(probes[0].irPath), dir / "temple_acoustics" / "probe_1.wav");
    EXPECT_EQ(fs::path(probes[1].irPath), dir / "temple_acoustics" / "probe_2.wav");

}

TEST(AcousticsIndexLoad, OversizedIndexAndExcessProbesAreBounded)
{
    const Testing::ScopedTempDir dirScope = uniqueDir("bounded");
    const fs::path& dir = dirScope.path();

    // Over the file-size cap: refused whole. The same index loads until it is
    // padded, so only its size can be the reason.
    {
        nlohmann::json idx;
        idx["probes"] = nlohmann::json::array({
            { { "id", 1 }, { "position", { 0.0, 0.0, 0.0 } }, { "ir", "p.wav" } } });
        const std::string scene = writeIndexBeside(dir / "big.json", idx);
        ASSERT_EQ(loadAcousticsIndex(scene).size(), 1u);
        std::ofstream(dir / "big_acoustics" / "acoustics_index.json",
                      std::ios::binary | std::ios::app)
            << std::string(5u * 1024u * 1024u, ' ');
        EXPECT_TRUE(loadAcousticsIndex(scene).empty());
    }

    // Under the file-size cap but with far more probes than a bake holds.
    {
        nlohmann::json idx;
        idx["probes"] = nlohmann::json::array();
        for (int i = 0; i < 5000; ++i)
        {
            idx["probes"].push_back({ { "id", i }, { "position", { 0.0, 0.0, 0.0 } },
                                      { "ir", "p.wav" } });
        }
        const auto probes = loadAcousticsIndex(writeIndexBeside(dir / "many.json", idx));
        EXPECT_LE(probes.size(), 4096u);
        EXPECT_FALSE(probes.empty());
    }

}

TEST(AcousticsIndexLoad, EmptyPathAndUnbakedSceneYieldNoProbes)
{
    EXPECT_TRUE(loadAcousticsIndex("").empty());  // in-memory scene, no file

    const Testing::ScopedTempDir dirScope = uniqueDir("unbaked");
    const fs::path& dir = dirScope.path();
    // A scene path with no `<stem>_acoustics/` sidecar → unbaked → empty so the
    // runtime falls back to authored zones.
    EXPECT_TRUE(loadAcousticsIndex((dir / "bare.json").string()).empty());
}

TEST(AcousticsIndexLoad, MalformedIndexYieldsNoProbes)
{
    const Testing::ScopedTempDir dirScope = uniqueDir("malformed");
    const fs::path& dir     = dirScope.path();
    const fs::path sidecar = dir / "scene_acoustics";
    fs::create_directories(sidecar);
    std::ofstream(sidecar / "acoustics_index.json", std::ios::binary) << "{ this is not json ";

    EXPECT_TRUE(loadAcousticsIndex((dir / "scene.json").string()).empty());
}

TEST(AcousticsIndexLoad, RejectsIrEntriesWithPathSeparators)
{
    const Testing::ScopedTempDir dirScope = uniqueDir("escape");
    const fs::path& dir   = dirScope.path();
    const fs::path scene = dir / "level.json";

    nlohmann::json idx;
    idx["probes"] = nlohmann::json::array({
        { { "id", 1 }, { "position", { 0.0, 0.0, 0.0 } }, { "ir", "../../etc/passwd" } },  // rejected
        { { "id", 2 }, { "position", { 0.0, 0.0, 0.0 } }, { "ir", "sub/probe.wav" } },      // rejected
        { { "id", 3 }, { "position", { 0.0, 0.0, 0.0 } }, { "ir", "probe_3.wav" } },        // kept
    });

    const auto probes = loadAcousticsIndex(writeIndexBeside(scene, idx));
    ASSERT_EQ(probes.size(), 1u);
    EXPECT_EQ(probes[0].id, 3u);
}

// A drive-relative name or a dot name is not a bare file name in the sidecar
// folder, so the entry is dropped (C-709).
TEST(AcousticsIndexLoad, RejectsIrEntriesThatAreNotBareFileNames)
{
    const Testing::ScopedTempDir dirScope = uniqueDir("notbare");
    const fs::path& dir   = dirScope.path();
    const fs::path scene = dir / "level.json";

    nlohmann::json idx;
    idx["probes"] = nlohmann::json::array({
        { { "id", 1 }, { "position", { 0.0, 0.0, 0.0 } }, { "ir", "C:probe.wav" } },
        { { "id", 2 }, { "position", { 0.0, 0.0, 0.0 } }, { "ir", ".." } },
        { { "id", 3 }, { "position", { 0.0, 0.0, 0.0 } }, { "ir", "." } },
        { { "id", 4 }, { "position", { 0.0, 0.0, 0.0 } }, { "ir", "" } },
        { { "id", 5 }, { "position", { 0.0, 0.0, 0.0 } }, { "ir", "probe_5.wav" } },
    });

    const auto probes = loadAcousticsIndex(writeIndexBeside(scene, idx));
    ASSERT_EQ(probes.size(), 1u);
    EXPECT_EQ(probes[0].id, 5u);
}

// A wrong-typed field is one malformed entry: skipped like the others, with
// the rest kept, and no exception out of the loader.
TEST(AcousticsIndexLoad, WrongTypedFieldsSkipThatEntryOnly)
{
    const Testing::ScopedTempDir dirScope = uniqueDir("wrongtype");
    const fs::path& dir   = dirScope.path();
    const fs::path scene = dir / "level.json";

    nlohmann::json idx;
    idx["probes"] = nlohmann::json::array({
        { { "id", 1 }, { "position", { "x", 0.0, 0.0 } }, { "ir", "probe_1.wav" } },
        { { "id", 2 }, { "position", { 0.0, 0.0, 0.0 } }, { "ir", "probe_2.wav" },
          { "influenceRadius", "big" } },
        { { "id", "three" }, { "position", { 0.0, 0.0, 0.0 } }, { "ir", "probe_3.wav" } },
        { { "id", 4 }, { "position", { 0.0, 0.0, 0.0 } }, { "ir", "probe_4.wav" } },
    });

    std::vector<LoadedAcousticProbe> probes;
    EXPECT_NO_THROW(probes = loadAcousticsIndex(writeIndexBeside(scene, idx)));
    ASSERT_EQ(probes.size(), 1u);
    EXPECT_EQ(probes[0].id, 4u);
}

TEST(AcousticsSidecarDir, DerivesFromSceneStemAndEmptyForInMemory)
{
    // The read path (loadAcousticsIndex) and the write path (bakeAcoustics) must
    // agree on this directory — it is the single source of truth for both.
    EXPECT_EQ(fs::path(acousticsSidecarDir("/a/b/temple.json")),
              fs::path("/a/b") / "temple_acoustics");
    EXPECT_EQ(fs::path(acousticsSidecarDir("hall.scene")),
              fs::path("hall_acoustics"));
    EXPECT_TRUE(acousticsSidecarDir("").empty());  // in-memory scene → nowhere.
}

// Each guard alone: a saved scene on an uninitialised system, then an unsaved
// scene on an initialised one. The warning names the guard that refused.
TEST(ReverbSystemBake, UninitialisedSystemBakesNothing)
{
    const Testing::ScopedTempDir dirScope = uniqueDir("uninitialised");
    const fs::path& dir = dirScope.path();
    ReverbSystem reverb;  // never initialize()'d → no engine handle.
    Scene scene("saved");
    scene.setSourcePath((dir / "level.json").string());
    Logger::clearEntries();

    const AcousticBakeResult result = reverb.bakeAcoustics(scene);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.probes.empty());
    EXPECT_EQ(Testing::countWarningsContaining("system not initialised"), 1u);
    EXPECT_FALSE(fs::exists(dir / "level_acoustics"));
}

TEST(ReverbSystemBake, UnsavedSceneBakesNothing)
{
    Engine engine;
    ReverbSystem reverb;
    ASSERT_TRUE(reverb.initialize(engine));
    Scene scene("unsaved");
    ASSERT_TRUE(scene.getSourcePath().empty());
    Logger::clearEntries();

    const AcousticBakeResult result = reverb.bakeAcoustics(scene);
    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.probes.empty());
    EXPECT_EQ(Testing::countWarningsContaining("save the scene before baking"), 1u);
    reverb.shutdown();
}

TEST(AcousticsIndexLoad, NearestLookupSelectsClosestBakedProbe)
{
    const Testing::ScopedTempDir dirScope = uniqueDir("nearest");
    const fs::path& dir   = dirScope.path();
    const fs::path scene = dir / "hall.json";

    nlohmann::json idx;
    idx["probes"] = nlohmann::json::array({
        { { "id", 10 }, { "position", { 0.0, 0.0, 0.0 } }, { "ir", "probe_10.wav" } },
        { { "id", 20 }, { "position", { 10.0, 0.0, 0.0 } }, { "ir", "probe_20.wav" } },
    });

    const auto probes = loadAcousticsIndex(writeIndexBeside(scene, idx));
    ASSERT_EQ(probes.size(), 2u);

    std::vector<glm::vec3> positions;
    std::vector<float> reaches;
    for (const LoadedAcousticProbe& p : probes)
    {
        positions.push_back(p.position);
        reaches.push_back(p.influenceRadius);
    }

    // Near the origin → probe 0; near x=10 → probe 1.
    EXPECT_EQ(acousticProbeIndexAt(positions, reaches, glm::vec3(1.0f, 0.0f, 0.0f)), 0);
    EXPECT_EQ(acousticProbeIndexAt(positions, reaches, glm::vec3(9.0f, 0.0f, 0.0f)), 1);
}

// 3D_E-1789: a bake names each room's wet gain; one of an earlier version
// still loads, at a moderate one, and says that it should be baked again.
TEST(AcousticsIndexLoad, WetGainIsReadAndAnEarlierVersionStillLoads)
{
    const Testing::ScopedTempDir dirScope = uniqueDir("version");
    const fs::path& dir = dirScope.path();
    const auto indexOf = [](const nlohmann::json& version)
    {
        nlohmann::json idx;
        idx["version"] = version;
        idx["probes"] = nlohmann::json::array({
            { { "id", 1 }, { "position", { 0.0, 0.0, 0.0 } }, { "ir", "p.wav" }, { "wetGain", 0.45 } } });
        return idx;
    };
    Logger::clearEntries();
    const auto now = loadAcousticsIndex(writeIndexBeside(dir / "now.json", indexOf(kAcousticsIndexVersion)));
    ASSERT_EQ(now.size(), 1u);
    EXPECT_FLOAT_EQ(now[0].wetGain, 0.45f);
    EXPECT_EQ(Testing::countWarningsContaining("Bake acoustics again"), 0u);

    nlohmann::json old = indexOf(1);
    old["probes"][0].erase("wetGain");
    const auto then = loadAcousticsIndex(writeIndexBeside(dir / "then.json", old));
    ASSERT_EQ(then.size(), 1u);
    EXPECT_FLOAT_EQ(then[0].wetGain, 0.30f);
    EXPECT_EQ(Testing::countWarningsContaining("Bake acoustics again"), 1u);

    // A version of the wrong type is no reason to throw.
    EXPECT_NO_THROW(EXPECT_EQ(
        loadAcousticsIndex(writeIndexBeside(dir / "odd.json", indexOf("two"))).size(), 1u));
}
