// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file physics_scene_sync.cpp
/// @brief PhysicsSceneSync implementation.
#include "physics/physics_scene_sync.h"

#include "physics/joint_component.h"
#include "physics/physics_world.h"
#include "physics/rigid_body.h"
#include "physics/static_collider_bodies.h"
#include "scene/entity.h"
#include "scene/scene.h"

namespace Vestige
{
namespace PhysicsSceneSync
{

namespace
{

/// Removes the static boxes Scene::collectColliders leaves out for a moving
/// body: the entity's and its children's.
void removeStaticBoxes(const Entity& entity, PhysicsWorld& world, StaticColliderBodies& boxes)
{
    boxes.removeBoxesOf(world, entity.getId());
    for (const auto& child : entity.getChildren())
    {
        removeStaticBoxes(*child, world, boxes);
    }
}

} // namespace

void step(Scene& scene, PhysicsWorld& world, StaticColliderBodies* staticBoxes)
{
    if (!world.isInitialized())
    {
        return;
    }

    scene.forEachEntity([&](Entity& entity)
    {
        if (auto* rb = entity.getComponent<RigidBody>(); rb && rb->isEnabled() && !rb->hasBody())
        {
            rb->createBody(world);
            if (staticBoxes && rb->hasBody() && rb->motionType != BodyMotionType::STATIC)
            {
                removeStaticBoxes(entity, world, *staticBoxes);
            }
        }
    });

    scene.forEachEntity([&](Entity& entity)
    {
        auto* joint = entity.getComponent<JointComponent>();
        auto* rb = entity.getComponent<RigidBody>();
        if (!joint || !joint->isEnabled() || joint->isCreated() || !rb || !rb->hasBody())
        {
            return;
        }
        JPH::BodyID bodyA;  // invalid = the world (Jolt wants the world as body A)
        JPH::BodyID bodyB = rb->getBodyId();
        if (joint->connectedEntityId != 0)
        {
            Entity* target = scene.findEntityById(joint->connectedEntityId);
            auto* otherBody = target ? target->getComponent<RigidBody>() : nullptr;
            if (!otherBody || !otherBody->hasBody())
            {
                return;  // wait until the other body exists
            }
            bodyA = bodyB;
            bodyB = otherBody->getBodyId();
        }
        joint->create(world, bodyA, bodyB);
    });
}

} // namespace PhysicsSceneSync
} // namespace Vestige
