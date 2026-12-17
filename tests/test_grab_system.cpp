// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_grab_system.cpp
/// @brief GrabSystem mass limit (review 2026-12-03 batch 10: C-240).

#include "experimental/physics/grab_system.h"
#include "physics/physics_world.h"
#include "physics/rigid_body.h"
#include "renderer/camera.h"
#include "scene/interactable_component.h"
#include "scene/scene.h"

#include <gtest/gtest.h>

using namespace Vestige;

namespace
{

// A grabbable box of the given mass two metres in front of a camera at the origin.
struct MassGrabScene
{
    PhysicsWorld world;
    Scene scene;
    Camera camera{glm::vec3(0.0f)};
    Entity* box = nullptr;

    explicit MassGrabScene(float mass, BodyMotionType motionType = BodyMotionType::DYNAMIC)
    {
        EXPECT_TRUE(world.initialize());
        box = scene.createEntity("Box");
        box->transform.position = camera.getPosition() + camera.getFront() * 2.0f;
        auto* body = box->addComponent<RigidBody>();
        body->motionType = motionType;
        body->shapeType = CollisionShapeType::BOX;
        body->shapeSize = glm::vec3(0.5f);
        body->mass = mass;
        box->addComponent<InteractableComponent>()->maxGrabMass = 50.0f;
        scene.update(0.0f);
        body->createBody(world);
    }
};

} // namespace

// C-240: "Check mass limit" had no check after it; maxGrabMass was never read.
TEST(GrabSystemMass, TooHeavyToGrabIsNeitherGrabbedNorHighlighted_C240)
{
    MassGrabScene s(80.0f);
    GrabSystem system;
    system.update(s.world, s.camera, s.scene, 1.0f / 60.0f);
    EXPECT_EQ(system.getLookedAtEntity(), nullptr) << "the highlight promises a grab of 80 kg";
    EXPECT_FALSE(system.tryGrab(s.world, s.camera, s.scene)) << "grabbed 80 kg with a 50 kg limit";
    EXPECT_FALSE(system.isHolding());
}

TEST(GrabSystemMass, WithinTheLimitIsGrabbed_C240)
{
    MassGrabScene s(50.0f);
    GrabSystem system;
    system.update(s.world, s.camera, s.scene, 1.0f / 60.0f);
    EXPECT_EQ(system.getLookedAtEntity(), s.box);
    EXPECT_TRUE(system.tryGrab(s.world, s.camera, s.scene));
    system.release(s.world);
}

// Review lane 2026-12-17: RigidBody::mass means something only for a dynamic
// body (static and kinematic ones are made without one, and the field
// defaults to 1 kg), so a static or kinematic body passed the mass limit.
TEST(GrabSystemMass, StaticAndKinematicBodiesAreNotGrabbed)
{
    for (BodyMotionType type : {BodyMotionType::STATIC, BodyMotionType::KINEMATIC})
    {
        MassGrabScene s(1.0f, type);
        GrabSystem system;
        system.update(s.world, s.camera, s.scene, 1.0f / 60.0f);
        EXPECT_EQ(system.getLookedAtEntity(), nullptr)
            << "a " << (type == BodyMotionType::STATIC ? "static" : "kinematic") << " body is highlighted";
        EXPECT_FALSE(system.tryGrab(s.world, s.camera, s.scene))
            << "a " << (type == BodyMotionType::STATIC ? "static" : "kinematic") << " body was grabbed";
    }
}

TEST(GrabSystemMass, CanGrabComparesTheMassWithTheLimit_C240)
{
    InteractableComponent c;
    c.type = InteractionType::GRAB;
    c.grabDistance = 3.0f;
    c.maxGrabMass = 20.0f;
    RigidBody body;
    body.motionType = BodyMotionType::DYNAMIC;
    body.mass = 20.0f;
    EXPECT_TRUE(GrabSystem::canGrab(c, 2.0f, body));
    EXPECT_FALSE(GrabSystem::canGrab(c, 4.0f, body));
    body.mass = 20.5f;
    EXPECT_FALSE(GrabSystem::canGrab(c, 2.0f, body));
    body.mass = 1.0f;
    body.motionType = BodyMotionType::STATIC;
    EXPECT_FALSE(GrabSystem::canGrab(c, 2.0f, body));
    body.motionType = BodyMotionType::KINEMATIC;
    EXPECT_FALSE(GrabSystem::canGrab(c, 2.0f, body));
}
