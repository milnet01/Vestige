// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_acoustic_baker.cpp
/// @brief AX3 B3 — bake driver + sidecar artifact. Covers the pure pieces
///        (coplanar-merge, geometry fingerprint), the real Jolt
///        triangle decode from a static body, and the design's B3 verify:
///        "bake a test scene; artifact round-trips; re-bake is deterministic."

#include "audio/acoustic_baker.h"

#include "audio/acoustic_bake.h"
#include "audio/audio_clip.h"
#include "core/job_system.h"
#include "physics/physics_world.h"
#include "physics/surface_material.h"

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>

#include <nlohmann/json.hpp>

#include <glm/glm.hpp>

#include <gtest/gtest.h>

#include "test_helpers.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <numeric>
#include <string>
#include <vector>

using namespace Vestige;
namespace fs = std::filesystem;

namespace
{

/// A fresh `<temp>/vestige_ax3_<name>_<stamp>` folder, removed when it goes
/// out of scope, so two runs at once never share it and a failed test leaves
/// nothing behind.
Testing::ScopedTempDir stampedTempDir(const std::string& name)
{
    return Testing::ScopedTempDir("ax3_" + name);
}

/// A quad (two triangles) on the plane z = `z`, spanning [-1,1]² in x/y.
/// `flip` reverses the winding so the two triangles carry opposite normals —
/// proving the merge treats n and -n as the same plane.
void pushQuadAtZ(std::vector<BakeTriangle>& out, float z, SurfaceMaterial mat, bool flip)
{
    const glm::vec3 a(-1.0f, -1.0f, z), b(1.0f, -1.0f, z), c(1.0f, 1.0f, z), d(-1.0f, 1.0f, z);
    if (flip)
    {
        out.push_back({ a, c, b, mat });
        out.push_back({ a, d, c, mat });
    }
    else
    {
        out.push_back({ a, b, c, mat });
        out.push_back({ a, c, d, mat });
    }
}

float totalArea(const std::vector<ReflectingFacet>& facets)
{
    return std::accumulate(facets.begin(), facets.end(), 0.0f,
                           [](float acc, const ReflectingFacet& f) { return acc + f.area; });
}

std::vector<char> readFileBytes(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    return { std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>() };
}

} // namespace

// --- Pure: coplanar merge ---------------------------------------------------

TEST(AcousticBaker, MergeSumsCoplanarAreaAndKeepsParallelWallsDistinct)
{
    std::vector<BakeTriangle> tris;
    pushQuadAtZ(tris, 0.0f, SurfaceMaterial::Stone, /*flip=*/false);
    pushQuadAtZ(tris, 0.0f, SurfaceMaterial::Stone, /*flip=*/true);   // opposite winding, same plane
    pushQuadAtZ(tris, 1.0f, SurfaceMaterial::Stone, /*flip=*/false);  // parallel wall 1 m away

    const auto facets = mergeTrianglesToFacets(tris, 1.0f);

    // z=0 (both windings) folds into one facet; z=1 is a distinct wall.
    ASSERT_EQ(facets.size(), 2u);
    EXPECT_FLOAT_EQ(facets[0].area, 8.0f);  // two 2×2 quads = 4 + 4
    EXPECT_FLOAT_EQ(facets[1].area, 4.0f);  // one 2×2 quad
}

TEST(AcousticBaker, MergeSplitsDifferentMaterialsOnSamePlane)
{
    // Coplanar quads of different materials must NOT merge — α differs.
    std::vector<BakeTriangle> tris;
    pushQuadAtZ(tris, 0.0f, SurfaceMaterial::Stone, false);
    pushQuadAtZ(tris, 0.0f, SurfaceMaterial::Cloth, false);

    const auto facets = mergeTrianglesToFacets(tris, 1.0f);
    ASSERT_EQ(facets.size(), 2u);
}

// --- Pure: geometry fingerprint ---------------------------------------------

TEST(AcousticBaker, FingerprintIsDeterministicAndSensitive)
{
    const std::vector<ReflectingFacet> facets = {
        { glm::vec4(0.0f, 0.0f, 1.0f, 0.0f), 8.0f, SurfaceMaterial::Stone },
    };
    const std::vector<glm::vec3> probes = { glm::vec3(0.0f), glm::vec3(1.0f, 0.0f, 0.0f) };

    const std::uint64_t base = geometryFingerprint(facets, probes);
    EXPECT_EQ(base, geometryFingerprint(facets, probes));  // deterministic

    // Move a probe → different fingerprint.
    std::vector<glm::vec3> movedProbes = probes;
    movedProbes[1].x = 2.0f;
    EXPECT_NE(base, geometryFingerprint(facets, movedProbes));

    // Change a facet material → different fingerprint.
    std::vector<ReflectingFacet> clothFacets = facets;
    clothFacets[0].material = SurfaceMaterial::Cloth;
    EXPECT_NE(base, geometryFingerprint(clothFacets, probes));
}

// --- Integration: real Jolt triangle decode from a static body --------------

TEST(AcousticBaker, ExtractsSixCleanFacetsFromStaticBox)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());

    // Zero convex radius → the decode is exactly the 6 box faces (12 tris),
    // not the bevelled default. Dims 4×4×3 → surface area 2·(16+12+12)=80.
    JPH::BoxShape* shape = new JPH::BoxShape(JPH::Vec3(2.0f, 2.0f, 1.5f), 0.0f);
    const JPH::BodyID id = world.createStaticBody(shape, glm::vec3(0.0f));
    world.setBodyTags(id, 0u, SurfaceMaterial::Stone);

    int untagged = -1;
    const auto tris = extractStaticTriangles(world, { id }, untagged);
    EXPECT_EQ(untagged, 0);              // tagged Stone
    EXPECT_EQ(tris.size(), 12u);         // 6 faces × 2 triangles

    const auto facets = mergeTrianglesToFacets(tris, 1.0f);
    EXPECT_EQ(facets.size(), 6u);
    EXPECT_NEAR(totalArea(facets), 80.0f, 1e-3f);
    for (const ReflectingFacet& f : facets)
    {
        EXPECT_EQ(f.material, SurfaceMaterial::Stone);
    }

    world.shutdown();
}

TEST(AcousticBaker, UntaggedStaticBodyIsCounted)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    JPH::BoxShape* shape = new JPH::BoxShape(JPH::Vec3(1.0f, 1.0f, 1.0f), 0.0f);
    const JPH::BodyID id = world.createStaticBody(shape, glm::vec3(0.0f));
    // No setBodyTags → reads back SurfaceMaterial::Default.

    int untagged = -1;
    (void)extractStaticTriangles(world, { id }, untagged);
    EXPECT_EQ(untagged, 1);

    world.shutdown();
}

// --- Integration: B3 verify — bake a scene, round-trip, determinism ---------

TEST(AcousticBaker, BakeAndWriteRoundTripsAndIsDeterministic)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    JPH::BoxShape* shape = new JPH::BoxShape(JPH::Vec3(2.0f, 2.0f, 1.5f), 0.0f);
    const JPH::BodyID id = world.createStaticBody(shape, glm::vec3(0.0f));
    world.setBodyTags(id, 0u, SurfaceMaterial::Stone);

    int untagged = 0;
    const auto tris = extractStaticTriangles(world, { id }, untagged);
    const auto facets = mergeTrianglesToFacets(tris, 1.0f);
    const float volume = 48.0f;  // 4×4×3

    const std::vector<BakeProbe> probes = {
        { 1u, glm::vec3(0.5f, 0.3f, 0.2f), 10.0f },
        { 2u, glm::vec3(-0.4f, 0.1f, -0.3f), 8.0f },
    };

    JobSystem jobs(JobSystemConfig{ 0 });  // synchronous → deterministic

    const Testing::ScopedTempDir rootScope = stampedTempDir("bake_test");
    const fs::path& root = rootScope.path();
    const std::string dirA = (root / "a").string();
    const std::string dirB = (root / "b").string();

    const AcousticBakeResult ra = bakeAndWrite(facets, volume, probes, BakeParams{}, jobs, dirA);
    ASSERT_TRUE(ra.ok);
    ASSERT_EQ(ra.probes.size(), 2u);

    // Sidecar files exist, named by probe id and bake generation.
    EXPECT_EQ(ra.probes[0].irFile.rfind("probe_1_g1_", 0), 0u) << ra.probes[0].irFile;
    EXPECT_EQ(ra.probes[1].irFile.rfind("probe_2_g1_", 0), 0u) << ra.probes[1].irFile;
    EXPECT_TRUE(fs::exists(fs::path(dirA) / ra.probes[0].irFile));
    EXPECT_TRUE(fs::exists(fs::path(dirA) / ra.probes[1].irFile));
    EXPECT_TRUE(fs::exists(fs::path(dirA) / "acoustics_index.json"));

    // Index parses and matches. Scope the reader so its handle is released
    // before the `fs::remove_all` below — Windows refuses to delete a file that
    // still has an open handle (a bare function-scope ifstream here would make
    // that cleanup fail with a sharing violation).
    {
        std::ifstream idxIn((fs::path(dirA) / "acoustics_index.json").string());
        nlohmann::json idx;
        idxIn >> idx;
        EXPECT_EQ(idx["version"].get<int>(), kAcousticsIndexVersion);
        EXPECT_EQ(idx["sampleRate"].get<int>(), BakeParams{}.sampleRate);
        EXPECT_EQ(idx["geometryFingerprint"].get<std::uint64_t>(), ra.geometryFingerprint);
        ASSERT_EQ(idx["probes"].size(), 2u);
        EXPECT_EQ(idx["probes"][0]["ir"].get<std::string>(), ra.probes[0].irFile);
    }

    // Each IR round-trips through the runtime loader (float-WAV → s16).
    const auto clip = AudioClip::loadFromFile((fs::path(dirA) / ra.probes[0].irFile).string());
    ASSERT_TRUE(clip.has_value());
    EXPECT_EQ(clip->getChannels(), 1u);
    EXPECT_EQ(clip->getSampleRate(), static_cast<uint32_t>(BakeParams{}.sampleRate));
    EXPECT_GT(clip->getFrameCount(), 0u);

    // Re-bake to a second dir → identical fingerprint + byte-identical IRs.
    const AcousticBakeResult rb = bakeAndWrite(facets, volume, probes, BakeParams{}, jobs, dirB);
    ASSERT_TRUE(rb.ok);
    EXPECT_EQ(ra.geometryFingerprint, rb.geometryFingerprint);
    ASSERT_EQ(rb.probes.size(), 2u);
    EXPECT_EQ(readFileBytes((fs::path(dirA) / ra.probes[0].irFile).string()),
              readFileBytes((fs::path(dirB) / rb.probes[0].irFile).string()));
    EXPECT_EQ(readFileBytes((fs::path(dirA) / ra.probes[1].irFile).string()),
              readFileBytes((fs::path(dirB) / rb.probes[1].irFile).string()));
    fs::remove_all(root);
    world.shutdown();
}

TEST(AcousticBaker, EmptyProbeSetWritesNothingButFingerprints)
{
    JobSystem jobs(JobSystemConfig{ 0 });
    const std::vector<ReflectingFacet> facets = {
        { glm::vec4(0.0f, 0.0f, 1.0f, 0.0f), 8.0f, SurfaceMaterial::Stone },
    };
    const Testing::ScopedTempDir dirScope = stampedTempDir("empty_test");
    const fs::path& dir = dirScope.path();

    const AcousticBakeResult r = bakeAndWrite(facets, 48.0f, {}, BakeParams{}, jobs, dir.string());
    EXPECT_FALSE(r.ok);                       // no probes → not a successful bake
    EXPECT_NE(r.geometryFingerprint, 0u);     // fingerprint still computed
    EXPECT_FALSE(fs::exists(dir / "acoustics_index.json"));  // no index written

}

// --- C-200: an unchanged scene's re-bake must not rewrite the sidecar --------

TEST(AcousticBaker, UnchangedRebakeLeavesSidecarUntouched)
{
    const std::vector<ReflectingFacet> facets = {
        { glm::vec4(0.0f, 0.0f, 1.0f, 0.0f), 8.0f, SurfaceMaterial::Stone },
        { glm::vec4(1.0f, 0.0f, 0.0f, -2.0f), 6.0f, SurfaceMaterial::Wood },
    };
    const std::vector<BakeProbe> probes = { { 3u, glm::vec3(0.5f, 0.2f, 0.1f), 6.0f } };
    JobSystem jobs(JobSystemConfig{ 0 });

    const Testing::ScopedTempDir dirScope = stampedTempDir("skip_test");
    const fs::path& dir = dirScope.path();
    const fs::path index = dir / "acoustics_index.json";

    const AcousticBakeResult first = bakeAndWrite(facets, 40.0f, probes, BakeParams{}, jobs, dir.string());
    ASSERT_TRUE(first.ok);

    // Age the index, so a rewrite shows as a new modification time.
    const fs::file_time_type aged = fs::last_write_time(index) - std::chrono::hours(1);
    fs::last_write_time(index, aged);

    const AcousticBakeResult again = bakeAndWrite(facets, 40.0f, probes, BakeParams{}, jobs, dir.string());
    EXPECT_TRUE(again.ok);
    EXPECT_EQ(again.geometryFingerprint, first.geometryFingerprint);
    EXPECT_EQ(again.probes.size(), 1u);
    EXPECT_EQ(fs::last_write_time(index), aged) << "an unchanged scene was baked again";

    // Moved geometry is a different bake and must be written.
    std::vector<ReflectingFacet> moved = facets;
    moved[0].plane.w = 0.5f;
    const AcousticBakeResult changed = bakeAndWrite(moved, 40.0f, probes, BakeParams{}, jobs, dir.string());
    EXPECT_TRUE(changed.ok);
    EXPECT_NE(fs::last_write_time(index), aged) << "changed geometry was not baked";

}

// --- C-398: a bake that fails part-way leaves the previous bake intact -------

#ifndef _WIN32
TEST(AcousticBaker, FailedRebakeKeepsPreviousIndexAndIrs)
{
    const std::vector<ReflectingFacet> facets = {
        { glm::vec4(0.0f, 0.0f, 1.0f, 0.0f), 8.0f, SurfaceMaterial::Stone },
    };
    const BakeProbe probeA{ 1u, glm::vec3(0.5f, 0.2f, 0.1f), 6.0f };
    const BakeProbe probeB{ 2u, glm::vec3(-0.5f, 0.1f, 0.3f), 6.0f };
    JobSystem jobs(JobSystemConfig{ 0 });

    const Testing::ScopedTempDir dirScope = stampedTempDir("failed_rebake_test");
    const fs::path& dir = dirScope.path();
    const fs::path index = dir / "acoustics_index.json";

    ASSERT_TRUE(bakeAndWrite(facets, 40.0f, { probeA }, BakeParams{}, jobs, dir.string()).ok);
    const std::vector<char> indexBefore = readFileBytes(index.string());
    std::string irName;
    {
        std::ifstream in(index.string());
        nlohmann::json j;
        in >> j;
        irName = j["probes"][0]["ir"].get<std::string>();
    }
    const std::vector<char> irBefore = readFileBytes((dir / irName).string());

    // A folder that takes no new files: existing files stay writable, so only
    // a bake that writes new files first and commits last can fail cleanly.
    fs::permissions(dir, fs::perms::owner_read | fs::perms::owner_exec, fs::perm_options::replace);
    if (std::ofstream(dir / "write_probe"))
    {
        fs::permissions(dir, fs::perms::owner_all, fs::perm_options::replace);
        fs::remove_all(dir);
        GTEST_SKIP() << "folder permissions are not enforced here (root?)";
    }

    std::vector<ReflectingFacet> moved = facets;
    moved[0].plane.w = 0.5f;
    const AcousticBakeResult failed =
        bakeAndWrite(moved, 40.0f, { probeA, probeB }, BakeParams{}, jobs, dir.string());
    fs::permissions(dir, fs::perms::owner_all, fs::perm_options::replace);

    EXPECT_FALSE(failed.ok);
    EXPECT_EQ(readFileBytes(index.string()), indexBefore) << "the index changed in a failed bake";
    EXPECT_EQ(readFileBytes((dir / irName).string()), irBefore)
        << "an IR the old index uses changed in a failed bake";

    // Once the folder takes files again the bake commits, and only the files
    // the new index names are left: no temporary index, no old generation.
    const AcousticBakeResult retried =
        bakeAndWrite(moved, 40.0f, { probeA, probeB }, BakeParams{}, jobs, dir.string());
    ASSERT_TRUE(retried.ok);
    std::vector<std::string> names;
    for (const fs::directory_entry& e : fs::directory_iterator(dir))
    {
        names.push_back(e.path().filename().string());
    }
    std::sort(names.begin(), names.end());
    ASSERT_EQ(retried.probes.size(), 2u);
    std::vector<std::string> expected = { "acoustics_index.json", retried.probes[0].irFile,
                                          retried.probes[1].irFile };
    std::sort(expected.begin(), expected.end());
    EXPECT_EQ(names, expected);
    EXPECT_EQ(retried.probes[0].irFile.rfind("probe_1_g2_", 0), 0u);

}
#endif

// --- What forces a re-bake (C-200 follow-up) ---------------------------------

namespace
{

const std::vector<ReflectingFacet>& oneWall()
{
    static const std::vector<ReflectingFacet> facets = {
        { glm::vec4(0.0f, 0.0f, 1.0f, 0.0f), 8.0f, SurfaceMaterial::Stone },
    };
    return facets;
}

/// Ages the index by an hour and returns the new time, so a rewrite shows.
fs::file_time_type ageIndex(const fs::path& dir)
{
    const fs::path index = dir / "acoustics_index.json";
    const fs::file_time_type aged = fs::last_write_time(index) - std::chrono::hours(1);
    fs::last_write_time(index, aged);
    return aged;
}

nlohmann::json readIndex(const fs::path& dir)
{
    std::ifstream in((dir / "acoustics_index.json").string());
    nlohmann::json j;
    in >> j;
    return j;
}

} // namespace

TEST(AcousticBaker, IndexWithoutParamsFingerprintIsRebaked)
{
    JobSystem jobs(JobSystemConfig{ 0 });
    const Testing::ScopedTempDir dirScope = stampedTempDir("old_index_test");
    const fs::path& dir = dirScope.path();
    const std::vector<BakeProbe> probes = { { 1u, glm::vec3(0.5f, 0.2f, 0.1f), 6.0f } };
    ASSERT_TRUE(bakeAndWrite(oneWall(), 40.0f, probes, BakeParams{}, jobs, dir.string()).ok);

    nlohmann::json j = readIndex(dir);  // as written before the field existed
    j.erase("paramsFingerprint");
    std::ofstream(dir / "acoustics_index.json", std::ios::binary | std::ios::trunc) << j.dump(2);
    const fs::file_time_type aged = ageIndex(dir);

    const AcousticBakeResult r = bakeAndWrite(oneWall(), 40.0f, probes, BakeParams{}, jobs, dir.string());
    EXPECT_TRUE(r.ok);
    EXPECT_FALSE(r.upToDate);
    EXPECT_NE(fs::last_write_time(dir / "acoustics_index.json"), aged);
}

TEST(AcousticBaker, MissingIrForcesRebake)
{
    JobSystem jobs(JobSystemConfig{ 0 });
    const Testing::ScopedTempDir dirScope = stampedTempDir("missing_ir_test");
    const fs::path& dir = dirScope.path();
    const std::vector<BakeProbe> probes = { { 1u, glm::vec3(0.5f, 0.2f, 0.1f), 6.0f } };
    const AcousticBakeResult first = bakeAndWrite(oneWall(), 40.0f, probes, BakeParams{}, jobs, dir.string());
    ASSERT_TRUE(first.ok);
    fs::remove(dir / first.probes[0].irFile);
    ageIndex(dir);

    const AcousticBakeResult r = bakeAndWrite(oneWall(), 40.0f, probes, BakeParams{}, jobs, dir.string());
    EXPECT_TRUE(r.ok);
    EXPECT_FALSE(r.upToDate);
    ASSERT_EQ(r.probes.size(), 1u);
    EXPECT_TRUE(fs::exists(dir / r.probes[0].irFile));
}

TEST(AcousticBaker, AnIndexOverTheSizeCapIsBakedAgain_1732)
{
    JobSystem jobs(JobSystemConfig{ 0 });
    const Testing::ScopedTempDir dirScope = stampedTempDir("index_cap_test");
    const fs::path& dir = dirScope.path();
    const std::vector<BakeProbe> probes = { { 1u, glm::vec3(0.5f, 0.2f, 0.1f), 6.0f } };
    ASSERT_TRUE(bakeAndWrite(oneWall(), 40.0f, probes, BakeParams{}, jobs, dir.string()).ok);
    ASSERT_TRUE(bakeAndWrite(oneWall(), 40.0f, probes, BakeParams{}, jobs, dir.string()).upToDate);

    // Spaces after the JSON: only the size of the file is wrong.
    std::ofstream(dir / "acoustics_index.json", std::ios::binary | std::ios::app)
        << std::string(5u * 1024u * 1024u, ' ');
    const AcousticBakeResult r = bakeAndWrite(oneWall(), 40.0f, probes, BakeParams{}, jobs, dir.string());
    EXPECT_TRUE(r.ok);
    EXPECT_FALSE(r.upToDate);
}

TEST(AcousticBaker, ANewProbeIdKeepsTheBakeAndANewRadiusForcesOne)
{
    JobSystem jobs(JobSystemConfig{ 0 });
    const Testing::ScopedTempDir dirScope = stampedTempDir("probe_change_test");
    const fs::path& dir = dirScope.path();
    const BakeProbe original{ 1u, glm::vec3(0.5f, 0.2f, 0.1f), 6.0f };
    ASSERT_TRUE(bakeAndWrite(oneWall(), 40.0f, { original }, BakeParams{}, jobs, dir.string()).ok);

    BakeProbe renumbered = original;
    renumbered.id = 2u;
    ageIndex(dir);
    AcousticBakeResult r = bakeAndWrite(oneWall(), 40.0f, { renumbered }, BakeParams{}, jobs, dir.string());
    EXPECT_TRUE(r.ok);
    EXPECT_TRUE(r.upToDate) << "a reloaded scene, whose entities have new ids, reads as changed";

    BakeProbe wider = renumbered;
    wider.influenceRadius = 9.0f;
    ageIndex(dir);
    r = bakeAndWrite(oneWall(), 40.0f, { wider }, BakeParams{}, jobs, dir.string());
    EXPECT_TRUE(r.ok);
    EXPECT_FALSE(r.upToDate) << "a new influence radius was taken as up to date";
    EXPECT_FLOAT_EQ(readIndex(dir)["probes"][0]["influenceRadius"].get<float>(), 9.0f);
}

TEST(AcousticBaker, RebakeKeepsNewerGenerationsAndRemovesOlderOnes)
{
    JobSystem jobs(JobSystemConfig{ 0 });
    const Testing::ScopedTempDir dirScope = stampedTempDir("generations_test");
    const fs::path& dir = dirScope.path();
    const std::vector<BakeProbe> probes = { { 1u, glm::vec3(0.5f, 0.2f, 0.1f), 6.0f } };
    ASSERT_TRUE(bakeAndWrite(oneWall(), 40.0f, probes, BakeParams{}, jobs, dir.string()).ok);

    // Another bake's files in flight (generation 7), and a pre-generation IR.
    std::ofstream(dir / "probe_9_g7_123x4.wav") << "in flight";
    std::ofstream(dir / "probe_9.wav") << "old scheme";

    std::vector<ReflectingFacet> moved = oneWall();
    moved[0].plane.w = 0.5f;
    const AcousticBakeResult r = bakeAndWrite(moved, 40.0f, probes, BakeParams{}, jobs, dir.string());
    ASSERT_TRUE(r.ok);
    EXPECT_TRUE(fs::exists(dir / "probe_9_g7_123x4.wav")) << "a newer generation's file was deleted";
    EXPECT_FALSE(fs::exists(dir / "probe_9.wav")) << "an older generation's file was kept";
}

TEST(AcousticBaker, IrNamesAndTheTemporaryIndexCarryAProcessUniqueTag)
{
    JobSystem jobs(JobSystemConfig{ 0 });
    const Testing::ScopedTempDir dirScope = stampedTempDir("unique_tag_test");
    const fs::path& dir = dirScope.path();
    const std::vector<BakeProbe> probes = { { 1u, glm::vec3(0.5f, 0.2f, 0.1f), 6.0f } };
    const AcousticBakeResult r = bakeAndWrite(oneWall(), 40.0f, probes, BakeParams{}, jobs, dir.string());
    ASSERT_TRUE(r.ok);
    ASSERT_EQ(r.probes.size(), 1u);
    // probe_<id>_g<generation>_<pid>x<counter>.wav
    const std::string& name = r.probes[0].irFile;
    const std::string prefix = "probe_1_g1_";
    const std::string pidTag = std::to_string(VESTIGE_GETPID()) + "x";
    ASSERT_EQ(name.rfind(prefix + pidTag, 0), 0u) << name;
    ASSERT_GT(name.size(), prefix.size() + pidTag.size() + 4u) << name;
    const std::string counter =
        name.substr(prefix.size() + pidTag.size(), name.size() - prefix.size() - pidTag.size() - 4u);
    ASSERT_FALSE(counter.empty()) << name;
    ASSERT_TRUE(std::all_of(counter.begin(), counter.end(), [](char c) { return c >= '0' && c <= '9'; }))
        << name;

    // The next bake in this process takes the next counter. A folder where its
    // temporary index would go makes the index write fail and name that path.
    const Testing::ScopedTempDir nextScope = stampedTempDir("unique_tag_next");
    const fs::path tmpIndex = nextScope.path()
        / ("acoustics_index.json." + pidTag + std::to_string(std::stoull(counter) + 1) + ".tmp");
    fs::create_directories(tmpIndex / "occupied");
    Logger::clearEntries();
    const AcousticBakeResult next =
        bakeAndWrite(oneWall(), 40.0f, probes, BakeParams{}, jobs, nextScope.path().string());
    EXPECT_FALSE(next.ok) << "the temporary index was not named by this bake's tag";
    bool named = false;
    for (const auto& entry : Logger::getEntries())
    {
        named = named || (entry.message.find("cannot open index for write") != std::string::npos
                          && entry.message.find(tmpIndex.filename().string()) != std::string::npos);
    }
    EXPECT_TRUE(named) << "no index-write error names " << tmpIndex.filename().string();
}

// --- 3D_E-1789: every probe rings like its own room --------------------------

namespace
{

/// A closed stone box between two corners.
void pushBox(std::vector<BakeTriangle>& out, const glm::vec3& lo, const glm::vec3& hi)
{
    const auto quad = [&out](const glm::vec3& a, const glm::vec3& b, const glm::vec3& c, const glm::vec3& d)
    {
        out.push_back({ a, b, c, SurfaceMaterial::Stone });
        out.push_back({ a, c, d, SurfaceMaterial::Stone });
    };
    quad({lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, hi.y, lo.z}, {lo.x, hi.y, lo.z});
    quad({lo.x, lo.y, hi.z}, {hi.x, lo.y, hi.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z});
    quad({lo.x, lo.y, lo.z}, {hi.x, lo.y, lo.z}, {hi.x, lo.y, hi.z}, {lo.x, lo.y, hi.z});
    quad({lo.x, hi.y, lo.z}, {hi.x, hi.y, lo.z}, {hi.x, hi.y, hi.z}, {lo.x, hi.y, hi.z});
    quad({lo.x, lo.y, lo.z}, {lo.x, hi.y, lo.z}, {lo.x, hi.y, hi.z}, {lo.x, lo.y, hi.z});
    quad({hi.x, lo.y, lo.z}, {hi.x, hi.y, lo.z}, {hi.x, hi.y, hi.z}, {hi.x, lo.y, hi.z});
}

/// A chamber (4×3×5 m) beside a hall (20×8×30 m), with a probe in each.
AcousticBakeInputs chamberAndHall()
{
    AcousticBakeInputs inputs;
    pushBox(inputs.triangles, {-2.0f, 0.0f, -5.0f}, {2.0f, 3.0f, 0.0f});
    pushBox(inputs.triangles, {-10.0f, 0.0f, -35.0f}, {10.0f, 8.0f, -5.0f});
    inputs.probes = { { 1u, glm::vec3(0.0f, 1.7f, -2.5f), 2.5f },
                      { 2u, glm::vec3(0.0f, 1.7f, -20.0f), 15.0f } };
    return inputs;
}

} // namespace

TEST(AcousticBaker, EachProbeRingsForItsOwnRoomsTime)
{
    const Testing::ScopedTempDir dirScope = stampedTempDir("rooms");
    const std::string dir = dirScope.path().string();
    const AcousticBakeResult r = bakeInputsAndWrite(chamberAndHall(), BakeParams{}, dir, nullptr, false);
    ASSERT_TRUE(r.ok);
    ASSERT_EQ(r.probes.size(), 2u);

    // Sabine: 0.161·60/(94·0.03) = 3.4 s and 0.161·4800/(2000·0.03) = 12.9 s.
    EXPECT_NEAR(r.probes[0].roomVolumeM3, 60.0f, 6.0f);
    EXPECT_NEAR(r.probes[0].rt60Seconds, 3.4f, 0.4f) << "the chamber rings like something else";
    EXPECT_NEAR(r.probes[1].roomVolumeM3, 4800.0f, 480.0f);
    EXPECT_NEAR(r.probes[1].rt60Seconds, 12.9f, 1.3f);
    EXPECT_GT(r.probes[0].wetGain, 0.0f);

    // What was written decays as the index says.
    const auto clip = AudioClip::loadFromFile((dirScope.path() / r.probes[0].irFile).string());
    ASSERT_TRUE(clip.has_value());
    std::vector<float> ir(clip->getSamples().begin(), clip->getSamples().end());
    EXPECT_NEAR(estimateRt60(ir, 48000), 3.4f, 0.4f);
}

TEST(AcousticBaker, ABakeOfAnEarlierVersionIsOutOfDate)
{
    const Testing::ScopedTempDir dirScope = stampedTempDir("old_version");
    const std::string dir = dirScope.path().string();
    const AcousticBakeInputs inputs = chamberAndHall();
    ASSERT_TRUE(bakeInputsAndWrite(inputs, BakeParams{}, dir, nullptr, false).ok);
    EXPECT_TRUE(bakeInputsAndWrite(inputs, BakeParams{}, dir, nullptr, true).upToDate);

    const fs::path path = dirScope.path() / "acoustics_index.json";
    nlohmann::json idx;
    {
        std::ifstream in(path);
        in >> idx;
    }
    idx["version"] = 1;
    std::ofstream(path, std::ios::trunc) << idx.dump(2);
    EXPECT_FALSE(bakeInputsAndWrite(inputs, BakeParams{}, dir, nullptr, true).upToDate);
}

// A screen shifted sideways keeps its plane and area, yet changes the room.
TEST(AcousticBaker, AWallMovedInItsOwnPlaneIsNoticed)
{
    const Testing::ScopedTempDir dirScope = stampedTempDir("moved_wall");
    const std::string dir = dirScope.path().string();
    AcousticBakeInputs inputs = chamberAndHall();
    pushQuadAtZ(inputs.triangles, -12.0f, SurfaceMaterial::Stone, false);
    ASSERT_TRUE(bakeInputsAndWrite(inputs, BakeParams{}, dir, nullptr, false).ok);
    for (std::size_t i = inputs.triangles.size() - 2; i < inputs.triangles.size(); ++i)
    {
        BakeTriangle& t = inputs.triangles[i];
        for (glm::vec3* v : { &t.v0, &t.v1, &t.v2 }) v->x += 4.0f;
    }
    EXPECT_FALSE(bakeInputsAndWrite(inputs, BakeParams{}, dir, nullptr, true).upToDate);
}
