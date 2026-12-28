// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_json_number_hardening.cpp
/// @brief A number read from a JSON file must be finite and in range before
///        it is narrowed to float or int; an out-of-range value is rejected
///        or replaced by the field's default, never passed on as infinity.
#include "audio/audio_ducking.h"
#include "audio/procedural/material_sound_bank.h"
#include "core/settings.h"
#include "editor/widgets/animation_curve.h"
#include "editor/widgets/color_gradient.h"
#include "environment/spline_path.h"
#include "animation/lip_sync.h"
#include "formula/expression.h"
#include "formula/formula.h"
#include "formula/formula_preset.h"
#include "renderer/material.h"
#include "resource/resource_manager.h"
#include "scripting/script_value.h"
#include "ui/caption_map.h"
#include "utils/material_json.h"
#include "utils/mesh_recipe.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <stdexcept>

using namespace Vestige;
using json = nlohmann::json;

TEST(JsonNumberHardening, MaterialSoundBankRejectsHugeNumbers)
{
    Procedural::MaterialSoundBank bank;
    ASSERT_TRUE(bank.loadFromString(R"({"materials":{"default":{"model":"modal",
        "durSec":1e300,"modes":[{"f":1e300,"d":1e300,"g":1e300}]}}})"));
    const auto& def = bank.defFor(SurfaceMaterial::Default);
    EXPECT_TRUE(std::isfinite(def.durSec));
    ASSERT_EQ(def.modes.size(), 1u);
    EXPECT_TRUE(std::isfinite(def.modes[0].freqHz));
    EXPECT_TRUE(std::isfinite(def.modes[0].decay));
    EXPECT_TRUE(std::isfinite(def.modes[0].gain));
}

TEST(JsonNumberHardening, DuckingRouteRejectsHugeNumbers)
{
    const json j = json::parse(R"({"routes":[{"source":"voice","target":"music",
        "attack":1e300,"release":1e300,"duckFactor":1e300}]})");
    const auto routes = parseDuckingRoutes(j);
    ASSERT_EQ(routes.size(), 1u);
    EXPECT_TRUE(std::isfinite(routes[0].params.attackSeconds));
    EXPECT_TRUE(std::isfinite(routes[0].params.releaseSeconds));
    EXPECT_TRUE(std::isfinite(routes[0].params.duckFactor));
}

TEST(JsonNumberHardening, SettingsHugeNumbersFallBackToDefaults)
{
    Settings defaults;
    Settings s;
    json j = json::object();
    j["schemaVersion"] = kCurrentSchemaVersion;
    j["display"] = {{"windowWidth", 1e20}, {"renderScale", 1e300}};
    ASSERT_TRUE(s.fromJson(j));
    EXPECT_EQ(s.display.windowWidth, defaults.display.windowWidth);
    EXPECT_FLOAT_EQ(s.display.renderScale, defaults.display.renderScale);
}

TEST(JsonNumberHardening, AnimationCurveRejectsHugeNumbersAndSkipsNonObjects)
{
    const json j = json::parse(R"([5, {"t":1e300,"v":0.5}, {"t":0.0,"v":1.0}, {"t":1.0,"v":0.0}])");
    AnimationCurve c;
    ASSERT_NO_THROW(c = AnimationCurve::fromJson(j));
    for (const auto& k : c.keyframes)
    {
        EXPECT_TRUE(std::isfinite(k.time));
        EXPECT_TRUE(std::isfinite(k.value));
    }
}

TEST(JsonNumberHardening, ColorGradientRejectsHugeNumbersAndSkipsNonObjects)
{
    const json j = json::parse(R"([5, {"pos":1e300,"r":1e300}, {"pos":0.0}, {"pos":1.0}])");
    ColorGradient g;
    ASSERT_NO_THROW(g = ColorGradient::fromJson(j));
    for (const auto& s : g.stops)
    {
        EXPECT_TRUE(std::isfinite(s.position));
        EXPECT_TRUE(std::isfinite(s.color.r));
    }
}

TEST(JsonNumberHardening, SplinePathSkipsBadWaypoints)
{
    SplinePath path;
    const json j = json::parse(R"({"waypoints":["x",[1,2,"a"],[1e300,0,0],[1,2,3]],"width":1e300})");
    ASSERT_NO_THROW(path.deserialize(j));
    ASSERT_EQ(path.getWaypointCount(), 1);
    EXPECT_FLOAT_EQ(path.getWaypoints()[0].z, 3.0f);
    EXPECT_TRUE(std::isfinite(path.width));
}

// Red here is an assert abort in nlohmann (read past the end), so it is its own test.
TEST(JsonNumberHardening, SplinePathSkipsShortWaypoint)
{
    SplinePath path;
    const json j = json::parse(R"({"waypoints":[[1,2],[4,5,6]]})");
    ASSERT_NO_THROW(path.deserialize(j));
    EXPECT_EQ(path.getWaypointCount(), 1);
}

TEST(JsonNumberHardening, LipSyncRejectsHugeDuration)
{
    LipSyncPlayer player;
    EXPECT_FALSE(player.loadTrackFromString(R"({"metadata":{"duration":1e300},
        "mouthCues":[{"start":0.0,"end":1.0,"value":"A"}]})"));
}

TEST(JsonNumberHardening, LipSyncRejectsHugeCueTimes)
{
    LipSyncPlayer player;
    EXPECT_FALSE(player.loadTrackFromString(R"({"mouthCues":[{"start":0.0,"end":1e300,"value":"A"}]})"));
}

TEST(JsonNumberHardening, ExpressionLiteralRejectsHugeNumber)
{
    EXPECT_NO_THROW(ExprNode::fromJson(json(2.5)));
    EXPECT_THROW(ExprNode::fromJson(json(1e300)), std::runtime_error);
}

TEST(JsonNumberHardening, FormulaCoefficientRejectsHugeNumber)
{
    const json ok = json::parse(R"({"name":"f","expression":1.0,"coefficients":{"k":2.0}})");
    ASSERT_NO_THROW(FormulaDefinition::fromJson(ok));
    const json bad = json::parse(R"({"name":"f","expression":1.0,"coefficients":{"k":1e300}})");
    EXPECT_THROW(FormulaDefinition::fromJson(bad), std::runtime_error);
}

TEST(JsonNumberHardening, FormulaPresetDropsOverrideWithHugeCoefficient)
{
    const json ok = json::parse(R"({"name":"p","overrides":[{"formula":"f","coefficients":{"k":2.0}}]})");
    EXPECT_EQ(FormulaPreset::fromJson(ok).overrides.size(), 1u);
    const json bad = json::parse(R"({"name":"p","overrides":[{"formula":"f","coefficients":{"k":1e300}}]})");
    EXPECT_EQ(FormulaPreset::fromJson(bad).overrides.size(), 0u);
}

TEST(JsonNumberHardening, ScriptValueHugeNumbersBecomeZero)
{
    json i = {{"type", "int"}, {"value", 1e20}};
    EXPECT_EQ(ScriptValue::fromJson(i).asInt(), 0);
    json f = {{"type", "float"}, {"value", 1e300}};
    EXPECT_EQ(ScriptValue::fromJson(f).asFloat(), 0.0f);
    json v = {{"type", "vec3"}, {"value", json::array({1e300, 1.0, 2.0})}};
    EXPECT_EQ(ScriptValue::fromJson(v).asVec3(), glm::vec3(0.0f));
    json a = {{"type", "any"}, {"value", 1e20}};
    EXPECT_TRUE(std::isfinite(ScriptValue::fromJson(a).asFloat()));
}

TEST(JsonNumberHardening, CaptionDurationIsBounded)
{
    CaptionMap map;
    ASSERT_TRUE(map.loadFromString(R"({"a.wav":{"text":"hi","duration":1e300},
                                      "b.wav":{"text":"hi","duration":3600}})"));
    ASSERT_NE(map.lookup("a.wav"), nullptr);
    EXPECT_LE(map.lookup("a.wav")->durationSeconds, 60.0f);
    EXPECT_GT(map.lookup("a.wav")->durationSeconds, 0.0f);
    ASSERT_NE(map.lookup("b.wav"), nullptr);
    EXPECT_LE(map.lookup("b.wav")->durationSeconds, 60.0f);
}

// Already behaves (the finite check after the cast catches it); the fix only
// removes the out-of-range cast itself. This keeps the behaviour pinned.
TEST(JsonNumberHardening, MaterialHugeNumbersFallBackToDefaults)
{
    const json j = {{"metallic", 1e300}, {"albedo", {1e300, 0.5, 0.5}}};
    Material material;
    ResourceManager resources;
    MaterialJson::apply(j, material, resources, MaterialJson::TexturePaths::SandboxedRelative);
    EXPECT_FLOAT_EQ(material.getMetallic(), 0.0f);
    EXPECT_EQ(material.getAlbedo(), glm::vec3(0.8f));
}

TEST(JsonNumberHardening, MeshRecipeStillRejectsHugeNumbers)
{
    const json wall = json::parse(R"({"generator":"wall","width":1e300,"height":2.0,"thickness":0.2})");
    EXPECT_FALSE(MeshRecipe::fromJson(wall).has_value());
}
