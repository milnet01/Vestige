// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file physics_world.cpp
/// @brief Jolt PhysicsSystem wrapper implementation.
#include "physics/physics_world.h"
#include "physics/collision_groups.h"
#include "physics/jolt_helpers.h"
#include "physics/contact_event.h"
#include "physics/ground_probe.h"
#include "core/event_bus.h"
#include "core/logger.h"

#include <Jolt/RegisterTypes.h>
#include <Jolt/Core/Factory.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyActivationListener.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Body/BodyLock.h>
#include <Jolt/Physics/Collision/RayCast.h>
#include <Jolt/Physics/Collision/ShapeCast.h>
#include <Jolt/Physics/Collision/CollideShape.h>
#include <Jolt/Physics/Collision/CollisionDispatch.h>
#include <Jolt/Physics/Collision/CastResult.h>
#include <Jolt/Physics/Collision/CollisionCollectorImpl.h>
#include <Jolt/Physics/Collision/Shape/SphereShape.h>
#include <Jolt/Physics/Constraints/ContactConstraintManager.h>
#include <Jolt/Physics/Constraints/HingeConstraint.h>
#include <Jolt/Physics/Constraints/FixedConstraint.h>
#include <Jolt/Physics/Constraints/DistanceConstraint.h>
#include <Jolt/Physics/Constraints/PointConstraint.h>
#include <Jolt/Physics/Constraints/SliderConstraint.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <utility>

namespace Vestige
{

// Jolt's allocator, factory and type registry are process-wide. Each
// PhysicsWorld holds one use of them: the first sets them up, the last
// tears them down, so two worlds never pull them from under each other.
static std::mutex s_joltGlobalsMutex;
static int s_joltGlobalsUsers = 0;

static void acquireJoltGlobals()
{
    std::lock_guard<std::mutex> lock(s_joltGlobalsMutex);
    if (s_joltGlobalsUsers++ > 0)
    {
        return;
    }
    JPH::RegisterDefaultAllocator();
    JPH::Factory::sInstance = new JPH::Factory();
    JPH::RegisterTypes();
}

static void releaseJoltGlobals()
{
    std::lock_guard<std::mutex> lock(s_joltGlobalsMutex);
    if (--s_joltGlobalsUsers > 0)
    {
        return;
    }
    JPH::UnregisterTypes();
    delete JPH::Factory::sInstance;
    JPH::Factory::sInstance = nullptr;
}

// Jolt requires a trace function and an assertion failure handler.
// Route both through our Logger.

// Jolt calls this printf-style; the attribute lets GCC and Clang check the
// format string Jolt passes through.
#if defined(__GNUC__) || defined(__clang__)
__attribute__((format(printf, 1, 2)))
#endif
static void joltTraceImpl(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    char buffer[1024];
    vsnprintf(buffer, sizeof(buffer), fmt, args);
    va_end(args);
    Logger::debug(std::string("[Jolt] ") + buffer);
}

/// @brief A cast direction too short to point anywhere (spec.md: a zero-length
///        direction misses).
static bool isZeroDirection(const glm::vec3& direction)
{
    return glm::dot(direction, direction) < 1e-12f;
}

#ifdef JPH_ENABLE_ASSERTS
static bool joltAssertFailed(const char* expression, const char* message,
                              const char* file, unsigned int line)
{
    // A full contact buffer is no fault in the code: PhysicsWorld::update()
    // logs it, and the step went on without those contacts.
    if (message && std::strstr(message, "see EPhysicsUpdateError") != nullptr)
    {
        return false;
    }
    // Nor is an empty job pool. Jobs the calling thread has already run stay in
    // it until a worker thread clears them, which takes a while on a machine too
    // busy to run the workers. Jolt then waits and tries again.
    if (message && std::strcmp(message, "No jobs available!") == 0)
    {
        static std::atomic<bool> s_isTold{false};
        if (!s_isTold.exchange(true))
        {
            Logger::warning("Physics waits for its worker threads: the computer is very busy");
        }
        return false;
    }
    std::string msg = "Jolt assertion failed: ";
    msg += expression;
    msg += " — ";
    msg += (message ? message : "");
    msg += " (";
    msg += file;
    msg += ":";
    msg += std::to_string(line);
    msg += ")";
    Logger::error(msg);
    return true;  // Break into debugger
}
#endif

PhysicsWorld::PhysicsWorld() = default;

PhysicsWorld::~PhysicsWorld()
{
    shutdown();
}

bool PhysicsWorld::initialize(const PhysicsWorldConfig& config)
{
    if (m_initialized)
    {
        Logger::warning("PhysicsWorld already initialized");
        return true;
    }

    // update() steps while the banked time reaches one step: a step of zero
    // or less never drains it (an endless loop), and a non-finite one never
    // steps at all.
    if (!(config.fixedTimestep > 0.0f) || !std::isfinite(config.fixedTimestep))
    {
        Logger::error("PhysicsWorld: refusing a fixed timestep of "
                      + std::to_string(config.fixedTimestep) + " s; it must be positive and finite");
        return false;
    }

    // Install trace and assert handlers
    JPH::Trace = joltTraceImpl;

#ifdef JPH_ENABLE_ASSERTS
    JPH::AssertFailed = joltAssertFailed;
#endif

    // Default allocator, factory (shape serialisation) and built-in types.
    acquireJoltGlobals();

    // Create temp allocator, for per-step temporaries: every step sets aside
    // all contact constraints it may need, and Jolt aborts when it runs out.
    // Besides the constraint each takes a few indices (islands, splitting).
    constexpr JPH::uint BYTES_PER_CONTACT =
        JPH::ContactConstraintManager::cMaxConstraintSize + 64;
    constexpr JPH::uint BYTES_FOR_THE_REST = 10 * 1024 * 1024;
    m_tempAllocator = std::make_unique<JPH::TempAllocatorImpl>(
        BYTES_FOR_THE_REST + config.maxContactConstraints * BYTES_PER_CONTACT);

    // Create job system
    int threads = config.threadCount;
    if (threads < 0)
    {
        threads = std::max(1, static_cast<int>(std::thread::hardware_concurrency()) - 1);
    }
    m_jobSystem = std::make_unique<JPH::JobSystemThreadPool>(
        JPH::cMaxPhysicsJobs, JPH::cMaxPhysicsBarriers, threads);

    Logger::info("Jolt Physics: " + std::to_string(threads) + " worker threads");

    // Create the physics system
    m_physicsSystem = std::make_unique<JPH::PhysicsSystem>();
    m_physicsSystem->Init(
        config.maxBodies,
        config.numBodyMutexes,
        config.maxBodyPairs,
        config.maxContactConstraints,
        m_broadPhaseMapping,
        m_objectVsBpFilter,
        m_objectPairFilter);

    // Register the collision-event listener (AX4 S3). It enqueues contacts on
    // Jolt job threads; PhysicsWorld::update drains + publishes them.
    m_contactListener = std::make_unique<ContactEventListener>();
    m_physicsSystem->SetContactListener(m_contactListener.get());

    m_fixedTimestep = config.fixedTimestep;
    m_collisionSteps = config.collisionSteps;
    m_accumulator = 0.0f;
    m_loggedUpdateErrors = 0;
    m_initialized = true;

    Logger::info("PhysicsWorld initialized (max bodies: " +
                 std::to_string(config.maxBodies) + ", timestep: " +
                 std::to_string(m_fixedTimestep) + "s)");
    return true;
}

void PhysicsWorld::addShutdownListener(const void* owner, std::function<void()> listener)
{
    removeShutdownListener(owner);
    m_shutdownListeners.emplace_back(owner, std::move(listener));
}

void PhysicsWorld::removeShutdownListener(const void* owner)
{
    m_shutdownListeners.erase(
        std::remove_if(m_shutdownListeners.begin(), m_shutdownListeners.end(),
                       [owner](const auto& entry) { return entry.first == owner; }),
        m_shutdownListeners.end());
}

void PhysicsWorld::shutdown()
{
    // Listeners run even for a world that never started, and while a started
    // one is still intact. Each may remove itself, so run a detached list.
    auto listeners = std::move(m_shutdownListeners);
    m_shutdownListeners.clear();
    for (auto& entry : listeners)
    {
        entry.second();
    }

    if (!m_initialized)
    {
        return;
    }

    // Remove all constraints before bodies
    for (auto& [idx, constraint] : m_constraints)
    {
        JPH::TwoBodyConstraint* jc = constraint.getJoltConstraint();
        if (jc)
        {
            m_physicsSystem->RemoveConstraint(jc);
        }
    }
    m_constraints.clear();
    m_kinematicTargets.clear();
    m_frameForces.clear();
    m_stepPushes.clear();

    // Remove and destroy all bodies
    JPH::BodyInterface& bodyInterface = m_physicsSystem->GetBodyInterface();
    JPH::BodyIDVector bodyIds;
    m_physicsSystem->GetBodies(bodyIds);

    for (const auto& id : bodyIds)
    {
        bodyInterface.RemoveBody(id);
        bodyInterface.DestroyBody(id);
    }

    // Detach the contact listener before tearing down the physics system.
    if (m_physicsSystem)
    {
        m_physicsSystem->SetContactListener(nullptr);
    }
    m_contactListener.reset();
    m_standInGround = JPH::BodyID();

    m_physicsSystem.reset();
    m_jobSystem.reset();
    m_tempAllocator.reset();

    releaseJoltGlobals();

    m_initialized = false;
    Logger::info("PhysicsWorld shut down");
}

void PhysicsWorld::update(float deltaTime)
{
    update(deltaTime, /*onFixedStep=*/{});
}

void PhysicsWorld::update(float deltaTime, const std::function<void(float)>& onFixedStep)
{
    // Paused (Edit mode, 3D_E-1367): no step, no substep callback, and no
    // time banked for later. A game's own stop keeps the pushes for when play
    // goes on.
    if (!m_initialized || isPaused())
    {
        if (m_paused)
        {
            m_frameForces.clear();
            m_stepPushes.clear();
        }
        return;
    }
    // A NaN would poison the banked time for good, and a negative frame time
    // would hold back the steps of the frames after it.
    if (!std::isfinite(deltaTime) || deltaTime < 0.0f)
    {
        return;
    }

    const float bankedBefore = m_accumulator;
    m_accumulator += deltaTime;

    // Clamp accumulator to prevent spiral of death
    float maxAccum = m_fixedTimestep * static_cast<float>(MAX_STEPS);
    if (m_accumulator > maxAccum)
    {
        m_accumulator = maxAccum;
    }
    // Only for time the world lives through, so not for what was clamped off.
    shareOutFrameForces(bankedBefore, m_accumulator);

    // Count this frame's steps first, so a kinematic body is moved to its
    // target over all of them and arrives as they end. A frame with no step
    // keeps the targets for the next.
    int steps = 0;
    for (float banked = m_accumulator; banked >= m_fixedTimestep; banked -= m_fixedTimestep)
    {
        ++steps;
    }
    if (steps > 0)
    {
        applyKinematicTargets(static_cast<float>(steps) * m_fixedTimestep);
    }

    for (int step = 0; step < steps; ++step)
    {
        m_contactListener->setGravityStep(m_physicsSystem->GetGravity() * m_fixedTimestep
                                          / static_cast<float>(m_collisionSteps));
        // Jolt forgets a force after each step.
        for (const auto& [key, push] : m_stepPushes)
        {
            const glm::vec3& amount = push.steps[static_cast<size_t>(step)];
            if (amount != glm::vec3(0.0f))  // Even no force would wake the body.
            {
                m_physicsSystem->GetBodyInterface().AddForce(push.body,
                                                             toJolt(amount / m_fixedTimestep));
            }
        }
        logUpdateErrors(static_cast<uint32_t>(
            m_physicsSystem->Update(m_fixedTimestep, m_collisionSteps,
                                    m_tempAllocator.get(), m_jobSystem.get())));
        // Phase 10.9 Slice 7 Ph1: per-substep callback hook so callers
        // (character controller, breakable-constraint check) integrate
        // at fixed-step cadence, not frame cadence. The dt passed is
        // `m_fixedTimestep` so dependents can divide impulses correctly.
        if (onFixedStep)
        {
            onFixedStep(m_fixedTimestep);
        }
        m_accumulator -= m_fixedTimestep;
    }
    if (steps == 0)
    {
        return;  // Nothing moved, so there are no contacts to publish.
    }
    forgetAppliedPushes(steps);

    // Publish all contacts accumulated across this frame's substeps.
    drainContactEvents();
}

void PhysicsWorld::logUpdateErrors(uint32_t errors)
{
    const uint32_t unlogged = errors & ~m_loggedUpdateErrors;
    if (unlogged == 0)
    {
        return;
    }
    m_loggedUpdateErrors |= unlogged;

    struct Kind
    {
        JPH::EPhysicsUpdateError bit;
        const char* limit;
    };
    static constexpr Kind KINDS[] = {
        {JPH::EPhysicsUpdateError::ManifoldCacheFull, "contacts kept (maxContactConstraints)"},
        {JPH::EPhysicsUpdateError::BodyPairCacheFull, "touching pairs (maxBodyPairs)"},
        {JPH::EPhysicsUpdateError::ContactConstraintsFull,
         "contacts solved (maxContactConstraints)"},
    };
    for (const Kind& kind : KINDS)
    {
        if ((unlogged & static_cast<uint32_t>(kind.bit)) != 0)
        {
            Logger::error(std::string("PhysicsWorld: too many objects touch at once, so some "
                                      "sink into each other; over the limit of ") + kind.limit);
        }
    }
}

bool PhysicsWorld::areTouching(JPH::BodyID bodyId1, JPH::BodyID bodyId2) const
{
    const JPH::BodyID ids[] = {bodyId1, bodyId2};
    const JPH::BodyLockMultiRead lock(m_physicsSystem->GetBodyLockInterface(), ids, 2);
    const JPH::Body* body1 = lock.GetBody(0);
    const JPH::Body* body2 = lock.GetBody(1);
    if (!body1 || !body2)
    {
        return false;
    }
    // Relative to body 1, as Jolt's own step does it.
    const JPH::RVec3 origin = body1->GetCenterOfMassPosition();
    const JPH::Vec3 unscaled = JPH::Vec3::sReplicate(1.0f);
    JPH::AnyHitCollisionCollector<JPH::CollideShapeCollector> touch;
    JPH::CollisionDispatch::sCollideShapeVsShape(
        body1->GetShape(), body2->GetShape(), unscaled, unscaled,
        JPH::Mat44::sRotation(body1->GetRotation()),
        body2->GetCenterOfMassTransform().PostTranslated(-origin).ToMat44(),
        JPH::SubShapeIDCreator(), JPH::SubShapeIDCreator(), JPH::CollideShapeSettings(), touch);
    return touch.HadHit();
}

void PhysicsWorld::drainContactEvents()
{
    if (!m_contactListener)
    {
        return;
    }
    // Always drain (even with no bus) so the listener's queue stays bounded.
    const auto& pending = m_contactListener->takeDrained(
        [this](const glm::vec3& point) -> std::optional<ContactEventListener::Ground>
        {
            const auto hit = realGroundAt(*this, point);
            if (!hit)
            {
                return std::nullopt;
            }
            const JPH::uint64 owner = getBodyInterface().GetUserData(hit->body);
            return ContactEventListener::Ground{hit->body, unpackEntity(owner), unpackMaterial(owner)};
        },
        [this](JPH::BodyID body) { return getBodyInterface().IsAdded(body); },
        [this](JPH::BodyID id)
        {
            ContactEventListener::BodyPose pose;
            const JPH::BodyLockRead lock(m_physicsSystem->GetBodyLockInterface(), id);
            if (lock.Succeeded())
            {
                const JPH::Body& body = lock.GetBody();
                pose.position = body.GetPosition();
                pose.rotation = body.GetRotation();
                pose.shape = body.GetShape();
                pose.isAwake = body.IsActive();
            }
            return pose;
        },
        [this](JPH::BodyID body1, JPH::BodyID body2) { return areTouching(body1, body2); });
    if (!m_eventBus)
    {
        return;
    }
    for (const PendingContact& pc : pending)
    {
        m_eventBus->publish(CollisionEvent(pc));
    }
}

JPH::BodyID PhysicsWorld::createStaticBody(const JPH::Shape* shape,
                                            const glm::vec3& position,
                                            const glm::quat& rotation)
{
    JPH::BodyCreationSettings settings(
        shape,
        toJolt(position),
        toJolt(rotation),
        JPH::EMotionType::Static,
        ObjectLayers::STATIC);
    settings.mFriction = DEFAULT_BODY_FRICTION;
    settings.mRestitution = FIXED_BODY_RESTITUTION;

    return addBody(settings, JPH::EActivation::DontActivate, "static");
}

JPH::BodyID PhysicsWorld::createDynamicBody(const JPH::Shape* shape,
                                             const glm::vec3& position,
                                             const glm::quat& rotation,
                                             float mass,
                                             float friction,
                                             float restitution,
                                             bool sweeps)
{
    JPH::BodyCreationSettings settings(
        shape,
        toJolt(position),
        toJolt(rotation),
        JPH::EMotionType::Dynamic,
        ObjectLayers::DYNAMIC);

    settings.mFriction = friction;
    settings.mRestitution = restitution;
    settings.mOverrideMassProperties = JPH::EOverrideMassProperties::CalculateInertia;
    settings.mMassPropertiesOverride.mMass = mass;
    settings.mMotionQuality =
        sweeps ? JPH::EMotionQuality::LinearCast : JPH::EMotionQuality::Discrete;

    return addBody(settings, JPH::EActivation::Activate, "dynamic");
}

JPH::BodyID PhysicsWorld::createKinematicBody(const JPH::Shape* shape,
                                               const glm::vec3& position,
                                               const glm::quat& rotation)
{
    JPH::BodyCreationSettings settings(
        shape,
        toJolt(position),
        toJolt(rotation),
        JPH::EMotionType::Kinematic,
        ObjectLayers::DYNAMIC);

    return addBody(settings, JPH::EActivation::Activate, "kinematic");
}

JPH::BodyID PhysicsWorld::createBody(const JPH::BodyCreationSettings& settings)
{
    switch (settings.mMotionType)
    {
        case JPH::EMotionType::Static:
            return addBody(settings, JPH::EActivation::DontActivate, "static");
        case JPH::EMotionType::Kinematic:
            return addBody(settings, JPH::EActivation::Activate, "kinematic");
        case JPH::EMotionType::Dynamic:
            break;
    }
    return addBody(settings, JPH::EActivation::Activate, "dynamic");
}

JPH::BodyID PhysicsWorld::addBody(const JPH::BodyCreationSettings& settings,
                                  JPH::EActivation activation, const char* kind)
{
    const JPH::BodyID bodyId =
        m_physicsSystem->GetBodyInterface().CreateAndAddBody(settings, activation);
    if (bodyId.IsInvalid())
    {
        // Jolt's only refusal here: every body slot is taken.
        Logger::error(std::string("PhysicsWorld: no ") + kind + " body created; the body limit ("
                      + std::to_string(m_physicsSystem->GetMaxBodies()) + ") is reached");
    }
    return bodyId;
}

void PhysicsWorld::destroyBody(JPH::BodyID bodyId)
{
    if (!m_initialized || bodyId.IsInvalid())
    {
        return;
    }

    // Remove any constraints referencing this body before destroying it
    removeConstraintsForBody(bodyId);
    m_kinematicTargets.erase(bodyId.GetIndexAndSequenceNumber());
    m_frameForces.erase(bodyId.GetIndexAndSequenceNumber());
    m_stepPushes.erase(bodyId.GetIndexAndSequenceNumber());
    wakeBodiesNear(bodyId);

    JPH::BodyInterface& bodyInterface = m_physicsSystem->GetBodyInterface();
    bodyInterface.RemoveBody(bodyId);
    bodyInterface.DestroyBody(bodyId);
}

void PhysicsWorld::wakeBodiesNear(JPH::BodyID bodyId)
{
    if (!m_initialized || bodyId.IsInvalid())
    {
        return;
    }
    JPH::BodyInterface& bodyInterface = m_physicsSystem->GetBodyInterface();
    if (!bodyInterface.IsAdded(bodyId))
    {
        return;
    }
    // Resting bodies sink into each other or stand a little apart, by
    // Jolt's penetration slop and speculative contact distance (0.02 m each).
    constexpr float kTouchDistance = 0.05f;
    JPH::AABox bounds = bodyInterface.GetTransformedShape(bodyId).GetWorldSpaceBounds();
    bounds.ExpandBy(JPH::Vec3::sReplicate(kTouchDistance));
    bodyInterface.ActivateBodiesInAABox(bounds, JPH::BroadPhaseLayerFilter(),
                                        JPH::ObjectLayerFilter());
}

void PhysicsWorld::wakeJointedBodies(const PhysicsConstraint& constraint)
{
    JPH::BodyInterface& bodyInterface = m_physicsSystem->GetBodyInterface();
    for (const JPH::BodyID bodyId : {constraint.getBodyA(), constraint.getBodyB()})
    {
        if (!bodyId.IsInvalid() && bodyInterface.IsAdded(bodyId))
        {
            bodyInterface.ActivateBody(bodyId);
        }
    }
}

void PhysicsWorld::setBodyTags(JPH::BodyID bodyId, EntityId entityId, SurfaceMaterial material)
{
    if (!m_initialized || bodyId.IsInvalid())
    {
        return;
    }
    m_physicsSystem->GetBodyInterface().SetUserData(bodyId, packBodyTags(entityId, material));
}

SurfaceMaterial PhysicsWorld::getSurfaceMaterial(JPH::BodyID bodyId) const
{
    if (!m_initialized || bodyId.IsInvalid())
    {
        return SurfaceMaterial::Default;
    }
    return unpackMaterial(m_physicsSystem->GetBodyInterface().GetUserData(bodyId));
}

void PhysicsWorld::setStandInGround(JPH::BodyID bodyId)
{
    if (!m_initialized)
    {
        return;
    }
    m_standInGround = bodyId;
    m_contactListener->setStandInGround(bodyId);
    if (!bodyId.IsInvalid())
    {
        m_physicsSystem->GetBodyInterface().SetCollisionGroup(
            bodyId, JPH::CollisionGroup(nullptr, CollisionGroups::STAND_IN_GROUND,
                                        JPH::CollisionGroup::cInvalidSubGroup));
    }
}

EntityId PhysicsWorld::getBodyEntity(JPH::BodyID bodyId) const
{
    if (!m_initialized || bodyId.IsInvalid())
    {
        return 0;
    }
    return unpackEntity(m_physicsSystem->GetBodyInterface().GetUserData(bodyId));
}

glm::vec3 PhysicsWorld::getBodyPosition(JPH::BodyID bodyId) const
{
    const JPH::BodyInterface& bodyInterface = m_physicsSystem->GetBodyInterface();
    return toGlm(bodyInterface.GetPosition(bodyId));
}

glm::quat PhysicsWorld::getBodyRotation(JPH::BodyID bodyId) const
{
    const JPH::BodyInterface& bodyInterface = m_physicsSystem->GetBodyInterface();
    return toGlm(bodyInterface.GetRotation(bodyId));
}

void PhysicsWorld::setBodyTransform(JPH::BodyID bodyId,
                                     const glm::vec3& position,
                                     const glm::quat& rotation)
{
    // Placed now, so an older target must not move it again.
    m_kinematicTargets.erase(bodyId.GetIndexAndSequenceNumber());
    JPH::BodyInterface& bodyInterface = m_physicsSystem->GetBodyInterface();
    bodyInterface.SetPositionAndRotation(bodyId, toJolt(position), toJolt(rotation),
                                          JPH::EActivation::Activate);
}

void PhysicsWorld::setKinematicTarget(JPH::BodyID bodyId,
                                      const glm::vec3& position,
                                      const glm::quat& rotation)
{
    if (!m_initialized || bodyId.IsInvalid())
    {
        return;
    }
    m_kinematicTargets[bodyId.GetIndexAndSequenceNumber()] = {bodyId, position, rotation};
}

void PhysicsWorld::applyKinematicTargets(float duration)
{
    JPH::BodyInterface& bodyInterface = m_physicsSystem->GetBodyInterface();
    for (const auto& [key, target] : m_kinematicTargets)
    {
        bodyInterface.MoveKinematic(target.body, toJolt(target.position),
                                    toJolt(target.rotation), duration);
    }
    m_kinematicTargets.clear();
}

void PhysicsWorld::warnConstraintRefused(const char* why)
{
    Logger::warning(std::string("PhysicsWorld: constraint not created; ") + why);
}

bool PhysicsWorld::isBodyAt(JPH::BodyID bodyId,
                            const glm::vec3& position,
                            const glm::quat& rotation) const
{
    const JPH::BodyInterface& bodyInterface = m_physicsSystem->GetBodyInterface();
    const glm::vec3 oldPosition = toGlm(bodyInterface.GetPosition(bodyId));
    const glm::quat oldRotation = toGlm(bodyInterface.GetRotation(bodyId));
    // Float round-off only: the position tolerance grows with distance from
    // the origin, and 1e-8 on 1 - |dot| is about 0.02 degree.
    const float kPositionEpsilon = 1e-5f * std::max(1.0f, glm::length(position));
    const float kRotationEpsilon = 1e-8f;
    return glm::length(position - oldPosition) <= kPositionEpsilon
        && 1.0f - std::abs(glm::dot(rotation, oldRotation)) <= kRotationEpsilon;
}

bool PhysicsWorld::holdBodyAt(JPH::BodyID bodyId,
                              const glm::vec3& position,
                              const glm::quat& rotation)
{
    // Compared first, so an untouched body costs a read, not a broad-phase
    // update every Edit-mode frame.
    if (isBodyAt(bodyId, position, rotation))
    {
        return false;
    }
    setBodyTransform(bodyId, position, rotation);
    m_physicsSystem->GetBodyInterface().SetLinearAndAngularVelocity(
        bodyId, JPH::Vec3::sZero(), JPH::Vec3::sZero());
    return true;
}

bool PhysicsWorld::moveStaticBody(JPH::BodyID bodyId,
                                  const glm::vec3& position,
                                  const glm::quat& rotation)
{
    if (!m_initialized || bodyId.IsInvalid() || isBodyAt(bodyId, position, rotation))
    {
        return false;
    }
    wakeBodiesNear(bodyId);
    m_physicsSystem->GetBodyInterface().SetPositionAndRotation(
        bodyId, toJolt(position), toJolt(rotation), JPH::EActivation::DontActivate);
    wakeBodiesNear(bodyId);
    for (const auto& [index, constraint] : m_constraints)
    {
        if (constraint.getBodyA() == bodyId || constraint.getBodyB() == bodyId)
        {
            wakeJointedBodies(constraint);
        }
    }
    return true;
}

void PhysicsWorld::setBodySurface(JPH::BodyID bodyId, float friction, float restitution)
{
    if (!m_initialized || bodyId.IsInvalid())
    {
        return;
    }
    JPH::BodyInterface& bodyInterface = m_physicsSystem->GetBodyInterface();
    bodyInterface.SetFriction(bodyId, friction);
    bodyInterface.SetRestitution(bodyId, restitution);
}

void PhysicsWorld::applyForce(JPH::BodyID bodyId, const glm::vec3& force)
{
    if (!m_initialized || isPaused() || bodyId.IsInvalid())
    {
        return;
    }
    FrameForce& asked = m_frameForces[bodyId.GetIndexAndSequenceNumber()];
    asked.body = bodyId;
    asked.newtons += force;
}

void PhysicsWorld::shareOutFrameForces(float from, float to)
{
    for (const auto& [key, force] : m_frameForces)
    {
        StepPushes& pushes = m_stepPushes[key];
        pushes.body = force.body;
        float stepStart = 0.0f;
        for (glm::vec3& push : pushes.steps)
        {
            const float stepEnd = stepStart + m_fixedTimestep;
            const float shared = std::min(to, stepEnd) - std::max(from, stepStart);
            if (shared > 0.0f)
            {
                push += force.newtons * shared;
            }
            stepStart = stepEnd;
        }
    }
    m_frameForces.clear();
}

void PhysicsWorld::forgetAppliedPushes(int steps)
{
    for (auto entry = m_stepPushes.begin(); entry != m_stepPushes.end();)
    {
        auto& pushes = entry->second.steps;
        const auto unused = std::move(pushes.begin() + steps, pushes.end(), pushes.begin());
        std::fill(unused, pushes.end(), glm::vec3(0.0f));
        const bool isDone = std::all_of(pushes.begin(), pushes.end(),
            [](const glm::vec3& push) { return push == glm::vec3(0.0f); });
        entry = isDone ? m_stepPushes.erase(entry) : std::next(entry);
    }
}

void PhysicsWorld::applyImpulse(JPH::BodyID bodyId, const glm::vec3& impulse)
{
    JPH::BodyInterface& bodyInterface = m_physicsSystem->GetBodyInterface();
    bodyInterface.AddImpulse(bodyId, toJolt(impulse));
}

bool PhysicsWorld::hasRoomForBody() const
{
    return m_initialized && m_physicsSystem->GetNumBodies() < m_physicsSystem->GetMaxBodies();
}

unsigned int PhysicsWorld::getActiveBodyCount() const
{
    if (!m_initialized)
    {
        return 0;
    }
    return m_physicsSystem->GetNumActiveBodies(JPH::EBodyType::RigidBody);
}

JPH::BodyInterface& PhysicsWorld::getBodyInterface()
{
    return m_physicsSystem->GetBodyInterface();
}

const JPH::BodyInterface& PhysicsWorld::getBodyInterface() const
{
    return m_physicsSystem->GetBodyInterface();
}

// ---------------------------------------------------------------------------
// Constraint helpers
// ---------------------------------------------------------------------------

glm::vec3 PhysicsWorld::computeSliderNormalAxis(const glm::vec3& slideAxis)
{
    // Hughes-Möller (1999): pick the smallest-magnitude component of
    // the unit axis and build an orthogonal vector by zeroing that
    // component and swap-negating the other two. The choice of branch
    // depends purely on the axis vector, never on a world axis, so the
    // basis is reproducible across scene rotations rather than snapping
    // at a world-Y dot-product threshold (the prior implementation).
    const glm::vec3 a = glm::normalize(slideAxis);
    const float ax = std::abs(a.x);
    const float ay = std::abs(a.y);
    const float az = std::abs(a.z);
    glm::vec3 ortho;
    if (ax <= ay && ax <= az)
    {
        ortho = glm::vec3(0.0f, -a.z, a.y);
    }
    else if (ay <= ax && ay <= az)
    {
        ortho = glm::vec3(-a.z, 0.0f, a.x);
    }
    else
    {
        ortho = glm::vec3(-a.y, a.x, 0.0f);
    }
    return glm::normalize(ortho);
}

ConstraintHandle PhysicsWorld::registerConstraint(JPH::TwoBodyConstraint* constraint,
                                                   ConstraintType type,
                                                   JPH::BodyID bodyA, JPH::BodyID bodyB)
{
    ConstraintHandle handle;
    handle.index = m_nextConstraintIndex++;
    // Per-slot generation: a fresh slot starts at 1. Indices grow
    // monotonically (no reuse), so the index alone disambiguates handles;
    // generation is reserved for future slot recycling.
    handle.generation = 1;

    PhysicsConstraint pc;
    pc.m_constraint = constraint;
    pc.m_handle = handle;
    pc.m_type = type;
    pc.m_bodyA = bodyA;
    pc.m_bodyB = bodyB;

    m_physicsSystem->AddConstraint(constraint);
    m_constraints[handle.index] = std::move(pc);

    return handle;
}

// ---------------------------------------------------------------------------
// Constraint creation
// ---------------------------------------------------------------------------

ConstraintHandle PhysicsWorld::addHingeConstraint(
    JPH::BodyID bodyA, JPH::BodyID bodyB,
    const glm::vec3& pivotPoint,
    const glm::vec3& hingeAxis,
    const glm::vec3& normalAxis,
    float limitsMinDeg, float limitsMaxDeg,
    float maxFrictionTorque)
{
    JPH::HingeConstraintSettings settings;
    settings.mSpace = JPH::EConstraintSpace::WorldSpace;
    settings.mPoint1 = toJolt(pivotPoint);
    settings.mPoint2 = toJolt(pivotPoint);
    settings.mHingeAxis1 = toJolt(hingeAxis);
    settings.mHingeAxis2 = toJolt(hingeAxis);
    settings.mNormalAxis1 = toJolt(normalAxis);
    settings.mNormalAxis2 = toJolt(normalAxis);
    settings.mLimitsMin = JPH::DegreesToRadians(limitsMinDeg);
    settings.mLimitsMax = JPH::DegreesToRadians(limitsMaxDeg);
    settings.mMaxFrictionTorque = maxFrictionTorque;

    return withBodyPair(bodyA, bodyB, [&](JPH::Body& bA, JPH::Body& bB)
    {
        auto* constraint = static_cast<JPH::HingeConstraint*>(
            settings.Create(bA, bB));
        return registerConstraint(constraint, ConstraintType::HINGE, bodyA, bodyB);
    });
}

ConstraintHandle PhysicsWorld::addFixedConstraint(
    JPH::BodyID bodyA, JPH::BodyID bodyB)
{
    JPH::FixedConstraintSettings settings;
    settings.mSpace = JPH::EConstraintSpace::WorldSpace;
    settings.mAutoDetectPoint = true;

    return withBodyPair(bodyA, bodyB, [&](JPH::Body& bA, JPH::Body& bB)
    {
        auto* constraint = static_cast<JPH::FixedConstraint*>(
            settings.Create(bA, bB));
        return registerConstraint(constraint, ConstraintType::FIXED, bodyA, bodyB);
    });
}

ConstraintHandle PhysicsWorld::addDistanceConstraint(
    JPH::BodyID bodyA, JPH::BodyID bodyB,
    const glm::vec3& pointA, const glm::vec3& pointB,
    float minDist, float maxDist,
    float springFrequency, float springDamping)
{
    JPH::DistanceConstraintSettings settings;
    settings.mSpace = JPH::EConstraintSpace::WorldSpace;
    settings.mPoint1 = toJolt(pointA);
    settings.mPoint2 = toJolt(pointB);
    settings.mMinDistance = minDist;
    settings.mMaxDistance = maxDist;

    if (springFrequency > 0.0f)
    {
        settings.mLimitsSpringSettings.mMode = JPH::ESpringMode::FrequencyAndDamping;
        settings.mLimitsSpringSettings.mFrequency = springFrequency;
        settings.mLimitsSpringSettings.mDamping = springDamping;
    }

    return withBodyPair(bodyA, bodyB, [&](JPH::Body& bA, JPH::Body& bB)
    {
        auto* constraint = static_cast<JPH::DistanceConstraint*>(
            settings.Create(bA, bB));
        return registerConstraint(constraint, ConstraintType::DISTANCE, bodyA, bodyB);
    });
}

ConstraintHandle PhysicsWorld::addPointConstraint(
    JPH::BodyID bodyA, JPH::BodyID bodyB,
    const glm::vec3& pivotPoint)
{
    JPH::PointConstraintSettings settings;
    settings.mSpace = JPH::EConstraintSpace::WorldSpace;
    settings.mPoint1 = toJolt(pivotPoint);
    settings.mPoint2 = toJolt(pivotPoint);

    return withBodyPair(bodyA, bodyB, [&](JPH::Body& bA, JPH::Body& bB)
    {
        auto* constraint = static_cast<JPH::PointConstraint*>(
            settings.Create(bA, bB));
        return registerConstraint(constraint, ConstraintType::POINT, bodyA, bodyB);
    });
}

ConstraintHandle PhysicsWorld::addSliderConstraint(
    JPH::BodyID bodyA, JPH::BodyID bodyB,
    const glm::vec3& slideAxis,
    float limitsMin, float limitsMax,
    float maxFrictionForce)
{
    JPH::SliderConstraintSettings settings;
    settings.mSpace = JPH::EConstraintSpace::WorldSpace;
    settings.mSliderAxis1 = toJolt(slideAxis);
    settings.mSliderAxis2 = toJolt(slideAxis);

    // Phase 10.9 Ph7: Hughes-Möller orthonormalize. See the static
    // helper for the rationale; in short, the basis depends only on
    // `slideAxis`, never on a world axis, so two scenes with identical
    // geometry rotated 90° produce a rotation-consistent basis instead
    // of crossing a world-Y dot-product threshold.
    const JPH::Vec3 normal = toJolt(computeSliderNormalAxis(slideAxis));
    settings.mNormalAxis1 = normal;
    settings.mNormalAxis2 = normal;

    // Anchor the slider between the two bodies as they stand now; unset, a
    // world-space slider is anchored at the world origin, so the pair tilts
    // and drifts off its axis.
    settings.mAutoDetectPoint = true;
    settings.mLimitsMin = limitsMin;
    settings.mLimitsMax = limitsMax;
    settings.mMaxFrictionForce = maxFrictionForce;

    return withBodyPair(bodyA, bodyB, [&](JPH::Body& bA, JPH::Body& bB)
    {
        auto* constraint = static_cast<JPH::SliderConstraint*>(
            settings.Create(bA, bB));
        return registerConstraint(constraint, ConstraintType::SLIDER, bodyA, bodyB);
    });
}

// ---------------------------------------------------------------------------
// Constraint access and removal
// ---------------------------------------------------------------------------

PhysicsConstraint* PhysicsWorld::getConstraint(ConstraintHandle handle)
{
    return const_cast<PhysicsConstraint*>(std::as_const(*this).getConstraint(handle));
}

// The one handle lookup: a handle is live only while its slot holds a
// constraint of the same generation.
const PhysicsConstraint* PhysicsWorld::getConstraint(ConstraintHandle handle) const
{
    if (!handle.isValid())
    {
        return nullptr;
    }

    auto it = m_constraints.find(handle.index);
    if (it == m_constraints.end() || it->second.getHandle().generation != handle.generation)
    {
        return nullptr;
    }
    return &it->second;
}

void PhysicsWorld::removeConstraint(ConstraintHandle handle)
{
    if (!m_initialized)
    {
        return;
    }

    PhysicsConstraint* constraint = getConstraint(handle);
    if (!constraint)
    {
        return;
    }

    wakeJointedBodies(*constraint);
    JPH::TwoBodyConstraint* joltConstraint = constraint->getJoltConstraint();
    if (joltConstraint)
    {
        m_physicsSystem->RemoveConstraint(joltConstraint);
    }

    m_constraints.erase(handle.index);
}

void PhysicsWorld::removeConstraintsForBody(JPH::BodyID bodyId)
{
    if (!m_initialized || bodyId.IsInvalid())
    {
        return;
    }

    // Collect handles to remove (don't modify map during iteration)
    std::vector<ConstraintHandle> toRemove;
    for (const auto& [idx, constraint] : m_constraints)
    {
        if (constraint.getBodyA() == bodyId || constraint.getBodyB() == bodyId)
        {
            toRemove.push_back(constraint.getHandle());
        }
    }

    for (const auto& handle : toRemove)
    {
        removeConstraint(handle);
    }
}

void PhysicsWorld::checkBreakableConstraints(float deltaTime)
{
    if (!m_initialized || deltaTime <= 0.0f)
    {
        return;
    }

    for (auto& [idx, constraint] : m_constraints)
    {
        if (constraint.getBreakForce() <= 0.0f || !constraint.isEnabled())
        {
            continue;
        }

        // Phase 10.9 Slice 7 Ph4: sum every lambda the constraint
        // exposes — position, rotation, position-limit (slider),
        // rotation-limit (hinge), motor. The pre-Ph4 code only read
        // the position lambda, so a hinge breaking from torque
        // (e.g. door slammed past its angle limit) or a slider
        // breaking from translation-limit force never registered.
        // Units are fudged: linear impulse (kg·m/s) and angular
        // impulse (kg·m²/s) are both treated as scalar contributions
        // to a single "stress" magnitude. That's the same Frobenius-
        // style aggregation Jolt's own ConstraintTester demos use,
        // and it lets game projects set a single `breakForce`
        // threshold without separately tuning torque vs force.
        float impulse = 0.0f;
        switch (constraint.getType())
        {
        case ConstraintType::HINGE:
            if (auto* h = constraint.asHinge())
            {
                impulse  = glm::length(toGlm(h->GetTotalLambdaPosition()));
                // Vector<2> rotation: pack with z=0 so glm::length works.
                JPH::Vector<2> rot = h->GetTotalLambdaRotation();
                impulse += glm::length(glm::vec2(rot[0], rot[1]));
                impulse += std::abs(h->GetTotalLambdaRotationLimits());
                impulse += std::abs(h->GetTotalLambdaMotor());
            }
            break;
        case ConstraintType::FIXED:
            if (auto* f = constraint.asFixed())
            {
                impulse  = glm::length(toGlm(f->GetTotalLambdaPosition()));
                impulse += glm::length(toGlm(f->GetTotalLambdaRotation()));
            }
            break;
        case ConstraintType::DISTANCE:
            if (auto* d = constraint.asDistance())
            {
                impulse = std::abs(d->GetTotalLambdaPosition());
            }
            break;
        case ConstraintType::POINT:
            if (auto* p = constraint.asPoint())
            {
                impulse = glm::length(toGlm(p->GetTotalLambdaPosition()));
            }
            break;
        case ConstraintType::SLIDER:
            if (auto* s = constraint.asSlider())
            {
                // Slider position is Vector<2> (perpendicular to slide).
                JPH::Vector<2> pos = s->GetTotalLambdaPosition();
                impulse  = glm::length(glm::vec2(pos[0], pos[1]));
                impulse += std::abs(s->GetTotalLambdaPositionLimits());
                impulse += glm::length(toGlm(s->GetTotalLambdaRotation()));
                impulse += std::abs(s->GetTotalLambdaMotor());
            }
            break;
        }

        float force = impulse / deltaTime;
        constraint.m_currentForce = force;

        if (force > constraint.getBreakForce())
        {
            constraint.setEnabled(false);
            wakeJointedBodies(constraint);
            Logger::info("Constraint " + std::to_string(constraint.getHandle().index) +
                         " broke (force: " + std::to_string(force) +
                         " > threshold: " + std::to_string(constraint.getBreakForce()) + ")");
        }
    }
}

std::vector<ConstraintHandle> PhysicsWorld::getConstraintHandles() const
{
    std::vector<ConstraintHandle> handles;
    handles.reserve(m_constraints.size());
    for (const auto& [idx, constraint] : m_constraints)
    {
        handles.push_back(constraint.getHandle());
    }
    return handles;
}

// ---------------------------------------------------------------------------
// Raycasting
// ---------------------------------------------------------------------------

bool PhysicsWorld::rayCast(const glm::vec3& origin, const glm::vec3& direction,
                            JPH::BodyID& outBodyId, float& outFraction) const
{
    outBodyId = JPH::BodyID();
    if (!m_initialized || isZeroDirection(direction))
    {
        return false;
    }

    JPH::RRayCast ray(toJolt(origin), toJolt(direction));
    JPH::RayCastResult result;

    bool hit = m_physicsSystem->GetNarrowPhaseQuery().CastRay(
        ray, result);

    if (hit)
    {
        outBodyId = result.mBodyID;
        outFraction = result.mFraction;
    }

    return hit;
}

bool PhysicsWorld::rayCast(const glm::vec3& origin, const glm::vec3& direction,
                            float maxDistance,
                            JPH::BodyID& outBodyId, float& outHitDistance,
                            JPH::BodyID ignoreBodyId) const
{
    // The invalid id matches no body, so nothing is ignored by default.
    return rayCast(origin, direction, maxDistance, outBodyId, outHitDistance,
                   JPH::IgnoreSingleBodyFilter{ignoreBodyId});
}

bool PhysicsWorld::rayCast(const glm::vec3& origin, const glm::vec3& direction,
                            float maxDistance,
                            JPH::BodyID& outBodyId, float& outHitDistance,
                            const JPH::BodyFilter& bodyFilter) const
{
    outBodyId = JPH::BodyID();
    if (!m_initialized || maxDistance <= 0.0f || isZeroDirection(direction))
    {
        return false;
    }

    // Phase 10.9 Ph2: Construct the Jolt ray with `direction * maxDistance`
    // exactly once — caller hands us the unit direction and the range
    // separately, and we compute the world-unit hit distance from the
    // returned fraction here. Removes the `dir * range` then
    // `fraction * range` double-scaling pattern from the call site.
    const JPH::RRayCast ray(toJolt(origin), toJolt(direction * maxDistance));
    JPH::RayCastResult result;

    const bool hit = m_physicsSystem->GetNarrowPhaseQuery().CastRay(
        ray, result, JPH::BroadPhaseLayerFilter{}, JPH::ObjectLayerFilter{}, bodyFilter);

    if (hit)
    {
        outBodyId = result.mBodyID;
        outHitDistance = result.mFraction * maxDistance;
    }

    return hit;
}

bool PhysicsWorld::sphereCast(const glm::vec3& origin,
                               const glm::vec3& direction,
                               float radius, float maxDistance,
                               JPH::BodyID& outBodyId, float& outHitDistance,
                               JPH::BodyID ignoreBodyId) const
{
    outBodyId = JPH::BodyID();
    if (!m_initialized || maxDistance <= 0.0f || radius <= 0.0f || isZeroDirection(direction))
    {
        return false;
    }

    // Phase 10.9 Slice 7 Ph3 — sweep a sphere of `radius` from `origin`
    // along `direction * maxDistance`. Mirrors the rayCast(maxDistance,
    // ignoreBody) shape so consumers don't have to translate fractions
    // back to world units. Jolt's RShapeCast::sFromWorldTransform takes
    // the direction as a translation vector, so we pre-multiply by the
    // range here (same convention as the rayCast overload above).
    JPH::Ref<JPH::Shape> sphere = new JPH::SphereShape(radius);
    const JPH::RShapeCast cast = JPH::RShapeCast::sFromWorldTransform(
        sphere,
        JPH::Vec3::sReplicate(1.0f),
        JPH::RMat44::sTranslation(JPH::RVec3(origin.x, origin.y, origin.z)),
        toJolt(direction * maxDistance));

    JPH::ShapeCastSettings settings;
    JPH::ClosestHitCollisionCollector<JPH::CastShapeCollector> collector;

    const JPH::NarrowPhaseQuery& query = m_physicsSystem->GetNarrowPhaseQuery();
    if (ignoreBodyId.IsInvalid())
    {
        query.CastShape(cast, settings, JPH::RVec3::sZero(), collector);
    }
    else
    {
        query.CastShape(cast, settings, JPH::RVec3::sZero(), collector,
                        JPH::BroadPhaseLayerFilter{},
                        JPH::ObjectLayerFilter{},
                        JPH::IgnoreSingleBodyFilter{ignoreBodyId});
    }

    if (!collector.HadHit())
    {
        return false;
    }
    outBodyId = collector.mHit.mBodyID2;
    outHitDistance = collector.mHit.mFraction * maxDistance;
    return true;
}

void PhysicsWorld::applyImpulseAtPoint(JPH::BodyID bodyId,
                                        const glm::vec3& impulse,
                                        const glm::vec3& worldPoint)
{
    if (!m_initialized || bodyId.IsInvalid())
    {
        return;
    }

    JPH::BodyInterface& bodyInterface = m_physicsSystem->GetBodyInterface();
    bodyInterface.AddImpulse(bodyId, toJolt(impulse), toJolt(worldPoint));
}

JPH::EMotionType PhysicsWorld::getBodyMotionType(JPH::BodyID bodyId) const
{
    if (!m_initialized || bodyId.IsInvalid())
    {
        return JPH::EMotionType::Static;
    }

    const JPH::BodyInterface& bodyInterface = m_physicsSystem->GetBodyInterface();
    return bodyInterface.GetMotionType(bodyId);
}

} // namespace Vestige
