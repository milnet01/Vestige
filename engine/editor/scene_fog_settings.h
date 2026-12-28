// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file scene_fog_settings.h
/// @brief 3D_E-1063 — the fog a scene file carries: distance and height fog,
///        the sun glow, the volumetric medium, god rays and the placed mist volumes.
///
/// The renderer holds the live fog. A scene save captures it into a
/// `FogSceneSettings`, writes it as the scene's `fog` block, and a load reads
/// the block back and applies it. A scene file without the block means "no
/// fog", so one scene's fog never carries into the next.
#pragma once

#include "renderer/fog.h"
#include "renderer/volumetric_fog.h"

#include <nlohmann/json_fwd.hpp>

#include <vector>

namespace Vestige
{

class Renderer;

/// @brief Every authored fog knob of one scene.
struct FogSceneSettings
{
    FogMode             mode = FogMode::None;
    FogParams           distance;
    bool                heightEnabled = false;
    HeightFogParams     height;
    bool                sunEnabled = false;
    SunInscatterParams  sun;
    VolumetricFogParams volumetric;
    GodRayParams        godRays;
    std::vector<FogVolume> volumes;
};

/// @brief Reads the renderer's current fog.
FogSceneSettings captureFogSettings(const Renderer& renderer);

/// @brief As above, into @a out: the memory @a out already has is used again.
void captureFogSettings(const Renderer& renderer, FogSceneSettings& out);

/// @brief Replaces the renderer's fog with @a settings.
void applyFogSettings(const FogSceneSettings& settings, Renderer& renderer);

/// @brief The scene-file `fog` block for @a settings.
nlohmann::json fogSettingsToJson(const FogSceneSettings& settings);

/// @brief Reads the `fog` block of @a sceneJson into @a out. An absent or
///        malformed block leaves @a out at its defaults (no fog). Returns the
///        number of values it had to drop or clamp.
int fogSettingsFromJson(const nlohmann::json& sceneJson, FogSceneSettings& out);

} // namespace Vestige
