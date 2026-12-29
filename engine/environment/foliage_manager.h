// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file foliage_manager.h
/// @brief Manages the chunk grid of environment instances with paint/erase/cull API.
#pragma once

#include "environment/density_map.h"
#include "environment/foliage_chunk.h"
#include "environment/foliage_instance.h"
#include "physics/surface_material.h"
#include "utils/aabb.h"
#include "utils/frustum.h"

#include <glm/glm.hpp>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <map>
#include <memory>
#include <unordered_map>
#include <vector>

namespace Vestige
{

class SkippedEntries;
class Terrain;

/// @brief Identifies an instance within the chunk grid (for undo support).
struct FoliageInstanceRef
{
    uint64_t chunkKey;       ///< Packed (gridX, gridZ) key.
    uint32_t typeId;         ///< Foliage type within the chunk.
    FoliageInstance instance; ///< The actual instance data.
};

/// @brief Where a scatter object or tree stands (for undo support).
struct InstanceLocation
{
    uint64_t chunkKey;   ///< Packed (gridX, gridZ) key.
    glm::vec3 position;  ///< The instance's exact position.
};

/// @brief What clearAlongPath removed, with chunk keys (for undo).
struct ClearedInstances
{
    std::vector<FoliageInstanceRef> foliage;
    std::vector<std::pair<uint64_t, ScatterInstance>> scatter;
    std::vector<std::pair<uint64_t, TreeInstance>> trees;
};

/// @brief Manages all environment instances across a 2D chunk grid.
///
/// Provides the high-level API for painting and erasing foliage, scatter,
/// and trees. Handles chunk creation, frustum culling, and serialization.
class FoliageManager
{
public:
    FoliageManager();

    /// @brief Paints foliage instances within a circular stamp area.
    /// @param typeId Foliage type to paint.
    /// @param center World-space center of the brush stamp.
    /// @param radius Brush radius in meters.
    /// @param density Instances per square meter.
    /// @param falloff Edge falloff (0 = sharp edge, 1 = full taper).
    /// @param config Type configuration (scale range, tint variation).
    /// @param densityMap Optional density map for spatial modulation (nullptr = no modulation).
    /// @param terrain When given, each instance stands on the ground below it
    ///        (groundHeightAt); without one they all stand at center.y.
    /// @return List of added instances with their chunk keys (for undo).
    std::vector<FoliageInstanceRef> paintFoliage(
        uint32_t typeId,
        const glm::vec3& center,
        float radius,
        float density,
        float falloff,
        const FoliageTypeConfig& config,
        const DensityMap* densityMap = nullptr,
        const Terrain* terrain = nullptr);

    /// @brief Erases foliage of the given type within a radius.
    /// @return List of removed instances with their chunk keys (for undo).
    std::vector<FoliageInstanceRef> eraseFoliage(
        uint32_t typeId,
        const glm::vec3& center,
        float radius);

    /// @brief Erases all foliage types within a radius.
    /// @return List of removed instances with their chunk keys (for undo).
    std::vector<FoliageInstanceRef> eraseAllFoliage(
        const glm::vec3& center,
        float radius);

    /// @brief Re-adds instances that were previously removed (for redo).
    void restoreFoliage(const std::vector<FoliageInstanceRef>& instances);

    /// @brief Removes one instance per reference (for undo of paint), found by
    ///        its exact position. Pass the whole stroke in one call: the cost is
    ///        one pass per chunk and type, not one per instance.
    void removeFoliage(const std::vector<FoliageInstanceRef>& instances);

    /// @brief Returns pointers to all chunks that intersect the view frustum.
    /// Allocates a fresh vector on every call — prefer the out-param overload
    /// for per-frame rendering callers.
    std::vector<const FoliageChunk*> getVisibleChunks(
        const glm::mat4& viewProjection) const;

    /// @brief Out-param overload — caller supplies the vector (whose capacity
    /// is preserved across frames), avoiding a heap allocation per cascade per
    /// frame on render hot paths. (AUDIT H9.)
    void getVisibleChunks(const glm::mat4& viewProjection,
                          std::vector<const FoliageChunk*>& out) const;

    /// @brief Gets a chunk by grid coordinates (nullptr if none exists).
    const FoliageChunk* getChunk(int gridX, int gridZ) const;

    /// @brief Returns pointers to all non-empty chunks (for shadow passes that
    /// need casters outside the camera frustum). By-value form allocates each
    /// call; use the out-param overload in hot paths.
    std::vector<const FoliageChunk*> getAllChunks() const;

    /// @brief Out-param overload — see getVisibleChunks. (AUDIT H9.)
    void getAllChunks(std::vector<const FoliageChunk*>& out) const;

    /// @brief Appends one upright trunk box per tree to @a out (camera/player
    /// collision). A tree mesh carries no separate trunk measurement, so the
    /// box is @a trunkRadius x @a trunkHeight at unit scale, times the
    /// instance's scale: it stops the eye passing through the trunk and
    /// leaves the canopy passable.
    void appendTreeTrunkColliders(std::vector<AABB>& out, float trunkRadius,
                                  float trunkHeight) const;

    /// @brief As above, and @a tags gets one Wood tag per trunk (trees are
    ///        not entities, so no entity id).
    void appendTreeTrunkColliders(std::vector<AABB>& out, std::vector<BodyTag>& tags,
                                  float trunkRadius, float trunkHeight) const;

    // --- Scatter API ---

    /// @brief Paints scatter instances within a circular area.
    /// @param config Scatter type configuration.
    /// @param center World-space center.
    /// @param radius Brush radius.
    /// @param density Instances per m².
    /// @param falloff Edge falloff.
    /// @param densityMap Optional density map for spatial modulation (nullptr = no modulation).
    /// @param terrain As for paintFoliage().
    /// @return References to added instances (for undo).
    std::vector<std::pair<uint64_t, ScatterInstance>> paintScatter(
        const ScatterTypeConfig& config,
        uint32_t meshIndex,
        const glm::vec3& center,
        float radius,
        float density,
        float falloff,
        const DensityMap* densityMap = nullptr,
        const Terrain* terrain = nullptr);

    /// @brief Erases scatter instances within a radius.
    /// @return References to removed instances (for undo).
    std::vector<std::pair<uint64_t, ScatterInstance>> eraseScatter(
        const glm::vec3& center, float radius);

    /// @brief Directly adds a scatter instance to a chunk (for undo/redo).
    void addScatterDirect(int gridX, int gridZ, const ScatterInstance& instance);

    /// @brief Removes one scatter instance per location (for undo/redo). Pass
    ///        the whole stroke in one call, as for removeFoliage().
    void removeScatter(const std::vector<InstanceLocation>& locations);

    // --- Tree API ---

    /// @brief Places a tree at a position with minimum spacing enforcement.
    /// @return References to the placed tree (for undo), empty if too close to another tree.
    std::vector<std::pair<uint64_t, TreeInstance>> placeTree(
        const TreeInstance& instance, float minSpacing);

    /// @brief Removes trees within a radius.
    /// @return References to removed trees (for undo).
    std::vector<std::pair<uint64_t, TreeInstance>> eraseTrees(
        const glm::vec3& center, float radius);

    /// @brief Directly adds a tree to a chunk (for undo/redo).
    void addTreeDirect(int gridX, int gridZ, const TreeInstance& instance);

    /// @brief Removes one tree per location (for undo/redo). Pass the whole
    ///        stroke in one call, as for removeFoliage().
    void removeTrees(const std::vector<InstanceLocation>& locations);

    // --- Path clearing ---

    /// @brief Erases all foliage, scatter, and trees along a spline path.
    /// @param path The spline path to clear along.
    /// @param margin Extra clearance beyond the path's width (meters). Nothing
    ///        is cleared when width plus margin is not above 0.
    /// @param cleared Receives the removed instances when not null (for undo).
    /// @return Total number of instances removed.
    int clearAlongPath(const SplinePath& path, float margin = 0.5f,
                       ClearedInstances* cleared = nullptr);

    // --- Wind per plant type ---

    /// @brief How a foliage type moves in the wind. The default for a type
    ///        nobody set.
    FoliageWind getTypeWind(uint32_t typeId) const;

    /// @brief Sets how a foliage type moves in the wind: every plant of the
    ///        type, painted or still to be. Saved with the scene.
    void setTypeWind(uint32_t typeId, const FoliageWind& wind);

    /// @brief The types that differ from the default, for the renderer.
    const std::map<uint32_t, FoliageWind>& getTypeWinds() const { return m_typeWinds; }

    // --- Stats ---

    /// @brief Gets the total number of foliage instances across all chunks.
    int getTotalFoliageCount() const;

    /// @brief Gets the total number of active chunks.
    int getChunkCount() const;

    /// @brief The scene's paintable density mask (3D_E-0632).
    ///
    /// Owned HERE rather than by the editor's EnvironmentPanel, because the
    /// panel is not reachable from the scene serialiser — which is why
    /// DensityMap::serialize() had no caller and every painted mask was
    /// discarded on save. Living beside the foliage chunks it modulates, it
    /// rides the existing scene-save path with no serialiser change.
    DensityMap& getDensityMap() { return m_densityMap; }

    /// @brief The scene's paintable density mask (const overload).
    const DensityMap& getDensityMap() const { return m_densityMap; }

    /// @brief Serializes all environment data to JSON.
    nlohmann::json serialize() const;

    /// @brief Replaces all environment data from JSON. An entry that cannot be
    ///        read is skipped with a warning naming it; the rest are kept.
    /// @return Number of entries skipped.
    int deserialize(const nlohmann::json& j);

    /// @brief Clears all environment data.
    void clear();

    /// @brief Packs grid coordinates into a single uint64_t key.
    static uint64_t packChunkKey(int gridX, int gridZ);

    /// @brief Unpacks a chunk key into grid coordinates.
    static void unpackChunkKey(uint64_t key, int& gridX, int& gridZ);

private:
    /// @brief Reads the "typeWinds" list of a saved scene.
    void readTypeWinds(const nlohmann::json& list, SkippedEntries& skipped);

    /// @brief Gets or creates a chunk at the given grid coordinates.
    FoliageChunk& getOrCreateChunk(int gridX, int gridZ);

    /// @brief Converts a world position to chunk grid coordinates.
    static std::pair<int, int> worldToGrid(const glm::vec3& pos);

    /// Maps packed (gridX, gridZ) key -> chunk.
    std::unordered_map<uint64_t, std::unique_ptr<FoliageChunk>> m_chunks;

    /// The scene's density mask. Uninitialised until something paints into it.
    DensityMap m_densityMap;

    /// Wind settings of the types that differ from the default.
    std::map<uint32_t, FoliageWind> m_typeWinds;

    /// Stamps painted so far; each one's random seed uses the next number.
    uint32_t m_stampCounter = 0;
};

} // namespace Vestige
