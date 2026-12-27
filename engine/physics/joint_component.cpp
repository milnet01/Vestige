// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file joint_component.cpp
/// @brief JointComponent implementation.
#include "physics/joint_component.h"

#include "physics/physics_world.h"
#include "scene/entity.h"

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

void JointComponent::refresh(PhysicsWorld& world, JPH::BodyID bodyA, JPH::BodyID bodyB)
{
    if (const PhysicsConstraint* constraint = liveConstraint())
    {
        m_isBroken = !constraint->isEnabled();
        return;
    }
    if (!m_isBroken)
    {
        create(world, bodyA, bodyB);
    }
}

bool JointComponent::create(PhysicsWorld& world, JPH::BodyID bodyA, JPH::BodyID bodyB)
{
    destroy();
    m_isBroken = false;
    const glm::vec3 pivot = (getOwner() ? getOwner()->getWorldPosition() : glm::vec3(0.0f)) + pivotOffset;
    const glm::vec3 dir = glm::length(axis) > 1e-5f ? glm::normalize(axis) : glm::vec3(0.0f, 1.0f, 0.0f);

    switch (type)
    {
    case ConstraintType::HINGE:
        m_handle = world.addHingeConstraint(bodyA, bodyB, pivot, dir,
                                            PhysicsWorld::computeSliderNormalAxis(dir),
                                            limitMin, limitMax);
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
        m_handle = world.addSliderConstraint(bodyA, bodyB, dir, limitMin, limitMax);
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
