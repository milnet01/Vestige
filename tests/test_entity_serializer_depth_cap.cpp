// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_entity_serializer_depth_cap.cpp
/// @brief Phase 10.9 Slice 5 D7 — pin recursion-depth cap on
///        scene-JSON deserialise + countJsonEntities.
///
/// A maliciously-crafted scene JSON with deeply-nested `children:`
/// blocks could blow the default 8 MB stack. D7 caps recursion at 128
/// levels: `deserializeEntity` drops the children below that and keeps the
/// rest, and `countJsonEntities` counts no further.

#include <gtest/gtest.h>

#include "editor/scene_serializer.h"
#include "resource/resource_manager.h"
#include "scene/scene.h"
#include "test_helpers.h"
#include "utils/entity_serializer.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <memory>
#include <string>

using json = nlohmann::json;

namespace Vestige::EntitySerializerDepthCap::Test
{

namespace
{
/// @brief Build a `{ "name": "...", "children": [{...}] }` chain @a depth
///        levels deep.
json buildNestedChain(int depth)
{
    json root;
    root["name"] = "root";
    json* cur = &root;
    for (int i = 0; i < depth; ++i)
    {
        (*cur)["children"] = json::array();
        json child;
        child["name"] = "level" + std::to_string(i);
        (*cur)["children"].push_back(child);
        cur = &(*cur)["children"][0];
    }
    return root;
}

/// @brief Levels of children below @a root along its deepest branch.
int measureDepth(const Entity& root)
{
    int deepest = 0;
    for (const auto& child : root.getChildren())
    {
        deepest = std::max(deepest, 1 + measureDepth(*child));
    }
    return deepest;
}
}

TEST(EntitySerializerDepthCap, AcceptsDepthJustBelowBoundary_D7_CV9)
{
    // Ts20-CV9: the boundary test below pins exactly 128 (the cap). Pin
    // 127 too — one level under the cap — so an off-by-one that rejected
    // at `depth >= cap` instead of `depth > cap` would be caught from the
    // accepting side, not just the rejecting side.
    Scene scene;
    ResourceManager rm;
    auto j = buildNestedChain(127);
    auto* e = EntitySerializer::deserializeEntity(j, scene, rm);
    ASSERT_NE(e, nullptr);
    EXPECT_EQ(measureDepth(*e), 127);
}

TEST(EntitySerializerDepthCap, AcceptsDepthAtBoundary_D7)
{
    // 128 levels = the cap. Should succeed.
    Scene scene;
    ResourceManager rm;
    auto j = buildNestedChain(128);
    auto* e = EntitySerializer::deserializeEntity(j, scene, rm);
    ASSERT_NE(e, nullptr);
    EXPECT_EQ(measureDepth(*e), 128);
}

TEST(EntitySerializerDepthCap, RejectsDepthAboveBoundary_D7)
{
    // 200 levels > the 128 cap. The root entity is created (depth 0)
    // but recursion bails out at the 129th nesting level — the
    // returned tree has at most 128 levels of nested children even
    // though the input had 200.
    Scene scene;
    ResourceManager rm;
    auto j = buildNestedChain(200);
    auto* e = EntitySerializer::deserializeEntity(j, scene, rm);
    ASSERT_NE(e, nullptr);

    EXPECT_EQ(measureDepth(*e), 128);
}

// A saved scene reports how many entities it holds. The count reads the file's
// nested children, so it stops at the same depth as the loader: the top entity
// and 128 levels below it.
TEST(EntitySerializerDepthCap, SaveAndLoadCountTheSameCappedChain_D7)
{
    Scene deep("Deep");
    Entity* tip = deep.createEntity("root");
    for (int i = 0; i < 200; ++i)
    {
        tip = tip->addChild(std::make_unique<Entity>("level" + std::to_string(i)));
    }

    const std::filesystem::path path = std::filesystem::temp_directory_path()
        / ("vestige_depth_cap_" + Testing::vestigeTestStamp() + ".scene");
    ResourceManager rm;
    const SceneSerializerResult saved = SceneSerializer::saveScene(deep, path, rm);
    Scene loadedScene("Loaded");
    const SceneSerializerResult loaded = SceneSerializer::loadScene(loadedScene, path, rm);
    std::error_code ec;
    std::filesystem::remove(path, ec);

    ASSERT_TRUE(saved.success) << saved.errorMessage;
    EXPECT_EQ(saved.entityCount, 129);
    ASSERT_TRUE(loaded.success) << loaded.errorMessage;
    EXPECT_EQ(loaded.entityCount, 129);
}

TEST(EntitySerializerDepthCap, FlatTreeWithManyChildrenIsAccepted_D7)
{
    // Wide-and-shallow trees should not be rejected — the cap is on
    // recursion depth, not entity count.
    Scene scene;
    ResourceManager rm;
    json j;
    j["name"] = "root";
    j["children"] = json::array();
    for (int i = 0; i < 5000; ++i)
    {
        json child;
        child["name"] = "c" + std::to_string(i);
        j["children"].push_back(child);
    }
    auto* e = EntitySerializer::deserializeEntity(j, scene, rm);
    ASSERT_NE(e, nullptr);
    EXPECT_EQ(e->getChildren().size(), 5000u);
}

}  // namespace Vestige::EntitySerializerDepthCap::Test
