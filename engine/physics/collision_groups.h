// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file collision_groups.h
/// @brief The Jolt collision group ids that mean something to the engine.
#pragma once

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Collision/CollisionGroup.h>

namespace Vestige
{

/// @brief Ids that say what kind of body it is. Each ragdoll has an id of its
///        own, counted up from the bottom; these are at the top.
namespace CollisionGroups
{
    /// A Physics2DSystem body. Its group filter holds its collision masks.
    static constexpr JPH::CollisionGroup::GroupID BODY_2D = 0xFFFFFF00u;
    /// The body PhysicsWorld::setStandInGround() names.
    static constexpr JPH::CollisionGroup::GroupID STAND_IN_GROUND = 0xFFFFFF01u;
}

} // namespace Vestige
