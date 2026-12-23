// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ragdoll_system.cpp
/// @brief RagdollSystem implementation.
#include "systems/ragdoll_system.h"

#include "core/engine.h"
#include "core/logger.h"
#include "physics/ragdoll_component.h"
#include "physics/rigid_body.h"
#include "physics/static_collider_bodies.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"

#include <cmath>

namespace Vestige
{

namespace
{

bool isFinite(const glm::vec3& v)
{
    return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
}

/// True when neither the entity nor one above it is switched off.
bool isActiveInScene(const Entity& entity)
{
    const Entity* at = &entity;
    while (at && at->isActive())
    {
        at = at->getParent();
    }
    return at == nullptr;
}

} // namespace

bool RagdollSystem::initialize(Engine& engine)
{
    m_scenes = &engine.getSceneManager();
    m_physics = &engine.getPhysicsWorld();
    m_staticBoxes = &engine.getStaticColliderBodies();
    m_bus = &engine.getEventBus();
    // Characters left lying when Play ends without a restore (its copy was
    // dropped) would otherwise lie in the edited scene.
    m_playbackGate.attach(*m_bus, [this](bool playing)
    {
        m_falls.clear();
        m_risers.clear();
        Scene* scene = m_scenes->getActiveScene();
        if (!playing && scene && RagdollComponent::liveCount() > 0)
        {
            scene->forEachEntity([](Entity& entity)
            {
                if (auto* ragdoll = entity.getComponent<RagdollComponent>())
                {
                    ragdoll->release();
                }
            });
        }
    });
    m_collisionSub = m_bus->subscribe<CollisionEvent>(
        [this](const CollisionEvent& event) { onCollision(event); });
    return true;
}

void RagdollSystem::shutdown()
{
    m_playbackGate.detach();
    if (m_bus != nullptr && m_collisionSub != 0)
    {
        m_bus->unsubscribe(m_collisionSub);
    }
    m_collisionSub = 0;
    m_bus = nullptr;
    m_scenes = nullptr;
    m_physics = nullptr;
    m_staticBoxes = nullptr;
    m_falls.clear();
    m_risers.clear();
}

void RagdollSystem::onSceneUnload(Scene& /*scene*/)
{
    m_falls.clear();
    m_risers.clear();
}

RagdollComponent* RagdollSystem::findRagdoll(std::uint32_t entityId) const
{
    Scene* scene = m_scenes ? m_scenes->getActiveScene() : nullptr;
    Entity* entity = scene && entityId != 0 ? scene->findEntityById(entityId) : nullptr;
    return entity ? entity->getComponent<RagdollComponent>() : nullptr;
}

void RagdollSystem::update(float deltaTime)
{
    Scene* scene = m_scenes ? m_scenes->getActiveScene() : nullptr;
    if (!scene || !m_playbackGate.playing())
    {
        return;
    }
    if (RagdollComponent::liveCount() > 0 && !m_physics->isPaused())
    {
        // One pointer is all a std::function holds without allocating.
        struct Step
        {
            PhysicsWorld& physics;
            StaticColliderBodies& staticBoxes;
            float deltaTime;
        };
        Step step{*m_physics, *m_staticBoxes, deltaTime};
        scene->forEachEntity([&step](Entity& entity)
        {
            auto* ragdoll = entity.getComponent<RagdollComponent>();
            if (!ragdoll)
            {
                return;
            }
            if (isActiveInScene(entity))
            {
                ragdoll->step(step.physics, step.staticBoxes, step.deltaTime);
            }
            else
            {
                ragdoll->leave(step.physics);
            }
        });
    }
    // After the step, which makes the bodies of a character just added.
    if (!m_falls.empty())
    {
        applyFalls();
    }
    for (const std::uint32_t entityId : m_risers)
    {
        if (RagdollComponent* ragdoll = findRagdoll(entityId))
        {
            ragdoll->getUp(*m_physics);
        }
    }
    m_risers.clear();
}

void RagdollSystem::applyFalls()
{
    // A character's own dynamic body has taken every hit of this frame, and its
    // limbs start with that body's velocity. Seen before the first fall, which
    // switches that body off. A push without a striker's speed is still to come.
    Scene* scene = m_scenes->getActiveScene();
    for (Strike& fall : m_falls)
    {
        const Entity* entity = scene ? scene->findEntityById(fall.struckId) : nullptr;
        const auto* ownBody = entity ? entity->getComponent<RigidBody>() : nullptr;
        if (fall.strikerSpeed > 0.0f && ownBody && ownBody->isEnabled() && ownBody->hasBody()
            && ownBody->motionType == BodyMotionType::DYNAMIC)
        {
            fall.impulse = glm::vec3(0.0f);
        }
    }
    for (const Strike& fall : m_falls)
    {
        RagdollComponent* ragdoll = findRagdoll(fall.struckId);
        if (!ragdoll
            || !ragdoll->goLimp(*m_physics, fall.point, fall.impulse, fall.strikerSpeed))
        {
            const char* problem = ragdoll ? ragdoll->problem() : "it has no Ragdoll component";
            Logger::warning("Entity " + std::to_string(fall.struckId) + " cannot go limp: "
                            + (problem ? problem : "it has no bodies"));
        }
    }
    m_falls.clear();
}

void RagdollSystem::goLimp(std::uint32_t entityId, const glm::vec3& worldPoint,
                           const glm::vec3& impulse)
{
    if (!m_playbackGate.playing())
    {
        return;
    }
    if (!isFinite(worldPoint) || !isFinite(impulse))
    {
        Logger::warning("Making entity " + std::to_string(entityId)
                        + " go limp refused: the point or the impulse is not finite");
        return;
    }
    m_falls.push_back({entityId, 0, worldPoint, impulse, 0.0f});
}

void RagdollSystem::getUp(std::uint32_t entityId)
{
    if (m_playbackGate.playing())
    {
        m_risers.push_back(entityId);
    }
}

void RagdollSystem::severJoint(std::uint32_t entityId, int joint)
{
    if (RagdollComponent* ragdoll = findRagdoll(entityId))
    {
        ragdoll->severJoint(*m_physics, joint);
    }
}

void RagdollSystem::onCollision(const CollisionEvent& event)
{
    if (!event.isEnter || RagdollComponent::liveCount() == 0 || !m_playbackGate.playing())
    {
        return;
    }
    for (const Strike& strike : strikesOf(event))
    {
        const RagdollComponent* ragdoll = findRagdoll(strike.struckId);
        if (ragdoll && ragdoll->isEnabled() && ragdoll->fallsUnder(glm::length(strike.impulse)))
        {
            // Queued: this runs inside the event dispatch, and other
            // listeners may still want the character standing.
            addStrike(m_falls, strike);
        }
    }
}

} // namespace Vestige
