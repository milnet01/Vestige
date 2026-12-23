// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file stasis_system.cpp
/// @brief StasisSystem implementation -- per-body freeze and slow-motion effects.
#include "physics/stasis_system.h"
#include "physics/physics_world.h"
#include "core/logger.h"

#include <Jolt/Physics/Body/BodyInterface.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Body/MotionProperties.h>

#include <cmath>
#include <string>
#include <vector>

namespace Vestige
{

namespace
{

/// Runs @p fn on the body, for the settings BodyInterface does not offer.
/// Does nothing for a static or destroyed body.
template <typename Fn>
void withMovingBody(PhysicsWorld& world, JPH::BodyID bodyId, Fn&& fn)
{
    JPH::BodyLockWrite lock(world.getSystem()->GetBodyLockInterface(), bodyId);
    if (lock.Succeeded() && !lock.GetBody().IsStatic())
    {
        fn(lock.GetBody());
    }
}

} // namespace

void StasisSystem::applyStasis(uint32_t bodyId, float duration, float timeScale)
{
    if (!m_physicsWorld || !m_physicsWorld->isInitialized())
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

    if (bodyInterface.GetMotionType(joltId) != JPH::EMotionType::Dynamic)
    {
        // Static and kinematic bodies are left alone: their motion is their
        // driver's.
    }
    else if (timeScale < 0.001f)
    {
        // Full freeze. Only putting it to sleep would not hold it: a contact
        // wakes a sleeping body and moves it within the same physics step.
        state.madeStatic = true;
        bodyInterface.SetMotionType(joltId, JPH::EMotionType::Static,
                                    JPH::EActivation::DontActivate);
    }
    else
    {
        // Slow motion: time runs timeScale times slower for this body, so its
        // speed and damping scale by timeScale and its gravity by timeScale
        // squared (damping takes a share of the speed each second).
        // Contacts then act on the slowed motion as usual.
        state.slowsMotion = true;
        state.gravityFactor = bodyInterface.GetGravityFactor(joltId);
        bodyInterface.SetLinearVelocity(joltId, linVel * timeScale);
        bodyInterface.SetAngularVelocity(joltId, angVel * timeScale);
        bodyInterface.SetGravityFactor(joltId, state.gravityFactor * timeScale * timeScale);
        withMovingBody(*m_physicsWorld, joltId, [&](JPH::Body& body)
        {
            // Jolt puts a body to sleep when it hardly moves for half a
            // second. In slow time that is any body at the top of its arc,
            // and it would hang there.
            state.allowSleeping = body.GetAllowSleeping();
            body.SetAllowSleeping(false);
            JPH::MotionProperties& motion = *body.GetMotionProperties();
            state.linearDamping = motion.GetLinearDamping();
            state.angularDamping = motion.GetAngularDamping();
            motion.SetLinearDamping(state.linearDamping * timeScale);
            motion.SetAngularDamping(state.angularDamping * timeScale);
        });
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

    if (m_physicsWorld && m_physicsWorld->isInitialized())
    {
        JPH::BodyInterface& bodyInterface = m_physicsWorld->getBodyInterface();
        JPH::BodyID joltId(bodyId);

        if (bodyInterface.IsAdded(joltId))
        {
            const StasisState& state = it->second;

            if (state.madeStatic)
            {
                // A motion type set by something else meanwhile stays, and
                // the body is then no longer ours to move.
                if (bodyInterface.GetMotionType(joltId) == JPH::EMotionType::Static)
                {
                    bodyInterface.SetMotionType(joltId, JPH::EMotionType::Dynamic,
                                                JPH::EActivation::Activate);
                    bodyInterface.SetLinearAndAngularVelocity(
                        joltId,
                        JPH::Vec3(state.linearVelocity.x,
                                  state.linearVelocity.y,
                                  state.linearVelocity.z),
                        JPH::Vec3(state.angularVelocity.x,
                                  state.angularVelocity.y,
                                  state.angularVelocity.z));
                }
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
                // Put the gravity factor and damping back only where they are
                // still what stasis set; something that changed one meanwhile
                // keeps its own.
                if (bodyInterface.GetGravityFactor(joltId)
                    == state.gravityFactor * state.timeScale * state.timeScale)
                {
                    bodyInterface.SetGravityFactor(joltId, state.gravityFactor);
                }
                withMovingBody(*m_physicsWorld, joltId, [&](JPH::Body& body)
                {
                    body.SetAllowSleeping(state.allowSleeping);
                    JPH::MotionProperties& motion = *body.GetMotionProperties();
                    if (motion.GetLinearDamping() == state.linearDamping * state.timeScale)
                    {
                        motion.SetLinearDamping(state.linearDamping);
                    }
                    if (motion.GetAngularDamping() == state.angularDamping * state.timeScale)
                    {
                        motion.SetAngularDamping(state.angularDamping);
                    }
                });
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
    if (m_stasisMap.empty() || !m_physicsWorld || !m_physicsWorld->isInitialized())
    {
        return;
    }

    JPH::BodyInterface& bodyInterface = m_physicsWorld->getBodyInterface();

    // Collect expired body IDs to avoid iterator invalidation during release
    std::vector<uint32_t> expired;

    for (auto it = m_stasisMap.begin(); it != m_stasisMap.end();)
    {
        const uint32_t bodyId = it->first;
        const JPH::BodyID joltId(bodyId);
        if (!bodyInterface.IsAdded(joltId))
        {
            it = m_stasisMap.erase(it);  // destroyed during stasis
            continue;
        }
        StasisState& state = it->second;
        ++it;

        // Only the time runs on here: what holds or slows a body was set
        // when its stasis began.
        if (state.duration > 0.0f)
        {
            state.elapsed += deltaTime;
            if (state.elapsed >= state.duration)
            {
                expired.push_back(bodyId);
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
