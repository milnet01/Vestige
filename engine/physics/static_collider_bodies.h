// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file static_collider_bodies.h
/// @brief Keeps Jolt's static boxes matching the scene's colliders.
#pragma once

#include "physics/collider_sync.h"
#include "physics/surface_material.h"
#include "utils/aabb.h"

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Body/BodyID.h>

#include <cstdint>
#include <vector>

namespace Vestige
{

class PhysicsWorld;

/// @brief A fingerprint of a collider set: equal sets give equal hashes, and
///        adding, moving, resizing, removing or retagging a box changes it.
std::uint64_t hashColliders(const std::vector<AABB>& colliders,
                            const std::vector<BodyTag>& tags = {});

/// @brief One static Jolt box per scene collider, rebuilt when the set changes.
///
/// The engine hands it the scene's colliders (blocking props and tree trunks)
/// every frame. Opening another scene, or adding, moving or deleting a
/// blocking prop, changes the set; once the change has held for a frame
/// (ColliderSync), the old boxes are removed and new ones built, so the
/// physics walker meets what the scene now holds (3D_E-0796).
///
/// @p tags[i] names the entity and surface material of @p colliders[i], so
/// footsteps, impact sounds and sound occlusion know what each box is made
/// of. A collider past the end of @p tags is left untagged.
class StaticColliderBodies
{
public:
    /// @brief Rebuilds when the set changed and has settled. Returns true when
    ///        it rebuilt.
    bool update(PhysicsWorld& world, const std::vector<AABB>& colliders,
                const std::vector<BodyTag>& tags = {});

    /// @brief Replaces every box with one per collider in @p colliders, thin
    ///        and flat ones included. An inside-out or non-finite collider
    ///        gets no box.
    void rebuild(PhysicsWorld& world, const std::vector<AABB>& colliders,
                 const std::vector<BodyTag>& tags = {});

    /// @brief Removes every box this object built.
    void clear(PhysicsWorld& world);

    /// @brief The bodies built by the last rebuild.
    const std::vector<JPH::BodyID>& bodies() const { return m_bodies; }

    /// @brief Boxes the last rebuild could not add (the world's body limit
    ///        was reached); they have no body and are not in bodies().
    size_t failedCount() const { return m_failedCount; }

private:
    ColliderSync m_sync;
    std::vector<JPH::BodyID> m_bodies;
    size_t m_failedCount = 0;
};

} // namespace Vestige
