// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file prefab_system.h
/// @brief Save/load entity hierarchies as reusable prefab JSON files.
#pragma once

#include <string>
#include <vector>

namespace Vestige
{

class Entity;
class ResourceManager;
class Scene;

/// @brief Manages saving and loading entity prefabs as JSON files in assets/prefabs/.
class PrefabSystem
{
public:
    /// @brief Saves an entity tree as a prefab JSON file.
    /// @param entity The root entity to save.
    /// @param name Human-readable prefab name (used as filename).
    /// @param resources ResourceManager for resolving resource references.
    /// @param assetsPath Path to the assets/ directory.
    /// @param overwrite Replace a prefab already saved under the same file
    ///        name. When false, the save takes the first free "name (N)".
    /// @param savedFileName If not null, receives the file name used, without
    ///        ".json".
    /// @return True if save succeeded.
    bool savePrefab(const Entity& entity, const std::string& name,
                    const ResourceManager& resources, const std::string& assetsPath,
                    bool overwrite = false, std::string* savedFileName = nullptr);

    /// @brief Turns a prefab name into a safe file name (without ".json"):
    ///        path, wildcard and control characters become '_', leading and
    ///        trailing dots and spaces go, and a Windows device name (CON,
    ///        NUL, COM1...) gets a '_' after it.
    /// @return The file name, or empty when nothing safe is left.
    static std::string sanitizeFileName(const std::string& name);

    /// @brief Loads a prefab from a JSON file and instantiates it into the scene.
    ///        A field that cannot be used takes its default, as in a scene.
    /// @param filePath Full path to the prefab .json file.
    /// @param scene Target scene to create entities in.
    /// @param resources ResourceManager for loading meshes/textures/materials.
    /// @param replacedValues When given, receives how many values could not be
    ///        used and were replaced or left out; the Console names each.
    /// @return Pointer to the root entity created, or nullptr on failure.
    Entity* loadPrefab(const std::string& filePath, Scene& scene,
                       ResourceManager& resources, int* replacedValues = nullptr);

    /// @brief Lists all prefab .json files in the prefabs directory.
    /// @param assetsPath Path to the assets/ directory.
    /// @return Vector of full file paths to prefab JSON files.
    std::vector<std::string> listPrefabs(const std::string& assetsPath) const;
};

} // namespace Vestige
