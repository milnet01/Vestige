// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file audio_occlusion_system.cpp
/// @brief AudioOcclusionSystem implementation (AX1).
#include "systems/audio_occlusion_system.h"

#include "audio/audio_engine.h"
#include "audio/audio_mixer.h"
#include "audio/audio_source_component.h"
#include "audio/occlusion_material_map.h"
#include "core/engine.h"
#include "core/job_system.h"
#include "core/logger.h"
#include "core/system_registry.h"
#include "systems/audio_system.h"
#include "physics/physics_world.h"
#include "physics/surface_material.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <string>
#include <unordered_set>

namespace Vestige
{

namespace
{

/// @brief Exponential slew rate for `occlusionFraction`, in units/second, so a
///        source crossing behind a wall muffles over ~125 ms instead of
///        clicking on the frame the ray flips. Hand-tuned — no measured
///        reference exists.
/// TODO: revisit via Formula Workbench once a perceptual target curve exists.
constexpr float kOcclusionSlewPerSec = 8.0f;

/// @brief Rays cast per spatial source. S3 default; becomes the
///        `occlusionRayCount` setting in S5. 8 rays give a smooth open-path
///        fraction near edges at 2× budget headroom (§4.5).
/// TODO: revisit via Formula Workbench once a perceptual target curve exists.
constexpr int kDefaultOcclusionRayCount = 8;

/// @brief Radius (metres) of the sphere the extra rays sample toward, so a
///        source near a doorway edge reads a partial fraction. S3 default;
///        becomes the `occlusionSourceRadius` setting in S5.
constexpr float kDefaultOcclusionSourceRadius = 0.5f;

/// @brief Cull radius (metres): beyond it, occlusion is imperceptible under
///        distance attenuation, so no rays are cast. S4 default; becomes the
///        `occlusionMaxDistance` setting in S5.
constexpr float kDefaultOcclusionMaxDistance = 40.0f;

/// @brief A source whose pre-compose gain (`master × bus × volume`, no
///        occlusion/ducking) is at or below this is effectively silent → not
///        worth casting rays for.
constexpr float kAudibleGainEps = 1e-4f;

} // namespace

const std::array<glm::vec3, kMaxOcclusionRayCount>& occlusionRayOffsets()
{
    static const std::array<glm::vec3, kMaxOcclusionRayCount> table = []
    {
        std::array<glm::vec3, kMaxOcclusionRayCount> t{};
        t[0] = glm::vec3(0.0f);  // ray 0 → exact source centre

        // Fibonacci lattice over the remaining entries: y linearly spaced away
        // from the poles, azimuth advanced by the golden angle. Each is a unit
        // vector, so scaling by the sampling radius places it on the source
        // sphere.
        constexpr int kSpherePoints = kMaxOcclusionRayCount - 1;
        const float goldenAngle =
            glm::pi<float>() * (3.0f - std::sqrt(5.0f));
        for (int i = 0; i < kSpherePoints; ++i)
        {
            const float y =
                1.0f - (2.0f * static_cast<float>(i) + 1.0f)
                           / static_cast<float>(kSpherePoints);
            const float ring   = std::sqrt(std::max(0.0f, 1.0f - y * y));
            const float theta  = goldenAngle * static_cast<float>(i);
            t[static_cast<std::size_t>(i + 1)] =
                glm::vec3(std::cos(theta) * ring, y, std::sin(theta) * ring);
        }
        return t;
    }();
    return table;
}

namespace
{

/// @brief One ray of a query. A target on top of the listener has no direction:
///        its ray keeps `maxDist == 0`, which `rayCast` reports as a miss, so
///        it counts as an unblocked sample.
struct FlatRay
{
    glm::vec3 origin{0.0f};
    glm::vec3 dir{0.0f, 0.0f, 1.0f};  // placeholder for maxDist==0 rays
    float maxDist = 0.0f;
    Scene* scene = nullptr;
    const Entity* source = nullptr;
};

/// @brief Lets a ray through the bodies of the object that makes the sound: its
///        rigid body, the static box of its mesh, and those of the parts below
///        it, all of which carry the id of their entity.
class PassThroughSoundSource : public JPH::BodyFilter
{
public:
    PassThroughSoundSource(Scene* scene, const Entity* source)
        : m_scene(scene), m_source(source)
    {
    }

    bool ShouldCollideLocked(const JPH::Body& body) const override
    {
        const EntityId id = unpackEntity(body.GetUserData());
        if (m_scene == nullptr || m_source == nullptr || id == 0)
        {
            return true;
        }
        const Entity* part = m_scene->findEntityById(id);
        while (part != nullptr && part != m_source)
        {
            part = part->getParent();
        }
        return part == nullptr;
    }

private:
    Scene* m_scene;
    const Entity* m_source;
};

struct RayHit
{
    bool blocked = false;
    JPH::BodyID body;
    float distance = 0.0f;
};

int clampedRayCount(const OcclusionQuery& query)
{
    return std::clamp(query.rayCount, 1, kMaxOcclusionRayCount);
}

/// @brief The query's ray number @a index, towards its point in the source sphere.
FlatRay makeRay(const OcclusionQuery& query, int index)
{
    const glm::vec3 target =
        query.sourcePos
        + occlusionRayOffsets()[static_cast<std::size_t>(index)] * query.sourceRadius;
    const glm::vec3 toTarget = target - query.listenerPos;
    const float distance     = glm::length(toTarget);

    FlatRay ray;
    ray.origin = query.listenerPos;
    ray.scene  = query.scene;
    ray.source = query.source;
    if (distance > 0.0f)
    {
        ray.dir     = toTarget / distance;
        ray.maxDist = distance;
    }
    return ray;
}

/// @brief Casts one ray. Only reads the physics world and the scene, which
///        nothing changes while the main thread waits, so safe on a worker.
RayHit castRay(const PhysicsWorld& physics, const FlatRay& ray)
{
    RayHit hit;
    hit.blocked = physics.rayCast(ray.origin, ray.dir, ray.maxDist, hit.body,
                                  hit.distance,
                                  PassThroughSoundSource(ray.scene, ray.source));
    return hit;
}

/// @brief Turns one query's @a count ray results into its measurement: the
///        blocked fraction and the nearest blocker's material. Main thread
///        only (the material read takes a body lock).
OcclusionMeasurement foldHits(const PhysicsWorld& physics, const RayHit* hits, int count)
{
    int blockedRays = 0;
    float nearestDistance = std::numeric_limits<float>::max();
    JPH::BodyID nearestBody;
    for (int i = 0; i < count; ++i)
    {
        const RayHit& hit = hits[i];
        if (hit.blocked)
        {
            ++blockedRays;
            if (hit.distance < nearestDistance)
            {
                nearestDistance = hit.distance;
                nearestBody     = hit.body;
            }
        }
    }

    OcclusionMeasurement result;
    if (blockedRays > 0)
    {
        result.blocked        = true;
        result.targetFraction = static_cast<float>(blockedRays) / static_cast<float>(count);
        result.material       = occlusionPresetForSurface(physics.getSurfaceMaterial(nearestBody));
    }
    return result;
}

} // namespace

OcclusionMeasurement measureOcclusion(const PhysicsWorld& physics,
                                      const glm::vec3& listenerPos,
                                      const glm::vec3& sourcePos,
                                      int rayCount,
                                      float sourceRadius,
                                      Scene* scene, const Entity* source)
{
    const OcclusionQuery query{listenerPos, sourcePos, rayCount, sourceRadius, scene, source};
    const int count = clampedRayCount(query);
    std::array<RayHit, kMaxOcclusionRayCount> hits;
    for (int i = 0; i < count; ++i)
    {
        hits[static_cast<std::size_t>(i)] = castRay(physics, makeRay(query, i));
    }
    return foldHits(physics, hits.data(), count);
}

std::vector<OcclusionMeasurement> measureOcclusionBatch(
    const PhysicsWorld& physics, JobSystem& jobs,
    const std::vector<OcclusionQuery>& queries)
{
    // --- main: every query's rays in one array, each query's in one run ---
    std::vector<FlatRay> rays;
    for (const OcclusionQuery& query : queries)
    {
        const int count = clampedRayCount(query);
        for (int i = 0; i < count; ++i)
        {
            rays.push_back(makeRay(query, i));
        }
    }

    // --- jobs: cast every ray on workers (read-only, no body lock held) ---
    std::vector<RayHit> hits(rays.size());
    const JobHandle handle = jobs.parallelFor(
        static_cast<std::uint32_t>(rays.size()),
        [&physics, &rays, &hits](std::uint32_t begin, std::uint32_t end)
        {
            for (std::uint32_t i = begin; i < end; ++i)
            {
                hits[i] = castRay(physics, rays[i]);
            }
        });
    jobs.wait(handle);

    // --- main: fold each query's run of hits ---
    std::vector<OcclusionMeasurement> out;
    out.reserve(queries.size());
    const RayHit* next = hits.data();
    for (const OcclusionQuery& query : queries)
    {
        const int count = clampedRayCount(query);
        out.push_back(foldHits(physics, next, count));
        next += count;
    }
    return out;
}

OcclusionServicingPlan planOcclusionServicing(int eligibleCount, int rayCount,
                                              int rayBudget, int cursor)
{
    OcclusionServicingPlan plan;
    if (eligibleCount <= 0)
    {
        return plan;  // nothing to service
    }

    const int perSource   = std::max(1, rayCount);
    const int serviceable = std::max(0, rayBudget / perSource);

    if (serviceable >= eligibleCount)
    {
        // Offered load fits — service everyone, reset the cursor.
        plan.serviced.reserve(static_cast<std::size_t>(eligibleCount));
        for (int i = 0; i < eligibleCount; ++i)
        {
            plan.serviced.push_back(i);
        }
        plan.nextCursor = 0;
        return plan;
    }

    // Over budget: service `serviceable` sources starting at the cursor,
    // wrapping. The rest are deferred; the cursor advances past this batch.
    plan.engaged = true;
    const int start = ((cursor % eligibleCount) + eligibleCount) % eligibleCount;
    plan.serviced.reserve(static_cast<std::size_t>(serviceable));
    for (int k = 0; k < serviceable; ++k)
    {
        plan.serviced.push_back((start + k) % eligibleCount);
    }
    plan.nextCursor = (start + serviceable) % eligibleCount;
    return plan;
}

float slewOcclusionFraction(float current, float target, float slewAmount)
{
    return current + (target - current) * slewAmount;
}

bool AudioOcclusionSystem::initialize(Engine& engine)
{
    m_engine = &engine;
    // Cache the AudioEngine the occlusion settings live on. All systems are
    // registered before initializeAll(), so AudioSystem resolves here; its
    // AudioEngine member exists from construction (device comes up later).
    m_audioSystem = engine.getSystemRegistry().getSystem<AudioSystem>();
    if (m_audioSystem != nullptr)
    {
        m_audioEngine = &m_audioSystem->getAudioEngine();
    }
    return true;
}

void AudioOcclusionSystem::shutdown()
{
    m_engine = nullptr;
    m_audioSystem = nullptr;
    m_audioEngine = nullptr;
}

void AudioOcclusionSystem::update(float deltaTime)
{
    if (m_engine == nullptr)
    {
        return;
    }

    PhysicsWorld& physics = m_engine->getPhysicsWorld();
    if (!physics.isInitialized())
    {
        return;  // No geometry to cast against — leave the fields untouched.
    }

    Scene* scene = m_engine->getSceneManager().getActiveScene();
    if (scene == nullptr)
    {
        return;
    }

    // The listener is the camera (single-listener engine). PostCamera phase
    // guarantees the camera has been stepped this frame.
    const glm::vec3 listenerPos = m_engine->getCamera().getPosition();
    const AudioMixer& mixer     = m_engine->getAudioMixer();

    // Occlusion settings (S5). Fall back to the built-in defaults, enabled,
    // when there is no AudioSystem (some test harnesses). When disabled, no
    // source is eligible → every source targets 0 → the slew releases it.
    const bool enabled = (m_audioEngine == nullptr)
                         || m_audioEngine->isOcclusionEnabled();
    const int rayCount = m_audioEngine ? m_audioEngine->occlusionRayCount()
                                       : kDefaultOcclusionRayCount;
    const float maxDistance = m_audioEngine
                                  ? m_audioEngine->occlusionMaxDistance()
                                  : kDefaultOcclusionMaxDistance;
    const float sourceRadius = m_audioEngine
                                   ? m_audioEngine->occlusionSourceRadius()
                                   : kDefaultOcclusionSourceRadius;

    // Per-frame slew fraction: how far occlusionFraction moves toward its
    // target this frame. clamp guards a long frame from overshooting.
    const float slew =
        std::clamp(deltaTime * kOcclusionSlewPerSec, 0.0f, 1.0f);

    // --- Pass 1: classify every source, build the eligible work list. ---
    // Every source is slewed (Pass 4); only eligible ones get rays.
    struct Visited { std::uint32_t id; AudioSourceComponent* comp; bool starting; };
    struct EligibleSource { std::uint32_t id; OcclusionQuery query; };
    std::vector<Visited> allSources;
    std::vector<EligibleSource> eligible;
    std::unordered_set<std::uint32_t> seen;

    scene->forEachEntity([&](Entity& entity)
    {
        auto* comp = entity.getComponent<AudioSourceComponent>();
        if (comp == nullptr)
        {
            return;
        }
        const std::uint32_t id = entity.getId();
        seen.insert(id);
        const AudioSystem::SceneVoice voice = m_audioSystem != nullptr
            ? m_audioSystem->sceneVoice(id, *comp) : AudioSystem::SceneVoice::Playing;
        allSources.push_back({id, comp, voice == AudioSystem::SceneVoice::Starting});

        // Eligible = spatial + playing, or started by AudioSystem later this
        // frame + audible (pre-compose gain above the floor) + in range. Any
        // other source is CULLED: its target is forced to 0 so the slew
        // releases it (never frozen muffled). Uses the pure 3-arg
        // resolveSourceGain (master × bus × volume, no occlusion/ducking) —
        // the composed gain doesn't exist yet here.
        bool eligibleNow = false;
        if (enabled && comp->spatial && voice != AudioSystem::SceneVoice::Silent)
        {
            const glm::vec3 sourcePos = entity.getWorldPosition();
            const float distance = glm::length(sourcePos - listenerPos);
            const float preGain =
                resolveSourceGain(mixer, comp->bus, comp->volume);
            if (preGain > kAudibleGainEps && distance <= maxDistance)
            {
                OcclusionQuery query;
                query.listenerPos  = listenerPos;
                query.sourcePos    = sourcePos;
                query.rayCount     = rayCount;
                query.sourceRadius = sourceRadius;
                query.scene        = scene;
                query.source       = &entity;
                eligible.push_back({id, query});
                eligibleNow = true;
            }
        }
        if (!eligibleNow)
        {
            m_targets[id].fraction = 0.0f;  // culled → release (material held)
        }
    });

    // --- Pass 2: budget plan — which eligible sources get rays this frame. ---
    const OcclusionServicingPlan plan = planOcclusionServicing(
        static_cast<int>(eligible.size()), rayCount,
        kMaxOcclusionRaysPerFrame, m_roundRobinCursor);
    m_roundRobinCursor = plan.nextCursor;
    if (plan.engaged && !m_budgetEngagedLogged)
    {
        Logger::info("[AudioOcclusion] Ray budget ("
                     + std::to_string(kMaxOcclusionRaysPerFrame)
                     + " rays/frame) exceeded by " + std::to_string(eligible.size())
                     + " eligible sources — round-robin amortizing across frames");
        m_budgetEngagedLogged = true;
    }

    // --- Pass 3: cast the serviced sources' rays in parallel, fold results. ---
    // Serviced sources refresh their target; deferred sources hold theirs.
    std::vector<OcclusionQuery> queries;
    queries.reserve(plan.serviced.size());
    for (const int idx : plan.serviced)
    {
        queries.push_back(eligible[static_cast<std::size_t>(idx)].query);
    }
    const std::vector<OcclusionMeasurement> results =
        measureOcclusionBatch(physics, m_engine->getJobSystem(), queries);
    for (std::size_t k = 0; k < plan.serviced.size(); ++k)
    {
        const std::uint32_t id =
            eligible[static_cast<std::size_t>(plan.serviced[k])].id;
        OcclusionTarget& target = m_targets[id];
        target.fraction = results[k].targetFraction;
        if (results[k].blocked)
        {
            target.material = results[k].material;  // fresh + paired with fraction
        }
    }

    // --- Pass 4: slew EVERY source toward its target; snap material. ---
    // Running over all sources (not just serviced) is what releases a culled
    // source rather than freezing it muffled (§4.4).
    for (const Visited& v : allSources)
    {
        const OcclusionTarget& target = m_targets[v.id];
        // A sound that starts now has no old gain to fade from: it starts at
        // the measured value, already muffled when behind a wall.
        v.comp->occlusionFraction = slewOcclusionFraction(
            v.comp->occlusionFraction, target.fraction, v.starting ? 1.0f : slew);
        // Material is only audible once fraction is audibly > 0, by which time
        // both have moved together; a target of 0 holds the last material.
        if (target.fraction > 0.0f)
        {
            v.comp->occlusionMaterial = target.material;
        }
    }

    // Reap targets for entities that left the scene this frame.
    for (auto it = m_targets.begin(); it != m_targets.end();)
    {
        it = (seen.find(it->first) == seen.end()) ? m_targets.erase(it)
                                                   : std::next(it);
    }
}

} // namespace Vestige
