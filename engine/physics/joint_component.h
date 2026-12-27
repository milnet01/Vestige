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
class RigidBody;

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
    float limitMin = -180.0f;                       ///< Hinge degrees, or slider distance; 0 or less.
    float limitMax = 180.0f;                        ///< 0 or more.
    float breakForce = 0.0f;                        ///< Newtons; 0 = unbreakable.

    /// @brief True while the Jolt constraint exists. It goes when either of
    ///        its bodies does.
    bool isCreated() const;

    /// @brief True once the joint broke. It stays broken when its body is made
    ///        again; create() mends it.
    bool isBroken() const { return m_isBroken; }

    /// @brief Creates the constraint between the two bodies. Returns false if it could not.
    bool create(PhysicsWorld& world, JPH::BodyID bodyA, JPH::BodyID bodyB);

    /// @brief Brings the constraint in step with the settings: makes it, gives
    ///        it new limits or a new break force, or makes it again for any
    ///        other edit and when the editor moved a body. A joint that broke
    ///        is only made again after such an edit. Cheap when there is
    ///        nothing to do; called every frame.
    /// @param own This entity's body, which exists.
    /// @param other The connected entity's, which exists; null for the world.
    void refresh(PhysicsWorld& world, const RigidBody& own, const RigidBody* other);

    /// @brief Removes the constraint if one exists.
    void destroy();

    void onLeaveScene() override { destroy(); }
    std::unique_ptr<Component> clone() const override;

private:
    /// What only a new constraint can take on.
    struct JointSource
    {
        ConstraintType type = ConstraintType::HINGE;
        uint32_t connectedEntityId = 0;
        glm::vec3 pivotOffset{0.0f};
        glm::vec3 axis{0.0f};
        uint32_t ownEditMoves = 0;
        uint32_t otherEditMoves = 0;

        bool operator==(const JointSource& other) const;
    };

    /// The limits as Jolt takes them: with zero, the pose the joint was made
    /// in, between the two, and a hinge's within half a turn.
    glm::vec2 usableLimits() const;

    PhysicsConstraint* liveConstraint() const;
    void applyLimits(PhysicsConstraint& constraint);

    ConstraintHandle m_handle;
    PhysicsWorld* m_world = nullptr;
    bool m_isBroken = false;
    JointSource m_madeFrom;
    glm::vec2 m_madeLimits{0.0f};
};

} // namespace Vestige
