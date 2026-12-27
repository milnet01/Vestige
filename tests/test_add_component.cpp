// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_add_component.cpp
/// @brief 3D_E-1055: the Inspector's Add Component list comes from the
///        serialiser registry, and adding one gives the entity the component.
#include <gtest/gtest.h>

#include "audio/audio_source_component.h"
#include "editor/command_history.h"
#include "editor/panels/add_component.h"
#include "editor/panels/inspector_panel.h"
#include "editor/panels/sprite_panel.h"
#include "editor/selection.h"
#include "imgui_panel_helpers.h"
#include "physics/physics_scene_sync.h"
#include "physics/physics_world.h"
#include "physics/rigid_body.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/light_component.h"
#include "scene/scene.h"
#include "scene/sprite_component.h"
#include "sprite_test_helpers.h"

#include <algorithm>

using namespace Vestige;
using Vestige::Test::PanelDriver;

namespace
{
bool contains(const std::vector<std::string>& v, const std::string& s)
{
    return std::find(v.begin(), v.end(), s) != v.end();
}
}

TEST(AddComponent, ListsRegistryTypesTheEntityLacks)
{
    Scene scene("AddTest");
    Entity* e = scene.createEntity("Host");
    ResourceManager resources;

    const auto names = AddComponent::addableNames(*e, resources);
    EXPECT_TRUE(contains(names, "PointLight"));
    EXPECT_TRUE(contains(names, "AudioSource"));
    EXPECT_FALSE(contains(names, "MeshRenderer")) << "needs a mesh; not addable from nothing";
}

TEST(AddComponent, AddingGivesTheEntityTheComponentAndDropsItFromTheList)
{
    Scene scene("AddTest");
    Entity* e = scene.createEntity("Host");
    ResourceManager resources;

    ASSERT_TRUE(AddComponent::addByName("PointLight", *e, resources));
    EXPECT_TRUE(e->hasComponent<PointLightComponent>());
    EXPECT_FALSE(contains(AddComponent::addableNames(*e, resources), "PointLight"));
    EXPECT_FALSE(AddComponent::addByName("PointLight", *e, resources)) << "single instance";

    ASSERT_TRUE(AddComponent::addByName("AudioSource", *e, resources));
    EXPECT_TRUE(e->hasComponent<AudioSourceComponent>());
}

TEST(AddComponent, RefusesUnknownAndMeshRenderer)
{
    Scene scene("AddTest");
    Entity* e = scene.createEntity("Host");
    ResourceManager resources;
    EXPECT_FALSE(AddComponent::addByName("NoSuchThing", *e, resources));
    EXPECT_FALSE(AddComponent::addByName("MeshRenderer", *e, resources));
}

// 3D_E-1584: a pick from the Inspector's list is an undo step.
TEST(AddComponent, AddingInTheInspectorIsOneUndoStep_1584)
{
    Scene scene("AddTest");
    Entity* e = scene.createEntity("Host");
    ResourceManager resources;
    Selection selection;
    selection.select(e->getId());
    CommandHistory history;
    InspectorPanel panel;
    panel.setCommandHistory(&history);
    panel.setResourceManager(&resources);
    PanelDriver ui([&]()
    {
        ImGui::Begin("inspector");
        panel.draw(&scene, selection);
        ImGui::End();
    });
    ui.frames(2);

    ASSERT_TRUE(ui.pickNextByKeyboard(PanelDriver::idIn("inspector", "##AddComponent")));
    const std::vector<uint32_t> added = e->getComponentTypeIds();
    ASSERT_EQ(added.size(), 1u) << "nothing was picked";
    EXPECT_TRUE(history.isDirty());
    ASSERT_TRUE(history.canUndo());

    history.undo();
    EXPECT_TRUE(e->getComponentTypeIds().empty());
    EXPECT_FALSE(history.isDirty());
    EXPECT_FALSE(history.canUndo()) << "more than one step";
    ui.frames(2);
    history.redo();
    EXPECT_EQ(e->getComponentTypeIds(), added);
}

TEST(AddComponent, UndoTakesTheBodyOutOfTheWorldAndRedoBringsTheSameBack_1584)
{
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    Scene scene("AddTest");
    Entity* e = scene.createEntity("Host");
    ResourceManager resources;
    CommandHistory history;
    ASSERT_TRUE(AddComponent::addByNameUndoable("RigidBody", *e, resources, scene, history));
    auto* body = e->getComponent<RigidBody>();
    ASSERT_NE(body, nullptr);
    body->mass = 42.0f;
    scene.update(0.0f);
    PhysicsSceneSync::step(scene, world);
    ASSERT_TRUE(body->hasBody());
    ASSERT_EQ(world.getSystem()->GetNumBodies(), 1u);

    history.undo();
    EXPECT_FALSE(e->hasComponent<RigidBody>());
    EXPECT_EQ(world.getSystem()->GetNumBodies(), 0u);
    history.redo();
    ASSERT_EQ(e->getComponent<RigidBody>(), body);
    EXPECT_EQ(body->getOwner(), e);
    EXPECT_FLOAT_EQ(body->mass, 42.0f);
    scene.update(0.0f);
    PhysicsSceneSync::step(scene, world);
    EXPECT_TRUE(body->hasBody());

    {
        Scene::Replacement empty(scene);  // bodies go before their world
    }
    world.shutdown();
}

TEST(AddComponent, TheSpritePanelsAddIsAnUndoStep_1584)
{
    Scene scene("AddTest");
    Entity* e = scene.createEntity("Host");
    Selection selection;
    selection.select(e->getId());
    CommandHistory history;
    SpritePanel panel;
    panel.setVisible(true);
    ASSERT_TRUE(panel.loadAtlasFromPath(Testing::writeAtlasJsonScratch(
        "add_component", "atlas.json",
        R"JSON({"frames": [{"filename":"idle","frame":{"x":0,"y":0,"w":16,"h":16},
                            "sourceSize":{"w":16,"h":16}}],
                "meta": {"image":"test.png","size":{"w":16,"h":16}}})JSON")));
    PanelDriver ui([&]() { panel.draw(&scene, &selection, &history); });
    ui.frames(2);

    ASSERT_TRUE(ui.click(PanelDriver::idIn("Sprite Atlas", "Add SpriteComponent")));
    ASSERT_TRUE(e->hasComponent<SpriteComponent>());
    EXPECT_TRUE(history.isDirty());
    history.undo();
    EXPECT_FALSE(e->hasComponent<SpriteComponent>());
}
