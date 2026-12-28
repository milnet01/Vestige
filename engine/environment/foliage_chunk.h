// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file foliage_chunk.h
/// @brief 16m x 16m spatial cell storing foliage, scatter, and tree instances.
#pragma once

#include "environment/foliage_instance.h"
#include "utils/aabb.h"

#include <glm/glm.hpp>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <unordered_map>
#include <vector>

namespace Vestige
{

class SkippedEntries;

/// @brief A 16m x 16m spatial cell that stores all environment instances within its bounds.
class FoliageChunk
{
public:
    static constexpr float CHUNK_SIZE = 16.0f;

    /// @brief Creates a chunk at the given grid coordinates.
    /// @param gridX X index in the chunk grid.
    /// @param gridZ Z index in the chunk grid.
    FoliageChunk(int gridX, int gridZ);

    // --- Foliage (grass, flowers) ---

    /// @brief Adds a foliage instance of the given type.
    void addFoliage(uint32_t typeId, const FoliageInstance& instance);

    /// @brief True when a position is inside a brush circle on the ground.
    ///
    /// Distance is measured in XZ only: a brush is a circle seen from above,
    /// so an instance further up a slope than the brush centre is still in it.
    static bool inBrush(const glm::vec3& position, const glm::vec3& center, float radius)
    {
        const float dx = position.x - center.x;
        const float dz = position.z - center.z;
        return dx * dx + dz * dz <= radius * radius;
    }

    /// @brief Removes all foliage of the given type inside a brush (see inBrush).
    /// @return Number of instances removed.
    int removeFoliageInRadius(uint32_t typeId, const glm::vec3& center, float radius);

    /// @brief Gets all foliage instances for a given type (const).
    const std::vector<FoliageInstance>& getFoliage(uint32_t typeId) const;

    /// @brief Removes one foliage instance of the type per listed position
    /// (undo/redo). Positions match exactly; one with no instance is ignored.
    /// Call it once per batch: each call is one pass over the type's list.
    /// @return Number of instances removed.
    int removeFoliageAt(uint32_t typeId, const std::vector<glm::vec3>& positions);

    /// @brief Every foliage instance, by type ID. For loops that only read; a
    /// loop that removes instances needs the copy from getFoliageTypeIds().
    const std::unordered_map<uint32_t, std::vector<FoliageInstance>>& getFoliageByType() const
    {
        return m_foliage;
    }

    /// @brief Gets all foliage type IDs that have instances in this chunk.
    /// Returns a copy, so the caller may remove instances while looping.
    std::vector<uint32_t> getFoliageTypeIds() const;

    // --- Scatter (rocks, debris) ---

    /// @brief Adds a scatter instance.
    void addScatter(const ScatterInstance& instance);

    /// @brief Removes all scatter objects inside a brush (see inBrush).
    /// @return Number of instances removed.
    int removeScatterInRadius(const glm::vec3& center, float radius);

    /// @brief Removes one scatter object per listed position (see removeFoliageAt).
    /// @return Number of instances removed.
    int removeScatterAt(const std::vector<glm::vec3>& positions);

    /// @brief Gets all scatter instances.
    const std::vector<ScatterInstance>& getScatter() const;

    // --- Trees ---

    /// @brief Adds a tree instance.
    void addTree(const TreeInstance& instance);

    /// @brief Removes all trees inside a brush (see inBrush).
    /// @return Number of instances removed.
    int removeTreesInRadius(const glm::vec3& center, float radius);

    /// @brief Removes one tree per listed position (see removeFoliageAt).
    /// @return Number of instances removed.
    int removeTreesAt(const std::vector<glm::vec3>& positions);

    /// @brief Gets all tree instances.
    const std::vector<TreeInstance>& getTrees() const;

    // --- Spatial ---

    /// @brief Gets the world-space bounding box for this chunk. Constant time:
    /// the Y range is kept up to date as instances are added and removed.
    AABB getBounds() const;

    /// @brief World-space X/Z centre of the chunk's grid cell.
    glm::vec2 getCenterXZ() const
    {
        return glm::vec2((static_cast<float>(m_gridX) + 0.5f) * CHUNK_SIZE,
                         (static_cast<float>(m_gridZ) + 0.5f) * CHUNK_SIZE);
    }

    /// @brief True if all instance lists are empty.
    bool isEmpty() const;

    /// @brief Total number of instances across all types.
    int getTotalInstanceCount() const;

    /// @brief Gets the grid X coordinate.
    int getGridX() const { return m_gridX; }

    /// @brief Gets the grid Z coordinate.
    int getGridZ() const { return m_gridZ; }

    // --- Serialization ---

    /// @brief Serializes all chunk data to JSON.
    nlohmann::json serialize() const;

    /// @brief Replaces the chunk's data from JSON. An entry that cannot be read
    /// is skipped with a warning naming it; the rest are kept.
    /// @return Number of entries skipped.
    int deserialize(const nlohmann::json& j);

    /// @brief Adds what @a j holds to what the chunk has, reading as
    ///        deserialize() does. The caller shares the count between chunks.
    void addFrom(const nlohmann::json& j, SkippedEntries& skipped);

private:
    /// Widens the cached Y range to include y.
    void extendYRange(float y);

    /// Rebuilds the cached Y range from every instance; called after a removal.
    void recomputeYRange();

    int m_gridX;
    int m_gridZ;

    /// Lowest and highest instance Y; min > max while the chunk is empty.
    float m_minY;
    float m_maxY;

    /// Maps foliage type ID -> instance list.
    std::unordered_map<uint32_t, std::vector<FoliageInstance>> m_foliage;

    std::vector<ScatterInstance> m_scatter;
    std::vector<TreeInstance> m_trees;

    /// Empty vector returned by getFoliage() when type not found.
    static const std::vector<FoliageInstance> EMPTY_FOLIAGE;
};

} // namespace Vestige
