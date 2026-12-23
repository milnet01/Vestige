// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file physics_animation_serializers.h
/// @brief Registry entries for RigidBody, Joint, Breakable, IK, AnimationStateMachine,
///        Interactable and Freezable components.
#pragma once

namespace Vestige
{

class ComponentSerializerRegistry;

/// @brief Adds the physics and animation component types to the registry, so the
///        editor can add them and scenes save and load them.
void registerPhysicsAnimationSerializers(ComponentSerializerRegistry& registry);

} // namespace Vestige
