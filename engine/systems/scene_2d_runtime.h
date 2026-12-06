// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file scene_2d_runtime.h
/// @brief Per-frame 2D runtime: the 2D camera's view-projection and the
/// platformer / camera-follow step (3D_E-1053).
///
/// Engine-independent so tests drive it with a hand-built Scene: the
/// frame loop only supplies the input snapshot, the time step and the
/// aspect ratio.
#pragma once

#include "scene/character_controller_2d_component.h"

#include <glm/glm.hpp>

namespace Vestige
{

class Physics2DSystem;
class Scene;

/// @brief Builds the orthographic view-projection of the scene's first
/// enabled Camera2DComponent. Returns false (and leaves @p outViewProj
/// alone) when the scene has no 2D camera, so a 3D scene draws no
/// sprite pass.
bool computeCamera2DViewProj(const Scene& scene, float aspectRatio,
                             glm::mat4& outViewProj);

/// @brief Advances the 2D runtime by @p deltaTime seconds.
///
/// For every CharacterController2DComponent: derives `onGround` from the
/// body's vertical speed (no contact listener exists yet), then calls
/// `stepCharacterController2D` with @p input. Then moves every
/// Camera2DComponent with `updateCamera2DFollow` toward the first
/// controller entity (or stays on its own entity when there is none).
///
/// @param physics The 2D physics system; null skips the controller step
///                (the camera still follows).
void stepScene2D(Scene& scene, Physics2DSystem* physics,
                 const CharacterControl2DInput& input, float deltaTime);

} // namespace Vestige
