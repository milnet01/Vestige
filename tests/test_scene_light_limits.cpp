// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_scene_light_limits.cpp
/// @brief Lights past the renderer's limits are reported, once for each new
///        highest count in a scene (3D_E-1378).
#include "core/event_bus.h"
#include "core/logger.h"
#include "core/system_events.h"
#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "renderer/camera.h"
#include "renderer/light.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "renderer/renderer.h"
#include "scene/entity.h"
#include "scene/light_component.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"
#include "test_helpers.h"

#include <gtest/gtest.h>

#include <memory>
#include <string>

namespace Vestige::Test
{

class SceneLightLimitsTest : public GLTestFixture {};

TEST_F(SceneLightLimitsTest, EachNewHighestCountIsReportedOnceAScene)
{
    ScopedLeakCheckDisable noLeakTracking;
    std::string assets = VESTIGE_SHADER_DIR;
    assets = assets.substr(0, assets.rfind('/'));
    EventBus bus;
    Renderer renderer(bus);
    ASSERT_TRUE(renderer.loadShaders(assets));
    renderer.initFramebuffers(64, 64, 1);

    SceneRenderData data;
    const Camera camera;
    const auto warningsAfterDrawing = [&](size_t pointLights, size_t spotLights)
    {
        data.pointLights.resize(pointLights);
        data.spotLights.resize(spotLights);
        renderer.renderScene(data, camera, 1.0f);
        return Testing::countWarningsContaining("lights over the limit are not lit");
    };
    const auto maxPoint = static_cast<size_t>(MAX_POINT_LIGHTS);
    const auto maxSpot = static_cast<size_t>(MAX_SPOT_LIGHTS);

    Logger::clearEntries();
    EXPECT_EQ(warningsAfterDrawing(maxPoint, maxSpot), 0u);
    EXPECT_EQ(warningsAfterDrawing(maxPoint + 2, maxSpot + 1), 1u);
    EXPECT_EQ(Testing::countWarningsContaining("2 point"), 1u);
    EXPECT_EQ(Testing::countWarningsContaining("1 spot"), 1u);
    EXPECT_EQ(warningsAfterDrawing(maxPoint + 2, maxSpot + 1), 1u) << "repeated every frame";
    EXPECT_EQ(warningsAfterDrawing(maxPoint + 3, maxSpot + 1), 2u) << "a higher number is news";
    EXPECT_EQ(warningsAfterDrawing(maxPoint, maxSpot), 2u);
    EXPECT_EQ(warningsAfterDrawing(maxPoint + 3, maxSpot + 1), 2u) << "a blinking light repeats it";

    bus.publish(SceneUnloadedEvent(nullptr, /*isRestoring=*/true));
    EXPECT_EQ(warningsAfterDrawing(maxPoint + 3, maxSpot + 1), 2u) << "leaving Play is no new scene";
    bus.publish(SceneUnloadedEvent(nullptr));
    EXPECT_EQ(warningsAfterDrawing(maxPoint + 1, maxSpot), 3u) << "a new scene reports its own";
}

// Scene collection used to drop them itself, before the renderer could count.
TEST_F(SceneLightLimitsTest, GlowingObjectsOverTheLimitReachTheRenderersCount)
{
    const auto mesh = std::make_shared<Mesh>(Mesh::createCube());
    const auto material = std::make_shared<Material>();
    material->setEmissive(glm::vec3(1.0f));
    Scene scene;
    const auto count = static_cast<size_t>(MAX_POINT_LIGHTS) + 4;
    for (size_t i = 0; i < count; ++i)
    {
        Entity* lantern = scene.createEntity("Lantern");
        auto* meshRenderer = lantern->addComponent<MeshRenderer>();
        meshRenderer->setMesh(mesh);
        meshRenderer->setMaterial(material);
        lantern->addComponent<EmissiveLightComponent>();
    }
    EXPECT_EQ(scene.collectRenderData().pointLights.size(), count);
}

}  // namespace Vestige::Test
