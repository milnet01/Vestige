// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_cloth_simulation_collision.cpp
/// @brief Unit tests for ClothSimulator mesh collision and self-collision.
#include "physics/cloth_simulator.h"
#include "physics/cloth_mesh_collider.h"
#include "cloth_test_helpers.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>

using namespace Vestige;

// Canonical definitions in cloth_test_helpers.h (Slice 18 Ts3, Slice 20 Ts20-DU5).
using Testing::clothSmallConfig;
using Testing::makeTriangle;

// ===========================================================================
// ClothSimulator — Mesh Collider Integration
// ===========================================================================

TEST(ClothMeshCollision, MeshColliderPreventsPassthrough)
{
    // Create a cloth that will fall onto a flat triangle mesh at Y=-2
    ClothSimulator sim;
    auto cfg = clothSmallConfig(3, 3);
    cfg.spacing = 0.5f;
    cfg.substeps = 10;
    sim.initialize(cfg);

    // Create a large flat quad collider at Y=-2
    std::vector<glm::vec3> quadVerts = {
        {-5, -2, -5}, {5, -2, -5}, {5, -2, 5}, {-5, -2, 5}
    };
    std::vector<uint32_t> quadIdx = {0, 1, 2, 0, 2, 3};

    ClothMeshCollider collider;
    collider.build(quadVerts.data(), quadVerts.size(),
                   quadIdx.data(), quadIdx.size());

    sim.addMeshCollider(&collider);

    // Simulate for 2 seconds (cloth falls under gravity)
    for (int i = 0; i < 120; ++i)
    {
        sim.simulate(1.0f / 60.0f);
    }

    // All particles should be above Y=-2 (collision prevents passthrough)
    const glm::vec3* pos = sim.getPositions();
    for (uint32_t i = 0; i < sim.getParticleCount(); ++i)
    {
        EXPECT_GE(pos[i].y, -2.02f) << "Particle " << i << " fell through mesh collider";
    }
}

TEST(ClothMeshCollision, ClearMeshColliders)
{
    ClothSimulator sim;
    auto cfg = clothSmallConfig(3, 3);
    cfg.spacing = 0.5f;
    cfg.substeps = 10;
    sim.initialize(cfg);

    // The floor MeshColliderPreventsPassthrough lands the cloth on. Once it is
    // cleared, the same fall goes straight through where it was.
    std::vector<glm::vec3> quadVerts = {
        {-5, -2, -5}, {5, -2, -5}, {5, -2, 5}, {-5, -2, 5}
    };
    std::vector<uint32_t> quadIdx = {0, 1, 2, 0, 2, 3};
    ClothMeshCollider collider;
    collider.build(quadVerts.data(), quadVerts.size(), quadIdx.data(), quadIdx.size());

    sim.addMeshCollider(&collider);
    sim.clearMeshColliders();

    for (int i = 0; i < 120; ++i)
    {
        sim.simulate(1.0f / 60.0f);
    }

    const glm::vec3* pos = sim.getPositions();
    for (uint32_t i = 0; i < sim.getParticleCount(); ++i)
    {
        EXPECT_LT(pos[i].y, -2.5f) << "particle " << i << " stopped on a cleared collider";
    }
}

// ===========================================================================
// ClothSimulator — Self-Collision
// ===========================================================================

TEST(ClothSelfCollision, DefaultDisabled)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig());
    EXPECT_FALSE(sim.isSelfCollisionEnabled());
    EXPECT_NEAR(sim.getSelfCollisionDistance(), 0.02f, 1e-5f);
}

TEST(ClothSelfCollision, EnableDisable)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig());

    sim.enableSelfCollision(true);
    EXPECT_TRUE(sim.isSelfCollisionEnabled());

    sim.enableSelfCollision(false);
    EXPECT_FALSE(sim.isSelfCollisionEnabled());
}

TEST(ClothSelfCollision, SetDistance)
{
    ClothSimulator sim;
    sim.initialize(clothSmallConfig());

    sim.setSelfCollisionDistance(0.05f);
    EXPECT_NEAR(sim.getSelfCollisionDistance(), 0.05f, 1e-5f);

    // Minimum clamp
    sim.setSelfCollisionDistance(0.0001f);
    EXPECT_GE(sim.getSelfCollisionDistance(), 0.001f);
}

TEST(ClothSelfCollision, SimulateWithSelfCollisionEnabled)
{
    ClothSimulator sim;
    auto cfg = clothSmallConfig(4, 4);
    cfg.spacing = 0.5f;
    cfg.substeps = 5;
    sim.initialize(cfg);

    sim.enableSelfCollision(true);
    sim.setSelfCollisionDistance(0.05f);

    // Should not crash when simulating with self-collision
    for (int i = 0; i < 60; ++i)
    {
        sim.simulate(1.0f / 60.0f);
    }

    // Basic sanity: cloth should still be finite
    const glm::vec3* pos = sim.getPositions();
    for (uint32_t i = 0; i < sim.getParticleCount(); ++i)
    {
        EXPECT_FALSE(std::isnan(pos[i].x));
        EXPECT_FALSE(std::isnan(pos[i].y));
        EXPECT_FALSE(std::isnan(pos[i].z));
    }
}

TEST(ClothSelfCollision, FoldedClothMaintainsMinDistance)
{
    // A 2x10 strip folded into a hanging loop: its two end rows are pinned
    // 3 cm apart, so the two halves hang side by side and press together.
    static constexpr uint32_t kW = 2;
    static constexpr uint32_t kH = 10;
    constexpr float kGap = 0.03f;
    constexpr float kCollisionDist = 0.08f;

    // Smallest distance between two free particles more than one grid step
    // apart (the pinned end rows are held 3 cm apart on purpose).
    auto closestNonAdjacent = [](const ClothSimulator& sim)
    {
        const glm::vec3* pos = sim.getPositions();
        float closest = 1e9f;
        for (uint32_t i = 0; i < kW * kH; ++i)
        {
            for (uint32_t j = i + 1; j < kW * kH; ++j)
            {
                const int dr = static_cast<int>(i / kW) - static_cast<int>(j / kW);
                const int dc = static_cast<int>(i % kW) - static_cast<int>(j % kW);
                if ((dr >= -1 && dr <= 1 && dc >= -1 && dc <= 1)
                    || sim.isParticlePinned(i) || sim.isParticlePinned(j))
                {
                    continue;
                }
                closest = std::min(closest, glm::length(pos[i] - pos[j]));
            }
        }
        return closest;
    };

    // Closest approach over the last half second of a 2 s hang.
    auto hangLoop = [&](bool selfCollision)
    {
        ClothSimulator sim;
        auto cfg = clothSmallConfig(kW, kH);
        cfg.spacing = 0.2f;
        cfg.substeps = 10;
        cfg.damping = 0.05f;
        sim.initialize(cfg);
        for (uint32_t c = 0; c < kW; ++c)
        {
            const glm::vec3 end = sim.getPositions()[c];
            sim.pinParticle(c, end);
            sim.pinParticle((kH - 1) * kW + c, end + glm::vec3(0.0f, 0.0f, kGap));
        }
        sim.enableSelfCollision(selfCollision);
        sim.setSelfCollisionDistance(kCollisionDist);

        float closest = 1e9f;
        for (int i = 0; i < 120; ++i)
        {
            sim.simulate(1.0f / 60.0f);
            if (i >= 90)
            {
                closest = std::min(closest, closestNonAdjacent(sim));
            }
        }
        return closest;
    };

    // Control: without self-collision the two halves touch.
    const float closestOff = hangLoop(false);
    ASSERT_LT(closestOff, 0.5f * kCollisionDist)
        << "fixture: the two halves of the loop never touched";

    const float closestOn = hangLoop(true);
    EXPECT_GE(closestOn, 0.5f * kCollisionDist)
        << "self-collision let the two halves come within " << closestOn << " m";
}

// ===========================================================================
// Combined: Mesh Collision + Self-Collision
// ===========================================================================

TEST(ClothCollisionCombined, BothCollisionModesSimultaneously)
{
    ClothSimulator sim;
    auto cfg = clothSmallConfig(3, 3);
    cfg.spacing = 0.5f;
    cfg.substeps = 8;
    sim.initialize(cfg);

    // Add mesh collider floor
    std::vector<glm::vec3> floorVerts = {
        {-5, -1.5f, -5}, {5, -1.5f, -5}, {5, -1.5f, 5}, {-5, -1.5f, 5}
    };
    std::vector<uint32_t> floorIdx = {0, 1, 2, 0, 2, 3};
    ClothMeshCollider floor;
    floor.build(floorVerts.data(), floorVerts.size(),
                floorIdx.data(), floorIdx.size());

    sim.addMeshCollider(&floor);
    sim.enableSelfCollision(true);
    sim.setSelfCollisionDistance(0.05f);

    // Simulate
    for (int i = 0; i < 120; ++i)
    {
        sim.simulate(1.0f / 60.0f);
    }

    // Particles should be above floor and not NaN
    const glm::vec3* pos = sim.getPositions();
    for (uint32_t i = 0; i < sim.getParticleCount(); ++i)
    {
        EXPECT_GE(pos[i].y, -1.52f);
        EXPECT_FALSE(std::isnan(pos[i].x));
    }
}
