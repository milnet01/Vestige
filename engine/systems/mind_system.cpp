// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file mind_system.cpp
/// @brief MindSystem implementation.
#include "systems/mind_system.h"

#include "animation/motion_matching_component.h"
#include "core/engine.h"
#include "core/engine_paths.h"
#include "core/logger.h"
#include "navigation/nav_agent_component.h"
#include "physics/jolt_helpers.h"
#include "physics/physics_layers.h"
#include "physics/physics_world.h"
#include "physics/surface_material.h"
#include "renderer/camera.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"

#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Body/BodyFilter.h>

#include <cmath>
#include <optional>

namespace Vestige
{

namespace
{

// People who are near the camera think often, the others less so.
constexpr float NEAR_METRES = 20.0f;
constexpr float MIDDLE_METRES = 60.0f;
constexpr double NEAR_TURN = 0.2;  ///< Seconds between two turns.
constexpr double MIDDLE_TURN = 1.0;
constexpr double FAR_TURN = 3.0;

/// How long a witness takes to grasp what happened (s).
constexpr float LEAST_DELAY = 0.2f;
constexpr float MOST_DELAY = 0.4f;

/// How far to either side of where it faces a person sees (degrees).
constexpr float VIEW_HALF_ANGLE = 100.0f;
/// Nearer than this a deed is at its feet, in no direction (m).
constexpr float AT_ITS_FEET = 0.01f;

constexpr float EYE_SHARE = 0.9f;   ///< How high the eyes are, of a Nav Agent's height.
constexpr float EYE_HEIGHT = 1.6f;  ///< Of a person without one (m).

/// A line of sight ends this far above the deed and short of that (m): the ground
/// it was done on must not hide it, nor when the place lies a little below it.
constexpr float SIGHT_MARGIN = 0.1f;

/// The strength of the note of who only heard it.
constexpr std::uint8_t HEARD_STRENGTH = MemoryNote::FULL_STRENGTH / 2 + 1;

/// How many unknown names the log gets, in case a script makes them up.
constexpr std::size_t MAX_UNKNOWN_DEEDS = 64;

/// A start for one person's chance, unlike that of its neighbours.
std::uint32_t personalSeed(std::uint32_t seed, std::uint32_t place)
{
    std::uint32_t mixed = seed ^ (place * 0x9E3779B9u);
    mixed ^= mixed >> 16;
    mixed *= 0x85EBCA6Bu;
    mixed ^= mixed >> 13;
    mixed *= 0xC2B2AE35u;
    return mixed ^ (mixed >> 16);
}

glm::vec3 eyesOf(const Entity& person)
{
    const auto* agent = person.getComponent<NavAgentComponent>();
    const float height = agent ? EYE_SHARE * agent->height : EYE_HEIGHT;
    return person.getWorldPosition() + glm::vec3(0.0f, height, 0.0f);
}

/// Whether a place is in front of a person, or not far enough round to be behind it.
bool isFacing(const Entity& person, const glm::vec3& place)
{
    const glm::mat4 world = person.getWorldMatrix();
    const glm::vec2 ahead(world[2].x, world[2].z);
    const glm::vec2 toPlace(place.x - world[3].x, place.z - world[3].z);
    const float lengths = glm::length(ahead) * glm::length(toPlace);
    if (lengths <= AT_ITS_FEET)
    {
        return true;
    }
    return glm::dot(ahead, toPlace) >= lengths * std::cos(glm::radians(VIEW_HALF_ANGLE));
}

/// Whether an entity is somebody who walks or thinks, so not a part of the scenery.
bool isSomebody(const Entity& entity)
{
    return entity.hasComponent<MindComponent>() || entity.hasComponent<NavAgentComponent>()
        || entity.hasComponent<MotionMatchingComponent>();
}

/// What hides a deed: what stands still, but not the thing the deed was done to, nor
/// people. A person whose mesh has a fixed box would else look out from inside it.
class SightBlockers final : public JPH::BodyFilter
{
public:
    SightBlockers(Scene& scene, std::uint32_t whom) : m_scene(scene), m_whom(whom) {}

    bool ShouldCollideLocked(const JPH::Body& body) const override
    {
        return body.GetObjectLayer() == ObjectLayers::STATIC && !body.IsSensor()
            && !isSeenPast(unpackEntity(body.GetUserData()));
    }

private:
    /// Whether an entity belongs to somebody, or to the thing the deed was done to.
    bool isSeenPast(std::uint32_t entity) const
    {
        for (const Entity* part = m_scene.findEntityById(entity); part; part = part->getParent())
        {
            if ((m_whom != MindRef::NOBODY && part->getId() == m_whom) || isSomebody(*part))
            {
                return true;
            }
        }
        return false;
    }

    Scene& m_scene;
    std::uint32_t m_whom;
};

} // namespace

bool MindSystem::initialize(Engine& engine)
{
    m_engine = &engine;
    m_scenes = &engine.getSceneManager();
    m_physics = &engine.getPhysicsWorld();
    m_pending.reserve(MAX_PENDING);
    loadPeople(peopleFilePath(engine.getAssetPath()));
    m_playbackGate.attach(engine.getEventBus(), [this](bool) { startAfresh(); });
    m_deedSubscription = engine.getEventBus().subscribe<DeedEvent>(
        [this](const DeedEvent& event) { onDeed(event); });
    return true;
}

void MindSystem::shutdown()
{
    m_playbackGate.detach();
    if (m_engine)
    {
        m_engine->getEventBus().unsubscribe(m_deedSubscription);
    }
    m_deedSubscription = 0;
    m_pending.clear();
    m_present.clear();
    m_engine = nullptr;
    m_scenes = nullptr;
    m_physics = nullptr;
}

bool MindSystem::loadPeople(const std::string& path)
{
    m_unknownDeeds.clear();
    startAfresh();  // notes and reactions hold places in the old lists
    return m_people.loadFromFile(path);
}

void MindSystem::setSeed(std::uint32_t seed)
{
    m_seed = seed;
    startAfresh();
}

void MindSystem::onSceneLoad(Scene& /*scene*/)
{
    startAfresh();
}

void MindSystem::onSceneUnload(Scene& /*scene*/)
{
    m_pending.clear();
    m_present.clear();
}

void MindSystem::startAfresh()
{
    ++m_play;
    m_now = 0.0;
    m_pending.clear();
    m_nextTurn = 0;
    m_hasToldOfTooMany = false;
    Scene* scene = m_scenes ? m_scenes->getActiveScene() : nullptr;
    if (!scene || MindComponent::liveCount() == 0)
    {
        return;
    }
    scene->forEachEntity([](Entity& entity)
    {
        if (auto* mind = entity.getComponent<MindComponent>())
        {
            mind->state = {};
        }
    });
}

void MindSystem::startMind(MindComponent& mind, std::uint32_t place) const
{
    MindState& state = mind.state;
    state = {};
    state.play = m_play;
    state.rng.seed(personalSeed(m_seed, place));
    state.mood = usualMood(m_people.personalityOrOrdinary(mind.personality));
    state.moodTime = m_now;
    // Not all of them in the same frame.
    state.lastThought = m_now - NEAR_TURN * static_cast<double>(state.rng.nextFloat());
}

void MindSystem::gatherPeople(Scene& scene)
{
    m_present.clear();
    // One pointer is all a std::function holds without allocating.
    scene.forEachEntity([this](Entity& entity)
    {
        auto* mind = entity.getComponent<MindComponent>();
        if (!mind || !mind->isEnabled() || !entity.isActiveInScene())
        {
            return;
        }
        if (mind->state.play != m_play)
        {
            startMind(*mind, static_cast<std::uint32_t>(m_present.size()));
        }
        m_present.push_back({&entity, mind});
    });
}

void MindSystem::onDeed(const DeedEvent& event)
{
    Scene* scene = m_scenes->getActiveScene();
    if (!m_playbackGate.playing() || !scene || MindComponent::liveCount() == 0)
    {
        return;
    }
    const std::optional<std::uint16_t> known = m_people.findDeed(event.deed);
    if (!known)
    {
        if (m_unknownDeeds.size() < MAX_UNKNOWN_DEEDS && m_unknownDeeds.insert(event.deed).second)
        {
            Logger::warning("[MindSystem] people.json has no deed '" + event.deed
                            + "'. Nobody notices it");
        }
        return;
    }
    const DeedKind& deed = m_people.getDeeds()[*known];
    gatherPeople(*scene);
    for (const Person& person : m_present)
    {
        if (person.entity->getId() == event.doer)
        {
            continue;  // it knows what it did
        }
        const float distance = glm::distance(eyesOf(*person.entity), event.position);
        const bool maySee =
            distance <= deed.seenMetres && isFacing(*person.entity, event.position);
        const bool hears = distance <= deed.heardMetres;
        if (!maySee && !hears)
        {
            continue;
        }
        if (m_pending.size() >= MAX_PENDING)
        {
            if (!m_hasToldOfTooMany)
            {
                m_hasToldOfTooMany = true;
                Logger::warning("[MindSystem] Too much happens at once: some people do not"
                                " notice some of it");
            }
            break;
        }
        const double delay = person.mind->state.rng.nextRange(LEAST_DELAY, MOST_DELAY);
        m_pending.push_back({person.entity->getId(), m_now + delay, maySee, hears,
                             {*known, event.doer, event.whom, event.position}});
    }
}

void MindSystem::update(float deltaTime)
{
    m_thinkerCount = 0;
    m_rayCount = 0;
    Scene* scene = m_scenes ? m_scenes->getActiveScene() : nullptr;
    if (!scene || !m_playbackGate.playing() || deltaTime <= 0.0f)
    {
        return;
    }
    if (MindComponent::liveCount() == 0)
    {
        m_pending.clear();
        return;
    }
    m_now += static_cast<double>(deltaTime);
    gatherPeople(*scene);
    for (const Person& person : m_present)
    {
        auto& reaction = person.mind->state.reaction;
        if (reaction && m_now >= reaction->until)
        {
            reaction.reset();
        }
    }
    takeInDeeds(*scene);
    takeTurns();
}

void MindSystem::takeInDeeds(Scene& scene)
{
    std::size_t waiting = 0;
    for (std::size_t i = 0; i < m_pending.size(); ++i)
    {
        const Pending pending = m_pending[i];
        if (!takeIn(scene, pending))
        {
            m_pending[waiting++] = pending;
        }
    }
    m_pending.resize(waiting);
}

bool MindSystem::takeIn(Scene& scene, const Pending& pending)
{
    if (m_now < pending.due)
    {
        return false;
    }
    Entity* person = scene.findEntityById(pending.witness);
    auto* mind = person ? person->getComponent<MindComponent>() : nullptr;
    if (!mind || !mind->isEnabled() || !person->isActiveInScene())
    {
        return true;
    }
    bool sees = false;
    if (pending.maySee)
    {
        if (m_rayCount >= MAX_RAYS_PER_FRAME)
        {
            return false;
        }
        ++m_rayCount;
        sees = isInSight(scene, *person, pending);
    }
    if (sees || pending.hears)
    {
        remember(*mind, pending, sees);
    }
    return true;
}

bool MindSystem::isInSight(Scene& scene, const Entity& person, const Pending& pending) const
{
    const glm::vec3 eyes = eyesOf(person);
    const glm::vec3 toDeed =
        pending.deed.place + glm::vec3(0.0f, SIGHT_MARGIN, 0.0f) - eyes;
    const float distance = glm::length(toDeed);
    if (distance <= SIGHT_MARGIN)
    {
        return true;
    }
    JPH::BodyID body;
    float hitDistance = 0.0f;
    return !m_physics->rayCast(eyes, toDeed / distance, distance - SIGHT_MARGIN, body, hitDistance,
                               SightBlockers(scene, pending.deed.whom));
}

void MindSystem::remember(MindComponent& mind, const Pending& pending, bool sees) const
{
    MindState& state = mind.state;
    KnownDeed known = pending.deed;
    if (!sees)
    {
        known.doer = MindRef::NOBODY;
    }
    MemoryNote note;
    note.doer = known.doer;
    note.whom = known.whom;
    note.when = tenths();
    note.deed = known.deed;
    note.strength = sees ? MemoryNote::FULL_STRENGTH : HEARD_STRENGTH;
    note.setSource(sees ? NoteSource::SEEN : NoteSource::HEARD, 0);

    const Personality& personality = m_people.personalityOrOrdinary(mind.personality);
    if (state.memory.remember(note, m_people, personality.warmth, tenths()))
    {
        letMoodRest(mind, personality);
        const float strength = strengthNow(note, m_people, personality.warmth, tenths());
        state.mood = moodAfterDeed(state.mood, personality, m_people.getDeeds()[known.deed],
                                   strength, true);
    }
    // Of two deeds before one turn, what matters less must not push the other out.
    if (!state.news
        || priorityOf(m_people, situationAfter(known, state, personality))
               >= priorityOf(m_people, situationAfter(*state.news, state, personality)))
    {
        state.news = known;
    }
}

void MindSystem::letMoodRest(MindComponent& mind, const Personality& personality) const
{
    MindState& state = mind.state;
    state.mood = moodAfterRest(state.mood, personality, static_cast<float>(m_now - state.moodTime));
    state.moodTime = m_now;
}

bool MindSystem::isDue(const Person& person) const
{
    if (person.mind->state.news)
    {
        return true;
    }
    const float distance =
        glm::distance(person.entity->getWorldPosition(), m_engine->getCamera().getPosition());
    const double turn = distance <= NEAR_METRES     ? NEAR_TURN
                        : distance <= MIDDLE_METRES ? MIDDLE_TURN
                                                    : FAR_TURN;
    return m_now - person.mind->state.lastThought >= turn;
}

void MindSystem::takeTurns()
{
    const std::size_t count = m_present.size();
    const std::size_t first = m_nextTurn < count ? m_nextTurn : 0;
    m_nextTurn = 0;
    for (std::size_t i = 0; i < count; ++i)
    {
        const std::size_t turn = (first + i) % count;
        const Person& person = m_present[turn];
        if (!isDue(person))
        {
            continue;
        }
        if (m_thinkerCount == MAX_THINKERS_PER_FRAME)
        {
            m_nextTurn = turn;  // left over: it comes first in the next frame
            return;
        }
        ++m_thinkerCount;
        think(*person.mind);
    }
}

void MindSystem::think(MindComponent& mind) const
{
    MindState& state = mind.state;
    const Personality& personality = m_people.personalityOrOrdinary(mind.personality);
    state.lastThought = m_now;
    letMoodRest(mind, personality);
    state.memory.forgetFaded(m_people, personality.warmth, tenths());
    if (state.news)
    {
        react(mind, personality, *state.news);
        state.news.reset();
    }
}

MindSituation MindSystem::situationAfter(const KnownDeed& deed, const MindState& state,
                                         const Personality& personality) const
{
    const float opinion =
        state.memory.opinionOf(deed.doer, m_people, personality.warmth, tenths());
    return {ReactionMoment::DEED, deed.deed, mindInputs(personality, state.mood, opinion)};
}

void MindSystem::react(MindComponent& mind, const Personality& personality,
                       const KnownDeed& deed) const
{
    MindState& state = mind.state;
    const std::optional<std::size_t> picked =
        pickReaction(m_people, situationAfter(deed, state, personality), state.rng);
    if (!picked)
    {
        return;
    }
    const std::vector<Reaction>& reactions = m_people.getReactions();
    const Reaction& reaction = reactions[*picked];
    if (state.reaction && reactions[state.reaction->reaction].priority > reaction.priority)
    {
        return;
    }
    const double seconds = state.rng.nextRange(reaction.seconds.x, reaction.seconds.y);
    state.reaction = PresentReaction{*picked, m_now + seconds, deed};
}

} // namespace Vestige
