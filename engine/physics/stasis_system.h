// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file stasis_system.h
/// @brief Per-body time freeze / slow-motion system.
#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <map>

namespace JPH { class BodyID; }

namespace Vestige
{

class PhysicsWorld;

/// @brief Stores saved motion state for a body under stasis.
struct StasisState
{
    glm::vec3 linearVelocity{0.0f};  ///< On entry; a frozen body gets it back on release.
    glm::vec3 angularVelocity{0.0f}; ///< On entry; a frozen body gets it back on release.
    float timeScale = 0.0f;         ///< 0 = frozen, 0.1 = slow-mo, 1.0 = normal.
    float gravityFactor = 1.0f;     ///< Slow motion: the gravity factor on entry, restored on release.
    float linearDamping = 0.0f;     ///< Slow motion: the linear damping on entry, restored on release.
    float angularDamping = 0.0f;    ///< Slow motion: the angular damping on entry, restored on release.
    bool allowSleeping = true;      ///< Slow motion: whether it could sleep on entry, restored on release.
    bool slowsMotion = false;       ///< Slow motion scaled this body (dynamic bodies only).
    bool madeStatic = false;        ///< A full freeze made this body static (dynamic bodies only).
    float duration = 0.0f;          ///< Total stasis time (0 = indefinite).
    float elapsed = 0.0f;           ///< Time elapsed since stasis started.
};

/// @brief Manages per-body time freeze/slow-motion effects.
///
/// When a body enters stasis:
/// - Its velocity is stored
/// - For full freeze (timeScale < 0.001), the body becomes static, so nothing
///   that hits, pushes or pulls it moves it. Others rest on it and hang from
///   it as from a wall. A push or a velocity it is given meanwhile is lost
/// - For slow motion, time runs timeScale times slower for the body: its
///   velocity and its damping are scaled by timeScale and its gravity by
///   timeScale squared, and contacts act on it as usual. It never falls
///   asleep, or it would hang at the top of an arc. The body lives in
///   slow time: anything that sets its velocity during stasis (an impulse, a
///   contact, a grab, a script) sets a slow-time velocity, which release
///   scales by 1 / timeScale.
/// - Static and kinematic bodies are neither frozen nor slowed; their motion is
///   their driver's
/// - What does NOT follow slow time: forces something applies each frame
///   (wind, buoyancy, PhysicsWorld::applyForce), constraint springs and motors
///   (a grab, a joint), and the speed below which Jolt lets a body land
///   without bouncing. They act at full strength, so in slow time they move
///   the body more than they would have
/// - A visual tint can be applied (caller's responsibility)
///
/// When stasis ends:
/// - A frozen body becomes dynamic again with its original velocity, unless
///   something else changed its motion type during stasis
/// - A slowed body's current velocity is scaled back up by 1 / timeScale, and
///   its gravity factor and damping restored unless something changed them
///   during stasis
///
/// A body destroyed during stasis is dropped by the next update.
class StasisSystem
{
public:
    StasisSystem() = default;

    /// @brief Set the physics world reference.
    void setPhysicsWorld(PhysicsWorld* world) { m_physicsWorld = world; }

    /// @brief Put a body into stasis (freeze/slow-motion).
    /// @param bodyId The Jolt body ID (as uint32_t index+sequence).
    /// @param duration Duration in seconds (0 = indefinite until releaseStasis called).
    /// @param timeScale 0.0 = complete freeze, 0.01 = extreme slow-mo. NaN,
    ///        infinite or negative values are refused. On a body already in
    ///        stasis it replaces the old time scale (and duration).
    void applyStasis(uint32_t bodyId, float duration = 0.0f, float timeScale = 0.0f);

    /// @brief Release a body from stasis, restoring its original motion.
    void releaseStasis(uint32_t bodyId);

    /// @brief Check if a body is currently in stasis.
    bool isInStasis(uint32_t bodyId) const;

    /// @brief Get remaining stasis duration for a body (0 if indefinite or not in stasis).
    float getRemainingDuration(uint32_t bodyId) const;

    /// @brief Update all stasis effects (call each frame).
    void update(float deltaTime);

    /// @brief Release all active stasis effects.
    void releaseAll();

    /// @brief Get number of bodies currently in stasis.
    size_t getActiveCount() const { return m_stasisMap.size(); }

private:
    PhysicsWorld* m_physicsWorld = nullptr;
    // std::map gives deterministic (sorted-by-bodyId) iteration so the
    // timed-expiry and release order are
    // reproducible across runs — a hash-dependent order would not be.
    std::map<uint32_t, StasisState> m_stasisMap;
};

} // namespace Vestige
