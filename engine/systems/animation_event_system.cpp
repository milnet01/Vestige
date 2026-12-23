// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file animation_event_system.cpp
/// @brief AnimationEventSystem implementation.
#include "systems/animation_event_system.h"

#include "animation/motion_matching_component.h"
#include "core/engine.h"
#include "core/system_events.h"
#include "physics/ragdoll_component.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"

namespace Vestige
{

bool AnimationEventSystem::initialize(Engine& engine)
{
    m_scenes = &engine.getSceneManager();
    m_bus = &engine.getEventBus();
    m_pending.reserve(64);  // more than a frame's worth of steps: it need not grow in play
    return true;
}

void AnimationEventSystem::shutdown()
{
    m_scenes = nullptr;
    m_bus = nullptr;
    m_pending.clear();
}

void AnimationEventSystem::update(float /*deltaTime*/)
{
    // No playback gate: the scene's animators only advance in Play. The editor's
    // model viewer plays one in Edit mode too, but it is in no scene.
    if (!m_scenes || !SkeletonAnimator::takeAnyEventPassed())
    {
        return;
    }
    Scene* scene = m_scenes->getActiveScene();
    if (!scene)
    {
        return;
    }
    scene->forEachEntity([this](Entity& entity) { collect(entity); });
    // After the walk: a listener may add or remove entities.
    for (const Pending& pending : m_pending)
    {
        AnimationClipEvent event;
        event.entityId = pending.entityId;
        event.name = pending.passed.name();
        event.value = pending.passed.event->value;
        event.position = pending.position;
        event.speed = pending.speed;
        m_bus->publish(event);
    }
    m_pending.clear();
}

void AnimationEventSystem::collect(Entity& entity)
{
    auto* animator = entity.getComponent<SkeletonAnimator>();
    if (!animator || animator->getPassedEvents().empty())
    {
        return;
    }
    const auto* ragdoll = entity.getComponent<RagdollComponent>();
    if (ragdoll && ragdoll->isEnabled() && ragdoll->getPhase() != RagdollPhase::ANIMATED)
    {
        animator->clearPassedEvents();
        return;  // it lies still while its animation runs on unseen
    }
    auto* walker = entity.getComponent<MotionMatchingComponent>();
    const glm::mat4& world = entity.getWorldMatrix();
    const bool matched = walker && walker->isMatching();
    const float speed = matched
        ? walker->getGroundSpeed()
        : animator->getClipTravelSpeed() * glm::length(glm::vec3(world[2]));
    for (const PassedClipEvent& passed : animator->getPassedEvents())
    {
        if (matched && walker->isRepeatedEvent(passed))
        {
            continue;
        }
        m_pending.push_back({entity.getId(), passed, glm::vec3(world[3]), speed});
    }
    // One switched off now is not updated, and would report them again.
    animator->clearPassedEvents();
}

} // namespace Vestige
