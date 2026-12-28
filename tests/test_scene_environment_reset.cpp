// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_scene_environment_reset.cpp
/// @brief 3D_E-1067: replacing the scene empties terrain, foliage, trees and grass.
#include "core/event_bus.h"
#include "core/system_events.h"
#include "environment/foliage_instance.h"
#include "environment/foliage_manager.h"
#include "environment/grass_config.h"
#include "environment/scene_environment_reset.h"
#include "environment/terrain.h"
#include "gl_test_fixture.h"
#include "physics/physics_world.h"
#include "renderer/grass_renderer.h"
#include "scene/scene.h"

#include <gtest/gtest.h>

#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>

#include <string>

using namespace Vestige;
using Vestige::Test::GLTestFixture;

namespace
{

class SceneEnvironmentResetTest : public GLTestFixture
{
protected:
    void TearDown() override
    {
        if (!Vestige::Test::GLTestEnvironment::wasInitialized())
        {
            return;
        }
    }
};

std::string assetDir()
{
    std::string shaders = VESTIGE_SHADER_DIR;
    return shaders.substr(0, shaders.rfind('/'));
}

}  // namespace

TEST_F(SceneEnvironmentResetTest, SceneReplacementEmptiesTheRendererOwnedWorld)
{
    EventBus bus;
    Scene scene;
    scene.attachEventBus(&bus);

    TerrainConfig terrainConfig;
    terrainConfig.width = 65;
    terrainConfig.depth = 65;
    terrainConfig.maxLodLevels = 3;
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(terrainConfig));

    FoliageManager foliage;
    TreeInstance tree;
    tree.position = glm::vec3(10.0f, 0.0f, 10.0f);
    foliage.placeTree(tree, 0.0f);
    ASSERT_GT(foliage.getChunkCount(), 0);

    GrassRenderer grass;
    ASSERT_TRUE(grass.init(assetDir()));
    grass.buildField(terrain, GrassConfig{});
    ASSERT_TRUE(grass.hasField());

    PhysicsWorld physics;
    ASSERT_TRUE(physics.initialize());
    const auto addGround = [&physics]()
    {
        return physics.createStaticBody(new JPH::BoxShape(JPH::Vec3(5.0f, 0.5f, 5.0f)),
                                        glm::vec3(0.0f));
    };
    const JPH::BodyID ground = addGround();
    const JPH::BodyID other = addGround();
    JPH::BodyID terrainBody = ground;

    SceneEnvironmentReset reset(bus, &foliage, &terrain, &grass, &physics, &terrainBody);
    {
        Scene::Replacement replacement(scene);  // what Start empty / a template / an open does
    }

    EXPECT_EQ(foliage.getChunkCount(), 0) << "trees and foliage survived the scene replacement";
    EXPECT_FALSE(terrain.isInitialized()) << "terrain survived the scene replacement";
    EXPECT_FALSE(grass.hasField()) << "the grass field survived the scene replacement";
    // Unseen ground would hold a new 2D scene's player up over every pit.
    EXPECT_FALSE(physics.getBodyInterface().IsAdded(ground)) << "the terrain can still be stood on";
    EXPECT_TRUE(terrainBody.IsInvalid());
    EXPECT_TRUE(physics.getBodyInterface().IsAdded(other));
}

// 3D_E-1367: leaving Play puts the same scene back. Terrain and foliage are
// not in the Play copy, so the restore must leave them alone.
TEST_F(SceneEnvironmentResetTest, RestoringTheSameSceneKeepsTheWorld)
{
    EventBus bus;
    Scene scene;
    scene.attachEventBus(&bus);

    TerrainConfig terrainConfig;
    terrainConfig.width = 65;
    terrainConfig.depth = 65;
    terrainConfig.maxLodLevels = 3;
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(terrainConfig));

    FoliageManager foliage;
    TreeInstance tree;
    tree.position = glm::vec3(10.0f, 0.0f, 10.0f);
    foliage.placeTree(tree, 0.0f);
    ASSERT_GT(foliage.getChunkCount(), 0);

    bool sawRestoring = false;
    bus.subscribe<SceneUnloadedEvent>([&sawRestoring](const SceneUnloadedEvent& e)
    {
        sawRestoring = e.restoring;
    });

    PhysicsWorld physics;
    ASSERT_TRUE(physics.initialize());
    JPH::BodyID terrainBody = physics.createStaticBody(
        new JPH::BoxShape(JPH::Vec3(5.0f, 0.5f, 5.0f)), glm::vec3(0.0f));

    SceneEnvironmentReset reset(bus, &foliage, &terrain, nullptr, &physics, &terrainBody);
    {
        Scene::Replacement replacement(scene, Scene::Replacement::Kind::Restore);
    }

    EXPECT_TRUE(sawRestoring);
    EXPECT_GT(foliage.getChunkCount(), 0) << "a Play restore emptied the foliage";
    EXPECT_TRUE(terrain.isInitialized()) << "a Play restore shut the terrain down";
    EXPECT_TRUE(physics.getBodyInterface().IsAdded(terrainBody)) << "a Play restore took its body";
}

TEST_F(SceneEnvironmentResetTest, NullPartsAreSkipped)
{
    EventBus bus;
    Scene scene;
    scene.attachEventBus(&bus);
    SceneEnvironmentReset reset(bus, nullptr, nullptr, nullptr, nullptr, nullptr);
    Scene::Replacement replacement(scene);
    SUCCEED();
}
