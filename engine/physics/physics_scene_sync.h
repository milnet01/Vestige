// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file physics_scene_sync.h
/// @brief Gives scene RigidBody and JointComponent components their Jolt bodies and constraints.
#pragma once

namespace Vestige
{

class PhysicsWorld;
class Scene;
class StaticColliderBodies;

namespace PhysicsSceneSync
{

/// @brief Creates the Jolt body for every enabled RigidBody that has none, then the
///        constraint for every enabled JointComponent whose two bodies now exist.
///        Cheap when nothing is new; call once per frame before the physics step.
/// @param staticBoxes The boxes of the scene's fixed meshes, if there are any.
///        An entity whose new body moves loses its own box, and its children's,
///        at once: left standing inside the body, they would push it away.
void step(Scene& scene, PhysicsWorld& world, StaticColliderBodies* staticBoxes = nullptr);

} // namespace PhysicsSceneSync
} // namespace Vestige
