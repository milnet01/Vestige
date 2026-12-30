// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_people_library.cpp
/// @brief people.json: what it may hold, and which reaction each kind of person
///        picks (3D_E-1843).
#include "people_test_helpers.h"
#include "test_helpers.h"

#include "mind/mind_rules.h"
#include "utils/deterministic_lcg_rng.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace Vestige::Test
{
namespace
{

using json = nlohmann::json;
using Testing::countWarningsContaining;

/// How a person who has just seen the player do a deed picks its reaction.
MindSituation justSaw(const PeopleLibrary& people, const Personality& kind, std::uint16_t deedIndex)
{
    const DeedKind& deed = people.getDeeds()[deedIndex];
    const Mood mood = moodAfterDeed(usualMood(kind), kind, deed, 1.0f, true);
    return {ReactionMoment::DEED, deedIndex, mindInputs(kind, mood, deed.goodness)};
}

std::string nameOfPick(const PeopleLibrary& people, const MindSituation& situation,
                       std::uint32_t seed)
{
    DeterministicLcgRng rng(seed);
    const auto picked = pickReaction(people, situation, rng);
    return picked ? people.getReactions()[*picked].name : "nothing";
}

// INV-4
TEST(PeopleLibrary, EachShippedKindReactsInItsOwnWay_1843)
{
    const PeopleLibrary people = shippedPeople();
    const auto deed = people.findDeed("stall_knocked_over");
    ASSERT_TRUE(deed.has_value());
    const std::map<std::string, std::string> expected = {{"timid", "back_off"},
                                                         {"proud", "scold"},
                                                         {"kind", "care"},
                                                         {"curious", "look"},
                                                         {"unmoved", "ignore"}};
    ASSERT_EQ(people.getPersonalities().size(), expected.size());
    for (const Personality& kind : people.getPersonalities())
    {
        SCOPED_TRACE(kind.name);
        ASSERT_EQ(expected.count(kind.name), 1u);
        const MindSituation situation = justSaw(people, kind, *deed);
        for (std::uint32_t seed = 0; seed < 100; ++seed)
        {
            ASSERT_EQ(nameOfPick(people, situation, seed), expected.at(kind.name)) << seed;
        }
    }
}

TEST(PeopleLibrary, EveryShippedKindAnswersEveryMoment_1843)
{
    const PeopleLibrary people = shippedPeople();
    const auto good = people.findDeed("stall_set_right");
    ASSERT_TRUE(good.has_value());
    for (const Personality& kind : people.getPersonalities())
    {
        SCOPED_TRACE(kind.name);
        EXPECT_EQ(nameOfPick(people, justSaw(people, kind, *good), 1), "nod");
        const auto at = [&](ReactionMoment when, float opinion)
        {
            return nameOfPick(people, {when, 0, mindInputs(kind, usualMood(kind), opinion)}, 1);
        };
        EXPECT_EQ(at(ReactionMoment::MEETING, -0.36f), "wary");
        EXPECT_EQ(at(ReactionMoment::MEETING, 0.0f), "nothing");
        EXPECT_EQ(at(ReactionMoment::MEETING, 0.3f), "greet");
        EXPECT_EQ(at(ReactionMoment::TELLING, 0.0f), "gossip");
        EXPECT_EQ(at(ReactionMoment::LISTENING, 0.0f), "hear_out");
    }
}

// INV-12: the shipped file itself has nothing to report.
TEST(PeopleLibrary, TheShippedFileReadsWithoutAWarning_1843)
{
    Logger::clearEntries();
    const PeopleLibrary people = shippedPeople();
    EXPECT_EQ(countWarningsContaining(""), 0u);
    EXPECT_EQ(people.getDeeds().size(), 2u);
    EXPECT_EQ(people.getReactions().size(), 10u);
    const DeedKind& deed = people.getDeeds()[*people.findDeed("stall_knocked_over")];
    EXPECT_FLOAT_EQ(deed.goodness, -0.6f);
    EXPECT_FLOAT_EQ(deed.startle, 0.6f);
    EXPECT_FLOAT_EQ(deed.seenMetres, 20.0f);
    EXPECT_FLOAT_EQ(deed.heardMetres, 12.0f);
    EXPECT_FLOAT_EQ(deed.halfLifeSeconds, 300.0f);
}

TEST(PeopleLibrary, TheHighestPriorityGoesFirstAndLowScoresNever_1843)
{
    const PeopleLibrary people = peopleFrom(R"({"reactions": [
        {"name": "loud", "when": "meeting", "priority": 1, "base": 5.0},
        {"name": "urgent", "when": "meeting", "priority": 2, "base": 0.2},
        {"name": "hopeless", "when": "meeting", "priority": 3, "base": 0.05},
        {"name": "elsewhere", "when": "telling", "priority": 4, "base": 1.0}]})");
    for (std::uint32_t seed = 0; seed < 20; ++seed)
    {
        EXPECT_EQ(nameOfPick(people, {ReactionMoment::MEETING, 0, {}}, seed), "urgent");
    }
}

TEST(PeopleLibrary, NearEqualsAreDrawnInProportionToTheirScores_1843)
{
    const PeopleLibrary people = peopleFrom(R"({"reactions": [
        {"name": "best", "when": "meeting", "base": 1.0},
        {"name": "near", "when": "meeting", "base": 0.75},
        {"name": "far", "when": "meeting", "base": 0.65}]})");
    DeterministicLcgRng rng(5);
    std::map<std::string, int> count;
    for (int i = 0; i < 7000; ++i)
    {
        const auto picked = pickReaction(people, {ReactionMoment::MEETING, 0, {}}, rng);
        ASSERT_TRUE(picked.has_value());
        ++count[people.getReactions()[*picked].name];
    }
    EXPECT_EQ(count["far"], 0);
    EXPECT_NEAR(count["best"], 4000, 200);
    EXPECT_NEAR(count["near"], 3000, 200);
}

// ---------------------------------------------------------------------------
// INV-12: the file is untrusted input.
// ---------------------------------------------------------------------------

class PeopleFileTest : public ::testing::Test
{
protected:
    Testing::ScopedTempDir m_folder{"people_file"};
    PeopleLibrary m_people;

    bool load(const std::string& text)
    {
        const std::string path = (m_folder.path() / "people.json").string();
        std::ofstream(path, std::ios::binary) << text;
        Logger::clearEntries();
        return m_people.loadFromFile(path);
    }

    static std::size_t loggedLines() { return Logger::getEntries().size(); }

    /// @a count entries with the names "0", "1" and so on.
    static json manyNamed(std::size_t count)
    {
        json list = json::array();
        for (std::size_t i = 0; i < count; ++i)
        {
            list.push_back({{"name", std::to_string(i)}});
        }
        return list;
    }
};

TEST_F(PeopleFileTest, WithoutAFileThereIsNobodyToKnow_1843)
{
    Logger::clearEntries();
    EXPECT_FALSE(m_people.loadFromFile((m_folder.path() / "none.json").string()));
    EXPECT_EQ(loggedLines(), 1u);
    EXPECT_TRUE(m_people.getReactions().empty());
    EXPECT_FLOAT_EQ(m_people.personalityOrOrdinary("timid").courage, 0.0f);
    EXPECT_FLOAT_EQ(m_people.personalityOrOrdinary("timid").pace, 1.0f);
}

TEST_F(PeopleFileTest, AFileOverAMebibyteIsRefused_1843)
{
    const std::string good = R"({"deeds": [{"name": "theft"}]})";
    const std::string spaces(PeopleLibrary::MAX_FILE_BYTES - good.size(), ' ');
    EXPECT_TRUE(load(good + spaces)) << "a file of just the limit";
    EXPECT_TRUE(m_people.findDeed("theft").has_value());
    EXPECT_FALSE(load(good + spaces + " "));
    EXPECT_GE(loggedLines(), 1u);
    EXPECT_FALSE(m_people.findDeed("theft").has_value()) << "it still holds the last file";
}

TEST_F(PeopleFileTest, ANewerVersionOrNoObjectIsRefused_1843)
{
    EXPECT_FALSE(load(R"({"version": 2, "deeds": [{"name": "theft"}]})"));
    EXPECT_EQ(countWarningsContaining("newer"), 1u);
    EXPECT_TRUE(m_people.getDeeds().empty());
    for (const char* version : {"4294967296", "1e300", "1.5", "\"2\"", "null"})
    {
        EXPECT_FALSE(load(std::string("{\"version\": ") + version + "}")) << version;
        EXPECT_EQ(countWarningsContaining("newer"), 1u) << version;
    }
    EXPECT_TRUE(load("{\"version\": 1}"));
    EXPECT_FALSE(load("[1, 2]"));
    EXPECT_EQ(countWarningsContaining("not a JSON object"), 1u);
    EXPECT_FALSE(load("{\"deeds\": ["));
    EXPECT_GE(loggedLines(), 1u);
}

TEST_F(PeopleFileTest, PastItsMostEntriesTheRestIsLeftOut_1843)
{
    json reactions = manyNamed(PeopleLibrary::MAX_REACTIONS + 5);
    for (int i = 0; i < 20; ++i)
    {
        reactions[0]["lines"].push_back("line." + std::to_string(i));
    }
    const json file = {{"personalities", manyNamed(PeopleLibrary::MAX_PERSONALITIES + 5)},
                       {"deeds", manyNamed(PeopleLibrary::MAX_DEEDS + 5)},
                       {"reactions", reactions}};
    ASSERT_TRUE(load(file.dump()));
    EXPECT_EQ(m_people.getPersonalities().size(), PeopleLibrary::MAX_PERSONALITIES);
    EXPECT_EQ(m_people.getDeeds().size(), PeopleLibrary::MAX_DEEDS);
    EXPECT_EQ(m_people.getReactions().size(), PeopleLibrary::MAX_REACTIONS);
    EXPECT_EQ(m_people.getReactions()[0].lines.size(), Reaction::MAX_LINES);
    EXPECT_EQ(countWarningsContaining("is cut short"), 4u);
}

TEST_F(PeopleFileTest, ABadListIsOneLineInTheLog_1843)
{
    json reaction = {{"name", "r"}};
    for (int i = 0; i < 30; ++i)
    {
        reaction["deeds"].push_back("deed " + std::to_string(i));
        reaction["deeds"].push_back(i);
    }
    ASSERT_TRUE(load(json({{"reactions", json::array({reaction})}}).dump()));
    EXPECT_EQ(countWarningsContaining("which is not there"), 1u);
    EXPECT_EQ(countWarningsContaining("\"deeds\""), 1u);
}

TEST_F(PeopleFileTest, NumbersOutsideTheirLimitsAreLimited_1843)
{
    const char* tooFar = R"({
        "personalities": [{"name": "a", "courage": -7, "temper": 7, "warmth": 1e30,
            "curiosity": -1e30, "talkativeness": 2, "mood": [-3, 3], "pace": 0}],
        "deeds": [{"name": "d", "goodness": -9, "startle": -1, "seen": 1e9, "heard": -5,
            "halfLife": 0}],
        "reactions": [{"name": "r", "priority": 1000000, "base": 1e9,
            "weights": {"temper": -1e9}, "opinion": [-5, 5], "pace": 100,
            "seconds": [-4, 1e9]}]})";
    ASSERT_TRUE(load(tooFar));
    EXPECT_EQ(countWarningsContaining("outside its limits"), 18u);
    const Personality& kind = m_people.getPersonalities().at(0);
    EXPECT_FLOAT_EQ(kind.courage, -1.0f);
    EXPECT_FLOAT_EQ(kind.temper, 1.0f);
    EXPECT_FLOAT_EQ(kind.warmth, 1.0f);
    EXPECT_FLOAT_EQ(kind.curiosity, -1.0f);
    EXPECT_FLOAT_EQ(kind.talkativeness, 1.0f);
    EXPECT_FLOAT_EQ(kind.usualPleasure, -1.0f);
    EXPECT_FLOAT_EQ(kind.usualExcitement, 1.0f);
    EXPECT_FLOAT_EQ(kind.pace, 0.5f);
    const DeedKind& deed = m_people.getDeeds().at(0);
    EXPECT_FLOAT_EQ(deed.goodness, -1.0f);
    EXPECT_FLOAT_EQ(deed.startle, 0.0f);
    EXPECT_FLOAT_EQ(deed.seenMetres, DeedKind::MAX_METRES);
    EXPECT_FLOAT_EQ(deed.heardMetres, 0.0f);
    EXPECT_FLOAT_EQ(deed.halfLifeSeconds, DeedKind::MIN_HALF_LIFE) << "it would divide by zero";
    const Reaction& reaction = m_people.getReactions().at(0);
    EXPECT_EQ(reaction.priority, Reaction::MAX_PRIORITY);
    EXPECT_FLOAT_EQ(reaction.base, Reaction::MAX_WEIGHT);
    EXPECT_FLOAT_EQ(reaction.weights[1], -Reaction::MAX_WEIGHT);
    EXPECT_EQ(reaction.opinion, glm::vec2(-1.0f, 1.0f));
    EXPECT_FLOAT_EQ(reaction.pace, Reaction::MAX_PACE);
    EXPECT_EQ(reaction.seconds, glm::vec2(0.0f, Reaction::MAX_SECONDS));
}

TEST_F(PeopleFileTest, ABrokenEntryCostsOnlyItself_1843)
{
    const char* broken = R"({
        "personalities": [7, {"courage": 1}, {"name": 5}, {"name": "ok", "courage": "much"},
            {"name": "ok", "courage": 1}, null, {"name": "last", "courage": 0.5}],
        "deeds": "none",
        "reactions": [{"name": "r", "when": "never"}, {"name": "s", "look": 3},
            {"name": "good", "when": "deed", "deeds": ["theft", 4], "weights": {"height": 1},
             "seconds": [5, 2], "lines": [1, "people.good.1"]}]})";
    ASSERT_TRUE(load(broken));
    ASSERT_EQ(m_people.getPersonalities().size(), 2u);
    EXPECT_FLOAT_EQ(m_people.personalityOrOrdinary("ok").courage, 0.0f);
    EXPECT_FLOAT_EQ(m_people.personalityOrOrdinary("last").courage, 0.5f);
    EXPECT_TRUE(m_people.getDeeds().empty());
    ASSERT_EQ(m_people.getReactions().size(), 1u);
    const Reaction& good = m_people.getReactions()[0];
    EXPECT_EQ(good.name, "good");
    EXPECT_EQ(good.seconds, Reaction().seconds);
    EXPECT_EQ(good.lines, std::vector<std::string>{"people.good.1"});
    EXPECT_EQ(countWarningsContaining("it has no name"), 4u);
    EXPECT_EQ(countWarningsContaining("is taken"), 1u);
    EXPECT_EQ(countWarningsContaining("is not a word it can be"), 2u);
    EXPECT_EQ(countWarningsContaining("'theft', which is not there"), 1u);
    EXPECT_EQ(countWarningsContaining("no score depends on"), 1u);
}

// INV-15
TEST_F(PeopleFileTest, NobodyCanBeToldToAttack_1843)
{
    const char* text = R"({"reactions": [
        {"name": "fight", "move": "attack"}, {"name": "flee", "move": "away"}]})";
    ASSERT_TRUE(load(text));
    ASSERT_EQ(m_people.getReactions().size(), 1u);
    EXPECT_EQ(m_people.getReactions()[0].name, "flee");
    EXPECT_EQ(m_people.getReactions()[0].move, ReactionMove::AWAY);
    EXPECT_EQ(countWarningsContaining("\"move\" is not a word it can be"), 1u);
}

} // namespace
} // namespace Vestige::Test
