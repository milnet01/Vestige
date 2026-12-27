// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file joint_component.h
/// @brief JointComponent — a physics joint between this entity's rigid body and another's (or the world).
#pragma once

#include "physics/physics_constraint.h"
#include "scene/component.h"

#include <glm/glm.hpp>

#include <cstdint>

namespace Vestige
{

class PhysicsWorld;

/// @brief Attach to an entity that has a RigidBody. PhysicsSceneSync creates the Jolt
///        constraint once both bodies exist. connectedEntityId 0 joins the body to the world.
class JointComponent : public Component
{
public:
    JointComponent() = default;
    ~JointComponent() override;

    ConstraintType type = ConstraintType::HINGE;
    uint32_t connectedEntityId = 0;                 ///< Entity holding the other body; 0 = the world.
    glm::vec3 pivotOffset{0.0f};                    ///< Joint point, as an offset from this entity (world axes).
    glm::vec3 axis{0.0f, 1.0f, 0.0f};               ///< Hinge axis / slider direction.
    float limitMin = -180.0f;                       ///< Hinge degrees, or slider distance.
    float limitMax = 180.0f;
    float breakForce = 0.0f;                        ///< Newtons; 0 = unbreakable.

    /// @brief True while the Jolt constraint exists. It goes when either of
    ///        its bodies does.
    bool isCreated() const;

    /// @brief True once the joint broke. It stays broken when its body is made
    ///        again; create() mends it.
    bool isBroken() const { return m_isBroken; }

    /// @brief Creates the constraint between the two bodies. Returns false if it could not.
    bool create(PhysicsWorld& world, JPH::BodyID bodyA, JPH::BodyID bodyB);

    /// @brief Creates the constraint if there is none and the joint is not
    ///        broken. Cheap when there is nothing to do; called every frame.
    void refresh(PhysicsWorld& world, JPH::BodyID bodyA, JPH::BodyID bodyB);

    /// @brief Removes the constraint if one exists.
    void destroy();

    void onLeaveScene() override { destroy(); }
    std::unique_ptr<Component> clone() const override;

private:
    PhysicsConstraint* liveConstraint() const;

    ConstraintHandle m_handle;
    PhysicsWorld* m_world = nullptr;
    bool m_isBroken = false;
};

} // namespace Vestige
