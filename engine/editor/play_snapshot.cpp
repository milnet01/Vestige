// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file play_snapshot.cpp
/// @brief PlaySnapshot implementation.
#include "editor/play_snapshot.h"

#include "core/logger.h"
#include "scene/camera_component.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/sprite_component.h"
#include "scene/tilemap_component.h"
#include "utils/entity_serializer.h"

#include <exception>
#include <string>

namespace Vestige
{

bool PlaySnapshot::capture(const Scene& scene, const ResourceManager& resources)
{
    clear();
    try
    {
        nlohmann::json entities = nlohmann::json::array();
        // getRoot has no const overload; nothing here changes the scene.
        const Entity* root = const_cast<Scene&>(scene).getRoot();
        if (root)
        {
            for (const auto& child : root->getChildren())
            {
                if (child->isTransient())
                {
                    continue;
                }
                entities.push_back(EntitySerializer::serializeEntityWithIds(*child, resources));
            }
        }
        m_entities = std::move(entities);
        m_rootId = root ? root->getId() : 0;
    }
    catch (const std::exception& e)
    {
        Logger::warning("Play: could not copy the scene, so leaving Play will keep "
                        "what changes (" + std::string(e.what()) + ")");
        clear();
        return false;
    }

    const CameraComponent* camera = scene.getActiveCamera();
    m_activeCameraEntityId = (camera && camera->getOwner()) ? camera->getOwner()->getId() : 0;
    m_scene = &scene;
    scene.forEachEntity([this](const Entity& entity)
    {
        const auto* sprite = entity.getComponent<SpriteComponent>();
        if (sprite && sprite->atlas)
        {
            m_atlases.push_back(sprite->atlas);
        }
        const auto* tilemap = entity.getComponent<TilemapComponent>();
        if (tilemap && tilemap->atlas)
        {
            m_atlases.push_back(tilemap->atlas);
        }
    });
    return true;
}

bool PlaySnapshot::restore(Scene& scene, ResourceManager& resources, int* skipped)
{
    int failed = 0;
    if (m_scene != &scene)
    {
        clear();
        return false;
    }

    {
        // One unload and one load announcement, as File > Open makes.
        // A Restore keeps terrain and foliage, which the copy does not hold.
        Scene::Replacement replacement(scene, Scene::Replacement::Kind::Restore);
        // Commands that recorded a top-level parent hold the root's id.
        scene.getRoot()->restoreId(m_rootId);
        // The scene is already empty here, so one bad entity must not stop
        // the rest from coming back.
        for (const auto& entityJson : m_entities)
        {
            bool ok = false;
            try
            {
                ok = EntitySerializer::deserializeEntityKeepingIds(entityJson, scene, resources)
                     != nullptr;
            }
            catch (const std::exception& e)
            {
                Logger::warning("Play: " + std::string(e.what()));
            }
            if (!ok)
            {
                ++failed;
                Logger::warning("Play: entity '" + entityJson.value("name", std::string("?"))
                                + "' could not be restored and is skipped");
            }
        }
        // createEntity indexed each entity under its new id; restoreId changed it.
        scene.rebuildEntityIndex();

        if (Entity* cameraEntity = scene.findEntityById(m_activeCameraEntityId))
        {
            if (auto* camera = cameraEntity->getComponent<CameraComponent>())
            {
                scene.setActiveCamera(camera);
            }
        }
    }

    clear();
    if (skipped)
    {
        *skipped = failed;
    }
    return true;
}

void PlaySnapshot::clear()
{
    m_scene = nullptr;
    m_entities = nlohmann::json();
    m_rootId = 0;
    m_activeCameraEntityId = 0;
    m_atlases.clear();
}

} // namespace Vestige
