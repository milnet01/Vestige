// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file foliage_manager.cpp
/// @brief FoliageManager implementation — chunk grid management, painting, and culling.
#include "environment/foliage_manager.h"
#include "environment/ground_query.h"
#include "core/logger.h"
#include "environment/skipped_entries.h"
#include "utils/json_number.h"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <utility>

namespace Vestige
{

namespace
{

/// A stamp's random generator. The counter makes every stamp its own, so
/// painting twice on one spot does not stack exact copies.
std::mt19937 stampGenerator(const glm::vec3& center, uint32_t typeId, uint32_t stampCounter)
{
    std::seed_seq seed{static_cast<uint32_t>(std::hash<float>{}(center.x)),
                       static_cast<uint32_t>(std::hash<float>{}(center.z)), typeId, stampCounter};
    return std::mt19937(seed);
}

/// How many objects one stamp places. The left-over part of one is the chance
/// of one more, so a small brush still places a sparse type now and then.
int countForStamp(float radius, float density, std::mt19937& rng)
{
    const float expected = glm::pi<float>() * radius * radius * density;
    if (!(expected > 0.0f))
    {
        return 0;
    }
    return static_cast<int>(expected + std::uniform_real_distribution<float>(0.0f, 1.0f)(rng));
}

/// Turns a scatter object by `yaw`, then tilts it from upright towards the
/// ground's normal: not at all at alignment 0, all the way at 1.
glm::quat scatterRotation(const glm::vec3& groundNormal, float alignment, float yaw)
{
    const glm::vec3 up(0.0f, 1.0f, 0.0f);
    const glm::quat turn = glm::angleAxis(yaw, up);
    const glm::vec3 axis = glm::cross(up, groundNormal);
    const float axisLength = glm::length(axis);
    if (axisLength < 1e-5f)
    {
        return turn;  // level ground: there is no way to tilt
    }
    const float slope = std::atan2(axisLength, groundNormal.y);
    return glm::angleAxis(slope * alignment, axis / axisLength) * turn;
}

} // namespace

FoliageManager::FoliageManager()
{
}

std::vector<FoliageInstanceRef> FoliageManager::paintFoliage(
    uint32_t typeId,
    const glm::vec3& center,
    float radius,
    float density,
    float falloff,
    const FoliageTypeConfig& config,
    const DensityMap* densityMap,
    const Terrain* terrain)
{
    std::vector<FoliageInstanceRef> added;

    std::mt19937 rng = stampGenerator(center, typeId, m_stampCounter++);
    const int targetCount = countForStamp(radius, density, rng);

    std::uniform_real_distribution<float> angleDist(0.0f, glm::two_pi<float>());
    std::uniform_real_distribution<float> radiusDist(0.0f, 1.0f);
    std::uniform_real_distribution<float> rotDist(0.0f, glm::two_pi<float>());
    std::uniform_real_distribution<float> scaleDist(config.minScale, config.maxScale);
    std::uniform_real_distribution<float> tintDist(-1.0f, 1.0f);

    added.reserve(static_cast<size_t>(targetCount));

    for (int i = 0; i < targetCount; ++i)
    {
        // Random point within circle (uniform distribution via sqrt)
        float angle = angleDist(rng);
        float r = radius * std::sqrt(radiusDist(rng));
        float x = center.x + r * std::cos(angle);
        float z = center.z + r * std::sin(angle);

        // Apply falloff — reduce spawn probability near edges
        if (falloff > 0.0f)
        {
            float distRatio = r / radius;
            float falloffStart = 1.0f - falloff;
            if (distRatio > falloffStart)
            {
                float t = (distRatio - falloffStart) / falloff;
                float probability = 1.0f - t * t;  // Quadratic falloff
                if (radiusDist(rng) > probability)
                {
                    continue;
                }
            }
        }

        // Density map modulation — reject based on spatial density mask
        if (densityMap)
        {
            float mapDensity = densityMap->sample(x, z);
            if (radiusDist(rng) > mapDensity)
            {
                continue;
            }
        }

        FoliageInstance inst;
        inst.position = glm::vec3(x, terrain ? groundHeightAt(terrain, x, z) : center.y, z);
        inst.rotation = rotDist(rng);
        inst.scale = scaleDist(rng);
        inst.colorTint = glm::vec3(
            1.0f + tintDist(rng) * config.tintVariation.x,
            1.0f + tintDist(rng) * config.tintVariation.y,
            1.0f + tintDist(rng) * config.tintVariation.z);

        // Place into the appropriate chunk
        auto [gx, gz] = worldToGrid(inst.position);
        FoliageChunk& chunk = getOrCreateChunk(gx, gz);
        chunk.addFoliage(typeId, inst);

        FoliageInstanceRef ref;
        ref.chunkKey = packChunkKey(gx, gz);
        ref.typeId = typeId;
        ref.instance = inst;
        added.push_back(ref);
    }

    return added;
}

std::vector<FoliageInstanceRef> FoliageManager::eraseFoliage(
    uint32_t typeId,
    const glm::vec3& center,
    float radius)
{
    std::vector<FoliageInstanceRef> removed;

    // Find all chunks that could overlap the erase circle
    int minGx = static_cast<int>(std::floor((center.x - radius) / FoliageChunk::CHUNK_SIZE));
    int maxGx = static_cast<int>(std::floor((center.x + radius) / FoliageChunk::CHUNK_SIZE));
    int minGz = static_cast<int>(std::floor((center.z - radius) / FoliageChunk::CHUNK_SIZE));
    int maxGz = static_cast<int>(std::floor((center.z + radius) / FoliageChunk::CHUNK_SIZE));

    for (int gx = minGx; gx <= maxGx; ++gx)
    {
        for (int gz = minGz; gz <= maxGz; ++gz)
        {
            uint64_t key = packChunkKey(gx, gz);
            auto it = m_chunks.find(key);
            if (it == m_chunks.end())
            {
                continue;
            }

            // Capture instances before removal for undo
            const auto& before = it->second->getFoliage(typeId);
            for (const auto& inst : before)
            {
                if (FoliageChunk::inBrush(inst.position, center, radius))
                {
                    FoliageInstanceRef ref;
                    ref.chunkKey = key;
                    ref.typeId = typeId;
                    ref.instance = inst;
                    removed.push_back(ref);
                }
            }

            it->second->removeFoliageInRadius(typeId, center, radius);
        }
    }

    return removed;
}

std::vector<FoliageInstanceRef> FoliageManager::eraseAllFoliage(
    const glm::vec3& center,
    float radius)
{
    std::vector<FoliageInstanceRef> removed;

    int minGx = static_cast<int>(std::floor((center.x - radius) / FoliageChunk::CHUNK_SIZE));
    int maxGx = static_cast<int>(std::floor((center.x + radius) / FoliageChunk::CHUNK_SIZE));
    int minGz = static_cast<int>(std::floor((center.z - radius) / FoliageChunk::CHUNK_SIZE));
    int maxGz = static_cast<int>(std::floor((center.z + radius) / FoliageChunk::CHUNK_SIZE));

    for (int gx = minGx; gx <= maxGx; ++gx)
    {
        for (int gz = minGz; gz <= maxGz; ++gz)
        {
            uint64_t key = packChunkKey(gx, gz);
            auto it = m_chunks.find(key);
            if (it == m_chunks.end())
            {
                continue;
            }

            for (uint32_t typeId : it->second->getFoliageTypeIds())
            {
                const auto& before = it->second->getFoliage(typeId);
                for (const auto& inst : before)
                {
                    if (FoliageChunk::inBrush(inst.position, center, radius))
                    {
                        FoliageInstanceRef ref;
                        ref.chunkKey = key;
                        ref.typeId = typeId;
                        ref.instance = inst;
                        removed.push_back(ref);
                    }
                }

                it->second->removeFoliageInRadius(typeId, center, radius);
            }
        }
    }

    return removed;
}

void FoliageManager::restoreFoliage(const std::vector<FoliageInstanceRef>& instances)
{
    for (const auto& ref : instances)
    {
        int gx, gz;
        unpackChunkKey(ref.chunkKey, gx, gz);
        FoliageChunk& chunk = getOrCreateChunk(gx, gz);
        chunk.addFoliage(ref.typeId, ref.instance);
    }
}

void FoliageManager::removeFoliage(const std::vector<FoliageInstanceRef>& instances)
{
    // One pass over each (chunk, type) list, however many instances leave it.
    std::map<std::pair<uint64_t, uint32_t>, std::vector<glm::vec3>> positionsByList;
    for (const auto& ref : instances)
    {
        positionsByList[{ref.chunkKey, ref.typeId}].push_back(ref.instance.position);
    }
    for (const auto& [list, positions] : positionsByList)
    {
        const auto it = m_chunks.find(list.first);
        if (it != m_chunks.end())
        {
            it->second->removeFoliageAt(list.second, positions);
        }
    }
}

namespace
{

/// The locations' positions, grouped by chunk, so each chunk is visited once.
std::unordered_map<uint64_t, std::vector<glm::vec3>> positionsByChunk(
    const std::vector<InstanceLocation>& locations)
{
    std::unordered_map<uint64_t, std::vector<glm::vec3>> grouped;
    for (const InstanceLocation& location : locations)
    {
        grouped[location.chunkKey].push_back(location.position);
    }
    return grouped;
}

} // namespace

// --- Scatter API ---

std::vector<std::pair<uint64_t, ScatterInstance>> FoliageManager::paintScatter(
    const ScatterTypeConfig& config,
    uint32_t meshIndex,
    const glm::vec3& center,
    float radius,
    float density,
    float falloff,
    const DensityMap* densityMap,
    const Terrain* terrain)
{
    std::vector<std::pair<uint64_t, ScatterInstance>> added;

    std::mt19937 rng = stampGenerator(center, meshIndex, m_stampCounter++);
    const int targetCount = countForStamp(radius, density, rng);

    std::uniform_real_distribution<float> angleDist(0.0f, glm::two_pi<float>());
    std::uniform_real_distribution<float> radiusDist(0.0f, 1.0f);
    std::uniform_real_distribution<float> scaleDist(config.minScale, config.maxScale);
    std::uniform_real_distribution<float> yawDist(0.0f, glm::two_pi<float>());

    added.reserve(static_cast<size_t>(targetCount));

    for (int i = 0; i < targetCount; ++i)
    {
        float angle = angleDist(rng);
        float r = radius * std::sqrt(radiusDist(rng));
        float x = center.x + r * std::cos(angle);
        float z = center.z + r * std::sin(angle);

        // Falloff
        if (falloff > 0.0f)
        {
            float distRatio = r / radius;
            float falloffStart = 1.0f - falloff;
            if (distRatio > falloffStart)
            {
                float t = (distRatio - falloffStart) / falloff;
                if (radiusDist(rng) > (1.0f - t * t))
                {
                    continue;
                }
            }
        }

        // Density map modulation
        if (densityMap)
        {
            float mapDensity = densityMap->sample(x, z);
            if (radiusDist(rng) > mapDensity)
            {
                continue;
            }
        }

        ScatterInstance inst;
        inst.position = glm::vec3(x, terrain ? groundHeightAt(terrain, x, z) : center.y, z);
        inst.rotation = scatterRotation(groundNormalAt(terrain, x, z), config.surfaceAlignment,
                                        yawDist(rng));
        inst.scale = scaleDist(rng);
        inst.meshIndex = meshIndex;

        auto [gx, gz] = worldToGrid(inst.position);
        FoliageChunk& chunk = getOrCreateChunk(gx, gz);
        chunk.addScatter(inst);

        uint64_t key = packChunkKey(gx, gz);
        added.emplace_back(key, inst);
    }

    return added;
}

std::vector<std::pair<uint64_t, ScatterInstance>> FoliageManager::eraseScatter(
    const glm::vec3& center, float radius)
{
    std::vector<std::pair<uint64_t, ScatterInstance>> removed;

    int minGx = static_cast<int>(std::floor((center.x - radius) / FoliageChunk::CHUNK_SIZE));
    int maxGx = static_cast<int>(std::floor((center.x + radius) / FoliageChunk::CHUNK_SIZE));
    int minGz = static_cast<int>(std::floor((center.z - radius) / FoliageChunk::CHUNK_SIZE));
    int maxGz = static_cast<int>(std::floor((center.z + radius) / FoliageChunk::CHUNK_SIZE));

    for (int gx = minGx; gx <= maxGx; ++gx)
    {
        for (int gz = minGz; gz <= maxGz; ++gz)
        {
            uint64_t key = packChunkKey(gx, gz);
            auto it = m_chunks.find(key);
            if (it == m_chunks.end())
            {
                continue;
            }

            const auto& scatterBefore = it->second->getScatter();
            for (const auto& inst : scatterBefore)
            {
                if (FoliageChunk::inBrush(inst.position, center, radius))
                {
                    removed.emplace_back(key, inst);
                }
            }

            it->second->removeScatterInRadius(center, radius);
        }
    }

    return removed;
}

void FoliageManager::addScatterDirect(int gridX, int gridZ, const ScatterInstance& instance)
{
    FoliageChunk& chunk = getOrCreateChunk(gridX, gridZ);
    chunk.addScatter(instance);
}

void FoliageManager::removeScatter(const std::vector<InstanceLocation>& locations)
{
    for (const auto& [chunkKey, positions] : positionsByChunk(locations))
    {
        const auto it = m_chunks.find(chunkKey);
        if (it != m_chunks.end())
        {
            it->second->removeScatterAt(positions);
        }
    }
}

// --- Tree API ---

std::vector<std::pair<uint64_t, TreeInstance>> FoliageManager::placeTree(
    const TreeInstance& instance, float minSpacing)
{
    std::vector<std::pair<uint64_t, TreeInstance>> result;

    // Check minimum spacing against existing trees in nearby chunks
    float minSpacingSq = minSpacing * minSpacing;
    int minGx = static_cast<int>(std::floor((instance.position.x - minSpacing) / FoliageChunk::CHUNK_SIZE));
    int maxGx = static_cast<int>(std::floor((instance.position.x + minSpacing) / FoliageChunk::CHUNK_SIZE));
    int minGz = static_cast<int>(std::floor((instance.position.z - minSpacing) / FoliageChunk::CHUNK_SIZE));
    int maxGz = static_cast<int>(std::floor((instance.position.z + minSpacing) / FoliageChunk::CHUNK_SIZE));

    for (int gx = minGx; gx <= maxGx; ++gx)
    {
        for (int gz = minGz; gz <= maxGz; ++gz)
        {
            uint64_t key = packChunkKey(gx, gz);
            auto it = m_chunks.find(key);
            if (it == m_chunks.end()) continue;

            for (const auto& existing : it->second->getTrees())
            {
                glm::vec3 diff = existing.position - instance.position;
                if (glm::dot(diff, diff) < minSpacingSq)
                {
                    return result;  // Too close — reject placement
                }
            }
        }
    }

    auto [gx, gz] = worldToGrid(instance.position);
    FoliageChunk& chunk = getOrCreateChunk(gx, gz);
    chunk.addTree(instance);

    uint64_t key = packChunkKey(gx, gz);
    result.emplace_back(key, instance);
    return result;
}

std::vector<std::pair<uint64_t, TreeInstance>> FoliageManager::eraseTrees(
    const glm::vec3& center, float radius)
{
    std::vector<std::pair<uint64_t, TreeInstance>> removed;
    int minGx = static_cast<int>(std::floor((center.x - radius) / FoliageChunk::CHUNK_SIZE));
    int maxGx = static_cast<int>(std::floor((center.x + radius) / FoliageChunk::CHUNK_SIZE));
    int minGz = static_cast<int>(std::floor((center.z - radius) / FoliageChunk::CHUNK_SIZE));
    int maxGz = static_cast<int>(std::floor((center.z + radius) / FoliageChunk::CHUNK_SIZE));

    for (int gx = minGx; gx <= maxGx; ++gx)
    {
        for (int gz = minGz; gz <= maxGz; ++gz)
        {
            uint64_t key = packChunkKey(gx, gz);
            auto it = m_chunks.find(key);
            if (it == m_chunks.end()) continue;

            for (const auto& tree : it->second->getTrees())
            {
                if (FoliageChunk::inBrush(tree.position, center, radius))
                {
                    removed.emplace_back(key, tree);
                }
            }
            it->second->removeTreesInRadius(center, radius);
        }
    }

    return removed;
}

void FoliageManager::addTreeDirect(int gridX, int gridZ, const TreeInstance& instance)
{
    FoliageChunk& chunk = getOrCreateChunk(gridX, gridZ);
    chunk.addTree(instance);
}

void FoliageManager::removeTrees(const std::vector<InstanceLocation>& locations)
{
    for (const auto& [chunkKey, positions] : positionsByChunk(locations))
    {
        const auto it = m_chunks.find(chunkKey);
        if (it != m_chunks.end())
        {
            it->second->removeTreesAt(positions);
        }
    }
}

// --- Path clearing ---

int FoliageManager::clearAlongPath(const SplinePath& path, float margin,
                                   ClearedInstances* cleared)
{
    if (path.getWaypointCount() < 2)
    {
        return 0;
    }

    float totalLength = path.getArcLength();
    float clearRadius = path.width + margin;
    if (totalLength < 0.001f || clearRadius <= 0.0f)
    {
        return 0;
    }

    int totalRemoved = 0;

    // Sample at intervals smaller than the clear radius, stepped by
    // DISTANCE along the path so a long stretch gets its share of samples
    // (path.evaluate(t) splits t evenly between waypoints instead).
    float stepSize = clearRadius * 0.5f;
    int sampleCount = std::max(2, static_cast<int>(totalLength / stepSize) + 1);

    const auto append = [](auto& to, const auto& from)
    {
        to.insert(to.end(), from.begin(), from.end());
    };

    for (const glm::vec3& pos : path.sampleByArcLength(sampleCount))
    {
        auto removedFoliage = eraseAllFoliage(pos, clearRadius);
        totalRemoved += static_cast<int>(removedFoliage.size());

        auto removedScatter = eraseScatter(pos, clearRadius);
        totalRemoved += static_cast<int>(removedScatter.size());

        auto removedTrees = eraseTrees(pos, clearRadius);
        totalRemoved += static_cast<int>(removedTrees.size());

        if (cleared)
        {
            append(cleared->foliage, removedFoliage);
            append(cleared->scatter, removedScatter);
            append(cleared->trees, removedTrees);
        }
    }

    if (totalRemoved > 0)
    {
        Logger::info("Cleared " + std::to_string(totalRemoved)
                     + " instances along path '" + path.name + "'");
    }

    return totalRemoved;
}

void FoliageManager::getVisibleChunks(
    const glm::mat4& viewProjection,
    std::vector<const FoliageChunk*>& out) const
{
    FrustumPlanes planes = extractFrustumPlanes(viewProjection);
    out.clear();
    out.reserve(m_chunks.size());

    for (const auto& [key, chunk] : m_chunks)
    {
        if (chunk->isEmpty())
        {
            continue;
        }

        if (isAabbInFrustum(chunk->getBounds(), planes))
        {
            out.push_back(chunk.get());
        }
    }
}

std::vector<const FoliageChunk*> FoliageManager::getVisibleChunks(
    const glm::mat4& viewProjection) const
{
    std::vector<const FoliageChunk*> visible;
    getVisibleChunks(viewProjection, visible);
    return visible;
}

void FoliageManager::appendTreeTrunkColliders(std::vector<AABB>& out, float trunkRadius,
                                              float trunkHeight) const
{
    for (const auto& [key, chunk] : m_chunks)
    {
        for (const TreeInstance& tree : chunk->getTrees())
        {
            const float r = trunkRadius * tree.scale;
            const float h = trunkHeight * tree.scale;
            out.push_back(AABB{tree.position - glm::vec3(r, 0.0f, r),
                               tree.position + glm::vec3(r, h, r)});
        }
    }
}

void FoliageManager::appendTreeTrunkColliders(std::vector<AABB>& out, std::vector<BodyTag>& tags,
                                              float trunkRadius, float trunkHeight) const
{
    const size_t first = out.size();
    appendTreeTrunkColliders(out, trunkRadius, trunkHeight);
    tags.resize(tags.size() + (out.size() - first), BodyTag{0, SurfaceMaterial::Wood});
}

void FoliageManager::getAllChunks(std::vector<const FoliageChunk*>& out) const
{
    out.clear();
    out.reserve(m_chunks.size());
    for (const auto& [key, chunk] : m_chunks)
    {
        if (!chunk->isEmpty())
        {
            out.push_back(chunk.get());
        }
    }
}

std::vector<const FoliageChunk*> FoliageManager::getAllChunks() const
{
    std::vector<const FoliageChunk*> result;
    getAllChunks(result);
    return result;
}

const FoliageChunk* FoliageManager::getChunk(int gridX, int gridZ) const
{
    auto it = m_chunks.find(packChunkKey(gridX, gridZ));
    if (it != m_chunks.end())
    {
        return it->second.get();
    }
    return nullptr;
}

FoliageWind FoliageManager::getTypeWind(uint32_t typeId) const
{
    const auto it = m_typeWinds.find(typeId);
    return it != m_typeWinds.end() ? it->second : FoliageWind{};
}

void FoliageManager::setTypeWind(uint32_t typeId, const FoliageWind& wind)
{
    if (wind == FoliageWind{})
    {
        m_typeWinds.erase(typeId);
    }
    else
    {
        m_typeWinds[typeId] = wind;
    }
}

int FoliageManager::getTotalFoliageCount() const
{
    int total = 0;
    for (const auto& [key, chunk] : m_chunks)
    {
        total += chunk->getTotalInstanceCount();
    }
    return total;
}

int FoliageManager::getChunkCount() const
{
    return static_cast<int>(m_chunks.size());
}

nlohmann::json FoliageManager::serialize() const
{
    nlohmann::json j;
    nlohmann::json chunksArr = nlohmann::json::array();

    for (const auto& [key, chunk] : m_chunks)
    {
        if (!chunk->isEmpty())
        {
            chunksArr.push_back(chunk->serialize());
        }
    }

    j["chunks"] = std::move(chunksArr);

    // 3D_E-0632: the painted mask travels with the scene. Only written when
    // something actually painted, so a scene that never touched it gains no key.
    if (m_densityMap.isInitialized())
    {
        j["densityMap"] = m_densityMap.serialize();
    }

    // Only written when a type differs from the default (3D_E-1558).
    for (const auto& [typeId, wind] : m_typeWinds)
    {
        j["typeWinds"].push_back(
            {{"type", typeId}, {"amplitude", wind.amplitude}, {"frequency", wind.frequency}});
    }

    return j;
}

void FoliageManager::readTypeWinds(const nlohmann::json& list, SkippedEntries& skipped)
{
    if (!list.is_array())
    {
        skipped.add("the plant types' wind settings: not a list");
        return;
    }
    for (const auto& entry : list)
    {
        int typeId = -1;
        FoliageWind wind;
        if (!entry.is_object() || !entry.contains("type") || !entry.contains("amplitude")
            || !entry.contains("frequency") || !JsonNumber::toInt(entry["type"], typeId)
            || typeId < 0 || !JsonNumber::toFloat(entry["amplitude"], wind.amplitude)
            || !JsonNumber::toFloat(entry["frequency"], wind.frequency))
        {
            skipped.add("a plant type's wind settings: a value is missing or not a usable number");
            continue;
        }
        setTypeWind(static_cast<uint32_t>(typeId), wind);
    }
}

int FoliageManager::deserialize(const nlohmann::json& j)
{
    clear();
    SkippedEntries skipped;

    // BEFORE the chunks guard below, deliberately. That guard returns early
    // when "chunks" is absent, and a scene can carry a painted mask with no
    // foliage instances at all — restoring the mask after it would silently
    // drop exactly that case (3D_E-0632).
    if (j.contains("densityMap"))
    {
        m_densityMap.deserialize(j["densityMap"], skipped);
    }

    if (j.contains("typeWinds"))
    {
        readTypeWinds(j["typeWinds"], skipped);
    }

    if (!j.contains("chunks"))
    {
        return skipped.count();
    }
    if (!j["chunks"].is_array())
    {
        skipped.add("the foliage chunks: not a list");
        return skipped.count();
    }

    const auto& chunks = j["chunks"];
    for (size_t i = 0; i < chunks.size(); ++i)
    {
        const auto& chunkJson = chunks[i];
        int gx = 0;
        int gz = 0;
        if (!chunkJson.contains("gridX") || !chunkJson.contains("gridZ")
            || !JsonNumber::toInt(chunkJson["gridX"], gx)
            || !JsonNumber::toInt(chunkJson["gridZ"], gz))
        {
            skipped.add("foliage chunk " + std::to_string(i)
                        + ": gridX or gridZ is missing or not a usable number");
            continue;
        }
        if (m_chunks.count(packChunkKey(gx, gz)) != 0)
        {
            skipped.add("the repeats in foliage chunk (" + std::to_string(gx) + ", "
                        + std::to_string(gz)
                        + "), which is listed more than once; each different plant is kept");
        }
        getOrCreateChunk(gx, gz).addFrom(chunkJson, skipped);
    }

    Logger::info("Loaded environment: " + std::to_string(m_chunks.size()) + " chunks, "
                 + std::to_string(getTotalFoliageCount()) + " total instances, "
                 + std::to_string(skipped.count()) + " skipped");
    return skipped.count();
}

void FoliageManager::clear()
{
    m_chunks.clear();

    // The mask is scene state, so it clears with the scene (3D_E-0632).
    // Without this, loading a scene that never painted would inherit the
    // previous scene's mask and silently modulate its foliage.
    // DensityMap has no de-initialise, so assign a fresh one.
    m_densityMap = DensityMap{};
    m_typeWinds.clear();
}

uint64_t FoliageManager::packChunkKey(int gridX, int gridZ)
{
    // Pack two int32_t into a uint64_t
    uint32_t ux = static_cast<uint32_t>(gridX);
    uint32_t uz = static_cast<uint32_t>(gridZ);
    return (static_cast<uint64_t>(ux) << 32) | static_cast<uint64_t>(uz);
}

void FoliageManager::unpackChunkKey(uint64_t key, int& gridX, int& gridZ)
{
    gridX = static_cast<int>(static_cast<uint32_t>(key >> 32));
    gridZ = static_cast<int>(static_cast<uint32_t>(key & 0xFFFFFFFF));
}

FoliageChunk& FoliageManager::getOrCreateChunk(int gridX, int gridZ)
{
    uint64_t key = packChunkKey(gridX, gridZ);
    auto it = m_chunks.find(key);
    if (it != m_chunks.end())
    {
        return *it->second;
    }

    auto chunk = std::make_unique<FoliageChunk>(gridX, gridZ);
    auto& ref = *chunk;
    m_chunks[key] = std::move(chunk);
    return ref;
}

/*static*/ std::pair<int, int> FoliageManager::worldToGrid(const glm::vec3& pos)
{
    int gx = static_cast<int>(std::floor(pos.x / FoliageChunk::CHUNK_SIZE));
    int gz = static_cast<int>(std::floor(pos.z / FoliageChunk::CHUNK_SIZE));
    return {gx, gz};
}

} // namespace Vestige
