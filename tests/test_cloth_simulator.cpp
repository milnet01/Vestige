// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_cloth_simulator.cpp
/// @brief Unit tests for the ClothSimulator XPBD system.
#include "physics/cloth_constraint_graph.h"
#include "physics/cloth_presets.h"
#include "physics/cloth_simulator.h"
#include "physics/gpu_cloth_simulator.h"
#include "cloth_test_helpers.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

using namespace Vestige;

// Slice 18 Ts3: `smallConfig` was duplicated byte-identical across
// three cloth test files. Canonical definition now in
// `cloth_test_helpers.h`. /test-audit 2026-05-17 Ts19-D1: dropped the
// forwarding-stub alias — call-sites now go directly through
// `clothSmallConfig`, removing the second name that the audit flagged.
using Testing::clothSmallConfig;

// ---------------------------------------------------------------------------
// Initialization
// ---------------------------------------------------------------------------

TEST(ClothSimulator, InitializesCorrectParticleCount)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig(5, 3));
    EXPECT_EQ(sim.getParticleCount(), 15u);
    EXPECT_EQ(sim.getGridWidth(), 5u);
    EXPECT_EQ(sim.getGridHeight(), 3u);
    EXPECT_TRUE(sim.isInitialized());
}

TEST(ClothSimulator, InitialPositionsFormGrid)
{
    ClothSimulator sim;
    auto cfg = clothSmallConfig(3, 3);
    cfg.spacing = 2.0f;
    sim.initialize(cfg);

    const glm::vec3* pos = sim.getPositions();
    ASSERT_NE(pos, nullptr);

    // Grid is centered at origin. 3x3 with spacing 2 → positions at -2, 0, +2
    // Particle [0] = top-left corner (x=-2, y=0, z=-2)
    EXPECT_NEAR(pos[0].x, -2.0f, 0.01f);
    EXPECT_NEAR(pos[0].y, 0.0f, 0.01f);
    EXPECT_NEAR(pos[0].z, -2.0f, 0.01f);

    // Particle [4] = center (x=0, y=0, z=0)
    EXPECT_NEAR(pos[4].x, 0.0f, 0.01f);
    EXPECT_NEAR(pos[4].y, 0.0f, 0.01f);
    EXPECT_NEAR(pos[4].z, 0.0f, 0.01f);

    // Particle [8] = bottom-right corner (x=2, y=0, z=2)
    EXPECT_NEAR(pos[8].x, 2.0f, 0.01f);
    EXPECT_NEAR(pos[8].y, 0.0f, 0.01f);
    EXPECT_NEAR(pos[8].z, 2.0f, 0.01f);
}

TEST(ClothSimulator, GeneratesTriangleIndices)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig(3, 3));

    const auto& indices = sim.getIndices();
    // 2x2 cells, 2 triangles each, 3 indices per triangle = 24
    EXPECT_EQ(indices.size(), 24u);
}

// Honest scope: this pins only that the four corner UVs land on the
// unit-square corners. The internal grid layout (UVs at non-corner
// positions monotonic in row/column) is not asserted because the test
// only samples indices 0 and 8 of a 3×3 grid.
TEST(ClothSimulator, GeneratesTexCoordsAtCorners)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig(3, 3));

    const auto& uvs = sim.getTexCoords();
    EXPECT_EQ(uvs.size(), 9u);

    // Corner UVs
    EXPECT_NEAR(uvs[0].x, 0.0f, 0.01f);
    EXPECT_NEAR(uvs[0].y, 0.0f, 0.01f);
    EXPECT_NEAR(uvs[8].x, 1.0f, 0.01f);
    EXPECT_NEAR(uvs[8].y, 1.0f, 0.01f);
}

// ---------------------------------------------------------------------------
// Gravity
// ---------------------------------------------------------------------------

TEST(ClothSimulator, GravityPullsUnpinnedClothDown)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig());

    // getPositions() returns a pointer into the live buffer that simulate()
    // overwrites in place, so capture the starting height as a scalar before
    // stepping rather than holding the pointer across the call (matches the
    // UnpinRestoresMass pattern below).
    float y0 = sim.getPositions()[0].y;

    sim.simulate(1.0f / 60.0f);

    const glm::vec3* after = sim.getPositions();
    // All particles should have moved downward
    for (uint32_t i = 0; i < sim.getParticleCount(); ++i)
    {
        EXPECT_LT(after[i].y, y0) << "Particle " << i << " didn't fall";
    }
}

// 3D_E-1501: the sleep check compared energy, of which a light cloth has little,
// so a falling sheet stopped in mid-air.
TEST(ClothSimulator, ALightSheetFallsUntilItRests_1501)
{
    ClothConfig cfg = clothSmallConfig(8, 8);
    cfg.spacing = 0.1f;
    cfg.particleMass = 0.005f;  // The lightest fabric.
    ClothSimulator sim;
    sim.initialize(cfg);
    const float top = sim.getPositions()[0].y;
    sim.setGroundPlane(top - 2.0f);

    float previous = top;
    int frame = 0;
    for (; frame < 1200 && !sim.isSleeping(); ++frame)
    {
        sim.simulate(1.0f / 60.0f);
        previous = sim.getPositions()[0].y;
    }
    EXPECT_NEAR(previous, top - 2.0f, 0.1f) << "asleep after " << frame << " frames";
    EXPECT_TRUE(sim.isSleeping()) << "it never came to rest";
}

// The threshold is no use if a hanging cloth never gets under it.
TEST(ClothSimulator, EveryPresetHangsStillInCalmAir_1501)
{
    for (int type = 1; type < static_cast<int>(ClothPresetType::COUNT); ++type)
    {
        ClothConfig cfg = ClothPresets::getPresetConfig(static_cast<ClothPresetType>(type)).solver;
        cfg.width = 8;
        cfg.height = 8;
        cfg.spacing = 0.1f;
        ClothSimulator sim;
        sim.initialize(cfg);
        for (const uint32_t corner : {0u, 7u})
        {
            sim.pinParticle(corner, sim.getPositions()[corner]);
        }
        for (int frame = 0; frame < 600 && !sim.isSleeping(); ++frame)
        {
            sim.simulate(1.0f / 60.0f);
        }
        EXPECT_TRUE(sim.isSleeping()) << ClothPresets::getPresetName(static_cast<ClothPresetType>(type));
    }
}

// Nor if one that lies on something never does. Tent fabric is among the slowest.
TEST(ClothSimulator, AClothOnAColliderComesToRest_1501)
{
    for (const bool onBall : {true, false})
    {
        SCOPED_TRACE(onBall ? "ball" : "box");
        ClothConfig cfg = ClothPresets::getPresetConfig(static_cast<ClothPresetType>(2)).solver;
        cfg.width = 14;
        cfg.height = 14;
        cfg.spacing = 0.1f;
        ClothSimulator sim;
        sim.initialize(cfg);
        const float top = sim.getPositions()[0].y;
        sim.setGroundPlane(top - 3.0f);
        if (onBall)
        {
            sim.addSphereCollider(glm::vec3(0.0f, top - 0.8f, 0.0f), 0.5f);
        }
        else
        {
            sim.addBoxCollider(glm::vec3(-0.6f, top - 1.0f, -0.4f), glm::vec3(0.6f, top - 0.3f, 0.4f));
        }
        for (int frame = 0; frame < 300 && !sim.isSleeping(); ++frame)
        {
            sim.simulate(1.0f / 60.0f);
        }
        EXPECT_TRUE(sim.isSleeping());
        const uint32_t middle = 7 * 14 + 7;
        EXPECT_GT(sim.getPositions()[middle].y, top - 0.5f) << "it slid off";
    }
}

TEST(ClothSimulator, MultipleFramesFallFurther)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig());

    sim.simulate(1.0f / 60.0f);
    float y1 = sim.getPositions()[0].y;

    sim.simulate(1.0f / 60.0f);
    float y2 = sim.getPositions()[0].y;

    EXPECT_LT(y2, y1);
}

// ---------------------------------------------------------------------------
// Pin constraints
// ---------------------------------------------------------------------------

TEST(ClothSimulator, PinnedParticleStaysInPlace)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig());

    glm::vec3 pinPos(0.0f, 5.0f, 0.0f);
    sim.pinParticle(0, pinPos);

    EXPECT_TRUE(sim.isParticlePinned(0));

    // Simulate several frames
    for (int i = 0; i < 60; ++i)
    {
        sim.simulate(1.0f / 60.0f);
    }

    const glm::vec3* pos = sim.getPositions();
    EXPECT_NEAR(pos[0].x, pinPos.x, 0.001f);
    EXPECT_NEAR(pos[0].y, pinPos.y, 0.001f);
    EXPECT_NEAR(pos[0].z, pinPos.z, 0.001f);
}

TEST(ClothSimulator, UnpinRestoresMass)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig());

    glm::vec3 pinPos(0.0f, 5.0f, 0.0f);
    sim.pinParticle(0, pinPos);
    EXPECT_TRUE(sim.isParticlePinned(0));

    sim.unpinParticle(0);
    EXPECT_FALSE(sim.isParticlePinned(0));

    // After unpin, particle should fall
    float yBefore = sim.getPositions()[0].y;
    sim.simulate(1.0f / 60.0f);
    EXPECT_LT(sim.getPositions()[0].y, yBefore);
}

TEST(ClothSimulator, SetPinPositionMoves)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig());

    sim.pinParticle(0, glm::vec3(0, 5, 0));
    sim.setPinPosition(0, glm::vec3(10, 5, 0));
    sim.simulate(1.0f / 60.0f);

    EXPECT_NEAR(sim.getPositions()[0].x, 10.0f, 0.001f);
}

// ---------------------------------------------------------------------------
// Distance constraints maintain approximate rest length
// ---------------------------------------------------------------------------

TEST(ClothSimulator, StretchConstraintsMaintainLength)
{
    ClothSimulator sim;
    auto cfg = clothSmallConfig(2, 2);  // Minimum 2x2 grid (4 particles)
    cfg.substeps = 20;
    cfg.stretchCompliance = 0.0f;  // Rigid
    sim.initialize(cfg);

    // Load: pin the near edge (particles 0 and 1) so gravity swings the far
    // edge (2 and 3) down. Edges 0-2, 1-3 and 2-3 are held only by the
    // stretch constraints; the diagonal shear constraints alone let them
    // stretch.
    const glm::vec3* pos = sim.getPositions();
    const float restLength = glm::length(pos[1] - pos[0]);
    sim.pinParticle(0, pos[0]);
    sim.pinParticle(1, pos[1]);

    // The free edge swings like a pendulum, so record how low it reached.
    float lowest = pos[2].y;
    for (int i = 0; i < 120; ++i)
    {
        sim.simulate(1.0f / 60.0f);
        lowest = std::min(lowest, sim.getPositions()[2].y);
    }

    pos = sim.getPositions();
    ASSERT_LT(lowest, -0.5f * restLength) << "fixture: the free edge did not swing down";
    EXPECT_NEAR(glm::length(pos[2] - pos[0]), restLength, 0.02f * restLength);
    EXPECT_NEAR(glm::length(pos[3] - pos[1]), restLength, 0.02f * restLength);
    EXPECT_NEAR(glm::length(pos[3] - pos[2]), restLength, 0.02f * restLength);
}

// ---------------------------------------------------------------------------
// Ground plane collision
// ---------------------------------------------------------------------------

TEST(ClothSimulator, GroundPlaneStopsParticles)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig());
    sim.setGroundPlane(-2.0f);

    // Cloth particles fall y=0 → y=-2 in √(2·2/9.81) ≈ 0.64s (~38 frames at
    // 60 Hz). 60 frames covers fall + settle without spending 1500 XPBD iters
    // (5 substeps × 300 frames) on what is a trivial floor-collision check.
    for (int i = 0; i < 60; ++i)
    {
        sim.simulate(1.0f / 60.0f);
    }

    const glm::vec3* pos = sim.getPositions();
    for (uint32_t i = 0; i < sim.getParticleCount(); ++i)
    {
        EXPECT_GE(pos[i].y, -2.0f - 0.01f) << "Particle " << i << " penetrated ground";
    }
}

TEST(ClothSimulator, DefaultGroundPlaneIsFarBelow)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig());
    EXPECT_LT(sim.getGroundPlane(), -100.0f);
}

// ---------------------------------------------------------------------------
// Sphere collision
// ---------------------------------------------------------------------------

TEST(ClothSimulator, SphereCollisionPushesParticlesOut)
{
    ClothSimulator sim;
    auto cfg = clothSmallConfig();
    cfg.gravity = glm::vec3(0, -20, 0);  // Strong gravity
    sim.initialize(cfg);

    // Place a sphere just below the starting position
    glm::vec3 center(0.0f, -1.0f, 0.0f);
    float radius = 1.5f;
    sim.addSphereCollider(center, radius);

    // Simulate one second (60 frames) — strong gravity settles the cloth
    // onto the sphere well within that, so the prior 120 was redundant.
    for (int i = 0; i < 60; ++i)
    {
        sim.simulate(1.0f / 60.0f);
    }

    // All particles should be outside the sphere
    const glm::vec3* pos = sim.getPositions();
    for (uint32_t i = 0; i < sim.getParticleCount(); ++i)
    {
        float dist = glm::length(pos[i] - center);
        EXPECT_GE(dist, radius - 0.05f) << "Particle " << i << " inside sphere";
    }
    // Cloth that fell through is outside the sphere too. The four in the middle
    // of the 4 x 4 grid started over the sphere: it holds them up.
    for (const uint32_t i : {5u, 6u, 9u, 10u})
    {
        EXPECT_GT(pos[i].y, center.y) << "Particle " << i << " fell through the sphere";
    }
}

TEST(ClothSimulator, ClearSphereColliders)
{
    ClothSimulator sim;
    auto cfg = clothSmallConfig();
    cfg.gravity = glm::vec3(0, -20, 0);  // strong gravity so the cloth reaches the sphere
    sim.initialize(cfg);

    // A sphere squarely in the fall path would push every particle out to its
    // surface (see SphereCollisionPushesParticlesOut). After clearing, the
    // same fall must penetrate the now-removed sphere — proving the collider
    // list was actually emptied, not merely that gravity still applies (the
    // prior "fell below 0" check passed with or without the colliders).
    const glm::vec3 center(0.0f, -1.0f, 0.0f);
    const float radius = 1.5f;
    sim.addSphereCollider(center, radius);
    sim.addSphereCollider(glm::vec3(1), 2.0f);
    sim.clearSphereColliders();

    for (int i = 0; i < 60; ++i)
    {
        sim.simulate(1.0f / 60.0f);
    }

    // A live collider would trap the cloth at or above the sphere's bottom
    // (center.y - radius); cleared, at least one particle free-falls past it.
    const glm::vec3* pos = sim.getPositions();
    bool fellPastSphere = false;
    for (uint32_t i = 0; i < sim.getParticleCount(); ++i)
    {
        if (pos[i].y < center.y - radius)
        {
            fellPastSphere = true;
            break;
        }
    }
    EXPECT_TRUE(fellPastSphere)
        << "no particle fell below the cleared sphere — colliders not cleared";
}

// ---------------------------------------------------------------------------
// Wind
// ---------------------------------------------------------------------------

TEST(ClothSimulator, WindAppliesForce)
{
    ClothSimulator sim;
    auto cfg = clothSmallConfig();
    cfg.gravity = glm::vec3(0.0f);  // No gravity to isolate wind effect
    sim.initialize(cfg);

    // The cloth lies flat in XZ, and drag acts along each triangle's normal,
    // so the wind blows straight up through it (+Y). A wind along X would
    // slide across the plane and push nothing.
    sim.setWind(glm::vec3(0, 1, 0), 10.0f);
    sim.setDragCoefficient(2.0f);
    sim.setWindQuality(ClothWindQuality::APPROXIMATE);  // uniform drag, no noise

    auto meanY = [&sim]()
    {
        float sum = 0.0f;
        for (uint32_t i = 0; i < sim.getParticleCount(); ++i)
        {
            sum += sim.getPositions()[i].y;
        }
        return sum / static_cast<float>(sim.getParticleCount());
    };
    const float startMeanY = meanY();

    // Every cloth starts in a 3-5 s calm; 8 s reaches the first gust.
    for (int i = 0; i < 480; ++i)
    {
        sim.simulate(1.0f / 60.0f);
    }

    EXPECT_GT(meanY(), startMeanY + 0.1f) << "the wind did not move the cloth";
}

TEST(ClothSimulator, WindVelocityAccessor)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig());

    sim.setWind(glm::vec3(0, 0, 1), 5.0f);
    glm::vec3 wv = sim.getWindVelocity();
    EXPECT_NEAR(wv.x, 0.0f, 0.01f);
    EXPECT_NEAR(wv.y, 0.0f, 0.01f);
    EXPECT_NEAR(wv.z, 5.0f, 0.01f);
}

TEST(ClothSimulator, ZeroWindStrengthHasNoEffect)
{
    ClothSimulator sim;
    auto cfg = clothSmallConfig();
    cfg.gravity = glm::vec3(0.0f);
    sim.initialize(cfg);

    // Straight through the flat cloth, the way a wind would move it most.
    sim.setWind(glm::vec3(0, 1, 0), 0.0f);

    const std::vector<glm::vec3> before(sim.getPositions(),
                                        sim.getPositions() + sim.getParticleCount());

    // Every wind starts with up to five seconds of calm, then blows for at least one and a half.
    for (int i = 0; i < 6 * 60; ++i)
    {
        sim.simulate(1.0f / 60.0f);
    }

    // With no gravity and no wind, positions shouldn't change
    for (uint32_t i = 0; i < sim.getParticleCount(); ++i)
    {
        EXPECT_LT(glm::distance(sim.getPositions()[i], before[i]), 0.001f) << "Particle " << i;
    }
}

// ---------------------------------------------------------------------------
// Normal recomputation
// ---------------------------------------------------------------------------

TEST(ClothSimulator, NormalsAreUnitLength)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig());

    // Simulate a few frames to deform the cloth
    for (int i = 0; i < 10; ++i)
    {
        sim.simulate(1.0f / 60.0f);
    }

    const glm::vec3* normals = sim.getNormals();
    ASSERT_NE(normals, nullptr);

    for (uint32_t i = 0; i < sim.getParticleCount(); ++i)
    {
        float len = glm::length(normals[i]);
        EXPECT_NEAR(len, 1.0f, 0.01f) << "Normal " << i << " not unit length";
    }
}

TEST(ClothSimulator, FlatClothHasUpwardNormals)
{
    ClothSimulator sim;
    auto cfg = clothSmallConfig();
    cfg.gravity = glm::vec3(0.0f);  // Keep cloth flat
    sim.initialize(cfg);

    sim.simulate(1.0f / 60.0f);  // Trigger normal computation

    const glm::vec3* normals = sim.getNormals();
    for (uint32_t i = 0; i < sim.getParticleCount(); ++i)
    {
        // Flat XZ plane — normals should point roughly in +Y or -Y
        EXPECT_GT(std::abs(normals[i].y), 0.9f) << "Normal " << i << " not vertical";
    }
}

// ---------------------------------------------------------------------------
// Zero-mass (immovable) particle
// ---------------------------------------------------------------------------

TEST(ClothSimulator, ZeroMassRejectsInitialization)
{
    ClothConfig cfg;
    cfg.width = 4;
    cfg.height = 4;
    cfg.spacing = 1.0f;
    cfg.particleMass = 0.0f;  // Zero mass — should be rejected
    cfg.substeps = 5;

    ClothSimulator sim;
    sim.initialize(cfg);
    EXPECT_FALSE(sim.isInitialized());
}

TEST(ClothSimulator, NegativeMassRejectsInitialization)
{
    ClothConfig cfg;
    cfg.width = 4;
    cfg.height = 4;
    cfg.spacing = 1.0f;
    cfg.particleMass = -1.0f;  // Negative mass — should be rejected
    cfg.substeps = 5;

    ClothSimulator sim;
    sim.initialize(cfg);
    EXPECT_FALSE(sim.isInitialized());
}

// ---------------------------------------------------------------------------
// Phase 10.9 Slice 17 Cl8 — NaN / ±Inf rejection on every numeric field
// that touches per-particle physics. Pre-Cl8 only `<=0` was checked, so
// NaN squeaked through and poisoned every inverse mass via 1/NaN = NaN.
// ---------------------------------------------------------------------------

namespace
{

ClothConfig makeBaselineConfig_Cl8()
{
    ClothConfig cfg;
    cfg.width = 4;
    cfg.height = 4;
    cfg.spacing = 1.0f;
    cfg.particleMass = 0.1f;
    cfg.substeps = 5;
    return cfg;
}

} // namespace

TEST(ClothSimulator, NaNMassRejectsInitialization_Cl8)
{
    auto cfg = makeBaselineConfig_Cl8();
    cfg.particleMass = std::numeric_limits<float>::quiet_NaN();

    ClothSimulator sim;
    sim.initialize(cfg);
    EXPECT_FALSE(sim.isInitialized());
}

// 3D_E-0874: initialize() refused NaN and inf
// masses but setParticleMass() let them in, on both backends.
TEST(ClothSimulator, SetParticleMassRefusesNaNAndInf)
{
    ClothSimulator sim;
    sim.initialize(makeBaselineConfig_Cl8());
    ASSERT_TRUE(sim.isInitialized());
    const float before = sim.getConfig().particleMass;
    sim.setParticleMass(std::numeric_limits<float>::quiet_NaN());
    EXPECT_EQ(sim.getConfig().particleMass, before);
    sim.setParticleMass(std::numeric_limits<float>::infinity());
    EXPECT_EQ(sim.getConfig().particleMass, before);

    GpuClothSimulator gpu;  // the setter needs no GL context
    const float gpuBefore = gpu.getConfig().particleMass;
    gpu.setParticleMass(std::numeric_limits<float>::quiet_NaN());
    EXPECT_EQ(gpu.getConfig().particleMass, gpuBefore);
    gpu.setParticleMass(std::numeric_limits<float>::infinity());
    EXPECT_EQ(gpu.getConfig().particleMass, gpuBefore);
}

// 3D_E-0874: re-initializing kept the old pins,
// masses and velocities, because resize() fills only new elements.
TEST(ClothSimulator, ReinitializeStartsClean)
{
    ClothSimulator sim;
    const auto cfg = makeBaselineConfig_Cl8();
    sim.initialize(cfg);
    ASSERT_TRUE(sim.isInitialized());
    sim.pinParticle(0, sim.getPositions()[0]);
    for (int i = 0; i < 10; ++i) sim.simulate(1.0f / 60.0f);

    sim.initialize(cfg);
    EXPECT_EQ(sim.getPinnedCount(), 0u);
    EXPECT_FALSE(sim.isParticlePinned(0));
    for (int i = 0; i < 10; ++i) sim.simulate(1.0f / 60.0f);
    EXPECT_LT(sim.getPositions()[0].y, -0.01f)
        << "particle 0 must fall freely, not stay pinned by a stale mass";
}

TEST(ClothSimulator, InfMassRejectsInitialization_Cl8)
{
    auto cfg = makeBaselineConfig_Cl8();
    cfg.particleMass = std::numeric_limits<float>::infinity();

    ClothSimulator sim;
    sim.initialize(cfg);
    EXPECT_FALSE(sim.isInitialized());
}

TEST(ClothSimulator, NaNSpacingRejectsInitialization_Cl8)
{
    auto cfg = makeBaselineConfig_Cl8();
    cfg.spacing = std::numeric_limits<float>::quiet_NaN();

    ClothSimulator sim;
    sim.initialize(cfg);
    EXPECT_FALSE(sim.isInitialized());
}

TEST(ClothSimulator, ZeroSpacingRejectsInitialization_Cl8)
{
    // Zero spacing collapses every particle onto the same point —
    // zero-area triangles, undefined normals, useless physics.
    auto cfg = makeBaselineConfig_Cl8();
    cfg.spacing = 0.0f;

    ClothSimulator sim;
    sim.initialize(cfg);
    EXPECT_FALSE(sim.isInitialized());
}

TEST(ClothSimulator, NaNDampingRejectsInitialization_Cl8)
{
    auto cfg = makeBaselineConfig_Cl8();
    cfg.damping = std::numeric_limits<float>::quiet_NaN();

    ClothSimulator sim;
    sim.initialize(cfg);
    EXPECT_FALSE(sim.isInitialized());
}

TEST(ClothSimulator, NaNGravityComponentRejectsInitialization_Cl8)
{
    // Any of x/y/z being NaN poisons velocity. Test the most likely
    // case (Y, the gravity-down axis) plus a sanity check on X.
    auto cfgY = makeBaselineConfig_Cl8();
    cfgY.gravity.y = std::numeric_limits<float>::quiet_NaN();

    ClothSimulator sim1;
    sim1.initialize(cfgY);
    EXPECT_FALSE(sim1.isInitialized());

    auto cfgX = makeBaselineConfig_Cl8();
    cfgX.gravity.x = std::numeric_limits<float>::infinity();

    ClothSimulator sim2;
    sim2.initialize(cfgX);
    EXPECT_FALSE(sim2.isInitialized());
}

TEST(ClothSimulator, TooSmallGridRejectsInitialization)
{
    ClothSimulator sim;
    ClothConfig cfg;
    cfg.width = 1;
    cfg.height = 4;
    cfg.particleMass = 1.0f;

    sim.initialize(cfg);
    EXPECT_FALSE(sim.isInitialized());

    cfg.width = 4;
    cfg.height = 1;
    sim.initialize(cfg);
    EXPECT_FALSE(sim.isInitialized());
}

// ---------------------------------------------------------------------------
// Config accessors
// ---------------------------------------------------------------------------

TEST(ClothSimulator, SubstepsSetter)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig());

    sim.setSubsteps(20);
    EXPECT_EQ(sim.getConfig().substeps, 20);

    sim.setSubsteps(0);
    EXPECT_GE(sim.getConfig().substeps, 1);
}

// Phase 10.9 Cl2: syncBuffersOnly() must refresh normals without
// integrating physics. Positions must be unchanged after the call.
TEST(ClothSimulator, SyncBuffersOnlyDoesNotIntegrate_Cl2)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig());
    sim.pinParticle(0, sim.getPositions()[0]);
    // Run one tick to populate normals + warm caches; the free particles
    // now carry gravity's velocity, so an integrating sync would move them.
    sim.simulate(1.0f / 60.0f);

    // Lift the pinned corner. That moves its position but leaves every
    // normal as the last simulate() computed it.
    const glm::vec3 lifted = sim.getPositions()[0] + glm::vec3(0.0f, 1.0f, 0.0f);
    sim.setPinPosition(0, lifted);

    const uint32_t count = sim.getParticleCount();
    ASSERT_GT(count, 0u);
    std::vector<glm::vec3> beforePos(count);
    const glm::vec3* p0 = sim.getPositions();
    ASSERT_NE(p0, nullptr);
    std::copy(p0, p0 + count, beforePos.begin());
    const glm::vec3 staleNormal = sim.getNormals()[0];

    sim.syncBuffersOnly();

    const glm::vec3* p1 = sim.getPositions();
    ASSERT_NE(p1, nullptr);
    for (uint32_t i = 0; i < count; ++i)
    {
        EXPECT_FLOAT_EQ(p1[i].x, beforePos[i].x);
        EXPECT_FLOAT_EQ(p1[i].y, beforePos[i].y);
        EXPECT_FLOAT_EQ(p1[i].z, beforePos[i].z);
    }
    // The corner's normal now follows its lifted position.
    EXPECT_GT(glm::length(sim.getNormals()[0] - staleNormal), 0.1f)
        << "syncBuffersOnly() did not refresh the normals";
}

// Phase 10.9 Cl7: setSubsteps must clamp to MAX_SUBSTEPS so a stray
// inspector/preset value can't burn a frame stepping the cloth. The CPU
// simulate() loop has always silently clamped at 64; setSubsteps used to
// only clamp the lower bound.
TEST(ClothSimulator, SubstepsClampedToMaxSubsteps_Cl7)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig());

    sim.setSubsteps(MAX_SUBSTEPS + 100);
    EXPECT_EQ(sim.getConfig().substeps, MAX_SUBSTEPS);

    sim.setSubsteps(-5);
    EXPECT_EQ(sim.getConfig().substeps, 1);

    sim.setSubsteps(MAX_SUBSTEPS);
    EXPECT_EQ(sim.getConfig().substeps, MAX_SUBSTEPS);
}

TEST(ClothSimulator, NotInitializedBeforeInit)
{
    ClothSimulator sim;
    EXPECT_FALSE(sim.isInitialized());
    EXPECT_EQ(sim.getParticleCount(), 0u);
    EXPECT_EQ(sim.getPositions(), nullptr);
}

// ---------------------------------------------------------------------------
// Simulate with zero/negative deltaTime
// ---------------------------------------------------------------------------

TEST(ClothSimulator, ZeroDeltaTimeIsNoop)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig());

    glm::vec3 p0 = sim.getPositions()[0];
    sim.simulate(0.0f);
    EXPECT_NEAR(sim.getPositions()[0].y, p0.y, 0.001f);
}

TEST(ClothSimulator, NegativeDeltaTimeIsNoop)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig());

    glm::vec3 p0 = sim.getPositions()[0];
    sim.simulate(-1.0f);
    EXPECT_NEAR(sim.getPositions()[0].y, p0.y, 0.001f);
}

// ---------------------------------------------------------------------------
// Out-of-bounds pin operations are safe
// ---------------------------------------------------------------------------

TEST(ClothSimulator, PinOutOfBoundsIsSafe)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig());

    // Should not crash
    sim.pinParticle(9999, glm::vec3(0));
    sim.unpinParticle(9999);
    sim.setPinPosition(9999, glm::vec3(0));
    EXPECT_FALSE(sim.isParticlePinned(9999));
}

// ---------------------------------------------------------------------------
// Plane collider
// ---------------------------------------------------------------------------

TEST(ClothSimulator, PlaneColliderPushesParticlesAbove)
{
    ClothSimulator sim;
    auto cfg = clothSmallConfig();
    cfg.gravity = glm::vec3(0, -20, 0);  // Strong gravity to pull cloth down
    sim.initialize(cfg);

    // Add a plane at Y=0 with upward normal
    sim.addPlaneCollider(glm::vec3(0, 1, 0), 0.0f);

    // Simulate 120 frames
    for (int i = 0; i < 120; ++i)
    {
        sim.simulate(1.0f / 60.0f);
    }

    // All particles should be at or above the plane (with small tolerance)
    const glm::vec3* pos = sim.getPositions();
    for (uint32_t i = 0; i < sim.getParticleCount(); ++i)
    {
        EXPECT_GE(pos[i].y, -0.02f) << "Particle " << i << " penetrated plane";
    }
}

TEST(ClothSimulator, PlaneColliderRejectsZeroNormal)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig());

    // Zero-length normal should be rejected
    bool result = sim.addPlaneCollider(glm::vec3(0, 0, 0), 0.0f);
    EXPECT_FALSE(result);
}

// ---------------------------------------------------------------------------
// Cylinder collider
// ---------------------------------------------------------------------------

TEST(ClothSimulator, CylinderColliderPushesParticlesOut)
{
    ClothSimulator sim;
    auto cfg = clothSmallConfig();
    cfg.gravity = glm::vec3(0, -9.81f, 0);
    sim.initialize(cfg);

    // Place a large cylinder at origin, deeper than the cloth can fall in the
    // two seconds below (20 m)
    glm::vec3 base(0.0f, -50.0f, 0.0f);
    float radius = 2.0f;
    float height = 60.0f;
    sim.addCylinderCollider(base, radius, height);

    // Simulate 120 frames — gravity pulls cloth down and it drapes around cylinder
    for (int i = 0; i < 120; ++i)
    {
        sim.simulate(1.0f / 60.0f);
    }

    // All non-pinned particles within the cylinder's Y range should be pushed
    // outside its radius in the XZ plane
    const glm::vec3* pos = sim.getPositions();
    int checked = 0;
    for (uint32_t i = 0; i < sim.getParticleCount(); ++i)
    {
        if (sim.isParticlePinned(i))
        {
            continue;
        }
        // Check XZ distance from cylinder axis
        float dx = pos[i].x - base.x;
        float dz = pos[i].z - base.z;
        float distXZ = std::sqrt(dx * dx + dz * dz);

        // Only check particles that are within the cylinder's height range
        if (pos[i].y >= base.y && pos[i].y <= base.y + height)
        {
            ++checked;
            EXPECT_GE(distXZ, radius - 0.05f)
                << "Particle " << i << " inside cylinder at XZ dist=" << distXZ;
        }
    }
    EXPECT_EQ(checked, 16) << "some of the cloth is not beside the cylinder";
}

// ---------------------------------------------------------------------------
// Box collider
// ---------------------------------------------------------------------------

TEST(ClothSimulator, BoxColliderPushesParticlesOut)
{
    ClothSimulator sim;
    auto cfg = clothSmallConfig();
    cfg.gravity = glm::vec3(0, -20, 0);  // Strong gravity
    sim.initialize(cfg);

    // Place a box below the cloth that spans a wide area
    sim.addBoxCollider(glm::vec3(-5, -1, -5), glm::vec3(5, 0, 5));

    // Simulate 120 frames
    for (int i = 0; i < 120; ++i)
    {
        sim.simulate(1.0f / 60.0f);
    }

    // All particles should be pushed above the box top face
    const glm::vec3* pos = sim.getPositions();
    for (uint32_t i = 0; i < sim.getParticleCount(); ++i)
    {
        EXPECT_GE(pos[i].y, -0.02f)
            << "Particle " << i << " penetrated box, Y=" << pos[i].y;
    }
}

// ---------------------------------------------------------------------------
// LRA (Long Range Attachment) workflow
// ---------------------------------------------------------------------------

TEST(ClothSimulator, CaptureRestPositionsAndRebuildLRA)
{
    // The cloth is first moved to a new shape: every particle shrunk to 0.8x
    // its grid offset from particle 0, the top row pinned there. Capturing
    // that shape makes it the rest pose that reset() returns to, and the
    // rebuilt tethers take their lengths from it. Then a stretchy cloth under
    // heavy gravity is held within those lengths only by the tethers. (The
    // calm-wind rest-pose blend, active whenever tethers exist, holds back
    // light loads alone.)
    auto clothCfg = []()
    {
        auto cfg = clothSmallConfig();
        cfg.stretchCompliance = 0.01f;
        cfg.gravity = glm::vec3(0.0f, -300.0f, 0.0f);
        return cfg;
    };
    auto reshape = [](ClothSimulator& sim, uint32_t width)
    {
        const glm::vec3 origin = sim.getPositions()[0];
        for (uint32_t i = 0; i < sim.getParticleCount(); ++i)
        {
            sim.pinParticle(i, origin + 0.8f * (sim.getPositions()[i] - origin));
        }
        for (uint32_t i = width; i < sim.getParticleCount(); ++i)
        {
            sim.unpinParticle(i);
        }
        const glm::vec3* p = sim.getPositions();
        return std::vector<glm::vec3>(p, p + sim.getParticleCount());
    };
    auto hang = [](ClothSimulator& sim)
    {
        for (int i = 0; i < 60; ++i)
        {
            sim.simulate(1.0f / 60.0f);
        }
        const glm::vec3* p = sim.getPositions();
        return std::vector<glm::vec3>(p, p + sim.getParticleCount());
    };
    // How far the worst tethered particle sits beyond its rest distance.
    auto worstExcess = [](const std::vector<glm::vec3>& pos,
                          const std::vector<ClothSimulator::LRAConstraint>& tethers)
    {
        float worst = -1e9f;
        for (const auto& lra : tethers)
        {
            const float dist = glm::length(pos[lra.particleIndex] - pos[lra.pinIndex]);
            worst = std::max(worst, dist - lra.maxDistance);
        }
        return worst;
    };

    const auto cfg = clothCfg();
    ClothSimulator sim;
    sim.initialize(cfg);
    const glm::vec3* g = sim.getPositions();
    const std::vector<glm::vec3> grid(g, g + sim.getParticleCount());
    const auto shaped = reshape(sim, cfg.width);
    sim.captureRestPositions();
    sim.rebuildLRA();
    const auto tethers = sim.getLraConstraints();
    ASSERT_GT(tethers.size(), 0u);

    // Each tether is as long as the captured shape says, not the grid.
    for (const auto& lra : tethers)
    {
        SCOPED_TRACE("particle " + std::to_string(lra.particleIndex));
        const float restDist = glm::length(shaped[lra.particleIndex] - shaped[lra.pinIndex]);
        const float gridDist = glm::length(grid[lra.particleIndex] - grid[lra.pinIndex]);
        EXPECT_NEAR(lra.maxDistance, restDist, 1e-5f);
        EXPECT_GT(std::abs(lra.maxDistance - gridDist), 1e-3f) << "tether kept its grid length";
    }

    const auto tethered = hang(sim);
    for (uint32_t x = 0; x < cfg.width; ++x)
    {
        EXPECT_TRUE(sim.isParticlePinned(x));
        EXPECT_NEAR(glm::length(tethered[x] - shaped[x]), 0.0f, 1e-6f) << "pin " << x;
    }

    // Control: the same reshaped cloth with no tethers stretches past them.
    ClothSimulator loose;
    loose.initialize(cfg);
    reshape(loose, cfg.width);
    loose.captureRestPositions();
    const float looseExcess = worstExcess(hang(loose), tethers);
    const float tetheredExcess = worstExcess(tethered, tethers);
    ASSERT_GT(looseExcess, 0.05f)
        << "fixture: without tethers the cloth did not stretch, so this test could not fail";
    // Every tethered particle is no farther from its pin than it was at rest.
    EXPECT_LT(tetheredExcess, 1e-4f) << "a particle drifted past its LRA tether";

    // reset() returns to the captured shape, not to the grid.
    sim.reset();
    float worstFromShape = 0.0f;
    for (uint32_t i = 0; i < sim.getParticleCount(); ++i)
    {
        worstFromShape = std::max(worstFromShape, glm::length(sim.getPositions()[i] - shaped[i]));
    }
    EXPECT_LT(worstFromShape, 1e-6f) << "reset() did not return to the captured rest shape";
}

TEST(ClothSimulator, RebuildLRAWithNoPinsDoesNothing)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig());

    // No particles are pinned — rebuildLRA should not crash
    sim.rebuildLRA();

    // Simulate 10 frames — should work normally
    for (int i = 0; i < 10; ++i)
    {
        sim.simulate(1.0f / 60.0f);
    }

    // Verify simulation is still valid
    const glm::vec3* pos = sim.getPositions();
    EXPECT_NE(pos, nullptr);
    EXPECT_TRUE(sim.isInitialized());
}

// ---------------------------------------------------------------------------
// Phase 10.9 Pe8 — bucketed nearest-pin contract
//
// `buildLRAConstraints` previously did O(P·N) work per call (scan every pin
// for every non-pinned particle). The Pe8 refactor switches to a uniform
// spatial-bucket lookup. These tests pin the contract that must survive the
// algorithm change: same pin choice, same maxDistance, same coverage.
// ---------------------------------------------------------------------------

TEST(ClothSimulator, BuildLRAEachNonPinnedParticleGetsExactlyOneTether_Pe8)
{
    ClothSimulator sim;
    auto cfg = clothSmallConfig(8, 8);
    sim.initialize(cfg);

    // Pin two opposite corners.
    const glm::vec3* pos0 = sim.getPositions();
    const uint32_t topLeft     = 0;
    const uint32_t bottomRight = cfg.width * cfg.height - 1;
    sim.pinParticle(topLeft,     pos0[topLeft]);
    sim.pinParticle(bottomRight, pos0[bottomRight]);

    sim.captureRestPositions();
    sim.rebuildLRA();

    const auto& lra = sim.getLraConstraints();
    EXPECT_EQ(lra.size(), cfg.width * cfg.height - 2u)
        << "Every non-pinned particle should get exactly one LRA tether.";

    // Each constraint targets one of the two pinned particles.
    for (const auto& c : lra)
    {
        EXPECT_TRUE(c.pinIndex == topLeft || c.pinIndex == bottomRight);
        EXPECT_NE(c.particleIndex, topLeft);
        EXPECT_NE(c.particleIndex, bottomRight);
    }
}

TEST(ClothSimulator, BuildLRAPicksNearestPinAndExactDistance_Pe8)
{
    ClothSimulator sim;
    auto cfg = clothSmallConfig(8, 8);
    sim.initialize(cfg);

    const glm::vec3* pos = sim.getPositions();
    const uint32_t topLeft     = 0;
    const uint32_t bottomRight = cfg.width * cfg.height - 1;
    sim.pinParticle(topLeft,     pos[topLeft]);
    sim.pinParticle(bottomRight, pos[bottomRight]);

    sim.captureRestPositions();
    sim.rebuildLRA();

    // Index → constraint, for fast lookup.
    const auto& lra = sim.getLraConstraints();
    std::vector<const ClothSimulator::LRAConstraint*> byIndex(cfg.width * cfg.height, nullptr);
    for (const auto& c : lra)
    {
        byIndex[c.particleIndex] = &c;
    }

    // Brute-force the same query and compare.
    for (uint32_t i = 0; i < cfg.width * cfg.height; ++i)
    {
        if (i == topLeft || i == bottomRight)
        {
            EXPECT_EQ(byIndex[i], nullptr) << "Pinned particle " << i << " should have no tether.";
            continue;
        }

        const glm::vec3 dToTL = pos[i] - pos[topLeft];
        const glm::vec3 dToBR = pos[i] - pos[bottomRight];
        const float    d2TL  = glm::dot(dToTL, dToTL);
        const float    d2BR  = glm::dot(dToBR, dToBR);
        const uint32_t expectedPin = (d2TL <= d2BR) ? topLeft : bottomRight;
        const float    expectedDist = std::sqrt(std::min(d2TL, d2BR));

        ASSERT_NE(byIndex[i], nullptr) << "Particle " << i << " missing LRA constraint.";
        EXPECT_EQ(byIndex[i]->pinIndex, expectedPin)
            << "Particle " << i << " should tether to nearest pin.";
        EXPECT_NEAR(byIndex[i]->maxDistance, expectedDist, 1e-4f)
            << "Particle " << i << " maxDistance should equal nearest-pin Euclidean distance.";
    }
}

TEST(ClothSimulator, BuildLRAMatchesBruteForceOnDenseScatteredPins_Pe8)
{
    // Larger grid + scattered pin pattern stresses the bucket boundary cases:
    // pins at corners, edges, and interior cells; particles whose nearest pin
    // is across multiple bucket cells away.
    ClothSimulator sim;
    auto cfg = clothSmallConfig(16, 16);
    cfg.spacing = 0.5f;  // Mix spacing scales so the bucket sizing isn't trivial.
    sim.initialize(cfg);

    const glm::vec3* pos = sim.getPositions();
    const uint32_t total = cfg.width * cfg.height;

    // Deterministic pin scatter: every 11th particle (relatively prime to width=16).
    std::vector<uint32_t> pinIndices;
    for (uint32_t i = 0; i < total; i += 11)
    {
        sim.pinParticle(i, pos[i]);
        pinIndices.push_back(i);
    }

    sim.captureRestPositions();
    sim.rebuildLRA();

    const auto& lra = sim.getLraConstraints();
    EXPECT_EQ(lra.size(), total - pinIndices.size())
        << "Coverage: every non-pinned particle should be tethered.";

    // For every constraint, brute-force the nearest pin and compare.
    for (const auto& c : lra)
    {
        float    bestD2  = std::numeric_limits<float>::max();
        uint32_t bestPin = 0;
        for (uint32_t p : pinIndices)
        {
            const glm::vec3 d  = pos[c.particleIndex] - pos[p];
            const float    d2 = glm::dot(d, d);
            if (d2 < bestD2)
            {
                bestD2  = d2;
                bestPin = p;
            }
        }
        EXPECT_EQ(c.pinIndex, bestPin)
            << "Particle " << c.particleIndex << " should tether to brute-force-nearest pin "
            << bestPin << ", got " << c.pinIndex << ".";
        EXPECT_NEAR(c.maxDistance, std::sqrt(bestD2), 1e-4f);
    }
}

// 3D_E-0874: a particle exactly between two pins. The bucket search
// kept the first pin it met, so it could tether to a different pin than
// brute force, which takes the lower index on a tie.
TEST(ClothSimulator, BuildLRATiesGoToTheLowerPinLikeBruteForce)
{
    ClothSimulator sim;
    auto cfg = clothSmallConfig(16, 16);
    cfg.spacing = 0.5f;  // exact in binary, so mirrored distances tie exactly
    sim.initialize(cfg);

    const glm::vec3* pos = sim.getPositions();
    const uint32_t total = cfg.width * cfg.height;

    // Columns 3, 7, 11 and 15 of every row: columns 5, 9 and 13 sit exactly
    // between two pins, and with 2 m buckets the higher pin shares the
    // tied particle's bucket, so the search meets it first.
    std::vector<uint32_t> pinIndices;
    for (uint32_t i = 0; i < total; ++i)
    {
        if (i % 4 == 3)
        {
            sim.pinParticle(i, pos[i]);
            pinIndices.push_back(i);
        }
    }
    sim.captureRestPositions();
    sim.rebuildLRA();

    for (const auto& c : sim.getLraConstraints())
    {
        float    bestD2  = std::numeric_limits<float>::max();
        uint32_t bestPin = 0;
        for (uint32_t p : pinIndices)
        {
            const glm::vec3 d  = pos[c.particleIndex] - pos[p];
            const float    d2 = glm::dot(d, d);
            if (d2 < bestD2)
            {
                bestD2  = d2;
                bestPin = p;
            }
        }
        EXPECT_EQ(c.pinIndex, bestPin) << "particle " << c.particleIndex;
    }
}

// The CPU's bucket search and the GPU backend's builder
// (generateLraConstraints) are two copies of the nearest-pin rule. On a tie
// both must pick the same pin, whatever order the pins were added in.
TEST(ClothSimulator, BuildLRATiesMatchTheGpuBuilder)
{
    ClothSimulator sim;
    auto cfg = clothSmallConfig(16, 16);
    cfg.spacing = 0.5f;  // exact in binary, so mirrored distances tie exactly
    sim.initialize(cfg);

    const glm::vec3* pos = sim.getPositions();
    const uint32_t total = cfg.width * cfg.height;

    // The same pins as above, added highest index first, so a builder that
    // kept the first pin it met would pick the higher one on a tie.
    std::vector<uint32_t> pinIndices;
    for (uint32_t i = total; i-- > 0;)
    {
        if (i % 4 == 3)
        {
            sim.pinParticle(i, pos[i]);
            pinIndices.push_back(i);
        }
    }
    sim.captureRestPositions();
    sim.rebuildLRA();

    const std::vector<glm::vec3> positions(pos, pos + total);
    std::vector<GpuLraConstraint> gpuLras;
    generateLraConstraints(positions, pinIndices, gpuLras);

    const auto& cpuLras = sim.getLraConstraints();
    ASSERT_EQ(cpuLras.size(), gpuLras.size());
    for (size_t k = 0; k < cpuLras.size(); ++k)
    {
        EXPECT_EQ(cpuLras[k].particleIndex, gpuLras[k].particleIndex);
        EXPECT_EQ(cpuLras[k].pinIndex, gpuLras[k].pinIndex)
            << "particle " << cpuLras[k].particleIndex;
        EXPECT_FLOAT_EQ(cpuLras[k].maxDistance, gpuLras[k].maxDistance);
    }
}

TEST(ClothSimulator, BuildLRASinglePinTethersEverythingToIt_Pe8)
{
    ClothSimulator sim;
    auto cfg = clothSmallConfig(8, 8);
    sim.initialize(cfg);

    const glm::vec3* pos = sim.getPositions();
    const uint32_t pinIdx = (cfg.width * cfg.height) / 2;  // Centre particle.
    sim.pinParticle(pinIdx, pos[pinIdx]);

    sim.captureRestPositions();
    sim.rebuildLRA();

    const auto& lra = sim.getLraConstraints();
    EXPECT_EQ(lra.size(), cfg.width * cfg.height - 1u);

    for (const auto& c : lra)
    {
        EXPECT_EQ(c.pinIndex, pinIdx);
        const glm::vec3 d = pos[c.particleIndex] - pos[pinIdx];
        EXPECT_NEAR(c.maxDistance, glm::length(d), 1e-4f);
    }
}

TEST(ClothSimulator, BuildLRARebuildIsIdempotent_Pe8)
{
    // Calling rebuildLRA() twice with no pin changes should produce the same
    // constraint set — no duplicates, no drift.
    ClothSimulator sim;
    auto cfg = clothSmallConfig(8, 8);
    sim.initialize(cfg);

    const glm::vec3* pos = sim.getPositions();
    sim.pinParticle(0, pos[0]);
    sim.pinParticle(cfg.width * cfg.height - 1, pos[cfg.width * cfg.height - 1]);
    sim.captureRestPositions();
    sim.rebuildLRA();

    const auto firstSnapshot = sim.getLraConstraints();
    sim.rebuildLRA();
    const auto& secondSnapshot = sim.getLraConstraints();

    ASSERT_EQ(firstSnapshot.size(), secondSnapshot.size());
    for (size_t i = 0; i < firstSnapshot.size(); ++i)
    {
        EXPECT_EQ(firstSnapshot[i].particleIndex, secondSnapshot[i].particleIndex);
        EXPECT_EQ(firstSnapshot[i].pinIndex,      secondSnapshot[i].pinIndex);
        EXPECT_FLOAT_EQ(firstSnapshot[i].maxDistance, secondSnapshot[i].maxDistance);
    }
}

// ---------------------------------------------------------------------------
// Edge cases
// ---------------------------------------------------------------------------

// Slice 18 Ts3: dropped the literal-`64` `SubstepsClampedTo64` test —
// `SubstepsClampedToMaxSubsteps_Cl7` below pins the same contract
// using the named constant `MAX_SUBSTEPS`, which is more robust to
// future cap changes.

TEST(ClothSimulator, SimulateOnUninitializedDoesNotCrash)
{
    ClothSimulator sim;
    // Deliberately do NOT call initialize()
    EXPECT_FALSE(sim.isInitialized());

    // simulate() should return safely without crash
    sim.simulate(1.0f / 60.0f);

    // State should remain uninitialized
    EXPECT_FALSE(sim.isInitialized());
    EXPECT_EQ(sim.getParticleCount(), 0u);
    EXPECT_EQ(sim.getPositions(), nullptr);
}

// 3D_E-0874 — the grid is capped at 256 a side; the reported config said
// the size asked for, so a caller sizing from getConfig() read past the grid.
TEST(ClothSimulator, ConfigReportsTheCappedGrid_0874)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig(300, 3));
    ASSERT_TRUE(sim.isInitialized());
    EXPECT_EQ(sim.getGridWidth(), 256u);
    EXPECT_EQ(sim.getConfig().width, sim.getGridWidth());
    EXPECT_EQ(sim.getConfig().height, sim.getGridHeight());
}

// Collider lists stop growing at the limits the GPU backend already enforces.
TEST(ClothSimulator, ColliderCountsAreCappedAtTheGpuLimits)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig());

    for (int i = 0; i < 1000; ++i)
    {
        sim.addSphereCollider(glm::vec3(static_cast<float>(i), 0.0f, 0.0f), 1.0f);
        sim.addPlaneCollider(glm::vec3(0, 1, 0), static_cast<float>(i));
        sim.addCylinderCollider(glm::vec3(static_cast<float>(i), 0, 0), 1.0f, 1.0f);
        sim.addBoxCollider(glm::vec3(0.0f), glm::vec3(1.0f));
    }

    EXPECT_EQ(sim.getSphereColliderCount(), 32u);
    EXPECT_EQ(sim.getPlaneColliderCount(), 16u);
    EXPECT_LE(sim.getCylinderColliderCount(), 32u);
    EXPECT_LE(sim.getBoxColliderCount(), 32u);
}

// ---------------------------------------------------------------------------
// 3D_E-1281: cloth input guards and the LRA ring search
// ---------------------------------------------------------------------------

// Only the setters clamped compliance. A negative one from the config
// made the XPBD denominator shrink or flip sign, so the cloth could explode.
TEST(ClothSimulator, NegativeConfigComplianceIsClampedToZero)
{
    ClothConfig cfg = clothSmallConfig();
    cfg.stretchCompliance = -1.0f;
    cfg.shearCompliance = -2.0f;
    cfg.bendCompliance = -3.0f;
    ClothSimulator sim;
    sim.initialize(cfg);
    ASSERT_TRUE(sim.isInitialized());
    EXPECT_EQ(sim.getConfig().stretchCompliance, 0.0f);
    EXPECT_EQ(sim.getConfig().shearCompliance, 0.0f);
    EXPECT_EQ(sim.getConfig().bendCompliance, 0.0f);
}

// A non-finite compliance is refused, as a non-finite mass is (Cl8).
TEST(ClothSimulator, NonFiniteConfigComplianceRefusesInitialization)
{
    const float bad[] = {std::numeric_limits<float>::quiet_NaN(),
                         std::numeric_limits<float>::infinity()};
    for (int field = 0; field < 3; ++field)
    {
        for (float value : bad)
        {
            ClothConfig cfg = clothSmallConfig();
            float* target[] = {&cfg.stretchCompliance, &cfg.shearCompliance, &cfg.bendCompliance};
            *target[field] = value;
            ClothSimulator sim;
            sim.initialize(cfg);
            EXPECT_FALSE(sim.isInitialized()) << "field " << field << " = " << value;
        }
    }
}

// A cylinder with a zero, negative or NaN size was kept with size 0,
// and the collision margin then pushed cloth away from an invisible line.
TEST(ClothSimulator, CylinderWithoutPositiveFiniteSizeIsDropped)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig());
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    const glm::vec3 base(0.0f);
    sim.addCylinderCollider(base, 0.0f, 1.0f);
    sim.addCylinderCollider(base, -1.0f, 1.0f);
    sim.addCylinderCollider(base, nan, 1.0f);
    sim.addCylinderCollider(base, inf, 1.0f);
    sim.addCylinderCollider(base, 0.5f, 0.0f);
    sim.addCylinderCollider(base, 0.5f, -1.0f);
    sim.addCylinderCollider(base, 0.5f, nan);
    EXPECT_EQ(sim.getCylinderColliderCount(), 0u);

    sim.addCylinderCollider(base, 0.5f, 2.0f);
    EXPECT_EQ(sim.getCylinderColliderCount(), 1u);
}

// The interface documents stretch + shear + bend, and the GPU backend
// counts only those, but the CPU added the dihedrals, so the inspector showed
// a different number for the same cloth on each backend.
TEST(ClothSimulator, ConstraintCountIsDistanceConstraintsOnly)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig(4, 4));
    ASSERT_GT(sim.getDihedralConstraintCount(), 0u);
    // 4x4: stretch 2*4*3 = 24, shear 2*3*3 = 18, bend 2*4*2 = 16.
    EXPECT_EQ(sim.getConstraintCount(), 58u);
}

// 3D_E-1281: tethers for particles far from every pin (past the ring search's
// reach) still go to the nearest pin, a tie to the lowest pin index.
TEST(ClothSimulator, LraFarFromEveryPinMatchesBruteForce)
{
    ClothConfig cfg = clothSmallConfig(6, 6);
    ClothSimulator sim;
    sim.initialize(cfg);
    ASSERT_TRUE(sim.isInitialized());
    // Two pins at one far point (a tie), pinned high index first, and a third
    // further out: about 15 search rings from the grid.
    const glm::vec3 far(60.0f, 0.0f, 0.0f);
    ASSERT_TRUE(sim.pinParticle(7, far));
    ASSERT_TRUE(sim.pinParticle(3, far));
    ASSERT_TRUE(sim.pinParticle(30, glm::vec3(0.0f, 0.0f, -90.0f)));
    sim.rebuildLRA();

    const glm::vec3* p = sim.getPositions();
    const uint32_t pins[] = {3u, 7u, 30u};
    const auto& lras = sim.getLraConstraints();
    ASSERT_EQ(lras.size(), 33u);
    for (const auto& lra : lras)
    {
        float best = std::numeric_limits<float>::max();
        uint32_t bestPin = 0;
        for (uint32_t pin : pins)  // Ascending, so a tie keeps the lowest.
        {
            const glm::vec3 d = p[lra.particleIndex] - p[pin];
            if (glm::dot(d, d) < best)
            {
                best = glm::dot(d, d);
                bestPin = pin;
            }
        }
        EXPECT_EQ(lra.pinIndex, bestPin) << "particle " << lra.particleIndex;
        EXPECT_FLOAT_EQ(lra.maxDistance, std::sqrt(best)) << "particle " << lra.particleIndex;
    }
}

// 3D_E-1281: the old search walked every cell of each ring's cube, so its cost grew
// as the fourth power of the distance to the nearest pin. 50 rings out it took
// seconds per rebuild; the bounded search takes milliseconds. The bound is
// loose so a slow or busy machine still passes.
TEST(ClothSimulator, LraSearchFarFromEveryPinStaysCheap)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig(4, 4));
    ASSERT_TRUE(sim.isInitialized());
    // Cells are 4x the 1 m spacing, so 200 m is 50 rings from the grid.
    ASSERT_TRUE(sim.pinParticle(0, glm::vec3(200.0f, 0.0f, 0.0f)));

    const auto start = std::chrono::steady_clock::now();
    sim.rebuildLRA();
    const double seconds =
        std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();

    EXPECT_EQ(sim.getLraConstraints().size(), 15u);
    EXPECT_LT(seconds, 1.0) << "the tether search walked far past the nearest pin";
}
