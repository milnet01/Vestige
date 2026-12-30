// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file crowd_system.h
/// @brief Walks characters with a NavAgentComponent to their goals.
#pragma once

#include "core/i_system.h"
#include "core/scene_playback_gate.h"
#include "navigation/nav_crowd.h"

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace Vestige
{

class CharacterSystem;
class Engine;
class Entity;
class FirstPersonController;
class MotionMatchingComponent;
class NavAgentComponent;
class NavigationSystem;
class SceneManager;

/// @brief Joins the navmesh to the animated characters, only while the scene
///        plays.
///
/// Each frame it tells a NavCrowd where every character stands, lets it work out
/// the next step, and hands that step to the character's
/// MotionMatchingComponent, which moves the entity and picks the clips. So this
/// runs before MotionMatchingSystem. The player is an obstacle they step round.
///
/// Without a navmesh, or without a way to its goal, a character stands still.
class CrowdSystem : public ISystem
{
public:
    /// The most characters it walks; those past it stand still.
    static constexpr int MAX_WALKERS = 256;

    // -- ISystem interface --
    const std::string& getSystemName() const override { return m_name; }
    bool initialize(Engine& engine) override;
    void shutdown() override;
    void update(float deltaTime) override;

    /// @brief The controller that moves the player: the default one, or null for
    ///        CharacterSystem's physics character. Not owned; must stay valid
    ///        until replaced or shutdown().
    void setPlayerController(const FirstPersonController* controller) { m_controller = controller; }

private:
    /// A character in the crowd.
    struct Member
    {
        int walker = NavCrowd::NONE;
        std::uint32_t goalRevision = 0;  ///< Of the goal the crowd was given last.
        std::size_t nextRound = 0;
        float restSeconds = 0.0f;        ///< Left before it sets out again.
        std::uint64_t seenInFrame = 0;
    };

    /// A character that walks this frame.
    struct Step
    {
        NavAgentComponent* agent = nullptr;
        MotionMatchingComponent* character = nullptr;
        glm::vec3 position{0.0f};
        int walker = NavCrowd::NONE;
        float maxSpeed = 0.0f;  ///< Within the limits of a walker, unlike the agent's.
    };

    struct Player
    {
        glm::vec3 feet{0.0f};
        glm::vec3 velocity{0.0f};
    };

    /// Starts the crowd anew when the navmesh has changed.
    /// @return False when there is no navmesh.
    bool followNavMesh();
    void join(Entity& entity, NavAgentComponent& agent, float deltaTime);
    /// Whether the crowd takes one more character. One place in it is the player's.
    bool hasRoomForAnother();
    void giveGoal(NavAgentComponent& agent, Member& member, float deltaTime);
    void dropTheMissing();
    void placePlayer();
    std::optional<Player> findPlayer() const;
    void clear();

    static inline const std::string m_name = "Crowd";

    SceneManager* m_scenes = nullptr;
    NavigationSystem* m_navigation = nullptr;
    const CharacterSystem* m_characterSystem = nullptr;
    const FirstPersonController* m_controller = nullptr;
    ScenePlaybackGate m_playbackGate;

    NavCrowd m_crowd;
    std::uint64_t m_navMeshRevision = 0;
    std::unordered_map<std::uint32_t, Member> m_members;  ///< By entity id.
    std::vector<Step> m_steps;  ///< Of this frame; kept for its memory.
    std::uint64_t m_frame = 0;
    int m_playerObstacle = NavCrowd::NONE;
    bool m_hasToldOfTooMany = false;  ///< One line in the log for each crowd is enough.
};

} // namespace Vestige
