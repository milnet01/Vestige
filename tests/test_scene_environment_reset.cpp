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
#include "renderer/grass_renderer.h"
#include "scene/scene.h"

#include <gtest/gtest.h>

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

    SceneEnvironmentReset reset(bus, &foliage, &terrain, &grass);
    {
        Scene::Replacement replacement(scene);  // what Start empty / a template / an open does
    }

    EXPECT_EQ(foliage.getChunkCount(), 0) << "trees and foliage survived the scene replacement";
    EXPECT_FALSE(terrain.isInitialized()) << "terrain survived the scene replacement";
    EXPECT_FALSE(grass.hasField()) << "the grass field survived the scene replacement";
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

    SceneEnvironmentReset reset(bus, &foliage, &terrain, nullptr);
    {
        Scene::Replacement replacement(scene, Scene::Replacement::Kind::Restore);
    }

    EXPECT_TRUE(sawRestoring);
    EXPECT_GT(foliage.getChunkCount(), 0) << "a Play restore emptied the foliage";
    EXPECT_TRUE(terrain.isInitialized()) << "a Play restore shut the terrain down";
}

TEST_F(SceneEnvironmentResetTest, NullPartsAreSkipped)
{
    EventBus bus;
    Scene scene;
    scene.attachEventBus(&bus);
    SceneEnvironmentReset reset(bus, nullptr, nullptr, nullptr);
    Scene::Replacement replacement(scene);
    SUCCEED();
}
