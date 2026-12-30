// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_add_component.cpp
/// @brief 3D_E-1055: the Inspector's Add Component list comes from the
///        serialiser registry, and adding one gives the entity the component.
#include <gtest/gtest.h>

#include "animation/animation_state_machine_component.h"
#include "animation/facial_animation_component.h"
#include "animation/ik_component.h"
#include "animation/lip_sync_component.h"
#include "animation/motion_matching_component.h"
#include "animation/skeleton_animator.h"
#include "animation/tween.h"
#include "audio/acoustic_probe_component.h"
#include "audio/ambient_zone_component.h"
#include "audio/audio_source_component.h"
#include "audio/reverb_zone_component.h"
#include "editor/command_history.h"
#include "editor/panels/add_component.h"
#include "editor/panels/inspector_panel.h"
#include "editor/panels/sprite_panel.h"
#include "editor/selection.h"
#include "imgui_panel_helpers.h"
#include "mind/mind_component.h"
#include "navigation/nav_agent_component.h"
#include "physics/breakable_component.h"
#include "physics/dismemberable_component.h"
#include "physics/joint_component.h"
#include "physics/physics_scene_sync.h"
#include "physics/physics_world.h"
#include "physics/ragdoll_component.h"
#include "physics/rigid_body.h"
#include "resource/resource_manager.h"
#include "scene/camera_2d_component.h"
#include "scene/camera_component.h"
#include "scene/character_controller_2d_component.h"
#include "scene/collider_2d_component.h"
#include "scene/entity.h"
#include "scene/freezable_component.h"
#include "scene/interactable_component.h"
#include "scene/light_component.h"
#include "scene/particle_emitter.h"
#include "scene/pressure_plate_component.h"
#include "scene/rigid_body_2d_component.h"
#include "scene/scene.h"
#include "scene/shmup_controller_2d_component.h"
#include "scene/sprite_component.h"
#include "scene/tilemap_component.h"
#include "scene/water_surface.h"
#include "sprite_test_helpers.h"
#include "utils/component_serializer_registry.h"
#include "utils/entity_serializer.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <functional>
#include <map>
#include <string>
#include <vector>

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

// 3D_E-1806: a new component was read from an empty file entry, so it got what an
// old file without the value means, not what the class says.
TEST(AddComponent, ANewComponentHasTheDefaultsOfItsClass_1806)
{
    const std::map<std::string, std::function<void(Entity&)>> makers = {
        {"DirectionalLight", [](Entity& e) { e.addComponent<DirectionalLightComponent>(); }},
        {"PointLight", [](Entity& e) { e.addComponent<PointLightComponent>(); }},
        {"SpotLight", [](Entity& e) { e.addComponent<SpotLightComponent>(); }},
        {"EmissiveLight", [](Entity& e) { e.addComponent<EmissiveLightComponent>(); }},
        {"ParticleEmitter", [](Entity& e) { e.addComponent<ParticleEmitterComponent>(); }},
        {"WaterSurface", [](Entity& e) { e.addComponent<WaterSurfaceComponent>(); }},
        {"AudioSource", [](Entity& e) { e.addComponent<AudioSourceComponent>(); }},
        {"ReverbZone", [](Entity& e) { e.addComponent<ReverbZoneComponent>(); }},
        {"AmbientZone", [](Entity& e) { e.addComponent<AmbientZoneComponent>(); }},
        {"AcousticProbe", [](Entity& e) { e.addComponent<AcousticProbeComponent>(); }},
        {"RigidBody", [](Entity& e) { e.addComponent<RigidBody>(); }},
        {"Joint", [](Entity& e) { e.addComponent<JointComponent>(); }},
        {"Breakable", [](Entity& e) { e.addComponent<BreakableComponent>(); }},
        {"Ragdoll", [](Entity& e) { e.addComponent<RagdollComponent>(); }},
        {"Dismemberable", [](Entity& e) { e.addComponent<DismemberableComponent>(); }},
        {"IK", [](Entity& e) { e.addComponent<IKComponent>(); }},
        {"SkeletonAnimator", [](Entity& e) { e.addComponent<SkeletonAnimator>(); }},
        {"AnimationStateMachine", [](Entity& e) { e.addComponent<AnimationStateMachineComponent>(); }},
        {"MotionMatching", [](Entity& e) { e.addComponent<MotionMatchingComponent>(); }},
        {"NavAgent", [](Entity& e) { e.addComponent<NavAgentComponent>(); }},
        {"Mind", [](Entity& e) { e.addComponent<MindComponent>(); }},
        {"Interactable", [](Entity& e) { e.addComponent<InteractableComponent>(); }},
        {"Freezable", [](Entity& e) { e.addComponent<FreezableComponent>(); }},
        {"Tween", [](Entity& e) { e.addComponent<TweenManager>(); }},
        {"FacialAnimation", [](Entity& e) { e.addComponent<FacialAnimationComponent>(); }},
        {"LipSync", [](Entity& e) { e.addComponent<LipSyncComponent>(); }},
        {"Camera", [](Entity& e) { e.addComponent<CameraComponent>(); }},
        {"PressurePlate", [](Entity& e) { e.addComponent<PressurePlateComponent>(); }},
        {"Sprite", [](Entity& e) { e.addComponent<SpriteComponent>(); }},
        {"Tilemap", [](Entity& e) { e.addComponent<TilemapComponent>(); }},
        {"RigidBody2D", [](Entity& e) { e.addComponent<RigidBody2DComponent>(); }},
        {"Collider2D", [](Entity& e) { e.addComponent<Collider2DComponent>(); }},
        {"Camera2D", [](Entity& e) { e.addComponent<Camera2DComponent>(); }},
        {"CharacterController2D", [](Entity& e) { e.addComponent<CharacterController2DComponent>(); }},
        {"ShmupController2D", [](Entity& e) { e.addComponent<ShmupController2DComponent>(); }},
    };
    ResourceManager resources;
    const Entity blank("Blank");
    for (const std::string& name : AddComponent::addableNames(blank, resources))
    {
        SCOPED_TRACE(name);
        if (name.rfind("Test", 0) == 0)
        {
            continue;  // another test of this program registered it, for itself
        }
        const auto maker = makers.find(name);
        ASSERT_NE(maker, makers.end()) << "add the new type to this test";
        const auto* entry = ComponentSerializerRegistry::instance().findByName(name);
        ASSERT_NE(entry, nullptr);

        Entity picked("Picked");
        ASSERT_TRUE(AddComponent::addByName(name, picked, resources));
        Entity made("Made");
        maker->second(made);
        EXPECT_EQ(entry->trySerialize(picked, resources), entry->trySerialize(made, resources));
    }
}

// A body added in the editor does not make things bounce, and still does not
// after its scene was saved. A file from before the bounce was kept has 0.3.
TEST(AddComponent, ANewRigidBodyAddsNoBounce_1806)
{
    Scene scene("AddTest");
    ResourceManager resources;
    Entity* e = scene.createEntity("Floor");
    ASSERT_TRUE(AddComponent::addByName("RigidBody", *e, resources));
    EXPECT_FLOAT_EQ(e->getComponent<RigidBody>()->effectiveRestitution(), 0.0f);

    nlohmann::json saved = EntitySerializer::serializeEntity(*e, resources);
    const Entity* loaded = EntitySerializer::deserializeEntity(saved, scene, resources);
    ASSERT_NE(loaded, nullptr);
    EXPECT_FALSE(loaded->getComponent<RigidBody>()->restitution.has_value());

    saved["components"]["RigidBody"].erase("restitution");
    loaded = EntitySerializer::deserializeEntity(saved, scene, resources);
    ASSERT_NE(loaded, nullptr);
    EXPECT_FLOAT_EQ(loaded->getComponent<RigidBody>()->effectiveRestitution(), 0.3f);
}
