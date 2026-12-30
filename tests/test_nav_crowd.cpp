// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_nav_crowd.cpp
/// @brief People walk to their goals over a navmesh and step round each other
///        and the player (3D_E-1843). No scene, no GL: the ground is made here.
#include "navigation/nav_crowd.h"
#include "nav_ground_helpers.h"
#include "perf_bench_helpers.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <iostream>
#include <limits>
#include <random>
#include <vector>

namespace Vestige::Test
{
namespace
{

constexpr float DT = 1.0f / 60.0f;

/// Two bodies may press together a little, as Detour pushes them apart only
/// after they touch. More than this counts as walking through each other.
constexpr float MAX_PRESS = 0.05f;

class NavCrowdTest : public ::testing::Test
{
protected:
    NavMeshBuildResult m_ground;
    NavCrowd m_crowd;
    std::vector<int> m_walkers;
    float m_worstPress = 0.0f;
    float m_frameSeconds = DT;

    void build(const NavMeshGeometry& geometry)
    {
        m_ground = buildNavMesh(geometry, streetConfig());
        ASSERT_NE(m_ground.navMesh, nullptr);
        ASSERT_TRUE(m_crowd.initialize(m_ground.navMesh.get(), 64));
    }

    int addWalker(const glm::vec3& at)
    {
        const int id = m_crowd.addWalker(at, NavWalkerBody{});
        EXPECT_NE(id, NavCrowd::NONE);
        m_walkers.push_back(id);
        return id;
    }

    void step()
    {
        m_crowd.update(m_frameSeconds);
        for (std::size_t a = 0; a < m_walkers.size(); ++a)
        {
            for (std::size_t b = a + 1; b < m_walkers.size(); ++b)
            {
                notePress(m_crowd.getPosition(m_walkers[a]), m_crowd.getPosition(m_walkers[b]),
                          2.0f * NavWalkerBody{}.radius);
            }
        }
    }

    void notePress(const glm::vec3& a, const glm::vec3& b, float apart)
    {
        m_worstPress =
            std::max(m_worstPress, apart - glm::length(glm::vec2(a.x - b.x, a.z - b.z)));
    }

    /// Sends ten each way through a doorway from places, to places and at speeds
    /// that differ with @a seed.
    void meetInTheDoorway(unsigned seed)
    {
        m_walkers.clear();
        m_worstPress = 0.0f;
        build(groundWithDoorway(1.2f));
        std::minstd_rand random(seed);
        const auto within = [&random](float most)
        {
            return most * (static_cast<float>(random() % 1000) / 499.5f - 1.0f);
        };
        for (int i = 0; i < 20; ++i)
        {
            const float side = i % 2 == 0 ? -1.0f : 1.0f;
            const float x = side * (3.0f + 0.8f * static_cast<float>(i / 10));
            const float z = -1.6f + 0.8f * static_cast<float>((i / 2) % 5);
            NavWalkerBody body;
            body.maxSpeed = 1.25f + within(0.35f);
            const float startX = x + within(0.15f);
            const float startZ = z + within(0.15f);
            const int id = addWalker({startX, 0.0f, startZ});
            m_crowd.setBody(id, body);
            const float goalZ = z + within(0.15f);
            m_crowd.walkTo(id, {-x, 0.0f, goalZ});
        }
    }

    /// Steps until everybody has arrived.
    /// @return The seconds that took, or infinity after @a limit.
    float secondsUntilAllArrive(float limit)
    {
        for (float seconds = 0.0f; seconds < limit; seconds += m_frameSeconds)
        {
            if (std::all_of(m_walkers.begin(), m_walkers.end(), [this](int id)
                            { return m_crowd.getState(id) == NavWalkState::ARRIVED; }))
            {
                return seconds;
            }
            step();
        }
        return std::numeric_limits<float>::infinity();
    }
};

TEST_F(NavCrowdTest, AWalkerReachesItsGoalRoundAWall_1843)
{
    build(groundWithDoorway(1.2f));
    const int walker = addWalker({-6.0f, 0.0f, -5.0f});
    const glm::vec3 goal(6.0f, 0.0f, -5.0f);
    m_crowd.walkTo(walker, goal);
    // About 15.6 m by the doorway, at 1.4 m/s.
    EXPECT_LT(secondsUntilAllArrive(30.0f), 14.0f);
    EXPECT_LT(glm::distance(m_crowd.getPosition(walker), goal), 0.35f);

    // And there it stays.
    const glm::vec3 arrived = m_crowd.getPosition(walker);
    for (int i = 0; i < 60; ++i)
    {
        step();
    }
    EXPECT_LT(glm::distance(m_crowd.getPosition(walker), arrived), 0.15f);
}

TEST_F(NavCrowdTest, TwoHeadOnPassWithoutOverlapping_1843)
{
    build(openGround());
    const int one = addWalker({-5.0f, 0.0f, 0.0f});
    const int other = addWalker({5.0f, 0.0f, 0.0f});
    m_crowd.walkTo(one, {5.0f, 0.0f, 0.0f});
    m_crowd.walkTo(other, {-5.0f, 0.0f, 0.0f});
    // 10 m at 1.4 m/s take 7.1 s.
    EXPECT_LT(secondsUntilAllArrive(20.0f), 9.5f);
    EXPECT_LT(m_worstPress, MAX_PRESS);
}

TEST_F(NavCrowdTest, TwentyGetThroughADoorway_1843)
{
    build(groundWithDoorway(1.2f));
    for (int i = 0; i < 20; ++i)
    {
        const float x = -3.0f - 0.8f * static_cast<float>(i / 5);
        const float z = -1.6f + 0.8f * static_cast<float>(i % 5);
        m_crowd.walkTo(addWalker({x, 0.0f, z}), {-x, 0.0f, z});
    }
    const float seconds = secondsUntilAllArrive(120.0f);
    std::cout << "[ MEASURED ] 20 through a 1.2 m doorway: " << seconds << " s, pressed "
              << m_worstPress << " m" << std::endl;
    EXPECT_LT(seconds, 40.0f);
    EXPECT_LT(m_worstPress, 2.0f * MAX_PRESS) << "in the crush of the doorway";
}

TEST_F(NavCrowdTest, TwoStreamsMeetInADoorwayAndAllGetThrough_1843)
{
    build(groundWithDoorway(1.2f));
    for (int i = 0; i < 20; ++i)
    {
        const float side = i % 2 == 0 ? -1.0f : 1.0f;
        const float x = side * (3.0f + 0.8f * static_cast<float>(i / 10));
        const float z = -1.6f + 0.8f * static_cast<float>((i / 2) % 5);
        m_crowd.walkTo(addWalker({x, 0.0f, z}), {-x, 0.0f, z});
    }
    const float seconds = secondsUntilAllArrive(120.0f);
    std::cout << "[ MEASURED ] 10 each way through a 1.2 m doorway: " << seconds << " s, pressed "
              << m_worstPress << " m" << std::endl;
    EXPECT_LT(seconds, 60.0f);
    EXPECT_LT(m_worstPress, 2.0f * MAX_PRESS) << "in the crush of the doorway";
}

// Two who push each other head on can both stand still for good, but only from
// some places: so this tries several. Below about 22 frames a second the steps get
// longer than a crush needs, and bodies press more; nobody may walk right through
// another for that.
TEST_F(NavCrowdTest, HoweverTheyMeetInADoorwayNobodyStaysStuck_1843)
{
    struct Rate
    {
        float framesASecond;
        unsigned starts;
    };
    for (const auto [framesASecond, starts] : {Rate{60.0f, 8}, Rate{30.0f, 3}, Rate{10.0f, 3}})
    {
        m_frameSeconds = 1.0f / framesASecond;
        float press = 0.0f;
        for (unsigned seed = 1; seed <= starts; ++seed)
        {
            meetInTheDoorway(seed);
            EXPECT_LT(secondsUntilAllArrive(120.0f), 120.0f)
                << "seed " << seed << " at " << framesASecond;
            press = std::max(press, m_worstPress);
        }
        std::cout << "[ MEASURED ] at " << framesASecond << " frames a second pressed " << press
                  << " m" << std::endl;
        EXPECT_LT(press, framesASecond > 22.0f ? 2.0f * MAX_PRESS : NavWalkerBody{}.radius)
            << "at " << framesASecond;
    }
}

TEST_F(NavCrowdTest, AStandingPlayerIsWalkedRound_1843)
{
    build(openGround());
    constexpr float PLAYER_RADIUS = 0.3f;
    const glm::vec3 player(0.0f, 0.0f, 0.0f);
    const int obstacle = m_crowd.addObstacle(player, PLAYER_RADIUS, 1.8f);
    ASSERT_NE(obstacle, NavCrowd::NONE);
    const int walker = addWalker({-5.0f, 0.0f, 0.0f});
    m_crowd.walkTo(walker, {5.0f, 0.0f, 0.0f});
    float press = 0.0f;
    float seconds = 0.0f;
    for (; seconds < 20.0f && m_crowd.getState(walker) != NavWalkState::ARRIVED; seconds += DT)
    {
        step();
        const glm::vec3 at = m_crowd.getPosition(walker);
        press = std::max(press, PLAYER_RADIUS + NavWalkerBody{}.radius
                                    - glm::length(glm::vec2(at.x - player.x, at.z - player.z)));
    }
    EXPECT_LT(seconds, 9.5f);
    EXPECT_LT(press, MAX_PRESS);
    EXPECT_EQ(m_crowd.getPosition(obstacle), player) << "nobody pushes the player";
}

// Near is meant by the way that is left. These two are near only in a straight line.
TEST_F(NavCrowdTest, BelowItsGoalOnTheFloorAboveItHasNotArrived_1843)
{
    build(groundWithUpperFloor());
    const int walker = addWalker({-3.0f, 0.0f, 0.0f});
    const glm::vec3 goal(-3.0f, 3.0f, 0.0f);
    m_crowd.walkTo(walker, goal);
    // About 21 m by the stairs, at 1.4 m/s.
    EXPECT_LT(secondsUntilAllArrive(40.0f), 20.0f);
    EXPECT_LT(glm::distance(m_crowd.getPosition(walker), goal), 0.5f) << "it is not upstairs";
}

TEST_F(NavCrowdTest, HeldUpBehindAWallFromItsGoalItHasNotArrived_1843)
{
    build(groundWithDoorway(1.2f));
    const glm::vec3 start(-0.5f, 0.0f, 5.0f);
    const glm::vec3 goal(0.5f, 0.0f, 5.0f);
    const int walker = addWalker(start);
    m_crowd.walkTo(walker, goal);
    for (int i = 0; i < 300; ++i)
    {
        m_crowd.place(walker, start);  // it cannot get past the people round it
        step();
        ASSERT_EQ(m_crowd.getState(walker), NavWalkState::WALKING) << "after " << i << " frames";
    }
    EXPECT_LT(secondsUntilAllArrive(40.0f), 12.0f);
    EXPECT_LT(glm::distance(m_crowd.getPosition(walker), goal), 0.35f);
}

// Those who come first stand on the goal. The others stop beside them.
TEST_F(NavCrowdTest, PeopleWithOneGoalGatherRoundIt_1843)
{
    build(openGround());
    for (int i = 0; i < 6; ++i)
    {
        m_crowd.walkTo(addWalker({-6.0f, 0.0f, -2.5f + static_cast<float>(i)}),
                       {4.0f, 0.0f, 0.0f});
    }
    EXPECT_LT(secondsUntilAllArrive(40.0f), 20.0f);
}

TEST_F(NavCrowdTest, WithoutANavMeshNothingHappens_1843)
{
    EXPECT_FALSE(m_crowd.initialize(nullptr, 4));
    EXPECT_FALSE(m_crowd.isReady());
    EXPECT_EQ(m_crowd.addWalker(glm::vec3(0.0f), NavWalkerBody{}), NavCrowd::NONE);
    EXPECT_EQ(m_crowd.addObstacle(glm::vec3(0.0f), 0.3f, 1.8f), NavCrowd::NONE);
    m_crowd.walkTo(0, glm::vec3(1.0f));
    m_crowd.setHeld(0, true);
    m_crowd.stop(0);
    m_crowd.place(0, glm::vec3(1.0f));
    m_crowd.moveObstacle(0, glm::vec3(1.0f), glm::vec3(0.0f));
    m_crowd.remove(0);
    m_crowd.update(DT);
}

TEST_F(NavCrowdTest, WithNoWayToItsGoalItStandsStill_1843)
{
    NavMeshGeometry geometry = openGround();
    addBox(geometry, {20.0f, -0.5f, -3.0f}, {26.0f, 0.0f, 3.0f});  // an island
    build(geometry);
    const int walker = addWalker({0.0f, 0.0f, 0.0f});
    const glm::vec3 start = m_crowd.getPosition(walker);
    m_crowd.walkTo(walker, {23.0f, 0.0f, 0.0f});
    step();
    EXPECT_EQ(m_crowd.getState(walker), NavWalkState::NO_WAY) << "an island";
    m_crowd.walkTo(walker, {0.0f, 0.0f, 500.0f});  // nowhere near the ground
    for (int i = 0; i < 120; ++i)
    {
        step();
    }
    EXPECT_LT(glm::distance(m_crowd.getPosition(walker), start), 0.01f);
    EXPECT_EQ(m_crowd.getState(walker), NavWalkState::NO_WAY);
    m_crowd.walkTo(walker, {3.0f, 0.0f, 0.0f});
    step();
    EXPECT_EQ(m_crowd.getState(walker), NavWalkState::WALKING) << "it can be sent elsewhere";
}

// One part of a way goes over 200 polygons at most.
TEST_F(NavCrowdTest, AWayTooLongForOneSearchIsWalkedInParts_1843)
{
    m_ground.navMesh = makeStrip(700);
    ASSERT_NE(m_ground.navMesh, nullptr);
    ASSERT_TRUE(m_crowd.initialize(m_ground.navMesh.get(), 4));
    const int walker = addWalker({1.0f, 0.0f, 2.0f});
    NavWalkerBody runner;
    runner.maxSpeed = 10.0f;
    m_crowd.setBody(walker, runner);
    m_crowd.walkTo(walker, {698.0f, 0.0f, 2.0f});
    // It never stops between two parts: 697 m at 10 m/s.
    EXPECT_LT(secondsUntilAllArrive(120.0f), 72.0f);
    EXPECT_NEAR(m_crowd.getPosition(walker).x, 698.0f, 0.35f);
}

// The end of a part can lie close by behind a wall, with much of the way still to go.
TEST_F(NavCrowdTest, OnASwitchbackItWalksEachPartToItsEnd_1843)
{
    // From where it starts 200 polygons lead up the first lane and back down the
    // second one, to right beside it.
    constexpr int LANES = 4;
    constexpr int LANE_LENGTH = 110;
    m_ground.navMesh = makeSwitchback(LANES, LANE_LENGTH);
    ASSERT_NE(m_ground.navMesh, nullptr);
    ASSERT_TRUE(m_crowd.initialize(m_ground.navMesh.get(), 4));
    const int walker = addWalker({10.5f, 0.0f, 0.5f});
    NavWalkerBody runner;
    runner.maxSpeed = 5.0f;
    m_crowd.setBody(walker, runner);
    // The last lane ends on the side where the first begins.
    const glm::vec3 goal(0.5f, 0.0f, 2.0f * static_cast<float>(LANES) - 1.5f);
    m_crowd.walkTo(walker, goal);
    // About 433 m at 5 m/s.
    EXPECT_LT(secondsUntilAllArrive(200.0f), 105.0f)
        << "it is at " << m_crowd.getPosition(walker).x << ", " << m_crowd.getPosition(walker).z;
    EXPECT_LT(glm::distance(m_crowd.getPosition(walker), goal), 0.35f);
}

TEST_F(NavCrowdTest, WhereTheSearchGivesUpItSaysTooFar_1843)
{
    m_ground.navMesh = makeStrip(3000);
    ASSERT_NE(m_ground.navMesh, nullptr);
    ASSERT_TRUE(m_crowd.initialize(m_ground.navMesh.get(), 4));
    const int walker = addWalker({1.0f, 0.0f, 2.0f});
    m_crowd.walkTo(walker, {2998.0f, 0.0f, 2.0f});
    for (int i = 0; i < 60; ++i)
    {
        step();
    }
    EXPECT_EQ(m_crowd.getState(walker), NavWalkState::TOO_FAR);
    EXPECT_NEAR(m_crowd.getPosition(walker).x, 1.0f, 0.01f);
}

// All of them at once would hold up the frame in which Play starts.
TEST_F(NavCrowdTest, ManySentOutAtOnceLookUpTheirWaysInTurn_1843)
{
    constexpr int MANY = 60;
    build(groundWithDoorway(1.2f));
    for (int i = 0; i < MANY; ++i)
    {
        const float x = -8.0f + 0.7f * static_cast<float>(i % 10);
        const float z = -3.0f + 0.7f * static_cast<float>(i / 10);
        m_crowd.walkTo(addWalker({x, 0.0f, z}), {-x, 0.0f, z});
    }
    const auto waiting = [this]()
    {
        return static_cast<int>(std::count_if(m_walkers.begin(), m_walkers.end(), [this](int id)
                                { return m_crowd.getState(id) == NavWalkState::STANDING; }));
    };
    int before = MANY;
    int updates = 0;
    double slowest = 0.0;
    while (waiting() > 0 && updates < MANY)
    {
        const auto start = std::chrono::steady_clock::now();
        m_crowd.update(DT);
        const std::chrono::duration<double, std::milli> took =
            std::chrono::steady_clock::now() - start;
        slowest = std::max(slowest, took.count());
        ++updates;
        EXPECT_LE(before - waiting(), NavCrowd::WAYS_PER_UPDATE);
        before = waiting();
    }
    EXPECT_EQ(updates, MANY / NavCrowd::WAYS_PER_UPDATE) << "somebody never gets a turn";
    std::cout << "[ MEASURED ] slowest update while " << MANY << " set out: " << slowest << " ms"
              << std::endl;
}

// It lies on the ground, or a script has paused it. The people near its goal
// have nothing to do with that.
TEST_F(NavCrowdTest, OneThatCannotMoveHasNotArrived_1843)
{
    build(openGround());
    const int walker = addWalker({0.0f, 0.0f, 0.0f});
    const glm::vec3 fallen = m_crowd.getPosition(walker);
    m_crowd.walkTo(walker, {1.2f, 0.0f, 0.0f});
    m_crowd.setHeld(walker, true);
    for (int i = 0; i < 180; ++i)
    {
        m_crowd.place(walker, fallen);
        step();
        ASSERT_EQ(m_crowd.getState(walker), NavWalkState::WALKING) << "after " << i << " frames";
    }
    m_crowd.setHeld(walker, false);
    EXPECT_LT(secondsUntilAllArrive(5.0f), 2.0f);
    EXPECT_NEAR(m_crowd.getPosition(walker).x, 1.2f, 0.25f);
}

// A value a script got wrong must not reach Detour, nor the place it gives back.
TEST_F(NavCrowdTest, ABodyIsKeptWithinItsLimits_1843)
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const NavWalkerBody least = NavWalkerBody{-1.0f, nan, -3.0f, nan}.withinLimits();
    EXPECT_EQ(least.radius, NavWalkerBody::MIN_RADIUS);
    EXPECT_EQ(least.height, NavWalkerBody::MIN_HEIGHT);
    EXPECT_EQ(least.maxSpeed, 0.0f);
    EXPECT_EQ(least.maxAcceleration, 0.0f);
    const NavWalkerBody most = NavWalkerBody{9.0f, 99.0f, 999.0f, 999.0f}.withinLimits();
    EXPECT_EQ(most.radius, NavWalkerBody::MAX_RADIUS);
    EXPECT_EQ(most.height, NavWalkerBody::MAX_HEIGHT);
    EXPECT_EQ(most.maxSpeed, NavWalkerBody::MAX_SPEED);
    EXPECT_EQ(most.maxAcceleration, NavWalkerBody::MAX_ACCELERATION);
}

// If a slow frame took more steps than others the next would be slower still.
TEST_F(NavCrowdTest, ASlowFrameTakesNoMoreStepsInACrush_1843)
{
    const int most = NavCrowd::stepsFor(NavCrowd::MAX_SECONDS, false);
    for (int i = 1; i <= 250; ++i)
    {
        const float seconds = 0.001f * static_cast<float>(i);
        for (const bool isCrush : {false, true})
        {
            const int steps = NavCrowd::stepsFor(seconds, isCrush);
            EXPECT_LE(steps, most) << seconds << " s, crush: " << isCrush;
            EXPECT_LE(seconds / static_cast<float>(steps), 0.0501f) << seconds;
        }
    }
    // At 60 and 30 frames a second the steps are as short as the crush needs.
    EXPECT_LE(DT / static_cast<float>(NavCrowd::stepsFor(DT, true)), 0.0091f);
    EXPECT_LE(2.0f * DT / static_cast<float>(NavCrowd::stepsFor(2.0f * DT, true)), 0.0091f);
}

// It fell, was knocked over, or a script moved it.
TEST_F(NavCrowdTest, PutElsewhereItGoesOnFromThere_1843)
{
    build(groundWithDoorway(1.2f));
    const int walker = addWalker({-6.0f, 0.0f, 0.0f});
    m_crowd.walkTo(walker, {-6.0f, 0.0f, 8.0f});
    step();
    m_crowd.place(walker, {6.0f, 0.0f, 0.0f});  // beyond the wall
    EXPECT_LT(glm::distance(m_crowd.getPosition(walker), glm::vec3(6.0f, 0.0f, 0.0f)), 0.2f);
    EXPECT_LT(secondsUntilAllArrive(40.0f), 20.0f);
    EXPECT_LT(m_crowd.getPosition(walker).x, -5.0f);

    m_crowd.walkTo(walker, {-6.0f, 0.0f, 0.0f});
    m_crowd.place(walker, {0.0f, 50.0f, 0.0f});  // in the air
    for (int i = 0; i < 10; ++i)
    {
        step();
    }
    EXPECT_EQ(m_crowd.getState(walker), NavWalkState::NO_WAY);
    m_crowd.place(walker, {-6.0f, 0.0f, 5.0f});  // and down again
    EXPECT_LT(secondsUntilAllArrive(20.0f), 10.0f);
}

// Two that touch are pushed apart, which must not send one through a wall.
TEST_F(NavCrowdTest, NobodyLeavesTheNavMesh_1843)
{
    build(groundWithDoorway(1.2f));
    for (int i = 0; i < 30; ++i)
    {
        const float z = 0.2f * static_cast<float>(i % 10);
        m_crowd.walkTo(addWalker({-1.0f - 0.3f * static_cast<float>(i / 10), 0.0f, z}),
                       {5.0f, 0.0f, 0.0f});
    }
    // Beside the doorway the wall is 0.3 m thick, and a body keeps its radius
    // from it, give or take a cell of the bake.
    const float kept = 0.15f + NavWalkerBody{}.radius - 0.15f;
    for (int i = 0; i < 1200; ++i)
    {
        step();
        for (const int id : m_walkers)
        {
            const glm::vec3 at = m_crowd.getPosition(id);
            ASSERT_FALSE(std::abs(at.x) < kept && std::abs(at.z) > 0.6f)
                << "in the wall at " << at.x << ", " << at.z;
        }
    }
}

// The research puts all thinking for 20 people at 0.1 ms a frame. This prints
// what the walking takes, and holds a Release build on the development computer
// to that; elsewhere it is a figure only.
TEST_F(NavCrowdTest, TwentyWalkersCost_1843)
{
#if !defined(NDEBUG)
    const bool gating = false;
#else
    const bool gating = budgetsApplyToThisMachine(gatedPreset());
#endif
    build(groundWithDoorway(3.0f));
    std::vector<glm::vec3> goals;
    for (int i = 0; i < 20; ++i)
    {
        const float x = -4.0f + 0.8f * static_cast<float>(i % 4);
        const float z = -2.0f + 1.0f * static_cast<float>(i / 4);
        addWalker({x, 0.0f, z});
        goals.emplace_back(-x, 0.0f, z);
        m_crowd.walkTo(m_walkers.back(), goals.back());
    }
    const BenchResult cost = runBench([&]()
    {
        // They walk to and fro for as long as it takes.
        for (std::size_t i = 0; i < m_walkers.size(); ++i)
        {
            if (m_crowd.getState(m_walkers[i]) == NavWalkState::ARRIVED)
            {
                goals[i].x = -goals[i].x;
                m_crowd.walkTo(m_walkers[i], goals[i]);
            }
        }
        const auto start = std::chrono::steady_clock::now();
        m_crowd.update(DT);
        return std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start)
            .count();
    }, gating);
    std::cout << "[ BENCH    ] 20 walkers, one update: " << benchSummary(cost)
              << (gating ? "" : ", not a reading") << std::endl;
    if (gating)
    {
        EXPECT_LE(cost.gated, 100.0);
    }
}

// What it takes while somebody pushes in a doorway, and at its worst. Figures only:
// the budget above is for people who walk.
TEST_F(NavCrowdTest, APushingCrowdsCost_1843)
{
    using Micros = std::chrono::duration<double, std::micro>;
    for (const float framesASecond : {60.0f, 4.0f})
    {
        m_frameSeconds = 1.0f / framesASecond;
        meetInTheDoorway(1);
        std::vector<double> costs;
        for (float seconds = 0.0f; seconds < 20.0f; seconds += m_frameSeconds)
        {
            const auto start = std::chrono::steady_clock::now();
            m_crowd.update(m_frameSeconds);
            costs.push_back(Micros(std::chrono::steady_clock::now() - start).count());
        }
        std::sort(costs.begin(), costs.end());
        std::cout << "[ BENCH    ] 20 in the crush of a doorway, one update at " << framesASecond
                  << " frames a second: middle " << costs[costs.size() / 2] << " us, slowest "
                  << costs.back() << " us" << std::endl;
        EXPECT_GT(costs.back(), 0.0);
    }
}

} // namespace
} // namespace Vestige::Test
