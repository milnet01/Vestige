// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_demo_street.cpp
/// @brief The market street demo (3D_E-1843): its people, run through an engine.
#include "character_test_fixture.h"

#include "animation/motion_matching_component.h"
#include "core/demo_street.h"
#include "testing/demo_flythrough.h"

#include <algorithm>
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
    buildStreetDemo(*m_scene, m_resources, 20);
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

// The run without people gives the scene's own cost.
TEST_F(StreetDemoTest, ItCanBeEmpty_1843)
{
    buildStreetDemo(*m_scene, m_resources, 0);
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
