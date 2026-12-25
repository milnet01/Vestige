// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file scene_component_serializers.h
/// @brief Registry entries for Camera, PressurePlate and the 2D components.
#pragma once

namespace Vestige
{

class ComponentSerializerRegistry;

/// @brief Adds the camera, pressure plate, sprite, tilemap and 2D physics
///        components to the registry, so scenes save and load them.
void registerSceneComponentSerializers(ComponentSerializerRegistry& registry);

} // namespace Vestige
