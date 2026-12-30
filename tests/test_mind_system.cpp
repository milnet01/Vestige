// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_mind_system.cpp
/// @brief People notice deeds, remember them and choose a reaction, run through an
///        engine (3D_E-1843).
#include "character_test_fixture.h"
#include "people_test_helpers.h"
#include "test_helpers.h"

#include "animation/motion_matching_component.h"
#include "editor/play_snapshot.h"
#include "mind/mind_component.h"
#include "navigation/nav_agent_component.h"
#include "renderer/camera.h"
#include "systems/mind_system.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iostream>
#include <string>
#include <tuple>
#include <vector>

namespace Vestige::Test
{
namespace
{

using Testing::countWarningsContaining;

const char* const KINDS[] = {"timid", "proud", "kind", "curious", "unmoved"};

class MindSystemTest : public CharacterTest
{
protected:
    static constexpr int A_SECOND = 60;  // in frames
    /// By this frame everybody has taken a deed in: the longest delay and one more.
    static constexpr int TAKEN_IN = 26;

    MindSystem* m_minds = nullptr;

    void registerFirstSystems() override
    {
        m_minds = m_engine.getSystemRegistry().registerSystem<MindSystem>();
    }

    void SetUp() override
    {
        CharacterTest::SetUp();
        if (!IsSkipped())
        {
            ASSERT_TRUE(m_minds->loadPeople(shippedPeopleFile()));
            m_engine.getCamera().setPosition(glm::vec3(0.0f, 1.7f, 0.0f));
        }
    }

    /// Somebody who stands there and faces +Z, or turned by @a yaw degrees. A mind
    /// needs no figure to notice and choose.
    MindComponent* addPerson(const glm::vec3& position, const std::string& personality = "proud",
                             float yaw = 0.0f)
    {
        Entity* person = m_scene->createEntity("Person");
        person->transform.position = position;
        person->transform.rotation.y = yaw;
        auto* mind = person->addComponent<MindComponent>();
        mind->personality = personality;
        return mind;
    }

    /// @a count people of the five kinds in turn, in rings round the origin, facing it.
    std::vector<MindComponent*> addCrowd(int count)
    {
        std::vector<MindComponent*> crowd;
        for (int i = 0; i < count; ++i)
        {
            const float turn = 360.0f * static_cast<float>(i) / static_cast<float>(count);
            const float radius = 4.0f + static_cast<float>(i % 8);
            const float angle = glm::radians(turn);
            crowd.push_back(addPerson(-radius * glm::vec3(std::sin(angle), 0.0f, std::cos(angle)),
                                      KINDS[i % 5], turn));
        }
        return crowd;
    }

    /// A box that stands still. Its top is at @a height.
    Entity* addWall(const glm::vec3& foot, const glm::vec3& halfSize,
                    BodyMotionType motion = BodyMotionType::STATIC)
    {
        Entity* wall = m_scene->createEntity("Wall");
        wall->transform.position = foot + glm::vec3(0.0f, halfSize.y, 0.0f);
        auto* body = wall->addComponent<RigidBody>();
        body->motionType = motion;
        body->shapeSize = halfSize;
        return wall;
    }

    /// Gives somebody a figure to look at: a mesh as tall as a person, hung below it.
    /// The physics world makes a fixed box of it.
    void addFigure(Entity& person)
    {
        Entity* figure = m_scene->createEntity("Figure");
        ASSERT_TRUE(m_scene->reparentEntity(figure->getId(), person.getId()));
        figure->transform.position = glm::vec3(0.0f, 0.9f, 0.0f);
        figure->transform.scale = glm::vec3(0.5f, 1.8f, 0.5f);
        figure->addComponent<MeshRenderer>(m_resources.getCubeMesh(), nullptr);
    }

    void doDeed(const std::string& name, std::uint32_t doer, std::uint32_t whom,
                const glm::vec3& position = glm::vec3(0.0f))
    {
        DeedEvent deed;
        deed.deed = name;
        deed.doer = doer;
        deed.whom = whom;
        deed.position = position;
        m_engine.getEventBus().publish(deed);
    }

    void knockOver(const glm::vec3& position = glm::vec3(0.0f), std::uint32_t whom = 0)
    {
        doDeed("stall_knocked_over", MindRef::PLAYER, whom, position);
    }

    std::string reactionOf(const MindComponent& mind) const
    {
        return mind.state.reaction
                   ? m_minds->getPeople().getReactions()[mind.state.reaction->reaction].name
                   : "nothing";
    }

    static bool knowsThePlayerDidIt(const MindComponent& mind)
    {
        return std::any_of(mind.state.memory.begin(), mind.state.memory.end(),
                           [](const MemoryNote& note) { return note.doer == MindRef::PLAYER; });
    }

    /// The turns taken in @a seconds.
    int turnsIn(int seconds)
    {
        int turns = 0;
        for (int i = 0; i < seconds * A_SECOND; ++i)
        {
            frame();
            turns += m_minds->getLastThinkerCount();
        }
        return turns;
    }
};

TEST_F(MindSystemTest, AWitnessTakesADeedInAndReacts_1843)
{
    MindComponent* proud = addPerson({0.0f, 0.0f, -5.0f}, "proud");
    frames(5);
    knockOver({0.0f, 0.0f, 0.0f}, 77);
    frames(10);  // its delay is at least 0.2 s
    EXPECT_EQ(proud->state.memory.size(), 0u) << "it knew at once";
    frames(TAKEN_IN - 10);
    ASSERT_EQ(proud->state.memory.size(), 1u);
    const MemoryNote& note = *proud->state.memory.begin();
    EXPECT_EQ(note.doer, MindRef::PLAYER);
    EXPECT_EQ(note.whom, 77u);
    EXPECT_EQ(note.strength, 255);
    EXPECT_EQ(note.getSource(), NoteSource::SEEN);
    EXPECT_LT(proud->state.mood.pleasure, -0.25f);
    EXPECT_GT(proud->state.mood.excitement, 0.05f);

    ASSERT_EQ(reactionOf(*proud), "scold");
    EXPECT_EQ(proud->state.reaction->about.doer, MindRef::PLAYER);
    frames(5 * A_SECOND + 5);  // it lasts at most 5 s
    EXPECT_EQ(reactionOf(*proud), "nothing");
    EXPECT_EQ(proud->state.memory.size(), 1u) << "it forgot with the end of its reaction";
}

// Who has its back to it, or is far off, hears it at most.
TEST_F(MindSystemTest, WhatItSeesAndHearsDependsOnWhereItStands_1843)
{
    MindComponent* aside = addPerson({5.0f, 0.0f, 0.0f});          // it is 90 degrees round
    MindComponent* turned = addPerson({0.0f, 0.0f, 5.0f});         // faces away
    MindComponent* farTurned = addPerson({0.0f, 0.0f, 14.0f});     // likewise, too far to hear
    MindComponent* farOff = addPerson({0.0f, 0.0f, -21.0f});       // faces it
    MindComponent* seesFar = addPerson({0.0f, 0.0f, -19.0f});
    frames(2);
    knockOver();
    frames(TAKEN_IN);
    EXPECT_TRUE(knowsThePlayerDidIt(*aside));
    EXPECT_TRUE(knowsThePlayerDidIt(*seesFar));
    EXPECT_EQ(farTurned->state.memory.size(), 0u) << "it has eyes in its back";
    EXPECT_EQ(farOff->state.memory.size(), 0u);
    ASSERT_EQ(turned->state.memory.size(), 1u);
    const MemoryNote& heard = *turned->state.memory.begin();
    EXPECT_EQ(heard.doer, MindRef::NOBODY);
    EXPECT_EQ(heard.getSource(), NoteSource::HEARD);
    EXPECT_NEAR(heard.strength, 128, 1);
    ASSERT_TRUE(turned->state.reaction.has_value()) << "a noise is nothing to react to";
    EXPECT_EQ(turned->state.reaction->about.doer, MindRef::NOBODY);
}

// INV-5. The thing itself, other people and what lies about hide nothing.
TEST_F(MindSystemTest, AWallHidesWhoDidIt_1843)
{
    MindComponent* open = addPerson({4.0f, 0.0f, -5.0f});
    MindComponent* behindWall = addPerson({-4.0f, 0.0f, -5.0f});
    addWall({-2.0f, 0.0f, -2.5f}, {0.8f, 1.5f, 0.1f});
    // Between "open" and the deed: a crate, and somebody with a body of their own.
    addWall({2.0f, 0.0f, -2.5f}, {0.4f, 1.0f, 0.1f}, BodyMotionType::DYNAMIC);
    auto* body = addPerson({3.0f, 0.0f, -3.75f})->getOwner()->addComponent<RigidBody>();
    body->motionType = BodyMotionType::KINEMATIC;
    body->shapeSize = glm::vec3(0.3f, 1.7f, 0.3f);
    // The stall is a fixed thing here, and all round the place of the deed.
    const Entity* stall = addWall({0.0f, 0.0f, 0.0f}, {0.4f, 0.8f, 0.4f});
    frames(5);
    knockOver({0.0f, 0.0f, 0.0f}, stall->getId());
    frames(TAKEN_IN);
    EXPECT_TRUE(knowsThePlayerDidIt(*open));
    EXPECT_FALSE(knowsThePlayerDidIt(*behindWall)) << "it sees through a wall";
    EXPECT_EQ(behindWall->state.memory.size(), 1u) << "it heard nothing";
}

// INV-5. A person's mesh or body can be a fixed box, with its eyes inside. All of
// these are too far off to hear anything.
TEST_F(MindSystemTest, PeopleWithFixedBoxesHideNothing_1843)
{
    MindComponent* plain = addPerson({0.0f, 0.0f, -16.0f});
    addFigure(*plain->getOwner());
    MindComponent* walkerOff = addPerson({-6.0f, 0.0f, -14.0f});
    addFigure(*walkerOff->getOwner());
    walkerOff->getOwner()->addComponent<MotionMatchingComponent>()->setEnabled(false);
    MindComponent* fixedBody = addPerson({6.0f, 0.0f, -14.0f});
    fixedBody->getOwner()->addComponent<RigidBody>()->shapeSize = glm::vec3(0.3f, 1.8f, 0.3f);

    // One looks past somebody with a mind, one past a walker without.
    MindComponent* pastPerson = addPerson({16.0f, 0.0f, 0.0f}, "proud", -90.0f);
    addFigure(*addPerson({8.0f, 0.0f, 0.0f})->getOwner());
    MindComponent* pastWalker = addPerson({-16.0f, 0.0f, 0.0f}, "proud", 90.0f);
    Entity* walker = m_scene->createEntity("Walker");
    walker->transform.position = glm::vec3(-8.0f, 0.0f, 0.0f);
    walker->addComponent<NavAgentComponent>();
    addFigure(*walker);
    // The control: the same figure below something that is nobody.
    MindComponent* pastStatue = addPerson({11.0f, 0.0f, -11.0f}, "proud", -45.0f);
    Entity* statue = m_scene->createEntity("Statue");
    statue->transform.position = glm::vec3(5.5f, 0.0f, -5.5f);
    addFigure(*statue);

    frames(A_SECOND);
    knockOver();
    frames(TAKEN_IN);
    EXPECT_TRUE(knowsThePlayerDidIt(*plain)) << "its own mesh blinds it";
    EXPECT_TRUE(knowsThePlayerDidIt(*walkerOff)) << "its own mesh blinds it";
    EXPECT_TRUE(knowsThePlayerDidIt(*fixedBody)) << "its own body blinds it";
    EXPECT_TRUE(knowsThePlayerDidIt(*pastPerson)) << "a person hides the deed";
    EXPECT_TRUE(knowsThePlayerDidIt(*pastWalker)) << "a walker hides the deed";
    EXPECT_FALSE(knowsThePlayerDidIt(*pastStatue)) << "a figure has no fixed box here";
}

// A thing that lies on the ground can have its middle a little below it.
TEST_F(MindSystemTest, ADeedJustBelowTheGroundIsSeenFromAfar_1843)
{
    MindComponent* person = addPerson({0.0f, 0.0f, -19.0f});
    frames(2);
    knockOver({0.0f, -0.05f, 0.0f});
    frames(TAKEN_IN);
    EXPECT_TRUE(knowsThePlayerDidIt(*person)) << "the ground hides it";
}

TEST_F(MindSystemTest, WhoDidItIsNoWitness_1843)
{
    MindComponent* doer = addPerson({0.0f, 0.0f, -1.0f});
    MindComponent* other = addPerson({0.0f, 0.0f, -5.0f});
    frame();
    doDeed("stall_knocked_over", doer->getOwner()->getId(), 0);
    frames(TAKEN_IN);
    EXPECT_EQ(doer->state.memory.size(), 0u);
    EXPECT_EQ(other->state.memory.size(), 1u);
}

// INV-8
TEST_F(MindSystemTest, TwoHundredWitnessesTakeTurns_1843)
{
    const std::vector<MindComponent*> crowd = addCrowd(200);
    frames(A_SECOND);
    knockOver();
    EXPECT_EQ(m_minds->getPendingCount(), crowd.size());
    int rays = 0;
    for (int i = 0; i < A_SECOND; ++i)
    {
        frame();
        rays += m_minds->getLastRayCount();
        ASSERT_LE(m_minds->getLastRayCount(), 16) << "in frame " << i;
        ASSERT_LE(m_minds->getLastThinkerCount(), 16) << "in frame " << i;
    }
    EXPECT_EQ(rays, 200);
    for (std::size_t i = 0; i < crowd.size(); ++i)
    {
        EXPECT_TRUE(knowsThePlayerDidIt(*crowd[i])) << i;
        EXPECT_FALSE(crowd[i]->state.news.has_value()) << i << " never got its turn";
    }
}

TEST_F(MindSystemTest, FarFromTheCameraPeopleThinkLessOften_1843)
{
    addPerson({0.0f, 0.0f, 10.0f});
    frame();
    const int nearTurns = turnsIn(6);
    m_engine.getCamera().setPosition(glm::vec3(0.0f, 1.7f, 50.0f));
    const int middleTurns = turnsIn(6);
    m_engine.getCamera().setPosition(glm::vec3(0.0f, 1.7f, 90.0f));
    const int farTurns = turnsIn(6);
    EXPECT_NEAR(nearTurns, 30, 3);  // a turn waits for the next whole frame
    EXPECT_NEAR(middleTurns, 6, 1);
    EXPECT_NEAR(farTurns, 2, 1);
}

TEST_F(MindSystemTest, WhenTooMuchHappensTheNewestIsLost_1843)
{
    addCrowd(100);
    frame();
    Logger::clearEntries();
    for (int i = 0; i < 7; ++i)
    {
        knockOver(glm::vec3(0.0f), static_cast<std::uint32_t>(1000 + i));
    }
    EXPECT_EQ(m_minds->getPendingCount(), MindSystem::MAX_PENDING);
    EXPECT_EQ(countWarningsContaining("Too much happens at once"), 1u);
}

TEST_F(MindSystemTest, ADeedNobodyDefinedIsToldOnceAndIgnored_1843)
{
    const MindComponent* person = addPerson({0.0f, 0.0f, -2.0f});
    frame();
    Logger::clearEntries();
    doDeed("juggling", MindRef::PLAYER, 0);
    doDeed("juggling", MindRef::PLAYER, 0);
    doDeed("singing", MindRef::PLAYER, 0);
    EXPECT_EQ(countWarningsContaining("has no deed"), 2u);
    frames(TAKEN_IN);
    EXPECT_EQ(person->state.memory.size(), 0u);
}

// Everybody takes in all of them in one long frame, before anybody's turn.
TEST_F(MindSystemTest, OfSeveralDeedsBeforeATurnTheWeightiestCounts_1843)
{
    Testing::ScopedTempDir folder("mind_several_deeds");
    const std::string path = (folder.path() / "people.json").string();
    const char* text = R"({
        "deeds": [{"name": "big", "seen": 20}, {"name": "small", "seen": 20},
                  {"name": "dull", "seen": 20}],
        "reactions": [
            {"name": "stare", "deeds": ["big"], "priority": 2, "base": 1, "seconds": [1, 1]},
            {"name": "shrug", "deeds": ["small"], "priority": 1, "base": 1, "seconds": [1, 1]}]})";
    std::ofstream(path, std::ios::binary) << text;
    ASSERT_TRUE(m_minds->loadPeople(path));
    const MindComponent* person = addPerson({0.0f, 0.0f, -2.0f});
    const auto afterAll = [&](const std::vector<const char*>& deeds)
    {
        frames(2 * A_SECOND);  // the last reaction ends
        std::uint32_t whom = 100;
        for (const char* deed : deeds)
        {
            doDeed(deed, MindRef::PLAYER, ++whom);
        }
        m_minds->update(0.5f);
        return reactionOf(*person);
    };
    EXPECT_EQ(afterAll({"big", "small"}), "stare") << "a trifle took its place";
    EXPECT_EQ(afterAll({"small", "big"}), "stare");
    EXPECT_EQ(afterAll({"small", "dull"}), "shrug") << "what it does not react to took its place";
    ASSERT_EQ(afterAll({"big", "big"}), "stare");
    EXPECT_EQ(person->state.reaction->about.whom, 102u) << "of equals the later one counts";
    // Big and small, each done to two things, and dull to one.
    EXPECT_EQ(person->state.memory.size(), 5u) << "it remembers them all";
}

// A scold must not be broken off by something of less weight, but by the like.
TEST_F(MindSystemTest, OnlyWhatWeighsAsMuchInterruptsAReaction_1843)
{
    Testing::ScopedTempDir folder("mind_priorities");
    const std::string path = (folder.path() / "people.json").string();
    const char* text = R"({
        "deeds": [{"name": "big", "seen": 20}, {"name": "small", "seen": 20}],
        "reactions": [
            {"name": "stare", "deeds": ["big"], "priority": 2, "base": 1, "seconds": [5, 5]},
            {"name": "shrug", "deeds": ["small"], "priority": 1, "base": 1, "seconds": [5, 5]}]})";
    std::ofstream(path, std::ios::binary) << text;
    ASSERT_TRUE(m_minds->loadPeople(path));
    const MindComponent* person = addPerson({0.0f, 0.0f, -2.0f});
    frame();
    doDeed("small", MindRef::PLAYER, 0);
    frames(TAKEN_IN);
    ASSERT_EQ(reactionOf(*person), "shrug");
    doDeed("big", MindRef::PLAYER, 0);
    frames(TAKEN_IN);
    ASSERT_EQ(reactionOf(*person), "stare");
    const double end = person->state.reaction->until;
    doDeed("small", MindRef::PLAYER, 0);
    frames(TAKEN_IN);
    EXPECT_EQ(reactionOf(*person), "stare") << "a trifle broke it off";
    doDeed("big", MindRef::PLAYER, 0);
    frames(TAKEN_IN);
    EXPECT_EQ(reactionOf(*person), "stare");
    EXPECT_GT(person->state.reaction->until, end) << "the same again did not start it anew";
}

// INV-9
TEST_F(MindSystemTest, NothingIsAllocatedInAFrame_1843)
{
    addCrowd(40);
    frames(A_SECOND);
    std::size_t total = 0;
    for (int i = 0; i < 2 * A_SECOND; ++i)
    {
        if (i == 30)
        {
            knockOver();  // raising it may allocate; the frames after it may not
        }
        m_engine.getSceneManager().update(DT);
        AllocationCounter counter;
        m_minds->update(DT);
        total += counter.count();
    }
    EXPECT_EQ(total, 0u);
}

/// What somebody began to do in one frame: the frame, who (by place) and what.
using Chronicle = std::vector<std::tuple<int, std::size_t, std::string>>;

// INV-10. Every run makes the people anew, so their entities have other numbers
// and other addresses.
TEST_F(MindSystemTest, TheSameSeedGivesTheSameScene_1843)
{
    const auto run = [this](std::uint32_t seed)
    {
        const std::vector<MindComponent*> crowd = addCrowd(20);
        frame();
        m_minds->setSeed(seed);
        Chronicle chronicle;
        std::vector<std::string> before(crowd.size(), "nothing");
        for (int i = 0; i < 6 * A_SECOND; ++i)
        {
            if (i == 20)
            {
                knockOver();
            }
            frame();
            for (std::size_t person = 0; person < crowd.size(); ++person)
            {
                const std::string now = reactionOf(*crowd[person]);
                if (now != before[person])
                {
                    chronicle.emplace_back(i, person, now);
                    before[person] = now;
                }
            }
        }
        for (const MindComponent* mind : crowd)
        {
            m_scene->removeEntity(mind->getOwner()->getId());
        }
        return chronicle;
    };
    const Chronicle first = run(7);
    EXPECT_GE(first.size(), 20u) << "somebody did nothing";
    EXPECT_EQ(run(7), first);
    EXPECT_NE(run(8), first);
}

// INV-11. The deed done just before Stop is still on its way when Play ends.
TEST_F(MindSystemTest, AfterStopNobodyRemembersAnything_1843)
{
    const std::uint32_t id = addPerson({0.0f, 0.0f, -5.0f}, "kind")->getOwner()->getId();
    m_scene->rebuildEntityIndex();
    PlaySnapshot before;
    ASSERT_TRUE(before.capture(*m_scene, m_resources));
    const auto mindNow = [&]()
    { return m_scene->findEntityById(id)->getComponent<MindComponent>(); };
    frame();
    knockOver();
    frames(TAKEN_IN);
    ASSERT_EQ(mindNow()->state.memory.size(), 1u);
    knockOver(glm::vec3(0.0f), 5);

    setPlaying(false);
    EXPECT_EQ(mindNow()->state.memory.size(), 0u);
    EXPECT_FLOAT_EQ(mindNow()->state.mood.pleasure, 0.0f);
    EXPECT_FALSE(mindNow()->state.reaction.has_value());
    knockOver();  // nobody lives in Edit mode
    EXPECT_EQ(m_minds->getPendingCount(), 0u);
    ASSERT_TRUE(before.restore(*m_scene, m_resources));
    ASSERT_NE(mindNow(), nullptr);
    EXPECT_EQ(mindNow()->personality, "kind");

    setPlaying(true);
    frames(A_SECOND);
    EXPECT_EQ(mindNow()->state.memory.size(), 0u) << "it remembers the Play before";
    knockOver();
    frames(TAKEN_IN);
    EXPECT_EQ(reactionOf(*mindNow()), "care") << "nobody notices anything in the second Play";
}

// INV-11. The same people, met again in a scene that is loaded.
TEST_F(MindSystemTest, ALoadedSceneStartsEverybodyAfresh_1843)
{
    MindComponent* person = addPerson({0.0f, 0.0f, -5.0f});
    frame();
    knockOver();
    frames(TAKEN_IN);
    ASSERT_EQ(person->state.memory.size(), 1u);
    knockOver(glm::vec3(0.0f), 5);
    ASSERT_EQ(m_minds->getPendingCount(), 1u);

    m_engine.getEventBus().publish(SceneLoadedEvent(m_scene));
    EXPECT_EQ(m_minds->getPendingCount(), 0u) << "a deed of the last scene is on its way";
    frames(TAKEN_IN);
    EXPECT_EQ(person->state.memory.size(), 0u) << "it remembers the last scene";
    EXPECT_FALSE(person->state.reaction.has_value());
}

// Somebody whose memory never fades would never be forgiven.
TEST_F(MindSystemTest, FadedNotesGoAndTheMoodSettles_1843)
{
    MindComponent* person = addPerson({0.0f, 0.0f, -5.0f}, "kind");
    frame();
    knockOver();
    frames(TAKEN_IN);
    ASSERT_EQ(person->state.memory.size(), 1u);
    // 300 s, times 2^-0.9 for its warmth, five times over; in long frames.
    for (int i = 0; i < 90; ++i)
    {
        m_minds->update(10.0f);
    }
    EXPECT_EQ(person->state.memory.size(), 0u);
    EXPECT_NEAR(person->state.mood.pleasure, 0.0f, 0.001f);
    EXPECT_NEAR(person->state.mood.excitement, 0.0f, 0.001f);
}

// People can go while a deed is on its way to them.
TEST_F(MindSystemTest, AWitnessCanLeave_1843)
{
    const MindComponent* gone = addPerson({0.0f, 0.0f, -5.0f});
    const MindComponent* off = addPerson({1.0f, 0.0f, -5.0f});
    const MindComponent* stays = addPerson({2.0f, 0.0f, -5.0f});
    frame();
    knockOver();
    ASSERT_EQ(m_minds->getPendingCount(), 3u);
    ASSERT_TRUE(m_scene->removeEntity(gone->getOwner()->getId()));
    off->getOwner()->setActive(false);
    frames(TAKEN_IN);
    EXPECT_EQ(m_minds->getPendingCount(), 0u);
    EXPECT_EQ(off->state.memory.size(), 0u);
    EXPECT_EQ(stays->state.memory.size(), 1u);
}

// It asserts no time: machines differ. The numbers are for the log.
TEST_F(MindSystemTest, WhatItCosts_1843)
{
    using Clock = std::chrono::steady_clock;
    for (const int count : {20, 200})
    {
        const std::vector<MindComponent*> crowd = addCrowd(count);
        frames(A_SECOND);
        double total = 0.0;
        double slowest = 0.0;
        constexpr int FRAMES = 5 * A_SECOND;
        for (int i = 0; i < FRAMES; ++i)
        {
            m_engine.getSceneManager().update(DT);
            const Clock::time_point start = Clock::now();
            if (i == A_SECOND)
            {
                knockOver();
            }
            m_minds->update(DT);
            const double ms =
                std::chrono::duration<double, std::milli>(Clock::now() - start).count();
            total += ms;
            slowest = std::max(slowest, ms);
        }
        std::cout << "[ COST     ] MindSystem, " << count << " people: mean " << total / FRAMES
                  << " ms, slowest frame " << slowest << " ms\n";
        for (const MindComponent* mind : crowd)
        {
            EXPECT_GE(mind->state.memory.size(), 1u);
            ASSERT_TRUE(m_scene->removeEntity(mind->getOwner()->getId()));
        }
    }
}

} // namespace
} // namespace Vestige::Test
