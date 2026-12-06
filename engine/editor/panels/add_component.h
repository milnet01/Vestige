// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file add_component.h
/// @brief The Inspector's "Add Component" list, driven by ComponentSerializerRegistry.
#pragma once

#include <string>
#include <vector>

namespace Vestige
{

class Entity;
class ResourceManager;

namespace AddComponent
{

/// @brief Names of the serialisable component types the entity does not yet own,
///        in registry order. Types that cannot be created from nothing (a
///        MeshRenderer needs a mesh) are left out.
std::vector<std::string> addableNames(const Entity& entity, const ResourceManager& resources);

/// @brief Adds a default-valued component of the named registry type.
/// @return true when the entity now owns it; false for an unknown name, a type
///         the entity already owns, or one that cannot be made from defaults.
bool addByName(const std::string& typeName, Entity& entity, ResourceManager& resources);

} // namespace AddComponent
} // namespace Vestige
