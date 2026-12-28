// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ragdoll_component.h
/// @brief Component that lets an animated character fall limp and get up again.
#pragma once

#include "physics/ragdoll.h"
#include "scene/component.h"

#include <glm/glm.hpp>

#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>

namespace Vestige
{

class Entity;
class PhysicsWorld;
class SkeletonAnimator;
class StaticColliderBodies;

/// @brief What moves a ragdoll character's skeleton.
enum class RagdollPhase : std::uint8_t
{
    ANIMATED,   ///< Its animation.
    LIMP,       ///< Physics: it falls and lies where it lands.
    GETTING_UP  ///< A blend from where it lay to its animation.
};

/// @brief Lets an animated character go limp and come back.
///
/// Add it to the entity that has the SkeletonAnimator, the root of an animated
/// model. RagdollSystem drives it, only while the scene plays.
///
/// Its limbs get physics bodies that follow the animation, so the world can
/// touch them. An entity with a RigidBody of its own keeps that one instead
/// until it falls. A hit of knockdownImpulse or more or RagdollSystem::goLimp
/// makes it limp. Once it has lain still for getUpDelay it moves its entity to the
/// ground where it lies, and gets up into its animation.
class RagdollComponent : public Component
{
public:
    RagdollComponent();
    ~RagdollComponent() override;

    /// @brief Copies the settings and which limbs are cut off. The copy starts
    ///        animated, with its own body switched on. The copy of a limp
    ///        character stands on the ground under it.
    std::unique_ptr<Component> clone() const override;

    static constexpr float MAX_KNOCKDOWN_IMPULSE = 1.0e6f;
    static constexpr float MIN_MASS = 0.1f;
    static constexpr float MAX_MASS = 1.0e5f;
    static constexpr float MAX_SECONDS = 600.0f;

    /// @brief The weakest hit that knocks it over (N*s: mass times speed).
    float knockdownImpulse = 60.0f;

    /// @brief Weight of the whole body (kg).
    float bodyMass = 70.0f;

    /// @brief How hard its muscles hold the pose it fell in: 0 is fully limp, 1
    ///        nearly rigid.
    float stiffness = 0.1f;

    /// @brief Whether it gets up by itself.
    bool getsUp = true;

    /// @brief Seconds it lies still before it gets up.
    float getUpDelay = 1.5f;

    /// @brief Seconds it takes to get up.
    float getUpTime = 0.8f;

    RagdollPhase getPhase() const { return m_phase; }
    bool isLimp() const { return m_phase == RagdollPhase::LIMP; }

    /// @brief True when a hit of this size knocks it over. False for NaN.
    bool fallsUnder(float impulse) const { return !isLimp() && impulse >= knockdownImpulse; }

    /// @brief True while its limbs have bodies in the physics world.
    bool hasBodies() const { return m_ragdoll.getState() != RagdollState::INACTIVE; }

    /// @brief The physics bodies, for reading.
    const Ragdoll& getRagdoll() const { return m_ragdoll; }

    /// @brief Why it cannot go limp, in words for the Inspector, or null.
    ///        Only what can be seen without building its bodies.
    const char* problem() const;

    /// @brief One frame of play: makes the bodies when it has none, then moves
    ///        them with the animation, or the skeleton with them. Call after
    ///        the physics step.
    /// @param staticBoxes Loses the boxes of the character's meshes, which its
    ///        limbs replace.
    void step(PhysicsWorld& physics, StaticColliderBodies& staticBoxes, float deltaTime);

    /// @brief Makes it limp, or pushes it when it is.
    /// @param worldPoint Where the blow lands.
    /// @param impulse The push (N*s); zero lets it collapse.
    /// @param strikerSpeed Speed of the physics hit that caused this (m/s), whose
    ///        impulse was measured against a body that does not give way; 0 for
    ///        a push that is what it says.
    /// @return False when it has no bodies (see problem()).
    bool goLimp(PhysicsWorld& physics, const glm::vec3& worldPoint, const glm::vec3& impulse,
                float strikerSpeed);

    /// @brief Starts getting up, still or not. Does nothing unless limp.
    void getUp(PhysicsWorld& physics);

    /// @brief Takes the bodies of a joint and all that hangs from it away, for
    ///        a limb that was cut off. The rest keeps its place and speed.
    void severJoint(PhysicsWorld& physics, int joint);

    /// @brief Removes the bodies and hands the skeleton back to the animation.
    void release();

    void onLeaveScene() override { release(); }

    /// @brief release() for a character that stays in play, for when it is
    ///        switched off: one that lies somewhere stands there. Its own body
    ///        stays off until step(): nothing updates the place of an entity
    ///        that is switched off, and the body would be made at the old one.
    void leave(PhysicsWorld& physics);

    /// @brief True while this keeps the entity's own RigidBody switched off.
    bool isOwnBodyOff() const { return m_ownBodyOff; }

    /// @brief How many of these components exist, in any scene.
    static int liveCount() { return s_liveCount.load(std::memory_order_relaxed); }

private:
    /// The parts of the character this moves.
    struct Character
    {
        SkeletonAnimator* animator = nullptr;
        Entity* mesh = nullptr;  ///< The first mesh the skeleton moves.
    };

    Character findCharacter() const;
    bool build(PhysicsWorld& physics, const Character& character);
    void noteAnimatedPose(const SkeletonAnimator& animator);
    void showWorldPose(const Character& character);
    void placeEntity(const Character& character, float worldHeight);
    void standUpCopy(const PhysicsWorld& physics);
    void letGo();  ///< release() but for the entity's own body.
    /// How high the entity's origin is above the ground when it stands there.
    float standingHeight(const PhysicsWorld& physics, const Character& character) const;
    void stepLimp(PhysicsWorld& physics, const Character& character, float deltaTime);
    void stepGettingUp(const Character& character, float deltaTime);
    void followAnimation(PhysicsWorld& physics, float deltaTime);
    void setCullingForFall(const Character& character, bool falling);
    void switchOwnBody(bool on);

    Ragdoll m_ragdoll;
    RagdollPhase m_phase = RagdollPhase::ANIMATED;
    /// The skeleton the bodies were made for, or could not be made for.
    const Skeleton* m_builtFor = nullptr;
    std::vector<int> m_severedJoints;
    bool m_ownBodyOff = false;      ///< The entity's RigidBody is switched off.
    float m_heightAboveGround = 0.0f;  ///< Of the entity's origin, when it stands.
    /// The limp character this is a copy of, until the first step stands it up.
    std::uint32_t m_copiedFrom = 0;
    float m_hipsAboveOrigin = 0.0f;  ///< Of that character, lying.
    float m_secondsStill = 0.0f;
    float m_secondsGettingUp = 0.0f;

    /// The animation's last pose, in the animator's space. A paused animator
    /// does not give its own again after the ragdoll wrote over it.
    std::vector<glm::mat4> m_animatedPose;
    std::uint64_t m_poseGeneration = 0;

    std::vector<glm::mat4> m_worldPose;   ///< What is shown, in world space.
    std::vector<glm::mat4> m_fallenPose;  ///< Where it lay, in world space.
    std::vector<glm::mat4> m_fromPose;    ///< Reused by stepGettingUp.
    std::vector<glm::mat4> m_shownPose;   ///< Reused: the pose for the animator.

    static std::atomic<int> s_liveCount;
};

} // namespace Vestige
