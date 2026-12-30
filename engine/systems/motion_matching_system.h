// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file motion_matching_system.h
/// @brief Walks animated characters about with matched animation.
#pragma once

#include "animation/motion_database_cache.h"
#include "core/i_system.h"
#include "core/scene_playback_gate.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <string>

namespace Vestige
{

class Entity;
class JobSystem;
class MotionMatchingComponent;
class PhysicsWorld;
class SceneManager;
class StaticColliderBodies;

/// @brief Drives MotionMatchingComponent, only while the scene plays.
///
/// Characters of one model share one motion database, built on a worker; until
/// it is ready they go on with their own clip. A character keeps its height
/// above the ground under it, up and down slopes and steps. It does not steer
/// round anything, and walks through walls, unless CrowdSystem leads it. Nor does it fall: past an edge with
/// no ground within reach below, it walks on through the air at the same height.
///
/// Who has the animator: motion matching goes before an AnimationStateMachine.
/// A Ragdoll goes before motion matching: while the character is limp or getting
/// up it does not walk, and then it goes on from where it is. IK bends the
/// matched pose. An animator that is paused or switched off pauses the walk.
///
/// It runs after the scene update, which made this frame's poses, and picks the
/// clips and places for the next one.
class MotionMatchingSystem : public ISystem
{
public:
    // -- ISystem interface --
    const std::string& getSystemName() const override { return m_name; }
    bool initialize(Engine& engine) override;
    void shutdown() override;
    void update(float deltaTime) override;

    /// @brief Makes a character walk, or stand with a speed of 0. See
    ///        MotionMatchingComponent::walk().
    /// @return False when the entity has no Motion Matching component.
    bool walk(std::uint32_t entityId, const glm::vec2& worldDirection, float speed);

    /// @brief Sends a character back to its saved route.
    /// @return False when the entity has no Motion Matching component.
    bool followRoute(std::uint32_t entityId);

private:
    MotionMatchingComponent* findCharacter(std::uint32_t entityId) const;
    void step(Entity& entity, MotionMatchingComponent& character, float deltaTime);
    /// Notes how high the entity's origin is above the ground, the first time
    /// there is any.
    void keepStandingHeight(const Entity& entity, MotionMatchingComponent& character,
                            const glm::vec3& position) const;

    static inline const std::string m_name = "MotionMatching";

    SceneManager* m_scenes = nullptr;
    PhysicsWorld* m_physics = nullptr;
    StaticColliderBodies* m_staticBoxes = nullptr;
    JobSystem* m_jobs = nullptr;
    ScenePlaybackGate m_playbackGate;
    MotionDatabaseCache m_databases;
};

} // namespace Vestige
