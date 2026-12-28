// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file physics_world.h
/// @brief Jolt PhysicsSystem wrapper — the central physics subsystem.
#pragma once

#include "physics/physics_layers.h"
#include "physics/physics_constraint.h"
#include "physics/surface_material.h"

#include <Jolt/Jolt.h>
#include <Jolt/Core/TempAllocator.h>
#include <Jolt/Core/JobSystemThreadPool.h>
#include <Jolt/Physics/PhysicsSystem.h>
#include <Jolt/Physics/Body/BodyCreationSettings.h>
#include <Jolt/Physics/Body/BodyFilter.h>
#include <Jolt/Physics/Body/BodyID.h>
#include <Jolt/Physics/Body/BodyLockMulti.h>
#include <Jolt/Physics/Body/Body.h>

#include <array>
#include <functional>

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <map>
#include <memory>
#include <vector>

namespace Vestige
{

class EventBus;              // engine/core/event_bus.h — collision-event sink.
class ContactEventListener;  // engine/physics/contact_event.h — AX4 S3.

/// @brief Configuration for PhysicsWorld initialization.
struct PhysicsWorldConfig
{
    float fixedTimestep = 1.0f / 60.0f;
    int collisionSteps = 1;
    unsigned int maxBodies = 4096;
    unsigned int numBodyMutexes = 0;       ///< 0 = auto
    /// Limits on what touches at once. Past them objects sink into each other,
    /// so they go with maxBodies: a heap has about three contacts per body, and
    /// more pairs whose bounds overlap.
    unsigned int maxBodyPairs = 4 * 4096;
    unsigned int maxContactConstraints = 3 * 4096;
    int threadCount = -1;                  ///< -1 = auto (hardware_concurrency - 1)
};

/// @brief The grip of a body that sets none of its own, fixed or moving: a
///        RigidBody, a plain mesh, the terrain and the ground plane.
inline constexpr float DEFAULT_BODY_FRICTION = 0.5f;
/// @brief The bounce, 0 to 1, of a body that sets none of its own. When two
///        bodies touch the larger one counts, so a fixed body adds none.
///        So does a kinematic one: a lift must not make a crate hop.
inline constexpr float FIXED_BODY_RESTITUTION  = 0.0f;
inline constexpr float MOVING_BODY_RESTITUTION = 0.3f;

/// @brief Wraps the Jolt PhysicsSystem and manages the physics simulation.
class PhysicsWorld
{
public:
    PhysicsWorld();
    ~PhysicsWorld();

    // Non-copyable
    PhysicsWorld(const PhysicsWorld&) = delete;
    PhysicsWorld& operator=(const PhysicsWorld&) = delete;

    /// @brief Initializes the Jolt physics system.
    bool initialize(const PhysicsWorldConfig& config = {});

    /// @brief Shuts down the physics system and releases resources.
    /// Registered shutdown listeners run first, while the world is intact.
    void shutdown();

    /// @brief Registers a callback that runs once when this world shuts down
    ///        (or is destroyed), before anything is torn down. An owner of
    ///        bodies or constraints uses it to release them in time. One
    ///        listener per owner; a second call replaces the first.
    /// @param owner Key identifying the listener (normally the owner's this).
    void addShutdownListener(const void* owner, std::function<void()> listener);

    /// @brief Removes the listener registered for @a owner, if any.
    void removeShutdownListener(const void* owner);

    /// @brief Sets the EventBus that collision events are published on
    ///        (AX4 S3). Without one, contacts are still drained each frame
    ///        (so the queue can't grow unbounded) but nothing is published.
    void setEventBus(EventBus& bus) { m_eventBus = &bus; }

    /// @brief Steps the physics simulation with fixed-timestep accumulation.
    void update(float deltaTime);

    /// @brief Steps the physics simulation with fixed-timestep accumulation,
    ///        invoking @a onFixedStep once per substep with the substep
    ///        duration. Phase 10.9 Slice 7 Ph1: lets callers (engine,
    ///        character-controller integration) hook in at fixed-step
    ///        cadence rather than frame cadence, so a frame that runs
    ///        zero or multiple substeps produces a corresponding number
    ///        of integrations rather than the once-per-frame approximation
    ///        the simpler `update(deltaTime)` overload provides.
    void update(float deltaTime, const std::function<void(float dt)>& onFixedStep);

    /// @brief Pauses or resumes the simulation (3D_E-1367: paused in the
    ///        editor's Edit mode). While paused `update` steps nothing, and
    ///        RigidBody::syncTransform moves dynamic bodies to their entities.
    void setPaused(bool paused) { m_paused = paused; }
    bool isPaused() const { return m_paused || m_suspended; }

    /// @brief True in the editor's Edit mode only: every move of an object is
    ///        then the author's.
    bool isPausedForEditing() const { return m_paused; }

    /// @brief The game's own stop (a pause menu), held apart from setPaused()
    ///        so leaving the menu does not restart a world the editor paused
    ///        (3D_E-1476). The world steps only when neither holds it.
    void setSuspended(bool suspended) { m_suspended = suspended; }

    /// @brief Returns the configured fixed timestep (seconds).
    float getFixedTimestep() const { return m_fixedTimestep; }

    /// @brief Creates a static body and adds it to the world, with the grip and
    ///        bounce of DEFAULT_BODY_FRICTION and FIXED_BODY_RESTITUTION.
    /// @return The body ID, or invalid if creation failed.
    JPH::BodyID createStaticBody(const JPH::Shape* shape,
                                  const glm::vec3& position,
                                  const glm::quat& rotation = glm::quat(1, 0, 0, 0));

    /// @brief Creates a dynamic body and adds it to the world.
    /// @param sweeps Keeps the body from passing through something thin in one
    ///        step, for the price of a shape cast whenever it moves far for its
    ///        size: 0.75 of its inner radius per step, which for a 10 cm piece
    ///        is under 3 m/s. Not worth it for debris that is soon gone.
    JPH::BodyID createDynamicBody(const JPH::Shape* shape,
                                   const glm::vec3& position,
                                   const glm::quat& rotation = glm::quat(1, 0, 0, 0),
                                   float mass = 1.0f,
                                   float friction = DEFAULT_BODY_FRICTION,
                                   float restitution = MOVING_BODY_RESTITUTION,
                                   bool sweeps = true);

    /// @brief Creates a kinematic body and adds it to the world.
    JPH::BodyID createKinematicBody(const JPH::Shape* shape,
                                     const glm::vec3& position,
                                     const glm::quat& rotation = glm::quat(1, 0, 0, 0));

    /// @brief Creates a body from full Jolt settings and adds it to the world,
    ///        for what the calls above leave out, such as `mAllowedDOFs` (a
    ///        body locked to a plane). Take the layer from `ObjectLayers`.
    /// @return The body ID, or invalid if creation failed.
    JPH::BodyID createBody(const JPH::BodyCreationSettings& settings);

    /// @brief Removes a body from the world and destroys it, with every
    ///        constraint on it. Sleeping bodies that it held up wake.
    void destroyBody(JPH::BodyID bodyId);

    /// @brief Wakes the bodies that touch this one or nearly do. Jolt wakes
    ///        nobody when a body is removed or moved by hand, so a sleeper
    ///        that rested on it would hang in the air.
    void wakeBodiesNear(JPH::BodyID bodyId);

    /// @brief Tags a body with its owning entity id + surface material,
    ///        stored in the Jolt body user-data word (AX4 S2). Call once
    ///        after creation. Main thread only (uses BodyInterface).
    void setBodyTags(JPH::BodyID bodyId, EntityId entityId, SurfaceMaterial material);

    /// @brief Returns a body's surface material (Default if unset/invalid).
    /// @note MAIN THREAD ONLY — goes through `BodyInterface::GetUserData`,
    ///       which takes a body lock. Never call from a Jolt contact
    ///       callback (read `inBody.GetUserData()` lock-free there instead).
    SurfaceMaterial getSurfaceMaterial(JPH::BodyID bodyId) const;

    /// @brief Names the body that stands in for ground the scene does not have
    ///        (invalid for none). Where the scene has ground of its own at the
    ///        same height, that is what a foot stands on and what a falling
    ///        object hits: findGround() finds it first, and no CollisionEvent
    ///        reports the stand-in there. 2D bodies fall through it, so that a
    ///        2D level can have pits. Call after initialize().
    void setStandInGround(JPH::BodyID bodyId);
    JPH::BodyID getStandInGround() const { return m_standInGround; }

    /// @brief Returns a body's owning entity id (0 == none).
    /// @note MAIN THREAD ONLY — same locking caveat as getSurfaceMaterial.
    EntityId getBodyEntity(JPH::BodyID bodyId) const;

    /// @brief Gets the position of a body.
    glm::vec3 getBodyPosition(JPH::BodyID bodyId) const;

    /// @brief Gets the rotation of a body.
    glm::quat getBodyRotation(JPH::BodyID bodyId) const;

    /// @brief Sets the position and rotation of a kinematic body.
    void setBodyTransform(JPH::BodyID bodyId,
                           const glm::vec3& position,
                           const glm::quat& rotation);

    /// @brief Sets where a kinematic body must be when this frame's physics
    ///        steps end. update() moves it there over all of them, with the
    ///        velocity that takes it there, so it carries and pushes dynamic
    ///        bodies it touches. A frame that runs no step keeps the target
    ///        for the next; setBodyTransform() and destroyBody() drop it.
    void setKinematicTarget(JPH::BodyID bodyId,
                            const glm::vec3& position,
                            const glm::quat& rotation);

    /// @brief Moves a body to @p position / @p rotation and stops it, when it
    ///        is not already there. Used while paused, so an edited dynamic
    ///        body starts Play from rest where the author put it.
    /// @return True when it had to be moved.
    bool holdBodyAt(JPH::BodyID bodyId,
                    const glm::vec3& position,
                    const glm::quat& rotation);

    /// @brief Moves a static body to @p position / @p rotation when it is not
    ///        already there, and wakes what rested on it, what it now touches
    ///        and what is jointed to it. The body and its shape stay.
    /// @return True when it had to be moved.
    bool moveStaticBody(JPH::BodyID bodyId,
                        const glm::vec3& position,
                        const glm::quat& rotation);

    /// @brief Gives a body its grip and bounce. Wakes nobody.
    void setBodySurface(JPH::BodyID bodyId, float friction, float restitution);

    /// @brief Pushes a dynamic body with @p force (newtons) for one frame, the
    ///        one the next update() is for: call it every frame for a steady
    ///        push, which is then as strong on every step at any frame rate.
    ///        For a single kick use applyImpulse(), which does not depend on
    ///        the length of a frame. Forces add up, and the part of a frame
    ///        that no step covers yet waits for the step that does, also while
    ///        the world is suspended. Edit mode and destroyBody() drop them. A
    ///        force asked for in a paused world does nothing, as no time passes
    ///        there.
    void applyForce(JPH::BodyID bodyId, const glm::vec3& force);

    /// @brief Applies an impulse to a dynamic body.
    void applyImpulse(JPH::BodyID bodyId, const glm::vec3& impulse);

    /// @brief True while the body limit leaves room for another body.
    bool hasRoomForBody() const;

    /// @brief Returns the number of active bodies.
    unsigned int getActiveBodyCount() const;

    /// @brief Returns true if the physics world has been initialized.
    bool isInitialized() const { return m_initialized; }

    /// @brief Direct access to the Jolt physics system (for advanced use).
    JPH::PhysicsSystem* getSystem() { return m_physicsSystem.get(); }
    const JPH::PhysicsSystem* getSystem() const { return m_physicsSystem.get(); }

    /// @brief Access the body interface (thread-safe, locking variant).
    JPH::BodyInterface& getBodyInterface();
    const JPH::BodyInterface& getBodyInterface() const;

    /// @brief Access the temp allocator (for CharacterVirtual, etc.).
    JPH::TempAllocator* getTempAllocator() { return m_tempAllocator.get(); }

    /// @brief Access the collision layer filters.
    const BroadPhaseLayerMapping& getBroadPhaseMapping() const { return m_broadPhaseMapping; }
    const ObjectLayerPairFilter& getObjectPairFilter() const { return m_objectPairFilter; }
    const ObjectVsBroadPhaseFilter& getObjectVsBroadPhaseFilter() const { return m_objectVsBpFilter; }

    // ----- Constraint management -----

    /// @brief Creates a hinge constraint between two bodies.
    /// Pass invalid BodyID for bodyA to attach bodyB to the world.
    ConstraintHandle addHingeConstraint(
        JPH::BodyID bodyA, JPH::BodyID bodyB,
        const glm::vec3& pivotPoint,
        const glm::vec3& hingeAxis,
        const glm::vec3& normalAxis,
        float limitsMinDeg = -180.0f,
        float limitsMaxDeg = 180.0f,
        float maxFrictionTorque = 0.0f);

    /// @brief Creates a fixed constraint welding two bodies together.
    ConstraintHandle addFixedConstraint(
        JPH::BodyID bodyA, JPH::BodyID bodyB);

    /// @brief Creates a distance constraint between attachment points.
    /// Set minDist/maxDist to -1 for auto-detection from body positions.
    ConstraintHandle addDistanceConstraint(
        JPH::BodyID bodyA, JPH::BodyID bodyB,
        const glm::vec3& pointA, const glm::vec3& pointB,
        float minDist = -1.0f, float maxDist = -1.0f,
        float springFrequency = 0.0f, float springDamping = 0.0f);

    /// @brief Creates a point (ball-and-socket) constraint.
    ConstraintHandle addPointConstraint(
        JPH::BodyID bodyA, JPH::BodyID bodyB,
        const glm::vec3& pivotPoint);

    /// @brief Creates a slider constraint along an axis.
    ConstraintHandle addSliderConstraint(
        JPH::BodyID bodyA, JPH::BodyID bodyB,
        const glm::vec3& slideAxis,
        float limitsMin = -1.0f, float limitsMax = 1.0f,
        float maxFrictionForce = 0.0f);

    /// @brief Returns a constraint by handle, or nullptr if invalid/stale.
    PhysicsConstraint* getConstraint(ConstraintHandle handle);
    const PhysicsConstraint* getConstraint(ConstraintHandle handle) const;

    /// @brief Removes a constraint by handle, and wakes the bodies it joined.
    void removeConstraint(ConstraintHandle handle);

    /// @brief Removes all constraints that reference the given body.
    void removeConstraintsForBody(JPH::BodyID bodyId);

    /// @brief Checks breakable constraints and disables those exceeding their threshold.
    /// Call after update() each frame.
    void checkBreakableConstraints(float deltaTime);

    /// @brief All registered constraint handles, enabled or not. The debug
    ///        overlay relies on this to draw disabled (broken) ones red.
    std::vector<ConstraintHandle> getConstraintHandles() const;

    // ----- Raycasting -----

    /// @brief Casts a ray and returns the closest hit body.
    /// @param origin Ray origin in world space.
    /// @param direction Ray direction (not normalized — length = max distance).
    /// @param outBodyId The hit body, or an invalid ID on a miss.
    /// @param outFraction Set to the fraction along the ray [0,1] where the hit occurred.
    /// @return True if a body was hit.
    /// @note The newer overload that takes a `maxDistance` and writes
    ///       a world-unit `outHitDistance` is preferred for new code —
    ///       it avoids the `dir * range` then `fraction * range`
    ///       double-scaling pattern at the call site.
    bool rayCast(const glm::vec3& origin, const glm::vec3& direction,
                 JPH::BodyID& outBodyId, float& outFraction) const;

    /// @brief Casts a ray with an optional ignore-self filter.
    ///
    /// Direction is treated as a unit vector and `maxDistance` carries
    /// the range — separating them removes the
    ///     dir = unit * range; outFraction; hitPoint = origin + unit * outFraction * range
    /// pattern that the older overload encourages, where `range` has
    /// to appear at two call-sites in lockstep.
    ///
    /// @param origin Ray origin in world space.
    /// @param direction Unit-length ray direction.
    /// @param maxDistance Maximum cast distance in world units.
    /// @param outBodyId The hit body, or an invalid ID on a miss.
    /// @param outHitDistance Set to the world-unit distance from origin to hit.
    /// @param ignoreBodyId Optional body to exclude (e.g. the player's
    ///        own collider for combat / grab raycasts). Pass an
    ///        invalid `JPH::BodyID` (the default) to disable.
    /// @return True if a body was hit.
    bool rayCast(const glm::vec3& origin, const glm::vec3& direction,
                 float maxDistance,
                 JPH::BodyID& outBodyId, float& outHitDistance,
                 JPH::BodyID ignoreBodyId = JPH::BodyID()) const;

    /// @brief As the overload above, but the ray passes through every body
    ///        @a bodyFilter turns away.
    bool rayCast(const glm::vec3& origin, const glm::vec3& direction,
                 float maxDistance,
                 JPH::BodyID& outBodyId, float& outHitDistance,
                 const JPH::BodyFilter& bodyFilter) const;

    /// @brief Sweeps a sphere along a direction and returns the closest hit.
    ///
    /// Phase 10.9 Slice 7 Ph3 — pulled forward from Phase 10.8 CM3 (third-
    /// person camera boom-arm wall sweep). Mirrors the preferred `rayCast`
    /// shape: unit direction + range separated, world-unit hit distance,
    /// optional self-exclude filter for grab / boom cameras that own a
    /// collider in the swept volume.
    ///
    /// @param origin World-space sphere centre at start of sweep.
    /// @param direction Unit-length sweep direction.
    /// @param radius Sphere radius (world units, must be > 0).
    /// @param maxDistance Maximum sweep distance in world units (must be > 0).
    /// @param outBodyId The hit body, or an invalid ID on a miss.
    /// @param outHitDistance Set to world-unit distance from origin to first
    ///        contact along the sweep.
    /// @param ignoreBodyId Optional body to exclude (e.g. the camera rig's
    ///        own collider). Pass an invalid `JPH::BodyID` (the default)
    ///        to disable.
    /// @return True if the sphere hit something during the sweep.
    bool sphereCast(const glm::vec3& origin, const glm::vec3& direction,
                    float radius, float maxDistance,
                    JPH::BodyID& outBodyId, float& outHitDistance,
                    JPH::BodyID ignoreBodyId = JPH::BodyID()) const;

    /// @brief Applies an impulse at a specific world-space point on a body.
    void applyImpulseAtPoint(JPH::BodyID bodyId,
                              const glm::vec3& impulse,
                              const glm::vec3& worldPoint);

    /// @brief Returns the motion type of a body.
    JPH::EMotionType getBodyMotionType(JPH::BodyID bodyId) const;

    /// @brief Hughes-Möller orthonormalize: produce a unit vector
    /// perpendicular to `slideAxis` whose value depends only on
    /// `slideAxis` (no world-axis bias). Used for slider-constraint
    /// `normalAxis`. See Phase 10.9 Ph7 in ROADMAP.md.
    static glm::vec3 computeSliderNormalAxis(const glm::vec3& slideAxis);

private:
    std::unique_ptr<JPH::PhysicsSystem> m_physicsSystem;
    std::unique_ptr<JPH::TempAllocatorImpl> m_tempAllocator;
    std::unique_ptr<JPH::JobSystemThreadPool> m_jobSystem;

    BroadPhaseLayerMapping m_broadPhaseMapping;
    ObjectLayerPairFilter m_objectPairFilter;
    ObjectVsBroadPhaseFilter m_objectVsBpFilter;

    float m_fixedTimestep = 1.0f / 60.0f;
    int m_collisionSteps = 1;
    float m_accumulator = 0.0f;
    bool m_initialized = false;
    bool m_paused = false;
    bool m_suspended = false;
    std::vector<std::pair<const void*, std::function<void()>>> m_shutdownListeners;

    // ----- Collision-event bus (AX4 S3) -----
    std::unique_ptr<ContactEventListener> m_contactListener;
    EventBus* m_eventBus = nullptr;
    JPH::BodyID m_standInGround;  ///< See setStandInGround().

    /// @brief True when two bodies overlap now, asleep or not. False when
    ///        either is gone.
    bool areTouching(JPH::BodyID bodyId1, JPH::BodyID bodyId2) const;

    /// @brief Drains the contact listener's queue and publishes one
    ///        CollisionEvent per pending contact on m_eventBus. Always drains
    ///        (even with no bus) to bound the queue.
    void drainContactEvents();

    /// A kinematic body's pose for the end of the next frame's steps.
    struct KinematicTarget
    {
        JPH::BodyID body;
        glm::vec3 position;
        glm::quat rotation;
    };
    /// Targets not yet applied, by body index and sequence number (a map, so
    /// they apply in a fixed order).
    std::map<uint32_t, KinematicTarget> m_kinematicTargets;

    /// @brief Wakes both bodies of a constraint that no longer holds them.
    void wakeJointedBodies(const PhysicsConstraint& constraint);

    /// @brief True when a body stands at this pose, but for float round-off.
    bool isBodyAt(JPH::BodyID bodyId, const glm::vec3& position, const glm::quat& rotation) const;

    /// The most steps one update() runs; a longer frame loses the rest.
    static constexpr int MAX_STEPS = 4;

    /// The force applyForce() asked for since the last update().
    struct FrameForce
    {
        JPH::BodyID body;
        glm::vec3 newtons = glm::vec3(0.0f);
    };
    /// What each of the next steps pushes a body with, in newton seconds. The
    /// last holds the part of a frame after its last step.
    struct StepPushes
    {
        JPH::BodyID body;
        std::array<glm::vec3, MAX_STEPS + 1> steps{};
    };
    /// Both by body index and sequence number (maps, so they apply in a fixed
    /// order).
    std::map<uint32_t, FrameForce> m_frameForces;
    std::map<uint32_t, StepPushes> m_stepPushes;

    /// @brief Shares this frame's forces out to the steps it reaches over.
    /// @param from,to The frame's start and end in seconds, from the start of
    ///        the next step to run.
    void shareOutFrameForces(float from, float to);

    /// @brief Moves the pushes up by @p steps that have run.
    void forgetAppliedPushes(int steps);

    /// JPH::EPhysicsUpdateError kinds already logged, as its bits.
    uint32_t m_loggedUpdateErrors = 0;

    /// @brief Logs each kind of JPH::EPhysicsUpdateError in @p errors, once per
    ///        world: a crowded scene has them every step.
    void logUpdateErrors(uint32_t errors);

    /// @brief Moves each pending kinematic body to its target over
    ///        @p duration of steps, then forgets the targets.
    void applyKinematicTargets(float duration);

    /// @brief Logs why a constraint was not created. Out of line, so this
    ///        header needs no logger.
    static void warnConstraintRefused(const char* why);

    /// @brief Creates and adds a body, logging an error when Jolt refuses it
    ///        (the body limit is reached). @a kind names it in the log.
    JPH::BodyID addBody(const JPH::BodyCreationSettings& settings,
                        JPH::EActivation activation, const char* kind);

    // Constraint storage. std::map gives deterministic (sorted-by-index)
    // iteration so break-order tests and Phase 11A replay are reproducible
    // — a hash-dependent order would not be. Per-slot generation lives on
    // each PhysicsConstraint::m_handle (initialised to 1 on insert), not
    // a global counter; indices are not reused today, so no global state
    // is needed to disambiguate stale handles.
    std::map<uint32_t, PhysicsConstraint> m_constraints;
    uint32_t m_nextConstraintIndex = 0;

    /// @brief Locks @a bodyA and @a bodyB together for write, then invokes
    ///        @a fn with the resolved `Body&` references. If @a bodyA is
    ///        invalid (i.e. constraint anchored to the world), only
    ///        @a bodyB is locked and `JPH::Body::sFixedToWorld` is passed
    ///        as `bA`. Returns the result of @a fn (a `ConstraintHandle`),
    ///        or an empty handle if the lock did not succeed.
    ///
    ///        Phase 10.9 Slice 7 Ph8: replaces the prior pattern of
    ///        locking @a bodyA transiently to fetch its pointer and then
    ///        a separate `BodyLockWrite` on @a bodyB — that pattern leaked
    ///        the `Body*` from the bodyA scope and used it after unlock,
    ///        which is UB under concurrent broadphase update.
    template <typename Fn>
    ConstraintHandle withBodyPair(JPH::BodyID bodyA, JPH::BodyID bodyB, Fn&& fn);

    /// @brief Registers a newly created constraint and returns its handle.
    ConstraintHandle registerConstraint(JPH::TwoBodyConstraint* constraint,
                                         ConstraintType type,
                                         JPH::BodyID bodyA, JPH::BodyID bodyB);
};

template <typename Fn>
inline ConstraintHandle PhysicsWorld::withBodyPair(JPH::BodyID bodyA, JPH::BodyID bodyB, Fn&& fn)
{
    if (!m_initialized)
    {
        return {};
    }
    if (bodyB.IsInvalid())
    {
        warnConstraintRefused("its second body is invalid");
        return {};
    }

    // World-anchored constraint: only bodyB needs to be locked. bA falls
    // back to the always-valid `sFixedToWorld` singleton so the call to
    // settings.Create() inside @a fn works without dereferencing a stale
    // pointer.
    if (bodyA.IsInvalid())
    {
        const JPH::BodyID ids[1] = { bodyB };
        JPH::BodyLockMultiWrite lock(m_physicsSystem->GetBodyLockInterface(), ids, 1);
        JPH::Body* bB = lock.GetBody(0);
        if (bB == nullptr)
        {
            warnConstraintRefused("its body could not be locked");
            return {};
        }
        return fn(JPH::Body::sFixedToWorld, *bB);
    }

    // Both bodies locked together. BodyLockMultiWrite acquires the
    // mutexes for both bodies under one operation so no UB-prone window
    // exists between bodyA's lookup and bodyB's lock.
    const JPH::BodyID ids[2] = { bodyA, bodyB };
    JPH::BodyLockMultiWrite lock(m_physicsSystem->GetBodyLockInterface(), ids, 2);
    JPH::Body* bA = lock.GetBody(0);
    JPH::Body* bB = lock.GetBody(1);
    if (bA == nullptr || bB == nullptr)
    {
        warnConstraintRefused("its bodies could not be locked");
        return {};
    }
    return fn(*bA, *bB);
}

} // namespace Vestige
