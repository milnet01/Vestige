// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file crowd_system.cpp
/// @brief CrowdSystem implementation.
#include "systems/crowd_system.h"

#include "animation/motion_matching_component.h"
#include "core/engine.h"
#include "core/first_person_controller.h"
#include "core/logger.h"
#include "navigation/nav_agent_component.h"
#include "physics/physics_character_controller.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"
#include "systems/character_system.h"
#include "systems/navigation_system.h"

#include <algorithm>
#include <string>

namespace Vestige
{

namespace
{

constexpr float PLAYER_RADIUS = 0.3f;  ///< Metres.
constexpr float PLAYER_HEIGHT = 1.8f;

/// How long a character that did not set out, as no way leads there or it is there
/// already, stands before it tries its next place (s).
constexpr float LEAST_REST = 1.0f;

/// The most a character goes in one frame, as a share of its top speed: a push
/// adds to its own step, but must not make it jump.
constexpr float FASTEST_PUSH = 2.0f;

} // namespace

bool CrowdSystem::initialize(Engine& engine)
{
    m_scenes = &engine.getSceneManager();
    m_navigation = engine.getSystemRegistry().getSystem<NavigationSystem>();
    m_characterSystem = engine.getSystemRegistry().getSystem<CharacterSystem>();
    m_playbackGate.attach(engine.getEventBus(), [this](bool) { clear(); });
    return true;
}

void CrowdSystem::shutdown()
{
    m_playbackGate.detach();
    clear();
    m_scenes = nullptr;
    m_navigation = nullptr;
    m_characterSystem = nullptr;
    m_controller = nullptr;
}

void CrowdSystem::clear()
{
    m_crowd.shutdown();
    m_members.clear();
    m_playerObstacle = NavCrowd::NONE;
    m_hasToldOfTooMany = false;
}

bool CrowdSystem::followNavMesh()
{
    NavMeshBuilder& builder = m_navigation->getBuilder();
    if (!builder.hasMesh())
    {
        clear();
        return false;
    }
    if (!m_crowd.isReady() || m_navMeshRevision != builder.getRevision())
    {
        clear();
        m_navMeshRevision = builder.getRevision();
        return m_crowd.initialize(builder.getNavMesh(), MAX_WALKERS + 1);  // and the player
    }
    return true;
}

void CrowdSystem::update(float deltaTime)
{
    if (!m_navigation || !m_playbackGate.playing() || deltaTime <= 0.0f)
    {
        return;
    }
    if (NavAgentComponent::liveCount() == 0)
    {
        if (m_crowd.isReady())
        {
            clear();  // or the last of them would still stand in it
        }
        return;
    }
    Scene* scene = m_scenes->getActiveScene();
    if (!scene)
    {
        return;
    }
    const bool hasNavMesh = followNavMesh();
    ++m_frame;
    m_steps.clear();
    // One pointer is all a std::function holds without allocating.
    struct Gathering
    {
        CrowdSystem& system;
        float deltaTime;
        bool hasNavMesh;
    };
    Gathering gathering{*this, deltaTime, hasNavMesh};
    scene->forEachEntity([&gathering](Entity& entity)
    {
        auto* agent = entity.getComponent<NavAgentComponent>();
        if (!agent || !agent->isEnabled() || !entity.isActiveInScene())
        {
            return;
        }
        if (gathering.hasNavMesh)
        {
            gathering.system.join(entity, *agent, gathering.deltaTime);
        }
        else
        {
            agent->state = agent->getGoal() ? NavWalkState::NO_WAY : NavWalkState::STANDING;
            if (auto* character = entity.getComponent<MotionMatchingComponent>())
            {
                character->carry(glm::vec2(0.0f));
            }
        }
    });
    if (!hasNavMesh)
    {
        return;
    }
    dropTheMissing();
    placePlayer();
    m_crowd.update(deltaTime);

    for (const Step& step : m_steps)
    {
        step.agent->state = m_crowd.getState(step.walker);
        const glm::vec3 next = m_crowd.getPosition(step.walker);
        glm::vec2 travel(next.x - step.position.x, next.z - step.position.z);
        const float length = glm::length(travel);
        const float most = FASTEST_PUSH * step.maxSpeed * deltaTime;
        if (length > most)
        {
            travel *= most / length;
        }
        step.character->carry(travel);
    }
}

void CrowdSystem::join(Entity& entity, NavAgentComponent& agent, float deltaTime)
{
    auto* character = entity.getComponent<MotionMatchingComponent>();
    if (!character || !character->isEnabled())
    {
        return;  // nothing would move it
    }
    const glm::vec3 position = entity.getWorldPosition();
    const NavWalkerBody body =
        NavWalkerBody{agent.radius, agent.height, agent.maxSpeed, agent.maxAcceleration}
            .withinLimits();
    const bool isNew = m_members.count(entity.getId()) == 0;
    if (isNew && !hasRoomForAnother())
    {
        agent.state = NavWalkState::STANDING;
        character->carry(glm::vec2(0.0f));
        return;
    }
    Member& member = m_members[entity.getId()];
    member.seenInFrame = m_frame;
    if (isNew)
    {
        member.walker = m_crowd.addWalker(position, body);
    }
    else
    {
        m_crowd.setBody(member.walker, body);
    }
    m_crowd.place(member.walker, position);
    m_crowd.setHeld(member.walker, character->isStepWaiting());
    giveGoal(agent, member, deltaTime);
    m_steps.push_back({&agent, character, position, member.walker, body.maxSpeed});
}

bool CrowdSystem::hasRoomForAnother()
{
    if (m_members.size() < static_cast<std::size_t>(MAX_WALKERS))
    {
        return true;
    }
    if (!m_hasToldOfTooMany)
    {
        m_hasToldOfTooMany = true;
        Logger::warning("[CrowdSystem] More than " + std::to_string(MAX_WALKERS)
                        + " characters have a Nav Agent. Those past that stand still");
    }
    return false;
}

void CrowdSystem::giveGoal(NavAgentComponent& agent, Member& member, float deltaTime)
{
    const NavWalkState state = m_crowd.getState(member.walker);
    const bool isNewGoal = member.goalRevision != agent.getGoalRevision();
    if (state == NavWalkState::WALKING)
    {
        member.restSeconds = agent.restSeconds;
    }
    // Standing with a goal it waits for its way to be looked up.
    else if (!isNewGoal && !agent.rounds.empty()
             && !(state == NavWalkState::STANDING && agent.getGoal()))
    {
        member.restSeconds -= deltaTime;
        if (member.restSeconds <= 0.0f)
        {
            agent.walkTo(agent.rounds[member.nextRound % agent.rounds.size()]);
            member.nextRound = (member.nextRound + 1) % agent.rounds.size();
        }
    }
    if (member.goalRevision == agent.getGoalRevision())
    {
        return;
    }
    member.goalRevision = agent.getGoalRevision();
    if (!agent.getGoal())
    {
        m_crowd.stop(member.walker);
    }
    else
    {
        m_crowd.walkTo(member.walker, *agent.getGoal());
        member.restSeconds = std::max(agent.restSeconds, LEAST_REST);
    }
}

void CrowdSystem::dropTheMissing()
{
    for (auto it = m_members.begin(); it != m_members.end();)
    {
        if (it->second.seenInFrame == m_frame)
        {
            ++it;
            continue;
        }
        m_crowd.remove(it->second.walker);
        it = m_members.erase(it);
    }
}

void CrowdSystem::placePlayer()
{
    const std::optional<Player> player = findPlayer();
    if (!player)
    {
        m_crowd.remove(m_playerObstacle);
        m_playerObstacle = NavCrowd::NONE;
        return;
    }
    if (m_playerObstacle == NavCrowd::NONE)
    {
        m_playerObstacle = m_crowd.addObstacle(player->feet, PLAYER_RADIUS, PLAYER_HEIGHT);
    }
    m_crowd.moveObstacle(m_playerObstacle, player->feet, player->velocity);
}

std::optional<CrowdSystem::Player> CrowdSystem::findPlayer() const
{
    if (m_controller)
    {
        if (!m_controller->isEnabled())
        {
            return std::nullopt;  // a camera path or a test has the view
        }
        return Player{m_controller->getFeetPosition(), m_controller->getLinearVelocity()};
    }
    if (!m_characterSystem || !m_characterSystem->getPhysicsCharController().isInitialized())
    {
        return std::nullopt;
    }
    const PhysicsCharacterController& walker = m_characterSystem->getPhysicsCharController();
    return Player{walker.getPosition(), walker.getLinearVelocity()};
}

} // namespace Vestige
