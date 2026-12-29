// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_ground_scene.cpp
/// @brief 3D_E-1554, 3D_E-1558, 3D_E-1630: a scene of hills, a pond and a lot of
///        painted scatter, saved and loaded as the editor does it.
///
/// The process test ground_reaches_the_screen.py and timed runs open the same
/// scene: with VESTIGE_GROUND_SCENE set, it is written there and kept.
#include "core/engine.h"
#include "editor/command_history.h"
#include "editor/scene_serializer.h"
#include "editor/tools/brush_tool.h"
#include "environment/biome_preset.h"
#include "environment/foliage_chunk.h"
#include "environment/foliage_manager.h"
#include "environment/terrain.h"
#include "gl_test_fixture.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/light_component.h"
#include "scene/scene.h"
#include "scene/water_surface.h"
#include "systems/vegetation_system.h"
#include "test_helpers.h"

#include <glm/glm.hpp>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <memory>

using namespace Vestige;

namespace
{

const glm::vec2 POND(0.0f, -20.0f);
constexpr float WATER_Y = 4.6f;

/// Hills 8 m high and 40 m apart, with a hollow for the pond.
float groundAt(float x, float z)
{
    const float hills = 8.0f + 4.0f * std::sin(x * 0.157f + 1.2f) * std::cos(z * 0.157f);
    const float shore = glm::distance(glm::vec2(x, z), POND);
    return glm::mix(3.0f, hills, glm::smoothstep(5.0f, 14.0f, shore));
}

void shapeGround(Terrain& terrain)
{
    const TerrainConfig& config = terrain.getConfig();
    for (int z = 0; z < config.depth; ++z)
    {
        for (int x = 0; x < config.width; ++x)
        {
            const float height = groundAt(config.origin.x + static_cast<float>(x) * config.spacingX,
                                          config.origin.z + static_cast<float>(z) * config.spacingZ);
            terrain.setRawHeight(x, z, height / config.heightScale);
        }
    }
    terrain.updateHeightmapRegion(0, 0, config.width, config.depth);
    terrain.updateNormalMapRegion(0, 0, config.width, config.depth);
    terrain.buildQuadtree();
}

/// Paints the Desert biome over about 1000 square meters round the pond.
void paintDesert(FoliageManager& plants, const Terrain& terrain)
{
    const BiomeLibrary library;
    const auto names = library.getPresetNames();
    const auto desert = std::find(names.begin(), names.end(), "Desert");
    ASSERT_NE(desert, names.end());

    CommandHistory history;
    BrushTool brush;
    brush.setEnabled(true, plants, history);
    brush.mode = BrushTool::Mode::BIOME;
    brush.biome = library.getPreset(static_cast<int>(desert - names.begin()));
    brush.radius = 3.0f;
    for (float z = -36.0f; z <= 2.0f; z += 4.0f)
    {
        for (float x = -18.0f; x <= 18.0f; x += 4.0f)
        {
            if (glm::distance(glm::vec2(x, z), POND) < 11.0f)
            {
                continue;
            }
            const Ray down{glm::vec3(x, 100.0f, z), glm::vec3(0.0f, -1.0f, 0.0f)};
            brush.processInput(down, true, 0.016f, plants, history, &terrain);
            brush.processInput(down, false, 0.016f, plants, history, &terrain);
        }
    }
}

size_t countScatter(const FoliageManager& plants)
{
    size_t count = 0;
    for (const FoliageChunk* chunk : plants.getAllChunks())
    {
        count += chunk->getScatter().size();
    }
    return count;
}

class GroundSceneTest : public Vestige::Test::GLTestFixture
{
};

} // namespace

TEST_F(GroundSceneTest, HillsPondAndScatterSurviveSavingAndLoading_1554)
{
    TerrainConfig config;
    config.origin = glm::vec3(-128.0f, 0.0f, -128.0f);
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(config));
    shapeGround(terrain);
    FoliageManager plants;
    ASSERT_NO_FATAL_FAILURE(paintDesert(plants, terrain));
    const size_t objects = countScatter(plants);
    EXPECT_GT(objects, 1000u);

    Scene scene("Dense");
    auto* sun = scene.createEntity("Sun")->addComponent<DirectionalLightComponent>();
    sun->light.direction = glm::normalize(glm::vec3(1.0f, -0.28f, -0.3f));  // 15 degrees up
    Entity* pond = scene.createEntity("Pond");
    pond->transform.position = glm::vec3(POND.x, WATER_Y, POND.y);
    WaterSurfaceConfig& water = pond->addComponent<WaterSurfaceComponent>()->getConfig();
    water.width = 22.0f;
    water.depth = 22.0f;

    const Testing::ScopedTempDir dir("ground_scene");
    const char* kept = std::getenv("VESTIGE_GROUND_SCENE");
    const std::filesystem::path path = kept ? std::filesystem::path(kept) : dir.path() / "dense.scene";
    ResourceManager resources;
    ASSERT_TRUE(SceneSerializer::saveScene(scene, path, resources, &plants, &terrain).success);

    Scene loaded("Loaded");
    FoliageManager loadedPlants;
    Terrain loadedTerrain;
    const auto result =
        SceneSerializer::loadScene(loaded, path, resources, &loadedPlants, &loadedTerrain);
    ASSERT_TRUE(result.success) << result.errorMessage;
    EXPECT_EQ(result.warningCount, 0);
    EXPECT_EQ(countScatter(loadedPlants), objects);
    EXPECT_EQ(loadedPlants.getTotalFoliageCount(), plants.getTotalFoliageCount());
    EXPECT_NEAR(loadedTerrain.getHeight(10.0f, 5.0f), terrain.getHeight(10.0f, 5.0f), 0.01f);
    ASSERT_NE(loaded.findEntity("Pond"), nullptr);
    EXPECT_NE(loaded.findEntity("Pond")->getComponent<WaterSurfaceComponent>(), nullptr);
}

// The renderer reads each type's sway through a pointer the system sets.
TEST_F(GroundSceneTest, TheVegetationSystemGivesTheRendererItsWinds_1558)
{
    Engine engine;  // bare: no assets, so the shaders do not load
    VegetationSystem vegetation;
    ASSERT_TRUE(vegetation.initialize(engine));
    EXPECT_EQ(vegetation.getFoliageRenderer().typeWinds,
              &vegetation.getFoliageManager().getTypeWinds());
    vegetation.shutdown();
}
