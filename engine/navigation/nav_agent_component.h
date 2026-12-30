// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file nav_agent_component.h
/// @brief Entity component that sends an animated character to places.
#pragma once

#include "navigation/nav_crowd.h"
#include "scene/component.h"

#include <glm/glm.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

namespace Vestige
{

/// @brief Walks a character to places over the navmesh, round other people and
///        the player.
///
/// Data only: CrowdSystem reads it while the scene plays. It belongs beside a
/// MotionMatchingComponent, which moves the character and animates its steps;
/// without one nothing moves. The path keeps clear of walls by the agent radius
/// the navmesh was baked for, not by this one. Scenes keep its size, its speed
/// and its rounds, not where walkTo() sent it.
class NavAgentComponent : public Component
{
public:
    NavAgentComponent();
    ~NavAgentComponent() override;

    /// What a scene file and the Inspector accept; for the rest see NavWalkerBody.
    static constexpr std::size_t MAX_ROUNDS = 256;
    static constexpr float MAX_COORDINATE = 100000.0f;  ///< Of a place, in metres.
    static constexpr float MAX_REST = 3600.0f;          ///< Seconds.

    /// @brief Agent collision radius (meters).
    float radius = 0.4f;

    /// @brief Agent height (meters).
    float height = 1.8f;

    /// @brief Maximum movement speed (meters/second).
    float maxSpeed = 3.5f;

    /// @brief Maximum acceleration (meters/second^2).
    float maxAcceleration = 8.0f;

    /// @brief Places in the world it goes to by itself, one after another, for
    ///        ever. One that no way leads to is left out.
    std::vector<glm::vec3> rounds;

    /// @brief How long it stands at each of them (seconds).
    float restSeconds = 0.0f;

    /// @brief What it is doing. CrowdSystem writes it.
    NavWalkState state = NavWalkState::STANDING;

    /// @brief Sends it to a place in the world. Rounds go on from there.
    void walkTo(const glm::vec3& goal);

    /// @brief Makes it stand. Rounds go on after their rest.
    void stop();

    /// @brief Where it was sent last; nothing before that and after stop().
    const std::optional<glm::vec3>& getGoal() const { return m_goal; }

    /// @brief Changes with every walkTo() and stop(), to a number no other call
    ///        gets, on this component or another. 0 before the first.
    std::uint32_t getGoalRevision() const { return m_goalRevision; }

    /// @brief Creates a deep copy of this component, without its goal.
    std::unique_ptr<Component> clone() const override;

    /// @brief How many of these components exist, in any scene.
    static int liveCount() { return s_liveCount.load(std::memory_order_relaxed); }

private:
    std::optional<glm::vec3> m_goal;
    std::uint32_t m_goalRevision = 0;

    static std::atomic<int> s_liveCount;
    static std::atomic<std::uint32_t> s_lastRevision;
};

} // namespace Vestige
