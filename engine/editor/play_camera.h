// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file play_camera.h
/// @brief Play starts at the scene's active camera and looks through its lens.
#pragma once

#include "renderer/camera.h"

#include <optional>

namespace Vestige
{

class CameraComponent;
class Scene;

/// @brief Lends the engine's own camera the place, direction and lens of the
///        scene's active CameraComponent while Play runs.
///
/// Play starts where that camera is; from there the player's walking moves the
/// view. Its lens holds all the time, also when a script changes it. A scene
/// with no active camera, or a 2D scene (which draws through its
/// Camera2DComponent), leaves the engine's camera as it is.
class PlayCamera
{
public:
    /// @brief Call every frame of Play, once the scene has moved; the first call
    ///        after end() or sceneLoaded() starts at the scene's camera.
    /// @return True when it put @a camera in a new place: the caller moves the
    ///         player there too.
    bool update(const Scene* scene, Camera& camera);

    /// @brief Another scene was loaded: the next update() starts at its camera.
    void sceneLoaded();

    /// @brief Play is over: @a camera gets back the lens it had.
    /// @return True when this run started at the scene's camera, so the editor
    ///         goes back to its own view and not to the player's.
    bool end(Camera& camera);

private:
    static const CameraComponent* cameraOf(const Scene* scene);

    bool m_hasStarted = false;  ///< Playing on from the start, not about to start.
    bool m_startedAtSceneCamera = false;
    std::optional<CameraLens> m_ownLens;  ///< The engine camera's, while a scene camera's replaces it.
};

} // namespace Vestige
