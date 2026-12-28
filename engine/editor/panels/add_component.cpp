// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file add_component.cpp
/// @brief Inspector "Add Component" list .
#include "editor/panels/add_component.h"

#include "editor/command_history.h"
#include "editor/commands/add_component_command.h"
#include "scene/entity.h"
#include "utils/component_serializer_registry.h"
#include "utils/entity_serializer.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <memory>
#include <utility>

namespace Vestige
{
namespace AddComponent
{

namespace
{
/// Types that need data a blank entry cannot supply (a MeshRenderer needs a mesh).
bool needsData(const std::string& typeName)
{
    return typeName == "MeshRenderer";
}

bool owns(const ComponentSerializerRegistry::Entry& entry, const Entity& entity,
          const ResourceManager& resources)
{
    return !entry.trySerialize(entity, resources).is_null();
}
}

std::vector<std::string> addableNames(const Entity& entity, const ResourceManager& resources)
{
    EntitySerializer::ensureBuiltinsRegistered();
    std::vector<std::string> names;
    for (const auto& entry : ComponentSerializerRegistry::instance().entries())
    {
        if (!needsData(entry.typeName) && !owns(entry, entity, resources))
        {
            names.push_back(entry.typeName);
        }
    }
    return names;
}

bool addByName(const std::string& typeName, Entity& entity, ResourceManager& resources)
{
    EntitySerializer::ensureBuiltinsRegistered();
    const auto* entry = ComponentSerializerRegistry::instance().findByName(typeName);
    if (!entry || needsData(typeName) || owns(*entry, entity, resources))
    {
        return false;
    }
    if (entry->addBlank)
    {
        entry->addBlank(entity);
    }
    else
    {
        entry->deserialize(nlohmann::json::object(), entity, resources);
    }
    return owns(*entry, entity, resources);
}

bool addByNameUndoable(const std::string& typeName, Entity& entity, ResourceManager& resources,
                       Scene& scene, CommandHistory& history)
{
    const std::vector<uint32_t> before = entity.getComponentTypeIds();
    if (!addByName(typeName, entity, resources))
    {
        return false;
    }
    std::vector<uint32_t> added = entity.getComponentTypeIds();
    added.erase(std::remove_if(added.begin(), added.end(),
                               [&before](uint32_t id)
                               { return std::find(before.begin(), before.end(), id) != before.end(); }),
                added.end());
    if (added.empty())
    {
        // It took the place of one the engine had made for itself (an animator
        // that only carries face weights), so there is none to take off again.
        history.markUnsavedChange();
        return true;
    }
    history.execute(std::make_unique<AddComponentCommand>(scene, entity, std::move(added),
                                                          typeName));
    return true;
}

} // namespace AddComponent
} // namespace Vestige
