// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file play_camera.cpp
/// @brief PlayCamera implementation.
#include "editor/play_camera.h"

#include "scene/camera_component.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "systems/scene_2d_runtime.h"

namespace Vestige
{

const CameraComponent* PlayCamera::cameraOf(const Scene* scene)
{
    const CameraComponent* camera = scene ? scene->getActiveCamera() : nullptr;
    if (camera == nullptr || !camera->isEnabled() || !camera->getOwner()->isActiveInScene()
        || findCamera2DView(*scene, 1.0f))
    {
        return nullptr;
    }
    return camera;
}

bool PlayCamera::update(const Scene* scene, Camera& camera)
{
    const CameraComponent* active = cameraOf(scene);
    const bool isStart = !m_hasStarted;
    m_hasStarted = true;

    if (active == nullptr)
    {
        if (m_ownLens)
        {
            camera.setLens(*m_ownLens);
            m_ownLens.reset();
        }
        return false;
    }
    if (!m_ownLens)
    {
        m_ownLens = camera.getLens();
    }
    if (!isStart)
    {
        camera.setLens(active->getLens());
        return false;
    }
    active->syncToCamera(camera);
    m_startedAtSceneCamera = true;
    return true;
}

bool PlayCamera::end(Camera& camera)
{
    if (m_ownLens)
    {
        camera.setLens(*m_ownLens);
        m_ownLens.reset();
    }
    const bool startedAtSceneCamera = m_startedAtSceneCamera;
    m_startedAtSceneCamera = false;
    m_hasStarted = false;
    return startedAtSceneCamera;
}

void PlayCamera::sceneLoaded()
{
    m_hasStarted = false;
}

} // namespace Vestige
