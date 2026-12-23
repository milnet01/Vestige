// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file demo_talking_head.cpp
/// @brief addTalkingHeadDemo implementation.
#include "core/demo_talking_head.h"

#include "animation/facial_animation_component.h"
#include "animation/lip_sync_component.h"
#include "audio/audio_source_component.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "resource/model.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"

#include <glm/glm.hpp>

namespace Vestige
{

void addTalkingHeadDemo(Scene& scene, ResourceManager& resources)
{
    const auto model = resources.loadModel("models/talking_head.glb");
    if (!model)
    {
        return;  // loadModel has said why
    }

    // Tall enough to put the bust's eyes level with a standing visitor's.
    constexpr float kPedestalHeight = 1.1f;
    constexpr float kHeadScale = 1.6f;
    const glm::vec3 place(10.0f, 0.0f, -10.0f);

    auto stone = resources.createMaterial("demo_pedestal");
    stone->setType(MaterialType::PBR);
    stone->setAlbedo(glm::vec3(0.55f, 0.52f, 0.47f));
    stone->setRoughness(0.9f);
    const auto cube = resources.getCubeMesh();
    Entity* pedestal = scene.createEntity("Talking Head Pedestal");
    pedestal->transform.position = place + glm::vec3(0.0f, kPedestalHeight * 0.5f, 0.0f);
    pedestal->transform.scale = glm::vec3(0.6f, kPedestalHeight, 0.45f);
    pedestal->addComponent<MeshRenderer>(cube, stone)->setBounds(cube->getLocalBounds());

    Entity* head = model->instantiate(scene, nullptr, "Talking Head");
    head->transform.position = place + glm::vec3(0.0f, kPedestalHeight, 0.0f);
    head->transform.scale = glm::vec3(kHeadScale);

    auto* face = head->addComponent<FacialAnimationComponent>();
    face->gaze = FacialAnimationComponent::GazeMode::CAMERA;
    // Where tools/asset_prep/make_talking_head.py puts the eyes.
    face->eyePosition = glm::vec3(0.0f, 0.312f, 0.075f);

    // The track also names the expression for each line; the mouth and face
    // follow the sound, so its Loop repeats all three.
    head->addComponent<LipSyncComponent>()->trackPath = "audio/speech/talking_head.json";
    auto* voice = head->addComponent<AudioSourceComponent>();
    voice->clipPath = "audio/speech/talking_head.ogg";
    voice->bus = AudioBus::Voice;
    voice->loop = true;
    voice->autoPlay = true;
    voice->minDistance = 1.5f;
    voice->maxDistance = 15.0f;
}

} // namespace Vestige
