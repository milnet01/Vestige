// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file collision_event.h
/// @brief Jolt-free collision-event payload (AX4 S3; header split in S10).
///
/// The EventBus `CollisionEvent`, the `PendingContact` POD it is built from,
/// and the shared `kMinImpactSpeed` constant — none of which touch Jolt. Audio
/// (S7 `ImpactAudioSystem`) and scripting (S8 `OnCollisionEnter/Exit`) both
/// subscribe to `CollisionEvent`; including this header lets them do so without
/// dragging the Jolt physics backend into their translation unit.
///
/// The Jolt-side *producer* — the `ContactEventListener` that reads contacts
/// off Jolt bodies on job threads — lives in `physics/contact_event.h`, which
/// includes this header. See that file for the full threading contract and the
/// one-Enter-per-onset / one-Exit-per-removal model.
#pragma once

#include "core/event.h"
#include "physics/surface_material.h"

#include <glm/glm.hpp>

#include <cstdint>

namespace Vestige
{

/// @brief Recommended minimum normal approach speed (m/s) below which a
///        contact is inaudible. NOT applied in the bus layer — every contact
///        onset is published; the *audio* subscriber (S7) uses this to decide
///        whether to synthesise an impact. Kept here so producer and consumer
///        share one number.
/// TODO: revisit via Formula Workbench (perceptual onset threshold).
inline constexpr float kMinImpactSpeed = 0.5f;

/// @brief POD enqueued from a Jolt job thread; drained on the main thread.
///        Not an EventBus event (those must inherit Event + are published
///        only on the main thread). Jolt-free by construction — the producer
///        fills it from body reads, but the struct itself names no Jolt type.
struct PendingContact
{
    enum class Phase { Enter, Exit };

    EntityId        entityA = 0;
    EntityId        entityB = 0;
    glm::vec3       point{0.0f};            ///< Enter only (zero on Exit).
    glm::vec3       normal{0.0f};           ///< Enter only.
    float           approachSpeed = 0.0f;   ///< Enter only, m/s; see CollisionEvent.
    float           impulse = 0.0f;         ///< Enter only, N*s; see CollisionEvent.
    float           ownSpeedA = 0.0f;       ///< Enter only, m/s; see CollisionEvent.
    float           ownSpeedB = 0.0f;       ///< Enter only, m/s; see CollisionEvent.
    SurfaceMaterial matA = SurfaceMaterial::Default;  ///< Enter only.
    SurfaceMaterial matB = SurfaceMaterial::Default;  ///< Enter only.
    bool            isTrigger = false;      ///< Enter and Exit; see CollisionEvent.
    Phase           phase = Phase::Enter;
};

/// @brief EventBus payload, for 2D bodies (`Physics2DSystem`) as well as 3D.
///        The entity ids and `isTrigger` are always valid, the other fields
///        only when `isEnter` (Exit cannot carry geometry — Jolt's
///        OnContactRemoved has no body access at all).
struct CollisionEvent : public Event
{
    EntityId        entityA = 0;
    EntityId        entityB = 0;
    glm::vec3       point{0.0f};
    glm::vec3       normal{0.0f};
    /// Speed they close at along the normal (m/s), without the bit gravity
    /// added in this very step: 0 for an object that is only resting.
    float           approachSpeed = 0.0f;
    /// How hard the hit is: the momentum it takes to stop the approach along
    /// the normal, from both bodies' masses. 0 when neither can be pushed.
    float           impulse = 0.0f;
    /// How much of approachSpeed is each body's own motion towards the other:
    /// 0 for a crate at rest that something walks into.
    float           ownSpeedA = 0.0f;
    float           ownSpeedB = 0.0f;
    SurfaceMaterial matA = SurfaceMaterial::Default;
    SurfaceMaterial matB = SurfaceMaterial::Default;
    bool            isEnter = true;
    /// One of the two is a sensor: they overlap and nothing is hit, so the
    /// speeds and the impulse are 0.
    bool            isTrigger = false;

    CollisionEvent() = default;

    explicit CollisionEvent(const PendingContact& pc)
        : entityA(pc.entityA)
        , entityB(pc.entityB)
        , point(pc.point)
        , normal(pc.normal)
        , approachSpeed(pc.approachSpeed)
        , impulse(pc.impulse)
        , ownSpeedA(pc.ownSpeedA)
        , ownSpeedB(pc.ownSpeedB)
        , matA(pc.matA)
        , matB(pc.matB)
        , isEnter(pc.phase == PendingContact::Phase::Enter)
        , isTrigger(pc.isTrigger)
    {
    }
};

} // namespace Vestige
