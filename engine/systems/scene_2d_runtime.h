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

#include <optional>

namespace Vestige
{

class Camera2DComponent;
class Entity;
class Physics2DSystem;
class Scene;

/// @brief Builds the orthographic view-projection of the scene's first
/// enabled Camera2DComponent, seen from its object until stepScene2D has moved
/// the camera, as in the editor's Edit mode. Returns false (and leaves @p outViewProj
/// alone) when the scene has no 2D camera, so a 3D scene draws no
/// sprite pass.
bool computeCamera2DViewProj(const Scene& scene, float aspectRatio,
                             glm::mat4& outViewProj);

/// @brief The two halves of what computeCamera2DViewProj() gives.
struct Camera2DView
{
    glm::mat4 view;
    glm::mat4 projection;  ///< Orthographic.
};

/// @brief Where a camera of a scene looks: from its own object until stepScene2D
/// has moved it.
glm::vec2 camera2DCentre(const Camera2DComponent& camera);

/// @brief The view of the scene's first enabled Camera2DComponent, with
/// keepViewInBounds() applied for @p aspectRatio; nothing without a camera.
std::optional<Camera2DView> findCamera2DView(const Scene& scene, float aspectRatio);

/// @brief True for an entity that belongs to the 2D part of a scene: it or one
/// below it has a sprite, a tilemap, a 2D camera or a 2D body or collider.
bool isIn2DPart(const Entity& entity);

/// @brief Advances the 2D runtime by @p deltaTime seconds.
///
/// For every CharacterController2DComponent: sets its ground and wall flags
/// from what the body touches, then calls `stepCharacterController2D` with
/// @p input. Steps every ShmupController2DComponent with the same input, and
/// scrolls every tilemap that has a scrollSpeed. Then moves every
/// Camera2DComponent with `updateCamera2DFollow` toward the first
/// CharacterController2DComponent's entity (or stays on its own entity when
/// there is none).
///
/// @param physics The 2D physics system; null skips the controller steps
///                (the camera still follows).
/// @param aspectRatio Width over height of the picture, which
///                keepViewInBounds() and a ship's useViewWidth need; 0 when
///                there is none.
void stepScene2D(Scene& scene, Physics2DSystem* physics,
                 const CharacterControl2DInput& input, float deltaTime,
                 float aspectRatio = 0.0f);

} // namespace Vestige
