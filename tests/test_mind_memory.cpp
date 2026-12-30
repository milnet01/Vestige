// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_mind_memory.cpp
/// @brief What a person remembers: how many deeds, for how long, and what it makes
///        of them (3D_E-1843).
#include "people_test_helpers.h"

#include "mind/memory.h"
#include "mind/mind_rules.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Vestige::Test
{
namespace
{

constexpr std::uint32_t THIEF = 7;
constexpr std::uint32_t STALL = 9;

class MemoryTest : public ::testing::Test
{
protected:
    static constexpr std::uint16_t BAD = 0;
    static constexpr std::uint16_t GOOD = 1;
    static constexpr std::uint32_t HALF_LIFE = 1000;  // tenths of a second

    const PeopleLibrary m_people = peopleFrom(R"({"deeds": [
        {"name": "bad", "goodness": -0.6, "startle": 0.8, "halfLife": 100.0},
        {"name": "good", "goodness": 0.7, "halfLife": 100.0}]})");
    Memory m_memory;

    static MemoryNote note(std::uint16_t deed, std::uint32_t doer, std::uint32_t whom,
                           std::uint32_t when, int strength = 255,
                           NoteSource source = NoteSource::SEEN)
    {
        MemoryNote made;
        made.deed = deed;
        made.doer = doer;
        made.whom = whom;
        made.when = when;
        made.strength = static_cast<std::uint8_t>(strength);
        made.setSource(source, source == NoteSource::TOLD ? 1 : 0);
        return made;
    }

    bool remember(const MemoryNote& made, std::uint32_t now)
    {
        return m_memory.remember(made, m_people, 0.0f, now);
    }

    bool holdsDoer(std::uint32_t doer) const
    {
        return std::any_of(m_memory.begin(), m_memory.end(),
                           [doer](const MemoryNote& held) { return held.doer == doer; });
    }
};

// INV-1. The note stored weakest is the newest; the one that is weakest now was
// stored at full strength, long ago.
TEST_F(MemoryTest, AFullListGivesUpWhatIsWeakestNow_1843)
{
    constexpr std::uint32_t OLDEST = 100;
    constexpr std::uint32_t STORED_WEAKEST = 200;
    constexpr std::uint32_t NOW = 3 * HALF_LIFE;
    ASSERT_TRUE(remember(note(BAD, OLDEST, STALL, 0), 0));  // 32 of 255 by now
    ASSERT_TRUE(remember(note(BAD, STORED_WEAKEST, STALL, NOW, 60), NOW));
    for (std::uint32_t i = 1; i <= 30; ++i)
    {
        ASSERT_TRUE(remember(note(BAD, i, STALL, NOW - 10 * i, 200), NOW));
    }
    ASSERT_EQ(m_memory.size(), Memory::MAX_NOTES);

    EXPECT_FALSE(remember(note(BAD, 300, STALL, NOW, 20), NOW)) << "weaker than any it holds";
    EXPECT_FALSE(holdsDoer(300));
    EXPECT_TRUE(holdsDoer(OLDEST));

    EXPECT_TRUE(remember(note(BAD, 301, STALL, NOW, 50), NOW));
    EXPECT_EQ(m_memory.size(), Memory::MAX_NOTES);
    EXPECT_TRUE(holdsDoer(301));
    EXPECT_FALSE(holdsDoer(OLDEST)) << "it went by how strong the notes were when stored";
    EXPECT_TRUE(holdsDoer(STORED_WEAKEST));
}

// INV-2
TEST_F(MemoryTest, TheSameDeedAgainKeepsOneNote_1843)
{
    ASSERT_TRUE(remember(note(BAD, THIEF, STALL, 0), 0));
    ASSERT_TRUE(remember(note(BAD, THIEF, STALL, 500), 500));
    ASSERT_EQ(m_memory.size(), 1u);
    EXPECT_EQ(m_memory.begin()->when, 500u) << "the older one stayed";

    EXPECT_FALSE(remember(note(BAD, THIEF, STALL, 500, 100), 500)) << "weaker than the one held";
    EXPECT_EQ(m_memory.begin()->strength, 255);

    // Another deed, doer or thing is another note.
    EXPECT_TRUE(remember(note(GOOD, THIEF, STALL, 500), 500));
    EXPECT_TRUE(remember(note(BAD, THIEF + 1, STALL, 500), 500));
    EXPECT_TRUE(remember(note(BAD, THIEF, STALL + 1, 500), 500));
    EXPECT_EQ(m_memory.size(), 4u);
}

// INV-2
TEST_F(MemoryTest, HearsayNeverReplacesWhatItSaw_1843)
{
    ASSERT_TRUE(remember(note(BAD, THIEF, STALL, 0), 0));
    const std::uint32_t later = 2 * HALF_LIFE;  // the one seen is a quarter as strong
    EXPECT_FALSE(remember(note(BAD, THIEF, STALL, later, 150, NoteSource::TOLD), later));
    ASSERT_EQ(m_memory.size(), 1u);
    EXPECT_EQ(m_memory.begin()->getSource(), NoteSource::SEEN);

    // The other way round it does, and stronger hearsay replaces weaker.
    m_memory.clear();
    ASSERT_TRUE(remember(note(BAD, THIEF, STALL, 0, 100, NoteSource::TOLD), 0));
    ASSERT_TRUE(remember(note(BAD, THIEF, STALL, 0, 150, NoteSource::TOLD), 0));
    EXPECT_EQ(m_memory.begin()->strength, 150);
    EXPECT_EQ(m_memory.begin()->getHops(), 1);
    ASSERT_TRUE(remember(note(BAD, THIEF, STALL, 0), 0));
    EXPECT_EQ(m_memory.begin()->getSource(), NoteSource::SEEN);
    EXPECT_EQ(m_memory.size(), 1u);
}

// INV-3
TEST_F(MemoryTest, WarmPeopleForgiveABadDeedSooner_1843)
{
    const MemoryNote bad = note(BAD, THIEF, STALL, 0);
    const MemoryNote good = note(GOOD, THIEF, STALL, 0);
    for (const float warmth : {-1.0f, 0.0f, 1.0f})
    {
        SCOPED_TRACE(warmth);
        const float halfLife = static_cast<float>(HALF_LIFE) * std::exp2(-warmth);
        const auto asTime = [](float tenths) { return static_cast<std::uint32_t>(tenths); };
        EXPECT_FLOAT_EQ(strengthNow(bad, m_people, warmth, 0), 1.0f);
        EXPECT_NEAR(strengthNow(bad, m_people, warmth, asTime(halfLife)), 0.5f, 0.001f);
        EXPECT_NEAR(strengthNow(good, m_people, warmth, HALF_LIFE), 0.5f, 0.001f)
            << "a good deed is remembered by warmth";

        // 8 of 255 is left after 4.99 half-lives.
        m_memory.clear();
        ASSERT_TRUE(m_memory.remember(bad, m_people, warmth, 0));
        m_memory.forgetFaded(m_people, warmth, asTime(4.9f * halfLife));
        EXPECT_EQ(m_memory.size(), 1u) << "forgotten too soon";
        m_memory.forgetFaded(m_people, warmth, asTime(5.1f * halfLife));
        EXPECT_EQ(m_memory.size(), 0u) << "it is never forgotten";
    }
}

TEST_F(MemoryTest, ForgettingKeepsTheOthers_1843)
{
    ASSERT_TRUE(remember(note(BAD, 1, STALL, 0), 0));
    ASSERT_TRUE(remember(note(BAD, 2, STALL, 6 * HALF_LIFE), 6 * HALF_LIFE));
    ASSERT_TRUE(remember(note(BAD, 3, STALL, 0, 20), 0));
    m_memory.forgetFaded(m_people, 0.0f, 6 * HALF_LIFE);
    ASSERT_EQ(m_memory.size(), 1u);
    EXPECT_EQ(m_memory.begin()->doer, 2u);
}

TEST_F(MemoryTest, OpinionIsTheSumOfWhatItRemembersOfSomebody_1843)
{
    const auto opinion = [this](std::uint32_t who, std::uint32_t now)
    { return m_memory.opinionOf(who, m_people, 0.0f, now); };
    EXPECT_FLOAT_EQ(opinion(THIEF, 0), 0.0f);
    ASSERT_TRUE(remember(note(BAD, THIEF, STALL, 0), 0));
    ASSERT_TRUE(remember(note(BAD, MindRef::NOBODY, STALL, 0), 0));
    EXPECT_NEAR(opinion(THIEF, 0), -0.6f, 0.001f);
    EXPECT_NEAR(opinion(THIEF, HALF_LIFE), -0.3f, 0.001f);
    EXPECT_FLOAT_EQ(opinion(THIEF + 1, 0), 0.0f);
    EXPECT_FLOAT_EQ(opinion(MindRef::NOBODY, 0), 0.0f) << "nobody in particular";

    ASSERT_TRUE(remember(note(BAD, THIEF, STALL + 1, 0), 0));
    EXPECT_FLOAT_EQ(opinion(THIEF, 0), -1.0f) << "it is kept within its limits";
    ASSERT_TRUE(remember(note(GOOD, THIEF, STALL, 0), 0));
    EXPECT_NEAR(opinion(THIEF, 0), -0.5f, 0.001f);
}

TEST_F(MemoryTest, ADeedMovesTheMoodAndItDriftsBack_1843)
{
    Personality timid;
    timid.courage = -1.0f;
    timid.usualPleasure = 0.2f;
    const DeedKind& bad = m_people.getDeeds()[BAD];
    const Mood calm = usualMood(timid);
    const Mood upset = moodAfterDeed(calm, timid, bad, 0.5f, true);
    EXPECT_NEAR(upset.pleasure, 0.2f - 0.5f * 0.6f * 0.5f, 0.0001f);
    EXPECT_NEAR(upset.excitement, 0.8f, 0.0001f);
    EXPECT_FLOAT_EQ(moodAfterDeed(calm, timid, bad, 0.5f, false).excitement, 0.0f)
        << "news startles nobody";

    Personality brave;
    brave.courage = 1.0f;
    EXPECT_FLOAT_EQ(moodAfterDeed(usualMood(brave), brave, bad, 1.0f, true).excitement, 0.0f);

    const Mood later = moodAfterRest(upset, timid, 30.0f);
    EXPECT_NEAR(later.pleasure, 0.5f * (upset.pleasure + 0.2f), 0.0001f);
    EXPECT_NEAR(later.excitement, 0.4f, 0.0001f);

    Mood worst = upset;
    for (int i = 0; i < 20; ++i)
    {
        worst = moodAfterDeed(worst, timid, bad, 1.0f, true);
    }
    EXPECT_FLOAT_EQ(worst.pleasure, -1.0f);
    EXPECT_FLOAT_EQ(worst.excitement, 1.0f);
}

} // namespace
} // namespace Vestige::Test
