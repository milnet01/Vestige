// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_world_change_events.cpp
/// @brief 3D_E-1362, 3D_E-1542: a change of the weather or of the terrain's
///        heights is announced once, and the On Weather Changed node hears it.
#include "core/engine.h"
#include "core/event_bus.h"
#include "core/system_events.h"
#include "environment/environment_forces.h"
#include "gl_test_fixture.h"
#include "scripting/pin_id.h"
#include "scripting/script_events.h"
#include "scripting/script_graph.h"
#include "scripting/script_instance.h"
#include "scripting/scripting_system.h"
#include "systems/atmosphere_system.h"
#include "systems/terrain_system.h"

#include <gtest/gtest.h>

#include <vector>

using namespace Vestige;

TEST(WeatherChangedEvents, EachChangeIsAnnouncedOnce)
{
    Engine engine;
    AtmosphereSystem atmosphere;
    ASSERT_TRUE(atmosphere.initialize(engine));
    std::vector<WeatherChangedEvent> heard;
    engine.getEventBus().subscribe<WeatherChangedEvent>(
        [&heard](const WeatherChangedEvent& e) { heard.push_back(e); });
    atmosphere.update(0.1f);
    EXPECT_TRUE(heard.empty()) << "nothing changed";

    WeatherState rain;
    rain.temperature = 8.0f;
    rain.humidity = 0.9f;
    rain.precipitation = 0.7f;
    atmosphere.getEnvironmentForces().setWeather(rain);
    atmosphere.getEnvironmentForces().setWindStrength(5.0f);
    atmosphere.update(0.1f);
    atmosphere.update(0.1f);
    ASSERT_EQ(heard.size(), 1u);
    EXPECT_FLOAT_EQ(heard[0].temperature, 8.0f);
    EXPECT_FLOAT_EQ(heard[0].humidity, 0.9f);
    EXPECT_FLOAT_EQ(heard[0].precipitation, 0.7f);
    EXPECT_FLOAT_EQ(heard[0].windStrength, 5.0f);
    atmosphere.shutdown();
}

TEST(WeatherChangedEvents, TheScriptNodeHearsAChangeOnce)
{
    Engine engine;
    AtmosphereSystem atmosphere;
    ASSERT_TRUE(atmosphere.initialize(engine));
    ScriptingSystem scripting;
    ASSERT_TRUE(scripting.initialize(engine));
    int published = 0;
    engine.getEventBus().subscribe<ScriptCustomEvent>(
        [&published](const ScriptCustomEvent&) { ++published; });
    ScriptGraph graph;
    const uint32_t onWeather = graph.addNode("OnWeatherChanged");
    graph.addConnection(onWeather, "Changed", graph.addNode("PublishEvent"), "Exec");
    ScriptInstance script;
    script.initialize(graph, 1);
    scripting.registerInstance(script);

    WeatherState cold;
    cold.temperature = -4.0f;
    atmosphere.getEnvironmentForces().setWeather(cold);
    atmosphere.update(0.1f);
    atmosphere.update(0.1f);
    EXPECT_EQ(published, 1);
    EXPECT_FLOAT_EQ(
        script.getNodeInstance(onWeather)->outputValues[internPin("temperature")].asFloat(), -4.0f);
    scripting.shutdown();
    atmosphere.shutdown();
}

class TerrainModifiedEvents : public ::Vestige::Test::GLTestFixture
{
};

TEST_F(TerrainModifiedEvents, AFramesHeightEditsAreAnnouncedAsOneArea)
{
    Engine engine;
    TerrainSystem system;
    system.keepLoadedField();
    ASSERT_TRUE(system.initialize(engine));
    std::vector<TerrainModifiedEvent> heard;
    engine.getEventBus().subscribe<TerrainModifiedEvent>(
        [&heard](const TerrainModifiedEvent& e) { heard.push_back(e); });

    TerrainConfig config;
    config.width = 33;
    config.depth = 33;
    config.spacingX = 2.0f;
    config.spacingZ = 1.0f;
    config.origin = glm::vec3(-32.0f, 0.0f, -16.0f);
    config.gridResolution = 33;
    config.maxLodLevels = 1;
    Terrain& terrain = system.getTerrain();
    ASSERT_TRUE(terrain.initialize(config));
    system.update(0.1f);
    ASSERT_EQ(heard.size(), 1u) << "a new terrain is a change";
    EXPECT_FLOAT_EQ(heard[0].minX, -32.0f);
    EXPECT_FLOAT_EQ(heard[0].maxX, 32.0f);

    heard.clear();
    terrain.updateHeightmapRegion(4, 6, 2, 2);
    terrain.updateHeightmapRegion(10, 3, 1, 1);
    system.update(0.1f);
    system.update(0.1f);
    ASSERT_EQ(heard.size(), 1u);
    // cppcheck-suppress containerOutOfBounds  ; FP: update() refills heard through the bus callback
    const TerrainModifiedEvent& area = heard[0];
    EXPECT_FLOAT_EQ(area.minX, -32.0f + 4.0f * 2.0f);
    EXPECT_FLOAT_EQ(area.maxX, -32.0f + 10.0f * 2.0f);
    EXPECT_FLOAT_EQ(area.minZ, -16.0f + 3.0f);
    EXPECT_FLOAT_EQ(area.maxZ, -16.0f + 7.0f);
    system.shutdown();
}
