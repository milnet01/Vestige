// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file add_component_command.h
/// @brief Undoable adding of a component to an entity.
#pragma once

#include "editor/commands/editor_command.h"
#include "scene/component.h"
#include "scene/entity.h"
#include "scene/scene.h"

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Vestige
{

/// @brief Records components that an entity was just given. The first
///        execute() does nothing: they are there already. Undo takes them off
///        and keeps them, and redo puts the same ones back.
class AddComponentCommand : public EditorCommand
{
public:
    /// @param scene The scene the entity is in.
    /// @param entity The entity that has the new components.
    /// @param typeIds The new components' types (Entity::getComponentTypeIds).
    /// @param componentName What the user added, for the description.
    AddComponentCommand(Scene& scene, const Entity& entity, std::vector<uint32_t> typeIds,
                        const std::string& componentName)
        : m_scene(scene)
        , m_entityId(entity.getId())
        , m_typeIds(std::move(typeIds))
        , m_description("Add " + componentName + " to '" + entity.getName() + "'")
    {
    }

    void execute() override
    {
        Entity* entity = m_scene.findEntityById(m_entityId);
        if (!entity)
        {
            return;
        }
        for (auto& [typeId, component] : m_taken)
        {
            entity->putComponent(typeId, std::move(component));
        }
        m_taken.clear();
    }

    void undo() override
    {
        Entity* entity = m_scene.findEntityById(m_entityId);
        if (!entity)
        {
            return;
        }
        for (const uint32_t typeId : m_typeIds)
        {
            if (auto component = entity->takeComponent(typeId))
            {
                m_taken.emplace_back(typeId, std::move(component));
            }
        }
    }

    std::string getDescription() const override { return m_description; }

private:
    Scene& m_scene;
    uint32_t m_entityId;
    std::vector<uint32_t> m_typeIds;
    std::string m_description;
    std::vector<std::pair<uint32_t, std::unique_ptr<Component>>> m_taken;  ///< Held while undone.
};

} // namespace Vestige
