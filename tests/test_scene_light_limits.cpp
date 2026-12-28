// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_scene_light_limits.cpp
/// @brief Lights past the renderer's limits are reported, once per change
///        (3D_E-1378).
#include "core/event_bus.h"
#include "core/logger.h"
#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "renderer/camera.h"
#include "renderer/light.h"
#include "renderer/renderer.h"
#include "scene/scene.h"
#include "test_helpers.h"

#include <gtest/gtest.h>

#include <string>

namespace Vestige::Test
{

class SceneLightLimitsTest : public GLTestFixture {};

TEST_F(SceneLightLimitsTest, LightsOverTheLimitAreReportedOncePerChange)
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
    EXPECT_EQ(warningsAfterDrawing(maxPoint + 3, maxSpot + 1), 2u) << "a new number is news";
}

}  // namespace Vestige::Test
