// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file stasis_system.cpp
/// @brief StasisSystem implementation -- per-body freeze and slow-motion effects.
#include "experimental/physics/stasis_system.h"
#include "physics/physics_world.h"
#include "core/logger.h"

#include <Jolt/Physics/Body/BodyInterface.h>

#include <cmath>
#include <string>
#include <vector>

namespace Vestige
{

void StasisSystem::applyStasis(uint32_t bodyId, float duration, float timeScale)
{
    if (!m_physicsWorld)
    {
        return;
    }

    if (!std::isfinite(timeScale) || timeScale < 0.0f)
    {
        Logger::warning("StasisSystem: refused time scale " + std::to_string(timeScale)
                        + " for body " + std::to_string(bodyId));
        return;
    }

    JPH::BodyInterface& bodyInterface = m_physicsWorld->getBodyInterface();
    JPH::BodyID joltId(bodyId);

    if (!bodyInterface.IsAdded(joltId))
    {
        return;
    }

    // Already in stasis: go back to normal time first, so the new time scale
    // applies to the body's current motion.
    if (isInStasis(bodyId))
    {
        releaseStasis(bodyId);
    }

    StasisState state;
    JPH::Vec3 linVel = bodyInterface.GetLinearVelocity(joltId);
    JPH::Vec3 angVel = bodyInterface.GetAngularVelocity(joltId);
    state.linearVelocity = glm::vec3(linVel.GetX(), linVel.GetY(), linVel.GetZ());
    state.angularVelocity = glm::vec3(angVel.GetX(), angVel.GetY(), angVel.GetZ());
    state.timeScale = timeScale;
    state.duration = duration;
    state.elapsed = 0.0f;

    if (timeScale < 0.001f)
    {
        // Full freeze: zero velocities and deactivate
        bodyInterface.SetLinearVelocity(joltId, JPH::Vec3::sZero());
        bodyInterface.SetAngularVelocity(joltId, JPH::Vec3::sZero());
        bodyInterface.DeactivateBody(joltId);
    }
    else if (bodyInterface.GetMotionType(joltId) == JPH::EMotionType::Dynamic)
    {
        // Slow motion: time runs timeScale times slower for this body, so its
        // speed scales by timeScale and its gravity by timeScale squared.
        // Contacts then act on the slowed motion as usual. Static and
        // kinematic bodies are left alone: their motion is their driver's.
        state.slowsMotion = true;
        state.gravityFactor = bodyInterface.GetGravityFactor(joltId);
        bodyInterface.SetLinearVelocity(joltId, linVel * timeScale);
        bodyInterface.SetAngularVelocity(joltId, angVel * timeScale);
        bodyInterface.SetGravityFactor(joltId, state.gravityFactor * timeScale * timeScale);
    }

    m_stasisMap[bodyId] = state;
    Logger::info("StasisSystem: body " + std::to_string(bodyId)
                 + " entered stasis (timeScale=" + std::to_string(timeScale) + ")");
}

void StasisSystem::releaseStasis(uint32_t bodyId)
{
    auto it = m_stasisMap.find(bodyId);
    if (it == m_stasisMap.end())
    {
        return;
    }

    if (m_physicsWorld)
    {
        JPH::BodyInterface& bodyInterface = m_physicsWorld->getBodyInterface();
        JPH::BodyID joltId(bodyId);

        if (bodyInterface.IsAdded(joltId))
        {
            const StasisState& state = it->second;

            if (state.timeScale < 0.001f)
            {
                // A frozen body did not move: give back its original velocities.
                bodyInterface.SetLinearVelocity(
                    joltId,
                    JPH::Vec3(state.linearVelocity.x,
                               state.linearVelocity.y,
                               state.linearVelocity.z));
                bodyInterface.SetAngularVelocity(
                    joltId,
                    JPH::Vec3(state.angularVelocity.x,
                               state.angularVelocity.y,
                               state.angularVelocity.z));
                bodyInterface.ActivateBody(joltId);
            }
            else if (state.slowsMotion)
            {
                // A slowed body kept moving in slow time: bring its current
                // motion back to normal time.
                const float speedUp = 1.0f / state.timeScale;
                bodyInterface.SetLinearVelocity(
                    joltId, bodyInterface.GetLinearVelocity(joltId) * speedUp);
                bodyInterface.SetAngularVelocity(
                    joltId, bodyInterface.GetAngularVelocity(joltId) * speedUp);
                // Put the gravity factor back only if it is still the one
                // stasis set; something that changed it meanwhile keeps its own.
                if (bodyInterface.GetGravityFactor(joltId)
                    == state.gravityFactor * state.timeScale * state.timeScale)
                {
                    bodyInterface.SetGravityFactor(joltId, state.gravityFactor);
                }
            }
        }
    }

    m_stasisMap.erase(it);
    Logger::info("StasisSystem: body " + std::to_string(bodyId) + " released from stasis");
}

bool StasisSystem::isInStasis(uint32_t bodyId) const
{
    return m_stasisMap.count(bodyId) > 0;
}

float StasisSystem::getRemainingDuration(uint32_t bodyId) const
{
    auto it = m_stasisMap.find(bodyId);
    if (it == m_stasisMap.end())
    {
        return 0.0f;
    }

    const StasisState& state = it->second;
    if (state.duration <= 0.0f)
    {
        // Indefinite stasis
        return 0.0f;
    }

    float remaining = state.duration - state.elapsed;
    return (remaining > 0.0f) ? remaining : 0.0f;
}

void StasisSystem::update(float deltaTime)
{
    if (!m_physicsWorld || m_stasisMap.empty())
    {
        return;
    }

    JPH::BodyInterface& bodyInterface = m_physicsWorld->getBodyInterface();

    // Collect expired body IDs to avoid iterator invalidation during release
    std::vector<uint32_t> expired;

    for (auto& [bodyId, state] : m_stasisMap)
    {
        // Check for timed expiration
        if (state.duration > 0.0f)
        {
            state.elapsed += deltaTime;
            if (state.elapsed >= state.duration)
            {
                expired.push_back(bodyId);
                continue;
            }
        }

        // A slowed body needs nothing per frame: its scaled speed and gravity
        // were set on entry.
        if (state.timeScale < 0.001f)
        {
            // A fully frozen body was put to sleep when stasis began. A
            // contact or an impulse wakes it; put it back.
            JPH::BodyID joltId(bodyId);
            if (bodyInterface.IsAdded(joltId) && bodyInterface.IsActive(joltId))
            {
                bodyInterface.SetLinearVelocity(joltId, JPH::Vec3::sZero());
                bodyInterface.SetAngularVelocity(joltId, JPH::Vec3::sZero());
                bodyInterface.DeactivateBody(joltId);
            }
        }
    }

    // Release expired stasis effects
    for (uint32_t bodyId : expired)
    {
        releaseStasis(bodyId);
    }
}

void StasisSystem::releaseAll()
{
    // Collect all IDs first to avoid iterator invalidation
    std::vector<uint32_t> allIds;
    allIds.reserve(m_stasisMap.size());
    for (const auto& [bodyId, state] : m_stasisMap)
    {
        allIds.push_back(bodyId);
    }

    for (uint32_t bodyId : allIds)
    {
        releaseStasis(bodyId);
    }
}

} // namespace Vestige
