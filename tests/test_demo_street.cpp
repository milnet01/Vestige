// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_demo_street.cpp
/// @brief The market street demo (3D_E-1843): its people, run through an engine.
#include "character_test_fixture.h"

#include "animation/motion_matching_component.h"
#include "core/demo_street.h"
#include "navigation/nav_agent_component.h"
#include "systems/crowd_system.h"
#include "systems/navigation_system.h"
#include "testing/demo_flythrough.h"

#include <algorithm>
#include <cstddef>
#include <iostream>
#include <set>
#include <utility>
#include <vector>

namespace Vestige::Test
{
namespace
{

class StreetDemoTest : public CharacterTest
{
protected:
    NavigationSystem* m_navigation = nullptr;

    void registerFirstSystems() override
    {
        m_engine.getSystemRegistry().registerSystem<CrowdSystem>();
        m_navigation = m_engine.getSystemRegistry().registerSystem<NavigationSystem>();
    }

    /// The street as the engine sets it up.
    void build(int peopleCount)
    {
        buildStreetDemo(*m_scene, m_resources, peopleCount);
        m_scene->update(0.0f);
        ASSERT_TRUE(m_navigation->bakeNavMesh(*m_scene, streetNavMeshConfig()));
    }

    std::vector<MotionMatchingComponent*> people() const
    {
        std::vector<MotionMatchingComponent*> found;
        m_scene->forEachEntity([&found](Entity& entity)
        {
            if (auto* person = entity.getComponent<MotionMatchingComponent>())
            {
                found.push_back(person);
            }
        });
        return found;
    }
};

TEST_F(StreetDemoTest, ItsPeopleWalkOutOfStep_1843)
{
    build(20);
    const auto walkers = people();
    ASSERT_EQ(walkers.size(), 20u);
    ASSERT_TRUE(framesUntil(2000, [&]()
    {
        return std::all_of(walkers.begin(), walkers.end(),
                           [](const auto* walker) { return walker->isMatching(); });
    }));
    frames(180);
    int walking = 0;
    for (const auto* walker : walkers)
    {
        walking += walker->getGroundSpeed() > 0.5f ? 1 : 0;
    }
    EXPECT_GE(walking, 15) << "most of them walk at any time";

    // Now and then two happen to meet at one moment of a clip.
    std::set<std::pair<int, float>> poses;
    for (const auto* walker : walkers)
    {
        const auto& animator = *walker->getOwner()->getComponent<SkeletonAnimator>();
        poses.emplace(animator.getActiveClipIndex(), animator.getCurrentTime());
    }
    EXPECT_GE(poses.size(), 15u) << "they march in step";
}

// Half of them go to and fro through a gate as wide as a door.
TEST_F(StreetDemoTest, ItsPeopleKeepGoingAndKeepApart_1843)
{
    build(20);
    const auto walkers = people();
    ASSERT_EQ(walkers.size(), 20u);
    ASSERT_TRUE(framesUntil(2000, [&]()
    {
        return std::all_of(walkers.begin(), walkers.end(),
                           [](const auto* walker) { return walker->isMatching(); });
    }));
    std::vector<int> arrivals(walkers.size(), 0);
    std::vector<NavWalkState> before(walkers.size(), NavWalkState::STANDING);
    float nearest = 100.0f;
    int throughTheGate = 0;
    std::vector<bool> beyond(walkers.size(), false);
    constexpr int FRAMES_A_SECOND = 30;  // half as many as elsewhere, to walk for longer
    for (int i = 0; i < 90 * FRAMES_A_SECOND; ++i)
    {
        frame(1.0f / static_cast<float>(FRAMES_A_SECOND));
        for (std::size_t a = 0; a < walkers.size(); ++a)
        {
            const Entity& person = *walkers[a]->getOwner();
            const glm::vec3 at = person.getWorldPosition();
            const NavWalkState state = person.getComponent<NavAgentComponent>()->state;
            ASSERT_NE(state, NavWalkState::NO_WAY) << person.getName();
            arrivals[a] += state == NavWalkState::ARRIVED && before[a] != state ? 1 : 0;
            before[a] = state;
            const bool isBeyond = at.x > 9.3f;
            throughTheGate += isBeyond != beyond[a] ? 1 : 0;
            beyond[a] = isBeyond;
            for (std::size_t b = a + 1; b < walkers.size(); ++b)
            {
                const glm::vec3 other = walkers[b]->getOwner()->getWorldPosition();
                nearest = std::min(nearest, glm::length(glm::vec2(at.x - other.x, at.z - other.z)));
            }
        }
    }
    const auto [fewest, most] = std::minmax_element(arrivals.begin(), arrivals.end());
    std::cout << "[ MEASURED ] in 90 s each arrived " << *fewest << " to " << *most
              << " times, " << throughTheGate << " went through the gate, nearest "
              << nearest << " m" << std::endl;
    // The longest rounds take 50 s for three places, without anybody in the way.
    EXPECT_GE(*fewest, 3) << "somebody is stuck";
    EXPECT_GE(throughTheGate, 15);
    EXPECT_GT(nearest, 0.4f) << "two walked through each other";
}

// The run without people gives the scene's own cost.
TEST_F(StreetDemoTest, ItCanBeEmpty_1843)
{
    build(0);
    EXPECT_TRUE(people().empty());
}

// Two seconds of warm-up are left out of a reading, and four runs must take
// minutes, not longer.
TEST(StreetFlythrough, ItLastsHalfAMinuteAtMost_1843)
{
    DemoFlythrough flythrough;
    addStreetFlythrough(flythrough);
    EXPECT_GT(flythrough.totalSeconds(), 20.0f);
    EXPECT_LT(flythrough.totalSeconds(), 30.0f);
}

} // namespace
} // namespace Vestige::Test
