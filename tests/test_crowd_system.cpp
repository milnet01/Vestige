// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_crowd_system.cpp
/// @brief Animated characters that walk to their goals, run through an engine
///        (3D_E-1843).
#include "character_test_fixture.h"
#include "nav_ground_helpers.h"

#include "animation/motion_matching_component.h"
#include "core/first_person_controller.h"
#include "core/input_manager.h"
#include "navigation/nav_agent_component.h"
#include "renderer/camera.h"
#include "systems/crowd_system.h"
#include "systems/navigation_system.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <memory>

namespace Vestige::Test
{
namespace
{

class CrowdSystemTest : public CharacterTest
{
protected:
    CrowdSystem* m_people = nullptr;
    NavigationSystem* m_navigation = nullptr;

    // The people's system must be told of the engine before the one that moves
    // them runs, as in Engine::initialize.
    void registerFirstSystems() override
    {
        m_people = m_engine.getSystemRegistry().registerSystem<CrowdSystem>();
        m_navigation = m_engine.getSystemRegistry().registerSystem<NavigationSystem>();
    }

    void installGround(const NavMeshGeometry& geometry)
    {
        ASSERT_TRUE(m_navigation->getBuilder().install(buildNavMesh(geometry, streetConfig())));
    }

    /// Our biped, ready to walk.
    NavAgentComponent* addPerson(const glm::vec3& position)
    {
        Entity* figure = addBiped();
        if (!figure)
        {
            return nullptr;
        }
        figure->transform.position = position;
        auto* agent = figure->addComponent<NavAgentComponent>();
        agent->radius = NavWalkerBody{}.radius;
        agent->maxSpeed = NavWalkerBody{}.maxSpeed;
        const auto* walker = figure->addComponent<MotionMatchingComponent>();
        EXPECT_TRUE(framesUntil(2000, [&]() { return walker->isMatching(); }));
        return agent;
    }

    /// Where the last frame has put it. The world matrix follows in the next one.
    static glm::vec3 placeOf(const NavAgentComponent& agent)
    {
        return agent.getOwner()->transform.position;
    }

    static std::string clipOf(const NavAgentComponent& agent)
    {
        const auto& animator = *agent.getOwner()->getComponent<SkeletonAnimator>();
        return animator.getClip(animator.getActiveClipIndex())->getName();
    }
};

TEST_F(CrowdSystemTest, AFigureWalksThroughADoorwayToItsGoal_1843)
{
    installGround(groundWithDoorway(1.2f));
    NavAgentComponent* person = addPerson({-4.0f, 0.0f, -4.0f});
    ASSERT_NE(person, nullptr);
    const auto& walker = *person->getOwner()->getComponent<MotionMatchingComponent>();
    const glm::vec3 goal(4.0f, 0.0f, 4.0f);
    person->walkTo(goal);

    int walkingFrames = 0;
    int stepping = 0;
    float worstTurn = 1.0f;  // cosine between where it faces and where it goes
    float worstSlip = 0.0f;  // m/s between how fast its feet go and how fast it does
    glm::vec3 before = placeOf(*person);
    for (int i = 0; i < 1200 && person->state != NavWalkState::ARRIVED; ++i)
    {
        frame();
        const glm::vec3 at = placeOf(*person);
        const glm::vec3 moved = at - before;
        before = at;
        const float speed = glm::length(moved) / DT;
        if (speed < 1.2f)
        {
            continue;
        }
        ++walkingFrames;
        stepping += clipOf(*person) != "idle" ? 1 : 0;
        const glm::vec3 facing =
            glm::normalize(glm::vec3(person->getOwner()->getWorldMatrix()[2]));
        if (walkingFrames > 60)  // after the first turn, from +Z to its way
        {
            worstTurn = std::min(worstTurn, glm::dot(facing, moved / glm::length(moved)));
        }
        worstSlip = std::max(worstSlip, std::abs(walker.getGroundSpeed() - speed));
    }
    ASSERT_EQ(person->state, NavWalkState::ARRIVED);
    EXPECT_LT(glm::distance(placeOf(*person), goal), 0.35f);
    EXPECT_GT(walkingFrames, 300);
    EXPECT_GT(stepping, walkingFrames * 9 / 10) << "it glides";
    EXPECT_GT(worstTurn, 0.7f) << "it walks sideways";
    EXPECT_LT(worstSlip, 0.05f) << "its feet slide";

    frames(120);
    EXPECT_EQ(clipOf(*person), "idle");
    EXPECT_LT(glm::distance(placeOf(*person), goal), 0.35f);
}

TEST_F(CrowdSystemTest, TwoFiguresMeetAndPass_1843)
{
    installGround(openGround());
    NavAgentComponent* one = addPerson({-4.0f, 0.0f, 0.0f});
    NavAgentComponent* other = addPerson({4.0f, 0.0f, 0.0f});
    ASSERT_NE(other, nullptr);
    one->walkTo({4.0f, 0.0f, 0.0f});
    other->walkTo({-4.0f, 0.0f, 0.0f});
    float nearest = 100.0f;
    ASSERT_TRUE(framesUntil(1200, [&]()
    {
        nearest = std::min(nearest, glm::distance(placeOf(*one), placeOf(*other)));
        return one->state == NavWalkState::ARRIVED && other->state == NavWalkState::ARRIVED;
    }));
    EXPECT_GT(nearest, 2.0f * NavWalkerBody{}.radius - 0.05f);
}

TEST_F(CrowdSystemTest, ItStepsRoundThePlayer_1843)
{
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    const std::unique_ptr<GLFWwindow, decltype(&glfwDestroyWindow)> window(
        glfwCreateWindow(64, 64, "player", nullptr, nullptr), &glfwDestroyWindow);
    ASSERT_NE(window, nullptr);
    installGround(openGround());
    InputManager input(window.get(), m_engine.getEventBus());
    Camera camera(glm::vec3(0.0f, 1.7f, 0.0f));
    FirstPersonController player(camera, input);
    m_people->setPlayerController(&player);

    NavAgentComponent* person = addPerson({-4.0f, 0.0f, 0.0f});
    ASSERT_NE(person, nullptr);
    person->walkTo({4.0f, 0.0f, 0.0f});
    const auto nearestOnTheWay = [&]()
    {
        float nearest = 100.0f;
        EXPECT_TRUE(framesUntil(1200, [&]()
        {
            const glm::vec3 at = placeOf(*person);
            nearest = std::min(nearest, glm::length(glm::vec2(at.x, at.z)));
            return person->state == NavWalkState::ARRIVED;
        }));
        return nearest;
    };
    EXPECT_GT(nearestOnTheWay(), 0.45f) << "it walked through the player";

    // During a camera path nobody stands there.
    player.setEnabled(false);
    person->walkTo({-4.0f, 0.0f, 0.0f});
    frame();
    EXPECT_LT(nearestOnTheWay(), 0.1f);
    m_people->setPlayerController(nullptr);
}

TEST_F(CrowdSystemTest, WithoutANavMeshItStandsStill_1843)
{
    NavAgentComponent* person = addPerson({0.0f, 0.0f, 0.0f});
    ASSERT_NE(person, nullptr);
    person->walkTo({4.0f, 0.0f, 0.0f});
    frames(60);
    EXPECT_EQ(person->state, NavWalkState::NO_WAY);
    EXPECT_LT(glm::length(placeOf(*person)), 0.01f);

    // It sets out when there is one, and stops where it is when that goes.
    installGround(openGround());
    frames(90);
    EXPECT_EQ(person->state, NavWalkState::WALKING);
    EXPECT_GT(placeOf(*person).x, 0.5f);
    m_navigation->clearNavMesh();
    frames(5);
    const glm::vec3 stopped = placeOf(*person);
    frames(60);
    EXPECT_EQ(person->state, NavWalkState::NO_WAY);
    EXPECT_LT(glm::distance(placeOf(*person), stopped), 0.01f);
}

TEST_F(CrowdSystemTest, ItGoesTheRoundsAndRestsAtEachPlace_1843)
{
    installGround(openGround());
    NavAgentComponent* person = addPerson({0.0f, 0.0f, 0.0f});
    ASSERT_NE(person, nullptr);
    person->rounds = {{3.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 500.0f}, {0.0f, 0.0f, 3.0f}};
    person->restSeconds = 0.5f;
    for (int lap = 0; lap < 2; ++lap)
    {
        // The place no way leads to is left out.
        for (const glm::vec3 place : {person->rounds[0], person->rounds[2]})
        {
            ASSERT_TRUE(framesUntil(900, [&]()
            {
                return person->state == NavWalkState::ARRIVED
                    && glm::distance(placeOf(*person), place) < 0.35f;
            })) << "lap " << lap;
            frames(24);
            EXPECT_EQ(person->state, NavWalkState::ARRIVED) << "it did not rest";
        }
    }
}

TEST_F(CrowdSystemTest, PeopleCanGoAndPlayCanStopWhileTheyWalk_1843)
{
    installGround(openGround());
    NavAgentComponent* gone = addPerson({-3.0f, 0.0f, 0.0f});
    NavAgentComponent* stays = addPerson({3.0f, 0.0f, 0.0f});
    ASSERT_NE(stays, nullptr);
    gone->walkTo({3.0f, 0.0f, 0.0f});
    stays->walkTo({-3.0f, 0.0f, 0.0f});
    frames(60);
    ASSERT_TRUE(m_scene->removeEntity(gone->getOwner()->getId()));
    frames(30);
    const float reached = placeOf(*stays).x;
    EXPECT_LT(reached, 2.0f);

    setPlaying(false);
    frames(30);
    EXPECT_NEAR(placeOf(*stays).x, reached, 0.001f);
    setPlaying(true);
    ASSERT_TRUE(framesUntil(900, [&]() { return stays->state == NavWalkState::ARRIVED; }));
    EXPECT_NEAR(placeOf(*stays).x, -3.0f, 0.35f);
}

// Added by mistake, or to a model that cannot walk.
TEST_F(CrowdSystemTest, WithoutMotionMatchingNothingMovesIt_1843)
{
    installGround(openGround());
    Entity* crate = m_scene->createEntity("Crate");
    crate->addComponent<NavAgentComponent>()->walkTo({3.0f, 0.0f, 0.0f});
    frames(30);
    EXPECT_EQ(crate->getWorldPosition(), glm::vec3(0.0f));
}

} // namespace
} // namespace Vestige::Test
