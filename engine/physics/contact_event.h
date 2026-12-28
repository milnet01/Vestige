// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file contact_event.h
/// @brief Collision-event bus producer (AX4 S3): a single Jolt ContactListener
///        that turns physics contacts into EventBus `CollisionEvent`s for the
///        procedural-audio impact path (S7) and the scripting
///        OnCollisionEnter/Exit nodes (S8).
///
/// The Jolt-free payloads (`CollisionEvent`, `PendingContact`, `kMinImpactSpeed`)
/// live in `physics/collision_event.h` so audio/scripting subscribers can
/// consume them without pulling Jolt into their TU (S10 header split). This
/// header holds only the `ContactEventListener`, which genuinely needs Jolt.
///
/// Threading contract (Jolt 5.7.0, verified against ContactListener.h's class comment):
/// the OnContact* callbacks run on multiple Jolt job threads at once and may
/// only *read* from the bodies — never touch a BodyInterface or any locking
/// accessor. We therefore read velocity + user-data straight off the
/// already-locked `Body&` refs (lock-free), and the only lock taken is the
/// listener's OWN std::mutex guarding its private pending-queue + pair-cache.
/// The main thread drains the queue after PhysicsSystem::Update and publishes
/// on the (synchronous) EventBus, so audio/scripting subscribers never run in
/// a Jolt callback.
///
/// Model: one Enter event per contact *onset* (OnContactAdded), one Exit per
/// removal (OnContactRemoved). OnContactPersisted is ignored — impact audio
/// cares about the moment of contact, not its continuation, and a resting pair
/// must stay silent. Jolt guarantees a matching OnContactRemoved for every
/// OnContactAdded, so Enter/Exit stay balanced for the scripting nodes (S8).
/// The Enter event carries `approachSpeed`; the *audio* subscriber (S7) applies
/// the min-speed threshold + Default-material suppression, so a feather-touch
/// still raises a scripting enter but plays no sound. Keeping the threshold out
/// of this layer is what makes Enter/Exit balanced (a thresholded Enter with an
/// un-thresholded Exit would not be) and keeps the bus generic.
#pragma once

#include "physics/collision_event.h"   // CollisionEvent, PendingContact, kMinImpactSpeed
#include "physics/surface_material.h"  // unpackEntity / unpackMaterial

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/Shape/SubShapeIDPair.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace Vestige
{

/// @brief The single registered Jolt ContactListener. Enqueues contacts on
///        job threads; the owning PhysicsWorld drains + publishes them.
class ContactEventListener final : public JPH::ContactListener
{
public:
    /// @brief A contact as it waits in the queue.
    struct QueuedContact : PendingContact
    {
        JPH::SubShapeIDPair pair;
        bool onStandIn = false;  ///< Enter only: one of the two is the stand-in ground.
    };

    ContactEventListener() = default;

    /// @brief Swaps the accumulated pending contacts out for main-thread
    ///        draining. Reuses the internal buffer across frames (no per-frame
    ///        allocation in steady state). Must be called every frame even
    ///        when there is no EventBus, or the queue would grow unbounded.
    /// @param isRealGroundAt Whether the scene has ground of its own at a
    ///        point. There a contact with the stand-in ground is left out, its
    ///        Enter and its Exit: the hit is on the ground lying in it.
    template <typename IsRealGroundAt>
    const std::vector<QueuedContact>& takeDrained(IsRealGroundAt&& isRealGroundAt)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_drained.clear();
        m_drained.swap(m_pending);
        for (std::size_t i = 0; i < m_drained.size();)
        {
            if (m_drained[i].onStandIn && isRealGroundAt(m_drained[i].point))
            {
                dropContact(i);
            }
            else
            {
                ++i;
            }
        }
        return m_drained;
    }

    /// @brief Names the body that stands in for ground the scene does not have.
    ///        Call between physics steps, as setGravityStep.
    void setStandInGround(JPH::BodyID body) { m_standInGround = body; }

    /// @brief Sets the speed one Jolt collision step of gravity adds, which
    ///        approachSpeed leaves out. Call before each physics step, never
    ///        during one: the callbacks read it without a lock.
    void setGravityStep(const JPH::Vec3& speed) { m_gravityStep = speed; }

    void OnContactAdded(const JPH::Body& b1, const JPH::Body& b2,
                        const JPH::ContactManifold& manifold,
                        JPH::ContactSettings&) override
    {
        if (manifold.mRelativeContactPointsOn1.empty())
        {
            return;
        }

        // All body reads here are lock-free and sanctioned inside the callback
        // (the bodies are locked by Jolt). The manifold stores points relative
        // to mBaseOffset; GetPointVelocity wants world space, so use the
        // world-space accessor for the first (deepest) contact point.
        const JPH::RVec3 worldPoint = manifold.GetWorldSpaceContactPointOn1(0);
        const JPH::Vec3  normal = manifold.mWorldSpaceNormal;
        // The normal points from body 1 to body 2, so they close along it.
        // Jolt has already added this step's gravity to both. An object at
        // rest has only that speed, and it is not a hit. Bodies moving apart
        // do not approach at all.
        const float      towards2 =
            (b1.GetPointVelocity(worldPoint) - gravityFactor(b1) * m_gravityStep).Dot(normal);
        const float      towards1 =
            -(b2.GetPointVelocity(worldPoint) - gravityFactor(b2) * m_gravityStep).Dot(normal);
        // A sensor is passed through: nothing is hit, however fast.
        const bool       isTrigger = b1.IsSensor() || b2.IsSensor();
        const float      approachSpeed =
            isTrigger ? 0.0f : std::max(0.0f, towards2 + towards1);

        const std::uint64_t ud1 = b1.GetUserData();
        const std::uint64_t ud2 = b2.GetUserData();
        const EntityId      eA = unpackEntity(ud1);
        const EntityId      eB = unpackEntity(ud2);

        const JPH::SubShapeIDPair key(b1.GetID(), manifold.mSubShapeID1,
                                      b2.GetID(), manifold.mSubShapeID2);

        QueuedContact pc;
        pc.pair = key;
        pc.onStandIn = !isTrigger && (b1.GetID() == m_standInGround || b2.GetID() == m_standInGround);
        pc.entityA = eA;
        pc.entityB = eB;
        pc.point = glm::vec3(worldPoint.GetX(), worldPoint.GetY(), worldPoint.GetZ());
        pc.normal = glm::vec3(normal.GetX(), normal.GetY(), normal.GetZ());
        pc.approachSpeed = approachSpeed;
        const float inverseMasses = inverseMass(b1) + inverseMass(b2);
        pc.impulse = inverseMasses > 0.0f ? approachSpeed / inverseMasses : 0.0f;
        // A body chasing one that moves away only brings the difference.
        pc.ownSpeedA = std::clamp(towards2, 0.0f, approachSpeed);
        pc.ownSpeedB = std::clamp(towards1, 0.0f, approachSpeed);
        pc.matA = unpackMaterial(ud1);
        pc.matB = unpackMaterial(ud2);
        pc.isTrigger = isTrigger;
        pc.phase = PendingContact::Phase::Enter;

        std::lock_guard<std::mutex> lock(m_mutex);
        m_pairCache[key] = PairInfo{eA, eB, isTrigger};  // remember the pair for the Exit.
        m_pending.push_back(pc);
    }

    // OnContactPersisted intentionally NOT overridden — an ongoing contact is
    // not a new impact, so the base no-op is correct (a resting pair stays
    // silent).

    void OnContactRemoved(const JPH::SubShapeIDPair& pair) override
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        auto it = m_pairCache.find(pair);
        if (it == m_pairCache.end())
        {
            return;  // contact we never recorded (e.g. predates the listener).
        }
        QueuedContact pc;
        pc.pair = pair;
        pc.entityA = it->second.entityA;
        pc.entityB = it->second.entityB;
        pc.isTrigger = it->second.isTrigger;
        pc.phase = PendingContact::Phase::Exit;
        m_pending.push_back(pc);
        m_pairCache.erase(it);
    }

private:
    /// @brief Takes the Enter at @a index out of m_drained together with its
    ///        Exit, whether that is there too or still to come.
    void dropContact(std::size_t index)
    {
        const JPH::SubShapeIDPair pair = m_drained[index].pair;
        const auto enter = m_drained.begin() + static_cast<std::ptrdiff_t>(index);
        const auto exit = std::find_if(enter + 1, m_drained.end(), [&pair](const QueuedContact& c)
                                       { return c.phase == PendingContact::Phase::Exit && c.pair == pair; });
        if (exit != m_drained.end())
        {
            m_drained.erase(exit);
        }
        else
        {
            m_pairCache.erase(pair);
        }
        m_drained.erase(enter);
    }

    /// @brief 0 for a body no hit can push (static or kinematic).
    static float inverseMass(const JPH::Body& body)
    {
        return body.IsDynamic() ? body.GetMotionProperties()->GetInverseMass() : 0.0f;
    }

    /// @brief How much of the world's gravity pulls the body; 0 when none does.
    static float gravityFactor(const JPH::Body& body)
    {
        return body.IsDynamic() ? body.GetMotionProperties()->GetGravityFactor() : 0.0f;
    }

    /// @brief Per-contact record kept so OnContactRemoved (which has no body
    ///        access at all) can still name the entity pair on Exit.
    struct PairInfo
    {
        EntityId entityA = 0;
        EntityId entityB = 0;
        bool     isTrigger = false;
    };

    JPH::Vec3 m_gravityStep = JPH::Vec3::sZero();  ///< Written between steps only.
    JPH::BodyID m_standInGround;                   ///< Written between steps only.

    std::mutex m_mutex;
    std::vector<QueuedContact> m_pending;    ///< Filled on job threads.
    std::vector<QueuedContact> m_drained;    ///< Reused main-thread swap buffer.
    std::unordered_map<JPH::SubShapeIDPair, PairInfo> m_pairCache;  ///< Live contacts.
};

} // namespace Vestige