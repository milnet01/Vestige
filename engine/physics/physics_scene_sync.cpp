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

void removeStaticBoxes(const Entity& entity, PhysicsWorld& world, StaticColliderBodies& boxes)
{
    boxes.removeBoxesOf(world, entity.getId());
    for (const auto& child : entity.getChildren())
    {
        removeStaticBoxes(*child, world, boxes);
    }
}

namespace
{

/// What a frame's walk needs, behind one pointer: more than a std::function
/// holds without allocating.
struct Sync
{
    Scene& scene;
    PhysicsWorld& world;
    StaticColliderBodies* staticBoxes;
    bool hasJoints = false;
};

void syncBody(Entity& entity, Sync& sync)
{
    sync.hasJoints = sync.hasJoints || entity.hasComponent<JointComponent>();
    auto* body = entity.getComponent<RigidBody>();
    if (!body)
    {
        return;
    }
    if (!body->isEnabled() || !entity.isActiveInScene())
    {
        body->destroyBody();
        return;
    }
    if (body->hasBody())
    {
        return;
    }
    body->createBody(sync.world);
    if (sync.staticBoxes && body->hasBody() && body->motionType != BodyMotionType::STATIC)
    {
        removeStaticBoxes(entity, sync.world, *sync.staticBoxes);
    }
}

/// The body of the entity a joint names; null while there is none.
const RigidBody* connectedBody(const Entity& entity, const JointComponent& joint, Scene& scene)
{
    const Entity* other = scene.findEntityById(joint.connectedEntityId);
    const auto* body = other && other != &entity ? other->getComponent<RigidBody>() : nullptr;
    return body && body->hasBody() ? body : nullptr;
}

void syncJoint(Entity& entity, Sync& sync)
{
    auto* joint = entity.getComponent<JointComponent>();
    if (!joint)
    {
        return;
    }
    const auto* own = entity.getComponent<RigidBody>();
    const bool isToWorld = joint->connectedEntityId == 0;
    const RigidBody* other = isToWorld ? nullptr : connectedBody(entity, *joint, sync.scene);
    if (!joint->isEnabled() || !own || !own->hasBody() || (!isToWorld && !other))
    {
        joint->destroy();
        return;
    }
    // Jolt wants the world, an invalid id, as body A.
    joint->refresh(sync.world, isToWorld ? JPH::BodyID() : own->getBodyId(),
                   isToWorld ? own->getBodyId() : other->getBodyId());
}

} // namespace

void step(Scene& scene, PhysicsWorld& world, StaticColliderBodies* staticBoxes)
{
    if (!world.isInitialized())
    {
        return;
    }

    Sync sync{scene, world, staticBoxes};
    scene.forEachEntity([&sync](Entity& entity) { syncBody(entity, sync); });
    if (sync.hasJoints)
    {
        scene.forEachEntity([&sync](Entity& entity) { syncJoint(entity, sync); });
    }
}

} // namespace PhysicsSceneSync
} // namespace Vestige
