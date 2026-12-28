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
/// A sensor is told as one Enter and one Exit per pair of objects, however many
/// parts of them touch, and an object asleep inside it has not left it.
/// The Enter event carries `approachSpeed`; the *audio* subscriber (S7) applies
/// the min-speed threshold + Default-material suppression, so a feather-touch
/// still raises a scripting enter but plays no sound. Keeping the threshold out
/// of this layer is what makes Enter/Exit balanced (a thresholded Enter with an
/// un-thresholded Exit would not be) and keeps the bus generic.
#pragma once

#include "physics/collision_event.h"   // CollisionEvent, PendingContact, kMinImpactSpeed
#include "physics/collision_groups.h"
#include "physics/surface_material.h"  // unpackEntity / unpackMaterial

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Body/Body.h>
#include <Jolt/Physics/Collision/ContactListener.h>
#include <Jolt/Physics/Collision/Shape/Shape.h>
#include <Jolt/Physics/Collision/Shape/SubShapeIDPair.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Vestige
{

/// @brief The single registered Jolt ContactListener. Enqueues contacts on
///        job threads; the owning PhysicsWorld drains + publishes them.
class ContactEventListener final : public JPH::ContactListener
{
public:
    /// @brief One body of a contact pair.
    enum class Side : std::uint8_t { None, A, B };

    /// @brief A contact as it waits in the queue.
    struct QueuedContact : PendingContact
    {
        JPH::SubShapeIDPair pair;
        bool onStandIn = false;  ///< Enter only: one of the two is the stand-in ground.
        Side fixed = Side::None; ///< Which of the two is static; None for a trigger.
        glm::vec3 standInPoint{0.0f};  ///< With onStandIn: where that was met.
    };

    /// @brief Ground of the scene's own, for takeDrained().
    struct Ground
    {
        JPH::BodyID body;
        EntityId entity = 0;
        SurfaceMaterial material = SurfaceMaterial::Default;
    };

    /// @brief All that decides what a body overlaps, for takeDrained().
    struct BodyPose
    {
        JPH::RVec3 position = JPH::RVec3::sZero();
        JPH::Quat rotation = JPH::Quat::sIdentity();
        JPH::ShapeRefC shape;  ///< Null when the body is gone.
        bool isAwake = false;

        bool isAt(const BodyPose& o) const
        {
            return position == o.position && rotation == o.rotation && shape == o.shape;
        }
    };

    ContactEventListener() = default;

    /// @brief Swaps the accumulated pending contacts out for main-thread
    ///        draining. Reuses the internal buffer across frames (no per-frame
    ///        allocation in steady state). Must be called after every update
    ///        that ran a physics step, even when there is no EventBus, or the
    ///        queue would grow unbounded.
    /// @param realGroundAt The scene's own ground at a point, as an
    ///        std::optional<Ground>. A hit on the stand-in ground there is a
    ///        hit on that ground, and is told as one. A body may meet the
    ///        stand-in a step before the ground just below it, and be stopped
    ///        or bounce off: only the first of the two has the speed of the
    ///        hit. So what meets both gives one Enter, with the greater speed,
    ///        and one Exit.
    /// @param exists Whether a JPH::BodyID is still in the world.
    /// @param poseOf The BodyPose of a JPH::BodyID.
    /// @param areTouching Whether two JPH::BodyIDs overlap now; false when one
    ///        is gone. Costs a shape test, so it is not asked again about two
    ///        bodies that sleep on where they were.
    template <typename RealGroundAt, typename Exists, typename PoseOf, typename AreTouching>
    const std::vector<QueuedContact>& takeDrained(RealGroundAt&& realGroundAt, Exists&& exists,
                                                  PoseOf&& poseOf, AreTouching&& areTouching)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_drained.clear();
        m_drained.swap(m_pending);
        m_told.clear();
        ++m_drains;
        // First, so an object made anew under its old id leaves before it enters.
        endOverlaps([&](Overlap& overlap)
                    { return exists(overlap.body1) && exists(overlap.body2); });
        for (QueuedContact& contact : m_drained)
        {
            const bool isEnter = contact.phase == PendingContact::Phase::Enter;
            if (contact.isTrigger)
            {
                if (!isEnter)
                {
                    leaveTrigger(contact);  // The Exit is told below.
                }
                else if (enterTrigger(contact))
                {
                    m_told.push_back(contact);
                }
                continue;
            }
            const std::optional<Ground> real = isEnter && contact.onStandIn
                ? realGroundAt(contact.standInPoint) : std::nullopt;
            if (real ? enterThroughStandIn(contact, *real)
                     : isEnter ? enter(contact) : leave(contact))
            {
                m_told.push_back(contact);
            }
        }
        // Jolt drops the contacts of a body that falls asleep, so what has none
        // may still be inside.
        endOverlaps([&](Overlap& overlap)
        {
            if (overlap.contacts > 0)
            {
                return true;
            }
            BodyPose pose1 = poseOf(overlap.body1);
            BodyPose pose2 = poseOf(overlap.body2);
            if (!pose1.isAwake && !pose2.isAwake
                && pose1.isAt(overlap.tested1) && pose2.isAt(overlap.tested2))
            {
                return true;
            }
            overlap.tested1 = std::move(pose1);
            overlap.tested2 = std::move(pose2);
            return areTouching(overlap.body1, overlap.body2);
        });
        return m_told;
    }

    /// @brief Names the body that stands in for ground the scene does not have.
    ///        Call between physics steps, as setGravityStep.
    void setStandInGround(JPH::BodyID body) { m_standInGround = body; }

    /// @brief Sets the speed one Jolt collision step of gravity adds, which
    ///        approachSpeed leaves out. Call before each physics step, never
    ///        during one: the callbacks read it without a lock.
    void setGravityStep(const JPH::Vec3& speed) { m_gravityStep = speed; }

    /// @brief Refuses a pair that the masks of a 2D body in it do not allow.
    ///        Jolt asks only the first body's group filter, and a ragdoll part's
    ///        own lets it touch every body that is not in its ragdoll.
    JPH::ValidateResult OnContactValidate(const JPH::Body& b1, const JPH::Body& b2,
                                          JPH::RVec3Arg,
                                          const JPH::CollideShapeResult&) override
    {
        for (const JPH::Body* body : {&b1, &b2})
        {
            const JPH::CollisionGroup& group = body->GetCollisionGroup();
            if (group.GetGroupID() == CollisionGroups::BODY_2D)
            {
                return group.GetGroupFilter()->CanCollide(b1.GetCollisionGroup(),
                                                          b2.GetCollisionGroup())
                    ? JPH::ValidateResult::AcceptAllContactsForThisBodyPair
                    : JPH::ValidateResult::RejectAllContactsForThisBodyPair;
            }
        }
        return JPH::ValidateResult::AcceptAllContactsForThisBodyPair;
    }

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
        // The body may be up to 2 cm from the ground it is said to touch.
        const JPH::RVec3 standInPoint = b2.GetID() == m_standInGround
            ? manifold.GetWorldSpaceContactPointOn2(0) : worldPoint;
        pc.standInPoint = glm::vec3(standInPoint.GetX(), standInPoint.GetY(), standInPoint.GetZ());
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
        pc.fixed = isTrigger ? Side::None
            : b1.IsStatic() ? Side::A
            : b2.IsStatic() ? Side::B : Side::None;

        std::lock_guard<std::mutex> lock(m_mutex);
        m_pairCache[key] = PairInfo{eA, eB, isTrigger, pc.fixed};  // remember the pair for the Exit.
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
        pc.fixed = it->second.fixed;
        pc.phase = PendingContact::Phase::Exit;
        m_pending.push_back(pc);
        m_pairCache.erase(it);
    }

private:
    /// @brief Two bodies that overlap, one of them a sensor.
    struct Overlap
    {
        JPH::BodyID body1;
        JPH::BodyID body2;
        int contacts = 0;  ///< Between parts of them. 0 while they sleep.
        BodyPose tested1;  ///< Where they were when last found to touch without
        BodyPose tested2;  ///< a contact.
    };

    /// @brief Two objects that overlap, told by one Enter; an Exit is owed.
    struct Trigger
    {
        EntityId entityA = 0;
        EntityId entityB = 0;
        std::vector<Overlap> overlaps;  ///< Never empty. A ragdoll has many bodies.
    };
    using TriggerKey = std::pair<std::uint64_t, std::uint64_t>;

    /// @brief Names the object pair of a contact, in either order. A body of no
    ///        entity is an object of its own.
    static TriggerKey triggerKeyOf(const QueuedContact& c)
    {
        const auto objectOf = [](EntityId entity, JPH::BodyID body)
        {
            return entity != 0 ? std::uint64_t{entity}
                : (std::uint64_t{1} << 32) | body.GetIndexAndSequenceNumber();
        };
        const std::uint64_t a = objectOf(c.entityA, c.pair.GetBody1ID());
        const std::uint64_t b = objectOf(c.entityB, c.pair.GetBody2ID());
        return {std::min(a, b), std::max(a, b)};
    }

    /// @brief Finds the overlap of @a contact's two bodies in @a trigger.
    static std::vector<Overlap>::iterator findOverlap(Trigger& trigger, const QueuedContact& contact)
    {
        return std::find_if(trigger.overlaps.begin(), trigger.overlaps.end(),
            [&contact](const Overlap& overlap)
            {
                return overlap.body1 == contact.pair.GetBody1ID()
                    && overlap.body2 == contact.pair.GetBody2ID();
            });
    }

    /// @brief Counts an Enter with a sensor.
    /// @return Whether to tell it: only the first of the two objects.
    bool enterTrigger(const QueuedContact& contact)
    {
        const auto [entry, isNew] = m_triggers.try_emplace(
            triggerKeyOf(contact), Trigger{contact.entityA, contact.entityB, {}});
        std::vector<Overlap>& overlaps = entry->second.overlaps;
        auto overlap = findOverlap(entry->second, contact);
        if (overlap == overlaps.end())
        {
            overlap = overlaps.insert(
                overlap, Overlap{contact.pair.GetBody1ID(), contact.pair.GetBody2ID(), 0, {}, {}});
        }
        ++overlap->contacts;
        return isNew;
    }

    /// @brief Counts an Exit from a sensor; endOverlaps() tells it.
    void leaveTrigger(const QueuedContact& contact)
    {
        const auto entry = m_triggers.find(triggerKeyOf(contact));
        if (entry == m_triggers.end())
        {
            return;  // One of the bodies is gone, and the Exit was told for that.
        }
        const auto overlap = findOverlap(entry->second, contact);
        if (overlap != entry->second.overlaps.end())
        {
            --overlap->contacts;
        }
    }

    /// @brief Forgets each overlap unless @a lasts says it goes on, and tells an
    ///        Exit for two objects that have none left.
    template <typename Lasts>
    void endOverlaps(Lasts&& lasts)
    {
        for (auto entry = m_triggers.begin(); entry != m_triggers.end();)
        {
            // By hand: @a lasts writes to the overlap, which std::remove_if forbids.
            std::vector<Overlap>& overlaps = entry->second.overlaps;
            for (auto overlap = overlaps.begin(); overlap != overlaps.end();)
            {
                overlap = lasts(*overlap) ? overlap + 1 : overlaps.erase(overlap);
            }
            if (!overlaps.empty())
            {
                ++entry;
                continue;
            }
            QueuedContact exit;
            exit.entityA = entry->second.entityA;
            exit.entityB = entry->second.entityB;
            exit.isTrigger = true;
            exit.phase = PendingContact::Phase::Exit;
            m_told.push_back(exit);
            entry = m_triggers.erase(entry);
        }
    }

    /// @brief A part of a body on a static body.
    struct Footing
    {
        JPH::BodyID body;
        JPH::SubShapeID part;
        JPH::BodyID ground;

        bool operator==(const Footing& o) const
        {
            return body == o.body && part == o.part && ground == o.ground;
        }
    };
    struct FootingHash
    {
        std::size_t operator()(const Footing& f) const
        {
            const std::uint64_t bodies =
                (std::uint64_t{f.body.GetIndexAndSequenceNumber()} << 32)
                | f.ground.GetIndexAndSequenceNumber();
            return std::hash<std::uint64_t>{}(bodies)
                ^ (std::hash<std::uint32_t>{}(f.part.GetValue()) << 1);
        }
    };

    /// @brief The live contacts of one Footing, those with the stand-in ground
    ///        in its place among them.
    struct Contacts
    {
        int  own = 0;      ///< With the ground itself.
        int  standIn = 0;  ///< With the stand-in.
        /// The stand-in was met first: its Enter speaks for them all, and one
        /// Exit is owed. Else each contact with the ground itself is told, and
        /// none with the stand-in.
        bool throughStandIn = false;
        std::uint64_t drain = 0;     ///< The m_drains of the last Enter told,
        std::size_t   toldIndex = 0; ///< and where in m_told it is.
    };

    /// @brief What a live contact with the stand-in ground counts as.
    struct Redirected
    {
        Footing  footing;
        EntityId entity = 0;
    };

    static Footing footingOf(const QueuedContact& c)
    {
        return c.fixed == Side::A
            ? Footing{c.pair.GetBody2ID(), c.pair.GetSubShapeID2(), c.pair.GetBody1ID()}
            : Footing{c.pair.GetBody1ID(), c.pair.GetSubShapeID1(), c.pair.GetBody2ID()};
    }

    /// @brief Counts an Enter on the ground itself.
    /// @return Whether to tell it.
    bool enter(const QueuedContact& contact)
    {
        if (m_standInGround.IsInvalid() || contact.fixed == Side::None)
        {
            return true;
        }
        Contacts& contacts = m_contacts[footingOf(contact)];
        ++contacts.own;
        if (contacts.throughStandIn)
        {
            raiseSpeed(contacts, contact);
            return false;
        }
        contacts.drain = m_drains;
        contacts.toldIndex = m_told.size();
        return true;
    }

    /// @brief Counts an Enter on the stand-in ground as one on @a real, and
    ///        makes @a contact name that.
    /// @return Whether to tell it.
    bool enterThroughStandIn(QueuedContact& contact, const Ground& real)
    {
        Footing footing = footingOf(contact);
        footing.ground = real.body;
        m_redirected[contact.pair] = Redirected{footing, real.entity};
        (contact.fixed == Side::A ? contact.entityA : contact.entityB) = real.entity;
        (contact.fixed == Side::A ? contact.matA : contact.matB) = real.material;
        Contacts& contacts = m_contacts[footing];
        if (++contacts.standIn > 1 || contacts.own > 0)
        {
            raiseSpeed(contacts, contact);
            return false;
        }
        contacts.throughStandIn = true;
        contacts.drain = m_drains;
        contacts.toldIndex = m_told.size();
        return true;
    }

    /// @brief Counts an Exit, and makes one from the stand-in ground name the
    ///        ground it counted as.
    /// @return Whether to tell it.
    bool leave(QueuedContact& contact)
    {
        Footing footing = footingOf(contact);
        const auto redirected = m_redirected.find(contact.pair);
        const bool wasStandIn = redirected != m_redirected.end();
        if (wasStandIn)
        {
            footing = redirected->second.footing;
            (contact.fixed == Side::A ? contact.entityA : contact.entityB) = redirected->second.entity;
            m_redirected.erase(redirected);
        }
        const auto it = contact.fixed == Side::None ? m_contacts.end() : m_contacts.find(footing);
        if (it == m_contacts.end())
        {
            return true;
        }
        Contacts& contacts = it->second;
        --(wasStandIn ? contacts.standIn : contacts.own);
        // What still touches the stand-in may have moved off this ground, so
        // the last contact with the ground itself settles the Exit.
        const bool settles =
            contacts.throughStandIn && contacts.own == 0 && (!wasStandIn || contacts.standIn == 0);
        const bool tell = contacts.throughStandIn ? settles : !wasStandIn;
        if (settles)
        {
            contacts.throughStandIn = false;
        }
        if (contacts.own == 0 && contacts.standIn == 0)
        {
            m_contacts.erase(it);
        }
        return tell;
    }

    /// @brief Gives the Enter told for @a contacts the speed of @a contact when
    ///        that is greater and both are of this drain.
    void raiseSpeed(const Contacts& contacts, const QueuedContact& contact)
    {
        if (contacts.drain != m_drains
            || m_told[contacts.toldIndex].approachSpeed >= contact.approachSpeed)
        {
            return;
        }
        QueuedContact& told = m_told[contacts.toldIndex];
        const bool sameOrder = told.fixed == contact.fixed;
        told.approachSpeed = contact.approachSpeed;
        told.impulse = contact.impulse;
        told.ownSpeedA = sameOrder ? contact.ownSpeedA : contact.ownSpeedB;
        told.ownSpeedB = sameOrder ? contact.ownSpeedB : contact.ownSpeedA;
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
        Side     fixed = Side::None;
    };

    JPH::Vec3 m_gravityStep = JPH::Vec3::sZero();  ///< Written between steps only.
    JPH::BodyID m_standInGround;                   ///< Written between steps only.

    std::mutex m_mutex;
    std::vector<QueuedContact> m_pending;    ///< Filled on job threads.
    std::vector<QueuedContact> m_drained;    ///< Reused main-thread swap buffer.
    std::vector<QueuedContact> m_told;       ///< What takeDrained() returned last.
    std::uint64_t m_drains = 0;              ///< Calls of takeDrained() so far.
    /// Live contacts with static bodies, kept while there is a stand-in ground.
    std::unordered_map<Footing, Contacts, FootingHash> m_contacts;
    std::unordered_map<JPH::SubShapeIDPair, Redirected> m_redirected;
    std::map<TriggerKey, Trigger> m_triggers;  ///< A map, so Exits come in a fixed order.
    std::unordered_map<JPH::SubShapeIDPair, PairInfo> m_pairCache;  ///< Live contacts.
};

} // namespace Vestige
