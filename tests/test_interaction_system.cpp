// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_interaction_system.cpp
/// @brief 3D_E-1252, 3D_E-1253: grabbing, throwing and freezing run through
///        InteractionSystem, on a real scene and physics world, from the
///        player's bindings; their components can be added, saved and loaded.
#include <gtest/gtest.h>

#include "alloc_counter.h"
#include "core/demo_interaction.h"
#include "core/engine.h"
#include "core/first_person_controller.h"
#include "core/input_manager.h"
#include "core/system_events.h"
#include "core/system_registry.h"
#include "editor/panels/add_component.h"
#include "editor/play_session.h"
#include "gl_test_fixture.h"
#include "input/input_bindings.h"
#include "physics/physics_character_controller.h"
#include "physics/physics_scene_sync.h"
#include "physics/physics_world.h"
#include "physics/rigid_body.h"
#include "renderer/camera.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/freezable_component.h"
#include "scene/interactable_component.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"
#include "systems/character_system.h"
#include "systems/interaction_system.h"
#include "systems/ui_system.h"
#include "ui/ui_interaction_prompt.h"
#include "utils/aabb.h"
#include "utils/entity_serializer.h"

#include <GLFW/glfw3.h>
#include <Jolt/Physics/Collision/Shape/BoxShape.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string>
#include <vector>

using namespace Vestige;

namespace
{

constexpr float kDt = 1.0f / 60.0f;

/// The part of Engine::run the feature needs, on a bare engine: a scene, its
/// physics, and a player whose three keys the test holds down.
struct InteractionRig
{
    Engine engine;
    Camera camera{glm::vec3(0.0f, 1.7f, 0.0f)};
    InputActionMap bindings;
    InteractionSystem& system =
        *engine.getSystemRegistry().registerSystem<InteractionSystem>();
    Scene* scene = nullptr;
    PhysicsCharacterController* character = nullptr;
    int keyDown = 0;
    bool hasControl = true;

    static constexpr int kGrabKey = 1;
    static constexpr int kThrowKey = 2;
    static constexpr int kFreezeKey = 3;

    InteractionRig()
    {
        EXPECT_TRUE(world().initialize());
        loadEmptyScene("first");

        const auto bind = [this](const char* id, int key)
        {
            InputAction action;
            action.id = id;
            action.primary = InputBinding::scancode(key);
            bindings.addAction(action);
        };
        bind(InteractionActions::GRAB, kGrabKey);
        bind(InteractionActions::THROW, kThrowKey);
        bind(InteractionActions::FREEZE, kFreezeKey);

        engine.getSystemRegistry().registerSystem<UISystem>();
        character = &engine.getSystemRegistry().registerSystem<CharacterSystem>()
                         ->getPhysicsCharController();
        EXPECT_TRUE(system.initialize(engine));
        system.setPlayer({&camera, &bindings,
                          [this](const InputBinding& b) { return b.code == keyDown; },
                          [this]() { return hasControl; }});
    }

    ~InteractionRig()
    {
        engine.getSystemRegistry().shutdownAll();  // ends the scene events, if on
        system.shutdown();
        character->shutdown();
        const std::string name = scene->getName();  // a copy: the scene's own dies with it
        engine.getSceneManager().removeScene(name);  // its bodies leave the world
        world().shutdown();
    }

    void loadEmptyScene(const std::string& name)
    {
        scene = engine.getSceneManager().createScene(name);
        engine.getSceneManager().setActiveScene(name);
    }

    PhysicsWorld& world() { return engine.getPhysicsWorld(); }

    void frames(int count)
    {
        for (int i = 0; i < count; ++i)
        {
            Scene& active = *engine.getSceneManager().getActiveScene();
            active.update(kDt);
            PhysicsSceneSync::step(active, world());
            world().update(kDt, [this](float dt)
            {
                character->update(dt, glm::vec3(0.0f));
            });
            system.update(kDt);
        }
    }

    void press(int key)
    {
        keyDown = key;
        frames(1);
        keyDown = 0;
        frames(1);
    }

    /// A dynamic box of 0.4 m whose centre is 2 m in front of the camera.
    Entity& addBox()
    {
        Entity* box = scene->createEntity("Box");
        box->transform.position = camera.getPosition() + camera.getFront() * 2.0f;
        auto* body = box->addComponent<RigidBody>();
        body->motionType = BodyMotionType::DYNAMIC;
        body->shapeSize = glm::vec3(0.2f);
        body->mass = 2.0f;
        return *box;
    }

    glm::vec3 velocityOf(const Entity& entity)
    {
        const JPH::Vec3 v = world().getBodyInterface().GetLinearVelocity(
            entity.getComponent<RigidBody>()->getBodyId());
        return {v.GetX(), v.GetY(), v.GetZ()};
    }

    bool isFrozen(const Entity& entity) const
    {
        return system.getStasisSystem().isInStasis(
            entity.getComponent<RigidBody>()->getBodyId().GetIndexAndSequenceNumber());
    }

    UIInteractionPrompt& prompt(std::size_t index)
    {
        UICanvas& canvas = engine.getSystemRegistry().getSystem<UISystem>()->getWorldCanvas();
        return dynamic_cast<UIInteractionPrompt&>(*canvas.getElementAt(index));
    }
};

} // namespace

TEST(InteractionSystem, GrabsCarriesAndThrows)
{
    InteractionRig rig;
    Entity& box = rig.addBox();
    box.addComponent<InteractableComponent>()->throwForce = 20.0f;
    rig.frames(2);

    rig.press(InteractionRig::kGrabKey);
    ASSERT_TRUE(rig.system.getGrabSystem().isHolding());
    rig.frames(120);  // standing still long enough for the box to fall asleep
    rig.camera.setYaw(rig.camera.getYaw() + 90.0f);
    rig.frames(120);
    // The grabbed face sits at the hold distance, so the centre is within a
    // box's reach of it, on the side the player turned to.
    const glm::vec3 holdPoint = rig.camera.getPosition() + rig.camera.getFront() * 1.5f;
    EXPECT_LT(glm::distance(box.getWorldPosition(), holdPoint), 0.5f) << "the box was not carried";

    rig.press(InteractionRig::kThrowKey);
    EXPECT_FALSE(rig.system.getGrabSystem().isHolding());
    // 20 N s on 2 kg = 10 m/s.
    EXPECT_GT(glm::dot(rig.velocityOf(box), rig.camera.getFront()), 7.0f) << "the box was not thrown";
}

TEST(InteractionSystem, GrabKeyDropsTheHeldObject)
{
    InteractionRig rig;
    rig.addBox().addComponent<InteractableComponent>();
    rig.frames(2);
    const unsigned bodies = rig.world().getSystem()->GetNumBodies();
    rig.press(InteractionRig::kGrabKey);
    ASSERT_TRUE(rig.system.getGrabSystem().isHolding());
    rig.press(InteractionRig::kGrabKey);
    EXPECT_FALSE(rig.system.getGrabSystem().isHolding());
    EXPECT_EQ(rig.world().getSystem()->GetNumBodies(), bodies) << "the holder body was left behind";
}

TEST(InteractionSystem, FreezesAFallingObjectForItsDuration)
{
    InteractionRig rig;
    Entity& box = rig.addBox();
    box.addComponent<FreezableComponent>()->duration = 1.0f;
    rig.frames(3);  // it is falling already

    rig.press(InteractionRig::kFreezeKey);
    ASSERT_TRUE(rig.isFrozen(box));
    const float frozenAt = rig.world().getBodyPosition(
        box.getComponent<RigidBody>()->getBodyId()).y;
    rig.frames(50);
    EXPECT_FLOAT_EQ(rig.world().getBodyPosition(
        box.getComponent<RigidBody>()->getBodyId()).y, frozenAt) << "the frozen box moved";

    rig.frames(40);  // past the second
    EXPECT_FALSE(rig.isFrozen(box)) << "the freeze did not run out";
    EXPECT_LT(box.getWorldPosition().y, frozenAt - 0.1f) << "the released box hangs in the air";
}

TEST(InteractionSystem, FreezeKeyReleasesAFrozenObject)
{
    InteractionRig rig;
    Entity& box = rig.addBox();
    box.addComponent<FreezableComponent>()->duration = 0.0f;  // until released
    rig.frames(2);
    rig.press(InteractionRig::kFreezeKey);
    ASSERT_TRUE(rig.isFrozen(box));
    rig.press(InteractionRig::kFreezeKey);
    EXPECT_FALSE(rig.isFrozen(box));
}

TEST(InteractionSystem, ObjectsWithoutTheComponentsAreLeftAlone)
{
    InteractionRig rig;
    Entity& box = rig.addBox();
    rig.frames(2);
    rig.press(InteractionRig::kGrabKey);
    rig.press(InteractionRig::kFreezeKey);
    EXPECT_FALSE(rig.system.getGrabSystem().isHolding());
    EXPECT_FALSE(rig.isFrozen(box));
}

// A frozen body cannot follow the hand, and a slowed one would be flung away
// when its time ran out.
TEST(InteractionSystem, GrabbingAFrozenObjectUnfreezesIt)
{
    InteractionRig rig;
    Entity& box = rig.addBox();
    box.addComponent<InteractableComponent>();
    box.addComponent<FreezableComponent>()->duration = 0.0f;
    rig.frames(2);
    rig.press(InteractionRig::kFreezeKey);
    ASSERT_TRUE(rig.isFrozen(box));
    rig.press(InteractionRig::kGrabKey);
    EXPECT_TRUE(rig.system.getGrabSystem().isHolding());
    EXPECT_FALSE(rig.isFrozen(box));
}

TEST(InteractionSystem, NothingHappensInEditModeAndLeavingPlayLetsGo)
{
    InteractionRig rig;
    Entity& box = rig.addBox();
    box.addComponent<InteractableComponent>();
    rig.frames(2);
    rig.press(InteractionRig::kGrabKey);
    ASSERT_TRUE(rig.system.getGrabSystem().isHolding());

    rig.engine.getEventBus().publish(ScenePlaybackChangedEvent(false));
    EXPECT_FALSE(rig.system.getGrabSystem().isHolding()) << "still held after Play stopped";

    rig.press(InteractionRig::kGrabKey);
    EXPECT_FALSE(rig.system.getGrabSystem().isHolding()) << "grabbed in Edit mode";
    EXPECT_FALSE(box.getComponent<InteractableComponent>()->highlighted);
}

TEST(InteractionSystem, LeavingPlayEndsAFreeze)
{
    InteractionRig rig;
    Entity& box = rig.addBox();
    box.addComponent<FreezableComponent>()->duration = 0.0f;
    rig.frames(2);
    rig.press(InteractionRig::kFreezeKey);
    ASSERT_TRUE(rig.isFrozen(box));
    rig.engine.getEventBus().publish(ScenePlaybackChangedEvent(false));
    EXPECT_FALSE(rig.isFrozen(box));
}

TEST(InteractionSystem, KeysDoNothingInAMenuEvenHeldPastIt)
{
    InteractionRig rig;
    rig.addBox().addComponent<InteractableComponent>();
    rig.frames(2);
    rig.hasControl = false;
    rig.keyDown = InteractionRig::kGrabKey;
    rig.frames(2);
    EXPECT_FALSE(rig.system.getGrabSystem().isHolding()) << "the grab key worked in a menu";
    rig.hasControl = true;
    rig.frames(2);
    EXPECT_FALSE(rig.system.getGrabSystem().isHolding())
        << "a key pressed in the menu fired when it closed";
}

TEST(InteractionSystem, DeletingTheHeldEntityLetsGo)
{
    InteractionRig rig;
    const unsigned bodies = rig.world().getSystem()->GetNumBodies();
    Entity& box = rig.addBox();
    box.addComponent<InteractableComponent>();
    rig.frames(2);
    rig.press(InteractionRig::kGrabKey);
    ASSERT_TRUE(rig.system.getGrabSystem().isHolding());

    ASSERT_TRUE(rig.scene->removeEntity(box.getId()));
    rig.frames(2);
    EXPECT_FALSE(rig.system.getGrabSystem().isHolding());
    EXPECT_EQ(rig.world().getSystem()->GetNumBodies(), bodies) << "the holder body was left behind";
}

TEST(InteractionSystem, UnloadingTheSceneLetsGoAndTheNextSceneWorks)
{
    InteractionRig rig;
    rig.addBox().addComponent<InteractableComponent>();
    rig.frames(2);
    rig.press(InteractionRig::kGrabKey);
    ASSERT_TRUE(rig.system.getGrabSystem().isHolding());

    rig.system.onSceneUnload(*rig.scene);
    EXPECT_FALSE(rig.system.getGrabSystem().isHolding());
    rig.engine.getSceneManager().removeScene("first");
    rig.loadEmptyScene("second");
    rig.frames(2);

    rig.addBox().addComponent<InteractableComponent>();
    rig.frames(2);
    rig.press(InteractionRig::kGrabKey);
    EXPECT_TRUE(rig.system.getGrabSystem().isHolding());
}

// An object caught behind a wall must not follow the player on a rubber band.
TEST(InteractionSystem, WalkingOutOfReachDropsAStuckObject)
{
    InteractionRig rig;
    rig.addBox().addComponent<InteractableComponent>();
    rig.frames(2);
    rig.press(InteractionRig::kGrabKey);
    ASSERT_TRUE(rig.system.getGrabSystem().isHolding());
    rig.camera.setPosition(rig.camera.getPosition() + glm::vec3(20.0f, 0.0f, 0.0f));
    rig.frames(1);
    EXPECT_FALSE(rig.system.getGrabSystem().isHolding());
}

// Looking down swings the held object under the player's feet. Solid, it would
// lift them: hold a box, stand on it, fly.
TEST(InteractionSystem, HeldObjectDoesNotLiftOrThrowThePlayer)
{
    InteractionRig rig;
    const JPH::BodyID floor = rig.world().createStaticBody(
        new JPH::BoxShape(JPH::Vec3(20.0f, 0.5f, 20.0f)), glm::vec3(0.0f, -0.5f, 0.0f));
    ASSERT_FALSE(floor.IsInvalid());
    ASSERT_TRUE(rig.character->initialize(rig.world(), glm::vec3(0.0f)));
    Entity& box = rig.addBox();
    box.addComponent<InteractableComponent>()->holdDistance = 0.8f;
    rig.frames(2);
    rig.press(InteractionRig::kGrabKey);
    ASSERT_TRUE(rig.system.getGrabSystem().isHolding());

    rig.camera.setPitch(-89.0f);
    float highest = 0.0f;
    float farthest = 0.0f;
    const auto watch = [&](int count)
    {
        for (int i = 0; i < count; ++i)
        {
            rig.frames(1);
            const glm::vec3 feet = rig.character->getPosition();
            highest = std::max(highest, feet.y);
            farthest = std::max(farthest, std::hypot(feet.x, feet.z));
        }
    };
    watch(120);
    ASSERT_TRUE(rig.character->isTouchingBounds(box.getComponent<RigidBody>()->getBodyId()))
        << "the box never reached the player, so this proves nothing";
    EXPECT_LT(highest, 0.1f) << "the held box lifted the player";
    EXPECT_LT(farthest, 0.1f) << "the held box pushed the player";

    // Let go inside the player: still not solid until they part.
    rig.keyDown = InteractionRig::kGrabKey;
    watch(1);
    rig.keyDown = 0;
    ASSERT_FALSE(rig.system.getGrabSystem().isHolding());
    watch(60);
    EXPECT_LT(highest, 0.1f) << "the dropped box threw the player up";
    EXPECT_LT(farthest, 0.1f) << "the dropped box threw the player aside";
}

// The engine's own order: it hears of scene changes through the registry, and
// Stop deletes every entity and loads the copy taken when Play began.
TEST(InteractionSystem, StopWhileHoldingAndFreezingGivesBackAWorkingScene)
{
    InteractionRig rig;
    EventBus& bus = rig.engine.getEventBus();
    rig.engine.getSystemRegistry().subscribeSceneEvents(bus);
    rig.system.setActive(true);  // as initializeAll() leaves it: only then is it told
    rig.engine.getSceneManager().attachEventBus(bus);
    ResourceManager resources;
    PlaySession session(rig.engine.getSceneManager(), resources, rig.world());
    session.attach(bus);
    const auto setPlaying = [&bus](bool playing)
    {
        bus.publish(ScenePlaybackChangedEvent(playing));
    };
    const auto turn = [&rig](float degrees)
    {
        rig.camera.setYaw(rig.camera.getYaw() + degrees);
    };
    setPlaying(false);

    Entity& ahead = rig.addBox();
    ahead.addComponent<FreezableComponent>()->duration = 0.0f;
    const uint32_t frozenId = ahead.getId();
    const glm::vec3 frozenStart = ahead.transform.position;
    turn(90.0f);
    Entity& beside = rig.addBox();
    beside.addComponent<InteractableComponent>();
    const uint32_t heldId = beside.getId();
    const glm::vec3 heldStart = beside.transform.position;
    rig.frames(2);
    ASSERT_EQ(rig.world().getSystem()->GetNumBodies(), 2u);

    // Freezes the box ahead, then picks up the one beside it.
    const auto freezeOneAndHoldTheOther = [&]()
    {
        turn(-90.0f);
        rig.press(InteractionRig::kFreezeKey);
        turn(90.0f);
        rig.press(InteractionRig::kGrabKey);
        const Entity* frozen = rig.scene->findEntityById(frozenId);
        const Entity* held = rig.system.getGrabSystem().getHeldEntity();
        return frozen != nullptr && rig.isFrozen(*frozen) && held != nullptr
            && held->getId() == heldId;
    };
    setPlaying(true);
    ASSERT_TRUE(freezeOneAndHoldTheOther());
    rig.frames(10);

    setPlaying(false);
    EXPECT_FALSE(rig.system.getGrabSystem().isHolding());
    EXPECT_EQ(rig.system.getStasisSystem().getActiveCount(), 0u);
    rig.frames(2);
    EXPECT_EQ(rig.world().getSystem()->GetNumBodies(), 2u) << "the holder body was left behind";
    const Entity* frozenBack = rig.scene->findEntityById(frozenId);
    const Entity* heldBack = rig.scene->findEntityById(heldId);
    ASSERT_NE(frozenBack, nullptr);
    ASSERT_NE(heldBack, nullptr);
    EXPECT_LT(glm::distance(frozenBack->getWorldPosition(), frozenStart), 1e-4f);
    EXPECT_LT(glm::distance(heldBack->getWorldPosition(), heldStart), 1e-4f);

    setPlaying(true);
    EXPECT_TRUE(freezeOneAndHoldTheOther()) << "the restored scene does not work";

    // Another scene opened during Play: only the registry tells the system.
    {
        const Scene::Replacement open(*rig.scene);
        EXPECT_FALSE(rig.system.getGrabSystem().isHolding()) << "still holding a deleted object";
        EXPECT_EQ(rig.system.getStasisSystem().getActiveCount(), 0u);
    }
    rig.frames(2);
    EXPECT_EQ(rig.world().getSystem()->GetNumBodies(), 0u) << "the holder body was left behind";
}

TEST(InteractionSystem, PromptsNameTheKeyAndTheAction)
{
    InteractionRig rig;
    Entity& box = rig.addBox();
    box.addComponent<InteractableComponent>()->promptText = "lift";
    box.addComponent<FreezableComponent>()->duration = 0.0f;
    rig.frames(2);
    UIInteractionPrompt& upper = rig.prompt(0);
    UIInteractionPrompt& lower = rig.prompt(1);
    ASSERT_TRUE(upper.visible);
    EXPECT_EQ(upper.actionVerb, "lift");
    EXPECT_EQ(upper.keyLabel, bindingDisplayLabel(InputBinding::scancode(InteractionRig::kGrabKey)));
    ASSERT_TRUE(lower.visible);
    EXPECT_EQ(lower.actionVerb, "ui.prompt.verb.freeze");

    rig.press(InteractionRig::kFreezeKey);
    EXPECT_EQ(lower.actionVerb, "ui.prompt.verb.unfreeze");

    rig.press(InteractionRig::kGrabKey);
    EXPECT_EQ(upper.actionVerb, "ui.prompt.verb.drop");
    EXPECT_EQ(lower.actionVerb, "ui.prompt.verb.throw");

    rig.hasControl = false;
    rig.frames(1);
    EXPECT_FALSE(upper.visible) << "a prompt shows over a menu";
    rig.hasControl = true;
    rig.frames(1);
    ASSERT_TRUE(upper.visible);
    rig.engine.getEventBus().publish(ScenePlaybackChangedEvent(false));
    EXPECT_FALSE(upper.visible);
    EXPECT_FALSE(lower.visible);
}

TEST(InteractionSystem, UpdateAllocatesNothing)
{
    InteractionRig rig;
    const auto allocationsPer60Updates = [&rig]()
    {
        rig.frames(3);
        const Vestige::Test::AllocationCounter counter;
        for (int i = 0; i < 60; ++i)
        {
            rig.system.update(kDt);
        }
        return counter.count();
    };
    EXPECT_EQ(allocationsPer60Updates(), 0u) << "with nothing to interact with";

    Entity& box = rig.addBox();
    box.addComponent<InteractableComponent>();
    box.addComponent<FreezableComponent>()->duration = 0.0f;
    rig.frames(2);
    ASSERT_TRUE(rig.prompt(0).visible);
    rig.press(InteractionRig::kFreezeKey);
    EXPECT_EQ(allocationsPer60Updates(), 0u) << "looking at a frozen object";

    rig.press(InteractionRig::kGrabKey);
    ASSERT_TRUE(rig.system.getGrabSystem().isHolding());
    EXPECT_EQ(allocationsPer60Updates(), 0u) << "while holding an object";
}

TEST(InteractionComponents, CanBeAddedInTheEditorAndSurviveASaveAndLoad)
{
    Scene scene("T");
    Entity* e = scene.createEntity("E");
    ResourceManager r;
    ASSERT_TRUE(AddComponent::addByName("Interactable", *e, r));
    ASSERT_TRUE(AddComponent::addByName("Freezable", *e, r));
    auto* interactable = e->getComponent<InteractableComponent>();
    interactable->type = InteractionType::PUSH;
    interactable->maxGrabMass = 12.0f;
    interactable->throwForce = 34.0f;
    interactable->grabDistance = 2.5f;
    interactable->holdDistance = 1.25f;
    interactable->holdSpringFrequency = 5.0f;
    interactable->holdSpringDamping = 0.5f;
    interactable->promptText = "lift";
    e->getComponent<FreezableComponent>()->duration = 7.0f;
    e->getComponent<FreezableComponent>()->timeScale = 0.25f;

    const nlohmann::json j = EntitySerializer::serializeEntity(*e, r);
    Scene out("Out");
    const Entity* back = EntitySerializer::deserializeEntity(j, out, r);
    ASSERT_NE(back, nullptr);
    const auto* c = back->getComponent<InteractableComponent>();
    ASSERT_NE(c, nullptr);
    EXPECT_EQ(c->type, InteractionType::PUSH);
    EXPECT_FLOAT_EQ(c->maxGrabMass, 12.0f);
    EXPECT_FLOAT_EQ(c->throwForce, 34.0f);
    EXPECT_FLOAT_EQ(c->grabDistance, 2.5f);
    EXPECT_FLOAT_EQ(c->holdDistance, 1.25f);
    EXPECT_FLOAT_EQ(c->holdSpringFrequency, 5.0f);
    EXPECT_FLOAT_EQ(c->holdSpringDamping, 0.5f);
    EXPECT_EQ(c->promptText, "lift");
    const auto* f = back->getComponent<FreezableComponent>();
    ASSERT_NE(f, nullptr);
    EXPECT_FLOAT_EQ(f->duration, 7.0f);
    EXPECT_FLOAT_EQ(f->timeScale, 0.25f);
}

TEST(InteractionComponents, CopiesKeepEverySettingAndStayDisabled)
{
    FreezableComponent freezable;
    freezable.duration = 7.0f;
    freezable.timeScale = 0.25f;
    freezable.setEnabled(false);
    const auto freezableCopy = freezable.clone();
    const auto& f = dynamic_cast<const FreezableComponent&>(*freezableCopy);
    EXPECT_FLOAT_EQ(f.duration, 7.0f);
    EXPECT_FLOAT_EQ(f.timeScale, 0.25f);
    EXPECT_FALSE(f.isEnabled());

    InteractableComponent interactable;
    interactable.promptText = "lift";
    interactable.setEnabled(false);
    const auto interactableCopy = interactable.clone();
    const auto& c = dynamic_cast<const InteractableComponent&>(*interactableCopy);
    EXPECT_EQ(c.promptText, "lift");
    EXPECT_FALSE(c.isEnabled());
}

TEST(InteractionComponents, HostileSceneValuesAreMadeUsable)
{
    Scene scene("T");
    Entity* e = scene.createEntity("E");
    ResourceManager r;
    ASSERT_TRUE(AddComponent::addByName("Interactable", *e, r));
    ASSERT_TRUE(AddComponent::addByName("Freezable", *e, r));
    nlohmann::json j = EntitySerializer::serializeEntity(*e, r);
    auto& interactable = j["components"]["Interactable"];
    interactable["type"] = 99;
    interactable["maxGrabMass"] = -5.0;
    interactable["holdDistance"] = 1.0e300;        // out of a float's range: the default
    interactable["grabDistance"] = 1.0e6;
    interactable["holdSpringFrequency"] = 0.0;     // 0 would make the hold rigid
    j["components"]["Freezable"]["timeScale"] = -1.0;
    j["components"]["Freezable"]["duration"] = -1.0;

    Scene out("Out");
    const Entity* back = EntitySerializer::deserializeEntity(j, out, r);
    ASSERT_NE(back, nullptr);
    const auto* c = back->getComponent<InteractableComponent>();
    ASSERT_NE(c, nullptr);
    EXPECT_EQ(c->type, InteractionType::TOGGLE);
    EXPECT_FLOAT_EQ(c->maxGrabMass, 0.0f);
    EXPECT_FLOAT_EQ(c->holdDistance, 1.5f);
    EXPECT_FLOAT_EQ(c->grabDistance, InteractableComponent::MAX_REACH);
    EXPECT_FLOAT_EQ(c->holdSpringFrequency, 0.1f);
    const auto* f = back->getComponent<FreezableComponent>();
    ASSERT_NE(f, nullptr);
    EXPECT_FLOAT_EQ(f->timeScale, 0.0f);
    EXPECT_FLOAT_EQ(f->duration, 0.0f);
}

// value() throws on another type, and nothing between a scene file and here
// catches it: one hand-edited prompt stopped the program.
TEST(InteractionComponents, PromptTextThatIsNoStringKeepsTheDefault)
{
    Scene scene("T");
    Entity* e = scene.createEntity("E");
    ResourceManager r;
    ASSERT_TRUE(AddComponent::addByName("Interactable", *e, r));
    nlohmann::json j = EntitySerializer::serializeEntity(*e, r);
    for (const char* bad : {"5", "null", "{}"})
    {
        j["components"]["Interactable"]["promptText"] = nlohmann::json::parse(bad);
        Scene out("Out");
        const Entity* back = nullptr;
        ASSERT_NO_THROW(back = EntitySerializer::deserializeEntity(j, out, r)) << bad;
        ASSERT_NE(back, nullptr) << bad;
        const auto* c = back->getComponent<InteractableComponent>();
        ASSERT_NE(c, nullptr) << bad;
        EXPECT_EQ(c->promptText, "ui.prompt.verb.grab") << bad;
    }
}

/// Needs GL to upload the meshes, and GLFW for the key names and a window.
class InteractionDemoTest : public Vestige::Test::GLTestFixture {};

// The engine's default controller collides with the boxes of the scene's
// meshes, not with physics bodies, so the rule for the physics character does
// not reach it: a crate held close shoved the player along.
TEST_F(InteractionDemoTest, HeldObjectDoesNotPushTheDefaultController)
{
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    const std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)> window(
        glfwCreateWindow(64, 64, "player", nullptr, nullptr), &glfwDestroyWindow);
    ASSERT_NE(window, nullptr);

    InteractionRig rig;
    const JPH::BodyID floor = rig.world().createStaticBody(
        new JPH::BoxShape(JPH::Vec3(20.0f, 0.5f, 20.0f)), glm::vec3(0.0f, -0.5f, 0.0f));
    ASSERT_FALSE(floor.IsInvalid());
    InputManager input(window.get(), rig.engine.getEventBus());
    FirstPersonController player(rig.camera, input);
    player.setWalkMode(true);

    // The box and a part fixed to it, each with a mesh that blocks movement.
    const AABB meshBounds = AABB::fromCenterSize(glm::vec3(0.0f), glm::vec3(0.4f));
    Entity& box = rig.addBox();
    box.addComponent<InteractableComponent>()->holdDistance = 0.8f;
    box.addComponent<MeshRenderer>()->setBounds(meshBounds);
    auto part = std::make_unique<Entity>("Part");
    part->addComponent<MeshRenderer>()->setBounds(meshBounds);
    box.addChild(std::move(part));

    // One frame as Engine::run has it.
    std::vector<AABB> colliders;
    const auto frames = [&](int count)
    {
        for (int i = 0; i < count; ++i)
        {
            rig.frames(1);
            rig.system.collectPlayerColliders(*rig.scene, player.getPlayerBounds(), colliders);
            player.update(kDt, colliders);
        }
    };
    const auto isInsideThePlayer = [&]()
    {
        std::vector<AABB> boxes;
        rig.scene->collectEntityColliders(box, boxes);
        return boxes.size() == 2u && player.getPlayerBounds().intersects(boxes.front());
    };
    frames(2);
    ASSERT_EQ(colliders.size(), 2u) << "the box does not block the player to begin with";
    const glm::vec3 start = rig.camera.getPosition();

    rig.press(InteractionRig::kGrabKey);
    ASSERT_TRUE(rig.system.getGrabSystem().isHolding());
    rig.camera.setPitch(-89.0f);
    frames(120);
    ASSERT_TRUE(isInsideThePlayer()) << "the box never reached the player, so this proves nothing";
    EXPECT_TRUE(colliders.empty());
    EXPECT_LT(glm::distance(rig.camera.getPosition(), start), 1e-4f)
        << "the held box pushed the player";

    // Let go inside the player: still not solid until they part.
    rig.keyDown = InteractionRig::kGrabKey;
    frames(1);
    rig.keyDown = 0;
    ASSERT_FALSE(rig.system.getGrabSystem().isHolding());
    // Laid down at the player's feet: dropped from the hand it tumbles away.
    const JPH::BodyID boxBody = box.getComponent<RigidBody>()->getBodyId();
    rig.world().setBodyTransform(boxBody, glm::vec3(start.x, 0.2f, start.z),
                                 glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
    rig.world().getBodyInterface().SetLinearAndAngularVelocity(
        boxBody, JPH::Vec3::sZero(), JPH::Vec3::sZero());
    frames(60);
    ASSERT_TRUE(isInsideThePlayer()) << "the box is not at the player's feet";
    EXPECT_LT(glm::distance(rig.camera.getPosition(), start), 1e-4f)
        << "the dropped box pushed the player";
    {
        const Vestige::Test::AllocationCounter counter;
        for (int i = 0; i < 60; ++i)
        {
            rig.system.collectPlayerColliders(*rig.scene, player.getPlayerBounds(), colliders);
        }
        EXPECT_EQ(counter.count(), 0u);
    }

    rig.camera.setPosition(start + glm::vec3(3.0f, 0.0f, 0.0f));
    frames(1);
    EXPECT_EQ(colliders.size(), 2u) << "the box is not solid again";
    rig.camera.setPosition(start);
    frames(1);
    EXPECT_GT(glm::distance(rig.camera.getPosition(), start), 0.01f)
        << "the player walks through a box that lies there";
}

TEST_F(InteractionDemoTest, DefaultBindingsCoverKeyboardAndGamepadWithoutAClash)
{
    InputActionMap map;
    Engine::addDefaultInputActions(map);
    ASSERT_NE(map.findAction(MovementActions::Forward), nullptr);
    ASSERT_NE(map.findAction("ToggleWireframe"), nullptr);
    for (const char* id : {InteractionActions::GRAB, InteractionActions::THROW,
                           InteractionActions::FREEZE})
    {
        const InputAction* action = map.findAction(id);
        ASSERT_NE(action, nullptr) << id;
        EXPECT_TRUE(action->primary.isBound()) << id;
        EXPECT_TRUE(action->gamepad.isBound()) << id;
        EXPECT_TRUE(map.findConflicts(action->primary, id).empty()) << id;
        EXPECT_TRUE(map.findConflicts(action->gamepad, id).empty()) << id;
    }
}

TEST_F(InteractionDemoTest, StationRestsAndItsPendulumSwings)
{
    ResourceManager resources;
    PhysicsWorld world;
    ASSERT_TRUE(world.initialize());
    auto demoScene = std::make_unique<Scene>("demo");
    Scene& scene = *demoScene;
    world.createStaticBody(new JPH::BoxShape(JPH::Vec3(50.0f, 0.5f, 50.0f)),
                           glm::vec3(0.0f, -0.5f, 0.0f));
    addInteractionDemo(scene, resources);

    Entity* bob = scene.findEntity("Pendulum (freeze me)");
    ASSERT_NE(bob, nullptr);
    float nearSide = 1.0e9f;
    float farSide = -1.0e9f;
    for (int i = 0; i < 240; ++i)
    {
        scene.update(kDt);
        PhysicsSceneSync::step(scene, world);
        world.update(kDt);
        nearSide = std::min(nearSide, bob->getWorldPosition().z);
        farSide = std::max(farSide, bob->getWorldPosition().z);
        // The rod stays 1.8 m long, hanging from the beam.
        ASSERT_NEAR(glm::distance(bob->getWorldPosition(), glm::vec3(-9.0f, 2.6f, -11.0f)),
                    1.8f, 0.05f);
    }
    EXPECT_GT(farSide - nearSide, 2.0f) << "the pendulum does not swing";

    for (const char* name : {"Crate", "Steel Block (too heavy)", "Ball (throw, then freeze)"})
    {
        const Entity* entity = scene.findEntity(name);
        ASSERT_NE(entity, nullptr) << name;
        EXPECT_GT(entity->getWorldPosition().y, 0.0f) << name << " fell through the ground";
        EXPECT_LT(entity->getWorldPosition().y, 1.0f) << name;
    }
    demoScene.reset();
    world.shutdown();
}
