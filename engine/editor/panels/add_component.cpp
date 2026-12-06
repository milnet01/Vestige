// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file add_component.cpp
/// @brief Inspector "Add Component" list .
#include "editor/panels/add_component.h"

#include "scene/entity.h"
#include "utils/component_serializer_registry.h"
#include "utils/entity_serializer.h"

#include <nlohmann/json.hpp>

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
    entry->deserialize(nlohmann::json::object(), entity, resources);
    return owns(*entry, entity, resources);
}

} // namespace AddComponent
} // namespace Vestige
