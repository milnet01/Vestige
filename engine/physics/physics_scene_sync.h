// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file physics_scene_sync.h
/// @brief Gives scene RigidBody and JointComponent components their Jolt bodies and constraints.
#pragma once

namespace Vestige
{

class Entity;
class PhysicsWorld;
class Scene;
class StaticColliderBodies;

namespace PhysicsSceneSync
{

/// @brief Gives every RigidBody that is switched on, in an entity that is, its
///        Jolt body, and takes it from the others. Then does the same for the
///        constraint of every JointComponent, which also needs its two bodies.
///        An entity that leaves the scene gives both back by itself
///        (Component::onLeaveScene). Edited settings reach the bodies and
///        constraints that exist, too.
///        Cheap when nothing is new; call once per frame before the physics step.
/// @param staticBoxes The boxes of the scene's fixed meshes, if there are any.
///        An entity whose new body moves loses its own box, and its children's,
///        at once: left standing inside the body, they would push it away.
void step(Scene& scene, PhysicsWorld& world, StaticColliderBodies* staticBoxes = nullptr);

/// @brief Removes the boxes of an entity and its children at once, for one that
///        has just stopped being a fixed obstacle.
void removeStaticBoxes(const Entity& entity, PhysicsWorld& world, StaticColliderBodies& boxes);

} // namespace PhysicsSceneSync
} // namespace Vestige
