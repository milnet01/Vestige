// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file nav_crowd.h
/// @brief People who walk to places over a navmesh and step round each other.
#pragma once

#include "navigation/nav_mesh_query.h"

#include <glm/glm.hpp>

#include <cstddef>
#include <memory>
#include <optional>
#include <vector>

class dtCrowd;
struct dtCrowdAgent;

namespace Vestige
{

/// @brief What a walker is doing.
enum class NavWalkState
{
    STANDING,  ///< It has no goal, or waits for its turn to have the way looked up.
    WALKING,   ///< On its way.
    ARRIVED,   ///< At its goal, or as near as the people round it let it come.
    NO_WAY,    ///< No way leads to its goal, or it is not on the navmesh. It stands still.
    TOO_FAR,   ///< The search gave up before it knew of a way. It stands still.
};

/// @brief How large a walker is and how it moves.
struct NavWalkerBody
{
    /// What a walker can have; NavCrowd takes the nearest to what it is given.
    static constexpr float MIN_RADIUS = 0.05f;
    static constexpr float MAX_RADIUS = 0.5f;
    static constexpr float MIN_HEIGHT = 0.1f;
    static constexpr float MAX_HEIGHT = 10.0f;
    static constexpr float MAX_SPEED = 20.0f;
    static constexpr float MAX_ACCELERATION = 100.0f;

    float radius = 0.25f;          ///< Metres; two of these fit a doorway side by side.
    float height = 1.8f;           ///< Metres.
    float maxSpeed = 1.4f;         ///< m/s.
    float maxAcceleration = 8.0f;  ///< m/s^2.

    /// @brief This body within the limits above. A value that is not a number
    ///        becomes the least.
    NavWalkerBody withinLimits() const;
};

/// @brief Moves points with a radius over a navmesh. Knows nothing of scenes,
///        entities or animation.
///
/// Wraps Detour's own crowd, which leads each walker along its path, tries out
/// velocities each step and takes the one that meets nobody soon, and pushes
/// apart those who touch all the same. This class adds what a caller needs and
/// Detour leaves out: whether a walker has arrived, a refusal where no way leads
/// to the goal, and obstacles that move by themselves.
class NavCrowd
{
public:
    static constexpr int NONE = -1;

    NavCrowd();
    ~NavCrowd();
    NavCrowd(const NavCrowd&) = delete;
    NavCrowd& operator=(const NavCrowd&) = delete;

    /// @brief Starts an empty crowd. Anything in the one before is gone.
    /// @param navMesh Must stay until shutdown() or the next initialize().
    /// @param capacity The most walkers and obstacles together.
    /// @return False, and not ready, without a navmesh.
    bool initialize(dtNavMesh* navMesh, int capacity);

    void shutdown();

    bool isReady() const { return m_crowd != nullptr; }

    /// @brief Adds a walker, on the navmesh near @a position. Away from the
    ///        navmesh it stands still until place() brings it there.
    /// @return Its id, or NONE when the crowd is full or not ready.
    int addWalker(const glm::vec3& position, const NavWalkerBody& body);

    /// @brief Adds something the walkers step round and never move, such as the
    ///        player. It needs no navmesh under it.
    /// @return Its id, or NONE when the crowd is full or not ready.
    int addObstacle(const glm::vec3& position, float radius, float height);

    /// @brief Takes a walker or an obstacle away. Its id may be given out again.
    void remove(int id);

    void setBody(int walker, const NavWalkerBody& body);

    /// @brief Sends a walker to a place. It stands until an update() has looked up
    ///        the way: each does that for a few walkers only, in turn, so that many
    ///        sent out at once do not hold up a frame. getState() then says whether
    ///        it walks, or why not (NO_WAY, TOO_FAR).
    void walkTo(int walker, const glm::vec3& goal);

    /// @brief Makes a walker stand where it is. People can still nudge it aside.
    void stop(int walker);

    /// @brief Tells where a walker really is, for one that something else moves
    ///        or holds back. Its goal stays.
    void place(int walker, const glm::vec3& position);

    /// @brief Tells whether something else keeps a walker from taking its steps,
    ///        such as a fall. It still has its goal, but does not count as held up
    ///        by people: it neither makes do with where it is nor pushes.
    void setHeld(int walker, bool isHeld);

    void moveObstacle(int obstacle, const glm::vec3& position, const glm::vec3& velocity);

    /// @brief Moves everybody on. A long step is split; past MAX_SECONDS the
    ///        rest is dropped.
    void update(float deltaTime);

    /// @brief How many steps an update of up to MAX_SECONDS is split into.
    /// @param isCrush Somebody is pushing: shorter steps, but never more of them
    ///        than the longest update takes, or a slow frame would make the next
    ///        one slower still.
    static int stepsFor(float seconds, bool isCrush);

    static constexpr float MAX_SECONDS = 0.25f;  ///< The most one update moves on, after a hitch.
    static constexpr int WAYS_PER_UPDATE = 4;    ///< The most ways one update looks up.

    glm::vec3 getPosition(int id) const;
    glm::vec3 getVelocity(int id) const;
    NavWalkState getState(int walker) const;

private:
    struct Deleter
    {
        void operator()(dtCrowd* crowd) const;
    };

    struct Walker
    {
        NavWalkerBody body;
        NavWalkState state = NavWalkState::STANDING;
        std::optional<glm::vec3> goal;
        bool needsWay = false;       ///< The way to its goal is still to be looked up.
        bool isOnStage = false;      ///< It walks the first part of a way too long for one search.
        bool isHeld = false;         ///< Something else keeps it from taking its steps.
        glm::vec3 passed{0.0f};      ///< Where it last got on.
        float heldUpSeconds = 0.0f;  ///< How long it has not got on from there.
        bool isPushing = false;      ///< Held up for long, it squeezes past people.
    };

    dtCrowdAgent* agentOf(int id) const;
    int add(const glm::vec3& position, const NavWalkerBody& body, unsigned char updateFlags);
    /// Puts an agent on the navmesh at @a position, or marks it as off it.
    void settle(dtCrowdAgent& agent, const glm::vec3& position);
    /// Looks up the way for the next few walkers that need one.
    void findWays();
    void findWay(int id);
    /// Sends an agent along a way that was found.
    /// @return False when Detour does not take the end of it.
    bool setOut(int id, const PathResult& way);
    void step(float deltaTime);
    void noteProgress(int id, float deltaTime);
    /// Ends a walk: the walker stands, and gives way to others again.
    void halt(int id, NavWalkState state);
    /// Whether somebody close to an agent is pushing: two who push each other can
    /// both be stuck, so one at a time does.
    bool isPushedByNeighbour(const dtCrowdAgent& agent) const;
    /// Sets whether a walker squeezes past people or keeps out of their way.
    void setPushing(int id, bool isPushing);
    /// Tells Detour of a walker's body, and of how it now goes about.
    void applyBody(int id);

    std::unique_ptr<dtCrowd, Deleter> m_crowd;
    NavMeshQuery m_ways;            ///< Says whether a way leads to a goal.
    std::vector<Walker> m_walkers;  ///< By id; an obstacle's is unused.
    std::size_t m_nextToServe = 0;  ///< Whose turn it is to have a way looked up.
    bool m_hasToldOfTooFar = false; ///< One line in the log for each crowd is enough.
};

} // namespace Vestige
