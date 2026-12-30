// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file mind_system.h
/// @brief People notice deeds, remember them and choose how to react.
#pragma once

#include "core/i_system.h"
#include "core/scene_playback_gate.h"
#include "mind/mind_component.h"
#include "mind/people_library.h"

#include <glm/glm.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_set>
#include <vector>

namespace Vestige
{

class Engine;
class Entity;
class PhysicsWorld;
class Scene;
class SceneManager;

/// @brief Runs every MindComponent, only while the scene plays.
///
/// A DeedEvent on the event bus is put to the people within sight or hearing.
/// Each takes it in a moment later, if no wall is in the way, as a note in its
/// memory and a change of its mood. People then think in turns, a few in each
/// frame, and pick a reaction from people.json. It runs before CrowdSystem, so
/// that somebody who decides to walk sets out in the same frame.
class MindSystem : public ISystem
{
public:
    static constexpr int MAX_THINKERS_PER_FRAME = 16;
    static constexpr int MAX_RAYS_PER_FRAME = 16;
    /// The most deeds-to-witnesses that wait at once; past it the newest is lost.
    static constexpr std::size_t MAX_PENDING = 512;

    // -- ISystem interface --
    const std::string& getSystemName() const override { return m_name; }
    bool initialize(Engine& engine) override;
    void shutdown() override;
    void update(float deltaTime) override;
    void onSceneLoad(Scene& scene) override;
    void onSceneUnload(Scene& scene) override;

    /// @brief Reads people.json from another place. Everybody starts afresh.
    /// @return False when it cannot be used; then nobody reacts to anything.
    bool loadPeople(const std::string& path);

    /// @brief What people.json said. Valid as long as this system.
    const PeopleLibrary& getPeople() const { return m_people; }

    /// @brief Starts everybody's memory, turns and chance afresh, each person's
    ///        from this number and its place in the scene's order.
    void setSeed(std::uint32_t seed);

    /// @brief How many people thought in the last update.
    int getLastThinkerCount() const { return m_thinkerCount; }
    /// @brief How many lines of sight the last update tested.
    int getLastRayCount() const { return m_rayCount; }
    /// @brief How many deeds wait to be taken in by a witness.
    std::size_t getPendingCount() const { return m_pending.size(); }

private:
    struct Person
    {
        Entity* entity = nullptr;
        MindComponent* mind = nullptr;
    };

    /// A deed on its way into the mind of one witness.
    struct Pending
    {
        std::uint32_t witness = 0;  ///< Its entity.
        double due = 0.0;           ///< When it takes the deed in (seconds of play).
        bool maySee = false;        ///< Near enough and faces it, if nothing is between.
        bool hears = false;
        KnownDeed deed;  ///< With the doer, whom it may not get to know.
    };

    void onDeed(const DeedEvent& event);
    void startAfresh();
    void startMind(MindComponent& mind, std::uint32_t place) const;
    void gatherPeople(Scene& scene);
    void takeInDeeds(Scene& scene);
    /// @return False when it must wait for a later frame.
    bool takeIn(Scene& scene, const Pending& pending);
    void remember(MindComponent& mind, const Pending& pending, bool sees) const;
    bool isInSight(Scene& scene, const Entity& person, const Pending& pending) const;
    void takeTurns();
    bool isDue(const Person& person) const;
    void think(MindComponent& mind) const;
    void react(MindComponent& mind, const Personality& personality,
               const KnownDeed& deed) const;
    MindSituation situationAfter(const KnownDeed& deed, const MindState& state,
                                 const Personality& personality) const;
    void letMoodRest(MindComponent& mind, const Personality& personality) const;
    /// The time in the unit of MemoryNote::when.
    std::uint32_t tenths() const { return static_cast<std::uint32_t>(m_now * 10.0); }

    static inline const std::string m_name = "Mind";

    Engine* m_engine = nullptr;
    SceneManager* m_scenes = nullptr;
    const PhysicsWorld* m_physics = nullptr;
    ScenePlaybackGate m_playbackGate;
    SubscriptionId m_deedSubscription = 0;

    PeopleLibrary m_people;
    std::uint32_t m_seed = 1;
    std::uint32_t m_play = 1;  ///< Counts the fresh starts; see MindState::play.
    double m_now = 0.0;        ///< Seconds of play since the last of them.

    std::vector<Person> m_present;  ///< In the scene's order. Valid during one call only.
    std::vector<Pending> m_pending;
    std::size_t m_nextTurn = 0;  ///< In m_present: who comes first in the next frame.
    int m_thinkerCount = 0;
    int m_rayCount = 0;

    bool m_hasToldOfTooMany = false;               ///< In this Play.
    std::unordered_set<std::string> m_unknownDeeds;  ///< Names the log has had.
};

} // namespace Vestige
