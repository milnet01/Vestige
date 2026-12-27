// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file joint_component.cpp
/// @brief JointComponent implementation.
#include "physics/joint_component.h"

#include "physics/physics_world.h"
#include "physics/rigid_body.h"
#include "scene/entity.h"

#include <algorithm>
#include <limits>
#include <memory>

namespace Vestige
{

JointComponent::~JointComponent()
{
    destroy();
}

PhysicsConstraint* JointComponent::liveConstraint() const
{
    return m_world ? m_world->getConstraint(m_handle) : nullptr;
}

bool JointComponent::isCreated() const
{
    return liveConstraint() != nullptr;
}

bool JointComponent::JointSource::operator==(const JointSource& other) const
{
    return type == other.type && connectedEntityId == other.connectedEntityId
        && pivotOffset == other.pivotOffset && axis == other.axis
        && ownEditMoves == other.ownEditMoves && otherEditMoves == other.otherEditMoves;
}

glm::vec2 JointComponent::usableLimits() const
{
    const float reach =
        type == ConstraintType::HINGE ? 180.0f : std::numeric_limits<float>::max();
    return {std::clamp(limitMin, -reach, 0.0f), std::clamp(limitMax, 0.0f, reach)};
}

void JointComponent::applyLimits(PhysicsConstraint& constraint)
{
    const glm::vec2 limits = usableLimits();
    if (limits == m_madeLimits)
    {
        return;
    }
    m_madeLimits = limits;
    if (JPH::HingeConstraint* hinge = constraint.asHinge())
    {
        hinge->SetLimits(JPH::DegreesToRadians(limits.x), JPH::DegreesToRadians(limits.y));
    }
    else if (JPH::SliderConstraint* slider = constraint.asSlider())
    {
        slider->SetLimits(limits.x, limits.y);
    }
    // A sleeping body may be outside the new limits.
    m_world->getBodyInterface().ActivateConstraint(constraint.getJoltConstraint());
}

void JointComponent::refresh(PhysicsWorld& world, const RigidBody& own, const RigidBody* other)
{
    PhysicsConstraint* constraint = liveConstraint();
    if (constraint)
    {
        m_isBroken = !constraint->isEnabled();
    }
    const JointSource source{type, connectedEntityId, pivotOffset, axis, own.getEditMoveCount(),
                             other ? other->getEditMoveCount() : 0u};
    if ((constraint || m_isBroken) && source == m_madeFrom)
    {
        if (constraint)
        {
            applyLimits(*constraint);
            constraint->setBreakForce(breakForce);
        }
        return;
    }
    m_madeFrom = source;
    // Jolt wants the world, an invalid id, as body A.
    create(world, other ? own.getBodyId() : JPH::BodyID(),
           other ? other->getBodyId() : own.getBodyId());
}

bool JointComponent::create(PhysicsWorld& world, JPH::BodyID bodyA, JPH::BodyID bodyB)
{
    destroy();
    m_isBroken = false;
    m_madeLimits = usableLimits();
    const glm::vec3 pivot = (getOwner() ? getOwner()->getWorldPosition() : glm::vec3(0.0f)) + pivotOffset;
    const glm::vec3 dir = glm::length(axis) > 1e-5f ? glm::normalize(axis) : glm::vec3(0.0f, 1.0f, 0.0f);

    switch (type)
    {
    case ConstraintType::HINGE:
        m_handle = world.addHingeConstraint(bodyA, bodyB, pivot, dir,
                                            PhysicsWorld::computeSliderNormalAxis(dir),
                                            m_madeLimits.x, m_madeLimits.y);
        break;
    case ConstraintType::FIXED:
        m_handle = world.addFixedConstraint(bodyA, bodyB);
        break;
    case ConstraintType::DISTANCE:
        m_handle = world.addDistanceConstraint(bodyA, bodyB, pivot, pivot);
        break;
    case ConstraintType::POINT:
        m_handle = world.addPointConstraint(bodyA, bodyB, pivot);
        break;
    case ConstraintType::SLIDER:
        m_handle = world.addSliderConstraint(bodyA, bodyB, dir, m_madeLimits.x,
                                             m_madeLimits.y);
        break;
    }
    if (!m_handle.isValid())
    {
        return false;
    }
    m_world = &world;
    if (PhysicsConstraint* pc = world.getConstraint(m_handle))
    {
        pc->setBreakForce(breakForce);
    }
    return true;
}

void JointComponent::destroy()
{
    if (m_world && m_handle.isValid() && m_world->isInitialized())
    {
        m_world->removeConstraint(m_handle);
    }
    m_handle = ConstraintHandle();
    m_world = nullptr;
}

std::unique_ptr<Component> JointComponent::clone() const
{
    auto copy = std::make_unique<JointComponent>();
    copy->type = type;
    copy->connectedEntityId = connectedEntityId;
    copy->pivotOffset = pivotOffset;
    copy->axis = axis;
    copy->limitMin = limitMin;
    copy->limitMax = limitMax;
    copy->breakForce = breakForce;
    copy->setEnabled(isEnabled());
    return copy;
}

} // namespace Vestige
