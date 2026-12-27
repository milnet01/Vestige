// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_object_lifetimes.cpp
/// @brief Object-lifetime hardening (3D_E-1278, 3D_E-1291, 3D_E-1292,
///        3D_E-1294): a copied motion database, scene materials left in the
///        named store, and a script instance destroyed while registered.

#include "core/engine.h"
#include "animation/motion_database.h"
#include "gl_test_fixture.h"
#include "resource/resource_manager.h"
#include "scene/scene.h"
#include "scripting/script_component.h"
#include "scripting/script_graph.h"
#include "scripting/scripting_system.h"
#include "utils/entity_serializer.h"

#include <gtest/gtest.h>

#include <nlohmann/json.hpp>

#include <string>
#include <type_traits>

using namespace Vestige;

// C-681: the KD-tree keeps a raw pointer into the database's feature buffer,
// so a copy's tree would point at the source's buffer.
TEST(ObjectLifetimes, MotionDatabaseCannotBeCopied)
{
    EXPECT_FALSE(std::is_copy_constructible_v<MotionDatabase>);
    EXPECT_FALSE(std::is_copy_assignable_v<MotionDatabase>);
}

// C-332 / C-689: each loaded MeshRenderer used to register "__prefab_mat_<id>"
// in the resource manager's named store, which only clearAll empties.
// The built-in cube uploads its mesh, so this needs a GL context.
class ObjectLifetimesGL : public ::Vestige::Test::GLTestFixture {};

TEST_F(ObjectLifetimesGL, LoadedSceneMaterialsAreNotKeptInTheNamedStore)
{
    Scene scene;
    ResourceManager resources;

    nlohmann::json j;
    j["name"] = "Crate";
    j["components"]["MeshRenderer"]["mesh"] = "__builtin_cube";
    j["components"]["MeshRenderer"]["material"] = nlohmann::json::object();

    Entity* entity = EntitySerializer::deserializeEntity(j, scene, resources);
    ASSERT_NE(entity, nullptr);

    const auto* renderer = entity->getComponent<MeshRenderer>();
    ASSERT_NE(renderer, nullptr);
    EXPECT_NE(renderer->getMaterial(), nullptr);  // the entity still has its material
    EXPECT_EQ(resources.getMaterial("__prefab_mat_" + std::to_string(entity->getId())),
              nullptr);
}

// C-691: removing a script destroyed its instance without unregistering it,
// leaving a dangling pointer in the scripting system's active list.
TEST(ObjectLifetimes, RemovingAScriptUnregistersItsInstance)
{
    Engine engine;
    ScriptingSystem sys;
    ASSERT_TRUE(sys.initialize(engine));

    ScriptGraph graph;
    graph.name = "Lifetime";
    graph.addNode("OnKeyPressed");

    ScriptComponent component;
    component.addScript("lifetime.json");
    component.instances().push_back(std::make_unique<ScriptInstance>());
    ScriptInstance& instance = *component.instances()[0];
    instance.initialize(graph, 1);
    sys.registerInstance(instance);
    ASSERT_EQ(sys.activeInstances().size(), 1u);

    component.removeScript(0, sys);

    EXPECT_TRUE(sys.activeInstances().empty());
    sys.shutdown();
}
