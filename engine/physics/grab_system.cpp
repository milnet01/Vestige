// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file grab_system.cpp
/// @brief Object grab/carry/throw system implementation.

#include "physics/grab_system.h"
#include "physics/rigid_body.h"
#include "scene/interactable_component.h"
#include "scene/scene.h"
#include "core/logger.h"

#include <Jolt/Physics/Collision/Shape/SphereShape.h>

#include <string>

namespace Vestige
{

GrabSystem::~GrabSystem()
{
    if (m_world)
    {
        if (m_holding)
        {
            cleanupGrab(*m_world);
        }
        m_world->removeShutdownListener(this);
    }
}

void GrabSystem::bindWorld(PhysicsWorld& world)
{
    if (m_world == &world)
    {
        return;
    }
    if (m_world)
    {
        m_world->removeShutdownListener(this);
    }
    m_world = &world;
    world.addShutdownListener(this, [this]() { onWorldShutdown(); });
}

void GrabSystem::onWorldShutdown()
{
    if (m_holding && m_world && m_world->isInitialized())
    {
        cleanupGrab(*m_world);
    }
    m_holding = false;
    m_heldEntityId = 0;
    m_heldBodyId = JPH::BodyID();
    m_holderBodyId = JPH::BodyID();
    m_holdConstraint = {};
    m_world = nullptr;
}

Entity* GrabSystem::findEntity(uint32_t id) const
{
    return (m_scene != nullptr && id != 0) ? m_scene->findEntityById(id) : nullptr;
}

Entity* GrabSystem::castLookRay(const PhysicsWorld& world, const Camera& camera, Scene& scene,
                                float& outDistance, JPH::BodyID& outBodyId) const
{
    if (!world.rayCast(camera.getPosition(), camera.getFront(), maxLookDistance,
                       outBodyId, outDistance))
    {
        return nullptr;
    }
    // The body carries its owner's id. Static colliders built from a mesh
    // carry one too, so check that this is the entity's own RigidBody.
    Entity* entity = scene.findEntityById(world.getBodyEntity(outBodyId));
    const auto* body = entity ? entity->getComponent<RigidBody>() : nullptr;
    return (body && body->getBodyId() == outBodyId) ? entity : nullptr;
}

void GrabSystem::update(PhysicsWorld& world, const Camera& camera,
                        Scene& scene, float deltaTime)
{
    bindWorld(world);
    m_scene = &scene;

    if (m_holding && !isHoldIntact(world, camera))
    {
        release(world);
    }

    updateLookAt(world, camera, scene);

    if (m_holding)
    {
        updateHeldPosition(world, camera, deltaTime);
    }
}

bool GrabSystem::isHoldIntact(const PhysicsWorld& world, const Camera& camera) const
{
    const Entity* held = findEntity(m_heldEntityId);
    const auto* body = held ? held->getComponent<RigidBody>() : nullptr;
    if (!body || body->getBodyId() != m_heldBodyId || !world.getConstraint(m_holdConstraint))
    {
        return false;
    }
    const glm::vec3 grabPoint = world.getBodyPosition(m_heldBodyId)
        + world.getBodyRotation(m_heldBodyId) * m_grabPointLocal;
    return glm::distance(grabPoint, camera.getPosition()) <= maxLookDistance;
}

void GrabSystem::reset()
{
    if (m_world)
    {
        release(*m_world);
    }
    clearLookAt();
    m_scene = nullptr;
}

bool GrabSystem::tryGrab(PhysicsWorld& world, const Camera& camera, Scene& scene)
{
    if (m_holding)
        return false;

    // A grab can come before the first update; the destructor needs the
    // world to take the holder body and constraint back out.
    bindWorld(world);
    m_scene = &scene;

    JPH::BodyID hitBody;
    float hitDistance = 0.0f;
    Entity* hitEntity = castLookRay(world, camera, scene, hitDistance, hitBody);
    if (!hitEntity)
        return false;

    // Check for InteractableComponent
    auto* interactable = hitEntity->getComponent<InteractableComponent>();
    if (!interactable)
        return false;

    if (!canGrab(*interactable, hitDistance, *hitEntity->getComponent<RigidBody>()))
        return false;

    // Cache interaction properties
    m_holdDistance = interactable->holdDistance;
    m_throwForce = interactable->throwForce;

    // Create invisible kinematic holder body at the hold position
    glm::vec3 holdPos = camera.getPosition() + camera.getFront() * m_holdDistance;
    auto holderShape = JPH::Ref<JPH::Shape>(new JPH::SphereShape(0.01f));
    m_holderBodyId = world.createKinematicBody(holderShape.GetPtr(), holdPos);

    if (m_holderBodyId.IsInvalid())
    {
        Logger::error("Failed to create holder body for grab system");
        return false;
    }
    // It only carries the constraint: solid, it would push the held object,
    // the player and whatever else it swept through.
    world.getBodyInterface().SetObjectLayer(m_holderBodyId, ObjectLayers::NON_COLLIDING);

    // Create distance constraint between held object and holder
    const glm::vec3 grabPoint = camera.getPosition() + camera.getFront() * hitDistance;
    m_holdConstraint = world.addDistanceConstraint(
        m_holderBodyId, hitBody,
        holdPos, grabPoint,
        0.0f, 0.0f,  // the grabbed point is pulled right onto the holder
        interactable->holdSpringFrequency,
        interactable->holdSpringDamping);

    if (!m_holdConstraint.isValid())
    {
        world.destroyBody(m_holderBodyId);
        m_holderBodyId = JPH::BodyID();
        return false;
    }

    m_holding = true;
    m_heldEntityId = hitEntity->getId();
    m_heldBodyId = hitBody;
    m_grabPointLocal = glm::inverse(world.getBodyRotation(hitBody))
        * (grabPoint - world.getBodyPosition(hitBody));

    Logger::info("Grabbed entity '" + hitEntity->getName() + "'");
    return true;
}

bool GrabSystem::canGrab(const InteractableComponent& interactable, float distance)
{
    return interactable.isEnabled()
        && interactable.type == InteractionType::GRAB
        && distance <= interactable.grabDistance;
}

bool GrabSystem::canGrab(const InteractableComponent& interactable, float distance,
                         const RigidBody& body)
{
    // RigidBody::mass is the mass a dynamic body is created with; static and
    // kinematic bodies are made without one, so the field means nothing there.
    return canGrab(interactable, distance)
        && body.motionType == BodyMotionType::DYNAMIC
        && body.mass <= interactable.maxGrabMass;
}

void GrabSystem::release(PhysicsWorld& world)
{
    if (!m_holding)
        return;

    cleanupGrab(world);
    Logger::info("Released held object");
}

void GrabSystem::throwObject(PhysicsWorld& world, const glm::vec3& direction,
                              float forceMultiplier)
{
    if (!m_holding)
        return;

    JPH::BodyID bodyId = m_heldBodyId;
    float force = m_throwForce * forceMultiplier;

    cleanupGrab(world);

    // Apply throw impulse
    float dirLen = glm::length(direction);
    if (dirLen < 0.0001f)
        return;
    glm::vec3 impulse = (direction / dirLen) * force;
    world.applyImpulse(bodyId, impulse);

    Logger::info("Threw object with force " + std::to_string(force));
}

void GrabSystem::clearLookAt()
{
    if (Entity* lookedAt = findEntity(m_lookedAtEntityId))
    {
        if (auto* interactable = lookedAt->getComponent<InteractableComponent>())
        {
            interactable->highlighted = false;
        }
    }
    m_lookedAtEntityId = 0;
    m_rayHitEntityId = 0;
}

void GrabSystem::updateLookAt(PhysicsWorld& world, const Camera& camera, Scene& scene)
{
    clearLookAt();

    // Don't update look-at while holding
    if (m_holding)
        return;

    JPH::BodyID hitBody;
    float distance = 0.0f;
    Entity* hitEntity = castLookRay(world, camera, scene, distance, hitBody);
    if (!hitEntity)
        return;

    m_rayHitEntityId = hitEntity->getId();

    auto* interactable = hitEntity->getComponent<InteractableComponent>();
    if (!interactable || !canGrab(*interactable, distance, *hitEntity->getComponent<RigidBody>()))
        return;

    m_lookedAtEntityId = hitEntity->getId();
    m_lookAtDistance = distance;
    interactable->highlighted = true;
}

void GrabSystem::updateHeldPosition(PhysicsWorld& world, const Camera& camera,
                                     float /*deltaTime*/)
{
    if (!m_holding || m_holderBodyId.IsInvalid())
        return;

    // Move the kinematic holder body to the desired hold position
    glm::vec3 holdPos = camera.getPosition() + camera.getFront() * m_holdDistance;
    glm::quat holdRot = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);

    world.setBodyTransform(m_holderBodyId, holdPos, holdRot);
}

void GrabSystem::cleanupGrab(PhysicsWorld& world)
{
    if (m_holdConstraint.isValid())
    {
        world.removeConstraint(m_holdConstraint);
        m_holdConstraint = {};
    }

    if (!m_holderBodyId.IsInvalid())
    {
        world.destroyBody(m_holderBodyId);
        m_holderBodyId = JPH::BodyID();
    }

    m_holding = false;
    m_heldEntityId = 0;
    m_heldBodyId = JPH::BodyID();
}

} // namespace Vestige
