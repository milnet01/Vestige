// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file nav_crowd.cpp
/// @brief NavCrowd implementation, over Detour's dtCrowd.
#include "navigation/nav_crowd.h"

#include "core/logger.h"

#include <DetourCommon.h>
#include <DetourCrowd.h>
#include <DetourNavMeshQuery.h>

#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace Vestige
{

namespace
{

// How people walk. TODO: revisit via Formula Workbench
constexpr float LARGEST_RADIUS = 0.5f;     ///< Sizes Detour's grid, and how far off the navmesh it looks.
constexpr float ARRIVED_DISTANCE = 0.2f;   ///< This near the goal it has arrived (m).
constexpr float NEAR_GOAL = 1.5f;          ///< Held up this near, it makes do with where it is (m).
constexpr float HELD_UP_SPEED = 0.2f;      ///< The share of its top speed below which it is held up.
constexpr float HELD_UP_SECONDS = 1.5f;
constexpr float MAX_STEP = 0.05f;          ///< Longer steps let two walkers jump past each other (s).
constexpr float MAX_SECONDS = 0.25f;       ///< The most one update moves on, after a hitch.
constexpr float PLACED_APART = 0.3f;       ///< Further than this from its own idea of where it is, a
                                           ///< walker was put elsewhere, not held back (m).
constexpr float OTHER_FLOOR = 1.0f;        ///< The same, up or down (m).

constexpr unsigned char WALKER_FLAGS = DT_CROWD_ANTICIPATE_TURNS | DT_CROWD_OBSTACLE_AVOIDANCE
                                     | DT_CROWD_OPTIMIZE_VIS | DT_CROWD_OPTIMIZE_TOPO;

glm::vec3 toVec3(const float* v)
{
    return glm::vec3(v[0], v[1], v[2]);
}

float distanceOnGround(const glm::vec3& a, const glm::vec3& b)
{
    return glm::length(glm::vec2(a.x - b.x, a.z - b.z));
}

dtCrowdAgentParams paramsFor(const NavWalkerBody& body, unsigned char updateFlags)
{
    dtCrowdAgentParams params{};
    params.radius = std::clamp(body.radius, 0.05f, LARGEST_RADIUS);
    params.height = std::max(body.height, 0.1f);
    params.maxAcceleration = std::max(body.maxAcceleration, 0.0f);
    params.maxSpeed = std::max(body.maxSpeed, 0.0f);
    // The two ranges Detour's own demo uses.
    params.collisionQueryRange = params.radius * 12.0f;
    params.pathOptimizationRange = params.radius * 30.0f;
    params.updateFlags = updateFlags;
    return params;
}

} // namespace

void NavCrowd::Deleter::operator()(dtCrowd* crowd) const
{
    dtFreeCrowd(crowd);
}

NavCrowd::NavCrowd() = default;
NavCrowd::~NavCrowd() = default;

bool NavCrowd::initialize(dtNavMesh* navMesh, int capacity)
{
    shutdown();
    if (!navMesh || capacity < 1)
    {
        return false;
    }
    std::unique_ptr<dtCrowd, Deleter> crowd(dtAllocCrowd());
    if (!crowd || !crowd->init(capacity, LARGEST_RADIUS, navMesh) || !m_ways.initialize(navMesh))
    {
        Logger::error("[NavCrowd] Could not start a crowd");
        m_ways.shutdown();
        return false;
    }
    m_crowd = std::move(crowd);
    m_walkers.assign(static_cast<std::size_t>(capacity), Walker{});
    return true;
}

void NavCrowd::shutdown()
{
    m_crowd.reset();
    m_ways.shutdown();
    m_walkers.clear();
}

dtCrowdAgent* NavCrowd::agentOf(int id) const
{
    dtCrowdAgent* agent = m_crowd ? m_crowd->getEditableAgent(id) : nullptr;
    return agent && agent->active ? agent : nullptr;
}

int NavCrowd::add(const glm::vec3& position, const NavWalkerBody& body, unsigned char updateFlags)
{
    if (!m_crowd)
    {
        return NONE;
    }
    const dtCrowdAgentParams params = paramsFor(body, updateFlags);
    const int id = m_crowd->addAgent(glm::value_ptr(position), &params);
    if (id < 0)
    {
        return NONE;
    }
    m_walkers[static_cast<std::size_t>(id)] = Walker{};
    return id;
}

int NavCrowd::addWalker(const glm::vec3& position, const NavWalkerBody& body)
{
    return add(position, body, WALKER_FLAGS);
}

int NavCrowd::addObstacle(const glm::vec3& position, float radius, float height)
{
    NavWalkerBody body;
    body.radius = radius;
    body.height = height;
    const int id = add(position, body, 0);
    if (id != NONE)
    {
        moveObstacle(id, position, glm::vec3(0.0f));
    }
    return id;
}

void NavCrowd::remove(int id)
{
    if (agentOf(id))
    {
        m_crowd->removeAgent(id);
    }
}

void NavCrowd::setBody(int walker, const NavWalkerBody& body)
{
    if (agentOf(walker))
    {
        const dtCrowdAgentParams params = paramsFor(body, WALKER_FLAGS);
        m_crowd->updateAgentParameters(walker, &params);
    }
}

bool NavCrowd::walkTo(int id, const glm::vec3& goal)
{
    dtCrowdAgent* agent = agentOf(id);
    if (!agent)
    {
        return false;
    }
    Walker& walker = m_walkers[static_cast<std::size_t>(id)];
    walker.goal = goal;
    walker.heldUpSeconds = 0.0f;
    walker.state = NavWalkState::NO_WAY;
    m_crowd->resetMoveTarget(id);
    if (agent->state != DT_CROWDAGENT_STATE_WALKING)
    {
        return false;
    }
    // Left to itself Detour goes to the nearest place it can reach and never says so.
    const PathResult way = m_ways.findPathWithStatus(toVec3(agent->npos), goal);
    if (way.waypoints.empty() || way.partial)
    {
        return false;
    }
    dtPolyRef ground = 0;
    float nearest[3] = {goal.x, goal.y, goal.z};
    m_crowd->getNavMeshQuery()->findNearestPoly(glm::value_ptr(way.waypoints.back()),
                                                m_crowd->getQueryHalfExtents(),
                                                m_crowd->getFilter(0), &ground, nearest);
    if (!m_crowd->requestMoveTarget(id, ground, nearest))
    {
        return false;
    }
    walker.state = NavWalkState::WALKING;
    return true;
}

void NavCrowd::stop(int id)
{
    if (agentOf(id))
    {
        m_crowd->resetMoveTarget(id);
        m_walkers[static_cast<std::size_t>(id)] = Walker{};
    }
}

void NavCrowd::settle(dtCrowdAgent& agent, const glm::vec3& position)
{
    dtPolyRef ground = 0;
    glm::vec3 nearest = position;
    m_crowd->getNavMeshQuery()->findNearestPoly(glm::value_ptr(position),
                                                m_crowd->getQueryHalfExtents(),
                                                m_crowd->getFilter(0), &ground,
                                                glm::value_ptr(nearest));
    agent.corridor.reset(ground, glm::value_ptr(nearest));
    agent.boundary.reset();
    agent.partial = false;
    dtVcopy(agent.npos, glm::value_ptr(nearest));
    dtVset(agent.vel, 0.0f, 0.0f, 0.0f);
    agent.state = ground ? DT_CROWDAGENT_STATE_WALKING : DT_CROWDAGENT_STATE_INVALID;
}

void NavCrowd::place(int id, const glm::vec3& position)
{
    dtCrowdAgent* agent = agentOf(id);
    if (!agent)
    {
        return;
    }
    const auto isElsewhere = [&]()
    {
        const glm::vec3 believed = toVec3(agent->npos);
        return distanceOnGround(believed, position) > PLACED_APART
            || std::abs(believed.y - position.y) > OTHER_FLOOR;
    };
    if (agent->state == DT_CROWDAGENT_STATE_WALKING && !isElsewhere())
    {
        if (distanceOnGround(toVec3(agent->npos), position) > 1.0e-3f)
        {
            // Detour asks for a query it could change, and does not change it.
            agent->corridor.movePosition(glm::value_ptr(position),
                                         const_cast<dtNavMeshQuery*>(m_crowd->getNavMeshQuery()),
                                         m_crowd->getFilter(0));
            dtVcopy(agent->npos, agent->corridor.getPos());
        }
        return;
    }
    const bool wasLost = agent->state != DT_CROWDAGENT_STATE_WALKING;
    settle(*agent, position);
    const Walker& walker = m_walkers[static_cast<std::size_t>(id)];
    const bool isLost = agent->state != DT_CROWDAGENT_STATE_WALKING;
    if (walker.goal && walker.state != NavWalkState::ARRIVED && !(wasLost && isLost))
    {
        walkTo(id, glm::vec3(*walker.goal));
    }
}

void NavCrowd::moveObstacle(int id, const glm::vec3& position, const glm::vec3& velocity)
{
    if (dtCrowdAgent* agent = agentOf(id))
    {
        // Detour steers and moves only agents that are on the navmesh; the others
        // see this one all the same.
        agent->state = DT_CROWDAGENT_STATE_INVALID;
        dtVcopy(agent->npos, glm::value_ptr(position));
        dtVcopy(agent->vel, glm::value_ptr(velocity));
        dtVcopy(agent->dvel, glm::value_ptr(velocity));
    }
}

void NavCrowd::update(float deltaTime)
{
    if (!m_crowd || !(deltaTime > 0.0f))
    {
        return;
    }
    const float seconds = std::min(deltaTime, MAX_SECONDS);
    const int steps = static_cast<int>(std::ceil(seconds / MAX_STEP));
    for (int i = 0; i < steps; ++i)
    {
        step(seconds / static_cast<float>(steps));
    }
}

void NavCrowd::step(float deltaTime)
{
    m_crowd->update(deltaTime, nullptr);
    for (int id = 0; id < m_crowd->getAgentCount(); ++id)
    {
        if (agentOf(id) && m_walkers[static_cast<std::size_t>(id)].state == NavWalkState::WALKING)
        {
            noteProgress(id, deltaTime);
        }
    }
}

void NavCrowd::noteProgress(int id, float deltaTime)
{
    const dtCrowdAgent& agent = *agentOf(id);
    Walker& walker = m_walkers[static_cast<std::size_t>(id)];
    const float distance = distanceOnGround(toVec3(agent.npos), toVec3(agent.targetPos));
    const bool isHeldUp = glm::length(toVec3(agent.vel)) < HELD_UP_SPEED * agent.params.maxSpeed;
    walker.heldUpSeconds = isHeldUp ? walker.heldUpSeconds + deltaTime : 0.0f;
    if (distance <= ARRIVED_DISTANCE
        || (distance <= NEAR_GOAL && walker.heldUpSeconds >= HELD_UP_SECONDS))
    {
        m_crowd->resetMoveTarget(id);
        walker.state = NavWalkState::ARRIVED;
    }
    else if (agent.targetState == DT_CROWDAGENT_TARGET_FAILED
             || agent.targetState == DT_CROWDAGENT_TARGET_NONE)
    {
        m_crowd->resetMoveTarget(id);
        walker.state = NavWalkState::NO_WAY;
    }
}

glm::vec3 NavCrowd::getPosition(int id) const
{
    const dtCrowdAgent* agent = agentOf(id);
    return agent ? toVec3(agent->npos) : glm::vec3(0.0f);
}

glm::vec3 NavCrowd::getVelocity(int id) const
{
    const dtCrowdAgent* agent = agentOf(id);
    return agent ? toVec3(agent->vel) : glm::vec3(0.0f);
}

NavWalkState NavCrowd::getState(int walker) const
{
    return agentOf(walker) ? m_walkers[static_cast<std::size_t>(walker)].state
                           : NavWalkState::STANDING;
}

} // namespace Vestige
