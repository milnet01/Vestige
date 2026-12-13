// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_acoustic_baker.cpp
/// @brief AX3 B3 — bake driver + sidecar artifact. Covers the pure pieces
///        (coplanar-merge, AABB volume, geometry fingerprint), the real Jolt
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

// --- Pure: AABB volume ------------------------------------------------------

TEST(AcousticBaker, AabbVolumeSpansTriangleExtent)
{
    std::vector<BakeTriangle> tris;
    pushQuadAtZ(tris, 0.0f, SurfaceMaterial::Stone, false);  // spans x,y ∈ [-1,1]
    pushQuadAtZ(tris, 3.0f, SurfaceMaterial::Stone, false);  // z ∈ [0,3]
    EXPECT_FLOAT_EQ(trianglesAabbVolume(tris), 2.0f * 2.0f * 3.0f);  // 2×2×3 = 12
    EXPECT_FLOAT_EQ(trianglesAabbVolume({}), 0.0f);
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
    EXPECT_NEAR(trianglesAabbVolume(tris), 48.0f, 1e-3f);  // 4×4×3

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
    const float volume = trianglesAabbVolume(tris);

    const std::vector<BakeProbe> probes = {
        { 1u, glm::vec3(0.5f, 0.3f, 0.2f), 10.0f },
        { 2u, glm::vec3(-0.4f, 0.1f, -0.3f), 8.0f },
    };

    JobSystem jobs(JobSystemConfig{ 0 });  // synchronous → deterministic

    const fs::path root = fs::temp_directory_path() / "vestige_ax3_bake_test";
    fs::remove_all(root);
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
        EXPECT_EQ(idx["version"].get<int>(), 1);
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
    const fs::path dir = fs::temp_directory_path() / "vestige_ax3_empty_test";
    fs::remove_all(dir);

    const AcousticBakeResult r = bakeAndWrite(facets, 48.0f, {}, BakeParams{}, jobs, dir.string());
    EXPECT_FALSE(r.ok);                       // no probes → not a successful bake
    EXPECT_NE(r.geometryFingerprint, 0u);     // fingerprint still computed
    EXPECT_FALSE(fs::exists(dir / "acoustics_index.json"));  // no dir/files created

    fs::remove_all(dir);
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

    const fs::path dir = fs::temp_directory_path() / "vestige_ax3_skip_test";
    fs::remove_all(dir);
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

    fs::remove_all(dir);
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

    const fs::path dir = fs::temp_directory_path() / "vestige_ax3_failed_rebake_test";
    fs::remove_all(dir);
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

    fs::remove_all(dir);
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
    const fs::path dir = fs::temp_directory_path() / "vestige_ax3_old_index_test";
    fs::remove_all(dir);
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
    fs::remove_all(dir);
}

TEST(AcousticBaker, MissingIrForcesRebake)
{
    JobSystem jobs(JobSystemConfig{ 0 });
    const fs::path dir = fs::temp_directory_path() / "vestige_ax3_missing_ir_test";
    fs::remove_all(dir);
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
    fs::remove_all(dir);
}

TEST(AcousticBaker, ProbeIdOrRadiusChangeForcesRebake)
{
    JobSystem jobs(JobSystemConfig{ 0 });
    const fs::path dir = fs::temp_directory_path() / "vestige_ax3_probe_change_test";
    fs::remove_all(dir);
    const BakeProbe original{ 1u, glm::vec3(0.5f, 0.2f, 0.1f), 6.0f };
    ASSERT_TRUE(bakeAndWrite(oneWall(), 40.0f, { original }, BakeParams{}, jobs, dir.string()).ok);

    BakeProbe renumbered = original;
    renumbered.id = 2u;
    ageIndex(dir);
    AcousticBakeResult r = bakeAndWrite(oneWall(), 40.0f, { renumbered }, BakeParams{}, jobs, dir.string());
    EXPECT_TRUE(r.ok);
    EXPECT_FALSE(r.upToDate) << "a new probe id was taken as up to date";

    BakeProbe wider = renumbered;
    wider.influenceRadius = 9.0f;
    ageIndex(dir);
    r = bakeAndWrite(oneWall(), 40.0f, { wider }, BakeParams{}, jobs, dir.string());
    EXPECT_TRUE(r.ok);
    EXPECT_FALSE(r.upToDate) << "a new influence radius was taken as up to date";
    EXPECT_FLOAT_EQ(readIndex(dir)["probes"][0]["influenceRadius"].get<float>(), 9.0f);
    fs::remove_all(dir);
}

TEST(AcousticBaker, RebakeKeepsNewerGenerationsAndRemovesOlderOnes)
{
    JobSystem jobs(JobSystemConfig{ 0 });
    const fs::path dir = fs::temp_directory_path() / "vestige_ax3_generations_test";
    fs::remove_all(dir);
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
    fs::remove_all(dir);
}

TEST(AcousticBaker, IrNamesAndTheTemporaryIndexCarryAProcessUniqueTag)
{
    JobSystem jobs(JobSystemConfig{ 0 });
    const fs::path dir = fs::temp_directory_path() / "vestige_ax3_unique_tag_test";
    fs::remove_all(dir);
    const std::vector<BakeProbe> probes = { { 1u, glm::vec3(0.5f, 0.2f, 0.1f), 6.0f } };
    const AcousticBakeResult r = bakeAndWrite(oneWall(), 40.0f, probes, BakeParams{}, jobs, dir.string());
    ASSERT_TRUE(r.ok);
    ASSERT_EQ(r.probes.size(), 1u);
    // probe_<id>_g<generation>_<pid>x<counter>.wav
    const std::string& name = r.probes[0].irFile;
    EXPECT_EQ(name.rfind("probe_1_g1_", 0), 0u) << name;
    EXPECT_NE(name.find('x'), std::string::npos) << name;
    fs::remove_all(dir);
}
