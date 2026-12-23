// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file facial_animation_serializers.h
/// @brief Registry entries for the FacialAnimation and LipSync components.
#pragma once

namespace Vestige
{

class ComponentSerializerRegistry;

/// @brief Adds the face component types to the registry, so the editor can add
///        them and scenes save and load them.
void registerFacialAnimationSerializers(ComponentSerializerRegistry& registry);

} // namespace Vestige
