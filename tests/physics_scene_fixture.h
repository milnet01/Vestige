// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file physics_scene_fixture.h
/// @brief A scene stepped with physics the way the engine's frame does it.
#pragma once

#include "physics/joint_component.h"
#include "physics/physics_scene_sync.h"
#include "physics/rigid_body.h"
#include "physics_test_helpers.h"
#include "scene/entity.h"
#include "scene/scene.h"

#include <string>

namespace Vestige::Testing
{

/// @brief A floor with its top at Y 0, a scene, and the engine's frame order:
///        scene, then bodies and joints, then the physics steps.
class PhysicsSceneFixture : public PhysicsWorldFixture
{
protected:
    static constexpr float DT = 1.0f / 60.0f;

    void frame()
    {
        scene.update(DT);
        PhysicsSceneSync::step(scene, world);
        world.update(DT, [this](float fixedDt) { world.checkBreakableConstraints(fixedDt); });
    }

    void frames(int count)
    {
        for (int i = 0; i < count; ++i)
        {
            frame();
        }
    }

    /// A box with a RigidBody, standing for itself: it has no mesh.
    Entity* addBox(const std::string& name, const glm::vec3& position, BodyMotionType motion,
                   const glm::vec3& halfExtents = glm::vec3(0.5f))
    {
        Entity* entity = scene.createEntity(name);
        entity->transform.position = position;
        auto* body = entity->addComponent<RigidBody>();
        body->motionType = motion;
        body->shapeSize = halfExtents;
        return entity;
    }

    static RigidBody& bodyOf(Entity& entity) { return *entity.getComponent<RigidBody>(); }

    /// The entity a ray straight down from 20 m above this place hits first;
    /// 0 for the floor.
    EntityId standingAt(float x, float z = 0.0f) const
    {
        JPH::BodyID hit;
        float distance = 0.0f;
        return world.rayCast(glm::vec3(x, 20.0f, z), glm::vec3(0.0f, -1.0f, 0.0f), 40.0f, hit,
                             distance)
            ? world.getBodyEntity(hit)
            : 0;
    }

    /// How high the first thing under that ray is.
    float heightAt(float x, float z = 0.0f) const
    {
        JPH::BodyID hit;
        float distance = 0.0f;
        return world.rayCast(glm::vec3(x, 20.0f, z), glm::vec3(0.0f, -1.0f, 0.0f), 40.0f, hit,
                             distance)
            ? 20.0f - distance
            : -20.0f;
    }

    bool isAsleep(JPH::BodyID body) { return !world.getBodyInterface().IsActive(body); }

    /// Steps the world alone until the body sleeps. False if it never does.
    bool sleeps(JPH::BodyID body)
    {
        for (int i = 0; i < 600; ++i)
        {
            if (isAsleep(body))
            {
                return true;
            }
            world.update(DT);
        }
        return false;
    }

    Scene scene{"Physics"};
};

} // namespace Vestige::Testing
