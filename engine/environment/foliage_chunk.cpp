// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file foliage_chunk.cpp
/// @brief FoliageChunk implementation — spatial cell for environment instances.
#include "environment/foliage_chunk.h"
#include "environment/skipped_entries.h"
#include "utils/json_number.h"

#include <algorithm>
#include <charconv>
#include <functional>
#include <limits>
#include <set>
#include <string>
#include <system_error>
#include <tuple>
#include <type_traits>
#include <utility>

namespace Vestige
{

namespace
{

/// Hashes a position so equal positions meet in one bucket (std::hash gives 0
/// and -0, which compare equal, the same value).
struct PositionHash
{
    size_t operator()(const glm::vec3& p) const
    {
        const std::hash<float> h;
        size_t seed = h(p.x);
        seed = seed * 31u + h(p.y);
        return seed * 31u + h(p.z);
    }
};

/// Removes one instance per listed position, in one pass over the instances.
/// Undo and redo pass back the positions they were given, so an exact match is
/// the right test: a tolerance would also take a neighbour that happens to sit
/// within it. Where several instances share a position, the latest go first: a
/// stamp appends, so they are the ones being undone.
/// Returns how many were removed.
template <typename Instance>
int removeAtPositions(std::vector<Instance>& instances, const std::vector<glm::vec3>& positions)
{
    std::unordered_map<glm::vec3, int, PositionHash> owed;
    owed.reserve(positions.size());
    for (const glm::vec3& position : positions)
    {
        ++owed[position];
    }

    // Back to front, moving the kept ones towards the end.
    size_t firstKept = instances.size();
    for (size_t i = instances.size(); i-- > 0;)
    {
        const auto it = owed.find(instances[i].position);
        if (it != owed.end() && it->second > 0)
        {
            --it->second;
            continue;
        }
        --firstKept;
        if (firstKept != i)
        {
            instances[firstKept] = instances[i];
        }
    }
    const int removed = static_cast<int>(firstKept);
    instances.erase(instances.begin(), instances.begin() + static_cast<std::ptrdiff_t>(firstKept));
    return removed;
}

// --- Reading a scene file ---
//
// The file may be damaged or hand-edited, so every value is type- and
// range-checked: a read that fails skips that one instance.

bool readVec3(const nlohmann::json& v, glm::vec3& out)
{
    return v.is_array() && v.size() >= 3
        && JsonNumber::toFloat(v[0], out.x)
        && JsonNumber::toFloat(v[1], out.y)
        && JsonNumber::toFloat(v[2], out.z);
}

/// Reads an optional number: true when the key is absent (`out` keeps its
/// default) or readable, false when it holds anything else.
template <typename T>
bool readOptional(const nlohmann::json& item, const char* key, T& out)
{
    const auto it = item.find(key);
    if (it == item.end())
    {
        return true;
    }
    if constexpr (std::is_same_v<T, float>)
    {
        return JsonNumber::toFloat(*it, out);
    }
    else
    {
        return JsonNumber::toInt(*it, out);
    }
}

bool readPosition(const nlohmann::json& item, glm::vec3& out)
{
    return item.is_object() && item.contains("pos") && readVec3(item["pos"], out);
}

bool readInstance(const nlohmann::json& item, FoliageInstance& inst)
{
    return readPosition(item, inst.position)
        && readOptional(item, "rot", inst.rotation)
        && readOptional(item, "scale", inst.scale)
        && (!item.contains("tint") || readVec3(item["tint"], inst.colorTint));
}

bool readInstance(const nlohmann::json& item, ScatterInstance& inst)
{
    if (!readPosition(item, inst.position)
        || !readOptional(item, "scale", inst.scale)
        || !readOptional(item, "meshIdx", inst.meshIndex))
    {
        return false;
    }
    if (item.contains("rot"))
    {
        const auto& rot = item["rot"];
        return rot.is_array() && rot.size() >= 4
            && JsonNumber::toFloat(rot[0], inst.rotation.w)
            && JsonNumber::toFloat(rot[1], inst.rotation.x)
            && JsonNumber::toFloat(rot[2], inst.rotation.y)
            && JsonNumber::toFloat(rot[3], inst.rotation.z);
    }
    return true;
}

bool readInstance(const nlohmann::json& item, TreeInstance& inst)
{
    return readPosition(item, inst.position)
        && readOptional(item, "rot", inst.rotation)
        && readOptional(item, "scale", inst.scale)
        && readOptional(item, "species", inst.speciesIndex);
}

auto valuesOf(const FoliageInstance& inst)
{
    return std::make_tuple(inst.position.x, inst.position.y, inst.position.z, inst.rotation,
                           inst.scale, inst.colorTint.x, inst.colorTint.y, inst.colorTint.z);
}

auto valuesOf(const ScatterInstance& inst)
{
    return std::make_tuple(inst.position.x, inst.position.y, inst.position.z, inst.rotation.w,
                           inst.rotation.x, inst.rotation.y, inst.rotation.z, inst.scale,
                           inst.meshIndex);
}

auto valuesOf(const TreeInstance& inst)
{
    return std::make_tuple(inst.position.x, inst.position.y, inst.position.z, inst.rotation,
                           inst.scale, inst.speciesIndex);
}

/// Removes each instance from `firstNew` on that equals one before it.
template <typename Instance>
void dropRepeats(std::vector<Instance>& instances, size_t firstNew)
{
    if (firstNew == 0 || firstNew == instances.size())
    {
        return;
    }
    const auto added = instances.begin() + static_cast<std::ptrdiff_t>(firstNew);
    std::set<decltype(valuesOf(instances.front()))> held;
    for (auto it = instances.begin(); it != added; ++it)
    {
        held.insert(valuesOf(*it));
    }
    instances.erase(std::remove_if(added, instances.end(), [&held](const Instance& inst)
    {
        return held.count(valuesOf(inst)) != 0;
    }), instances.end());
}

/// Appends every readable instance of `list` to `out`, but for one that equals
/// an instance `out` held before; each unreadable one is recorded in `skipped`
/// under `where` and its place in the list.
template <typename Instance>
void readInstances(const nlohmann::json& list, const std::string& where,
                   std::vector<Instance>& out, SkippedEntries& skipped)
{
    if (!list.is_array())
    {
        skipped.add(where + ": not a list");
        return;
    }
    const size_t held = out.size();
    out.reserve(held + list.size());
    for (size_t i = 0; i < list.size(); ++i)
    {
        Instance inst;
        if (readInstance(list[i], inst))
        {
            out.push_back(inst);
        }
        else
        {
            skipped.add(where + ", entry " + std::to_string(i)
                        + ": a value is missing or not a usable number");
        }
    }
    dropRepeats(out, held);
}

/// The foliage type a scene-file key names; false unless the whole key is a
/// number that fits.
bool readTypeId(const std::string& key, uint32_t& typeId)
{
    const char* end = key.data() + key.size();
    const auto [parsedTo, error] = std::from_chars(key.data(), end, typeId);
    return error == std::errc{} && parsedTo == end;
}

} // namespace

const std::vector<FoliageInstance> FoliageChunk::EMPTY_FOLIAGE;

FoliageChunk::FoliageChunk(int gridX, int gridZ)
    : m_gridX(gridX)
    , m_gridZ(gridZ)
    , m_minY(std::numeric_limits<float>::max())
    , m_maxY(std::numeric_limits<float>::lowest())
{
}

void FoliageChunk::extendYRange(float y)
{
    m_minY = std::min(m_minY, y);
    m_maxY = std::max(m_maxY, y);
}

void FoliageChunk::recomputeYRange()
{
    m_minY = std::numeric_limits<float>::max();
    m_maxY = std::numeric_limits<float>::lowest();
    for (const auto& [typeId, instances] : m_foliage)
    {
        (void)typeId;
        for (const auto& inst : instances) { extendYRange(inst.position.y); }
    }
    for (const auto& inst : m_scatter) { extendYRange(inst.position.y); }
    for (const auto& inst : m_trees)   { extendYRange(inst.position.y); }
}

// --- Foliage ---

void FoliageChunk::addFoliage(uint32_t typeId, const FoliageInstance& instance)
{
    m_foliage[typeId].push_back(instance);
    extendYRange(instance.position.y);
}

int FoliageChunk::removeFoliageInRadius(uint32_t typeId, const glm::vec3& center, float radius)
{
    auto it = m_foliage.find(typeId);
    if (it == m_foliage.end())
    {
        return 0;
    }

    auto& instances = it->second;
    int removed = 0;

    // Use erase-remove pattern with distance check
    auto newEnd = std::remove_if(instances.begin(), instances.end(),
        [&](const FoliageInstance& inst)
        {
            if (inBrush(inst.position, center, radius))
            {
                ++removed;
                return true;
            }
            return false;
        });

    instances.erase(newEnd, instances.end());

    // Clean up empty type entries
    if (instances.empty())
    {
        m_foliage.erase(it);
    }

    if (removed > 0)
    {
        recomputeYRange();
    }
    return removed;
}

const std::vector<FoliageInstance>& FoliageChunk::getFoliage(uint32_t typeId) const
{
    auto it = m_foliage.find(typeId);
    if (it != m_foliage.end())
    {
        return it->second;
    }
    return EMPTY_FOLIAGE;
}

int FoliageChunk::removeFoliageAt(uint32_t typeId, const std::vector<glm::vec3>& positions)
{
    auto it = m_foliage.find(typeId);
    if (it == m_foliage.end())
    {
        return 0;
    }
    const int removed = removeAtPositions(it->second, positions);
    if (it->second.empty())
    {
        m_foliage.erase(it);
    }
    if (removed > 0)
    {
        recomputeYRange();
    }
    return removed;
}

std::vector<uint32_t> FoliageChunk::getFoliageTypeIds() const
{
    std::vector<uint32_t> ids;
    ids.reserve(m_foliage.size());
    for (const auto& [typeId, instances] : m_foliage)
    {
        if (!instances.empty())
        {
            ids.push_back(typeId);
        }
    }
    return ids;
}

// --- Scatter ---

void FoliageChunk::addScatter(const ScatterInstance& instance)
{
    m_scatter.push_back(instance);
    extendYRange(instance.position.y);
}

int FoliageChunk::removeScatterInRadius(const glm::vec3& center, float radius)
{
    int removed = 0;

    auto newEnd = std::remove_if(m_scatter.begin(), m_scatter.end(),
        [&](const ScatterInstance& inst)
        {
            if (inBrush(inst.position, center, radius))
            {
                ++removed;
                return true;
            }
            return false;
        });

    m_scatter.erase(newEnd, m_scatter.end());
    if (removed > 0)
    {
        recomputeYRange();
    }
    return removed;
}

int FoliageChunk::removeScatterAt(const std::vector<glm::vec3>& positions)
{
    const int removed = removeAtPositions(m_scatter, positions);
    if (removed > 0)
    {
        recomputeYRange();
    }
    return removed;
}

const std::vector<ScatterInstance>& FoliageChunk::getScatter() const
{
    return m_scatter;
}

// --- Trees ---

void FoliageChunk::addTree(const TreeInstance& instance)
{
    m_trees.push_back(instance);
    extendYRange(instance.position.y);
}

int FoliageChunk::removeTreesInRadius(const glm::vec3& center, float radius)
{
    int removed = 0;

    auto newEnd = std::remove_if(m_trees.begin(), m_trees.end(),
        [&](const TreeInstance& inst)
        {
            if (inBrush(inst.position, center, radius))
            {
                ++removed;
                return true;
            }
            return false;
        });

    m_trees.erase(newEnd, m_trees.end());
    if (removed > 0)
    {
        recomputeYRange();
    }
    return removed;
}

int FoliageChunk::removeTreesAt(const std::vector<glm::vec3>& positions)
{
    const int removed = removeAtPositions(m_trees, positions);
    if (removed > 0)
    {
        recomputeYRange();
    }
    return removed;
}

const std::vector<TreeInstance>& FoliageChunk::getTrees() const
{
    return m_trees;
}

// --- Spatial ---

AABB FoliageChunk::getBounds() const
{
    const float worldX = static_cast<float>(m_gridX) * CHUNK_SIZE;
    const float worldZ = static_cast<float>(m_gridZ) * CHUNK_SIZE;

    // Phase 10.9 E4: Y range derived from the chunk's own instance
    // positions (which were placed against the terrain at scatter time)
    // rather than the previous magic [-100, 200] ceiling. The range is
    // cached and kept current by every add and remove (3D_E-1153), so
    // this is constant time. Empty chunks get a small ±1 m default so the
    // AABB is still valid; callers skip empty chunks anyway.
    constexpr float kEmptyHalfRange = 1.0f;       // empty-chunk fallback
    constexpr float kCeilingMargin  = 50.0f;      // top-of-tree headroom
    constexpr float kFloorMargin    = 1.0f;       // pivot-below-ground margin

    float minY = m_minY;
    float maxY = m_maxY;

    if (minY > maxY)
    {
        // No instances — emit a minimal valid AABB at y=0.
        minY = -kEmptyHalfRange;
        maxY =  kEmptyHalfRange;
    }
    else
    {
        minY -= kFloorMargin;
        maxY += kCeilingMargin;
    }

    return AABB{
        glm::vec3(worldX,             minY, worldZ),
        glm::vec3(worldX + CHUNK_SIZE, maxY, worldZ + CHUNK_SIZE)
    };
}

bool FoliageChunk::isEmpty() const
{
    if (!m_scatter.empty() || !m_trees.empty())
    {
        return false;
    }
    for (const auto& [typeId, instances] : m_foliage)
    {
        if (!instances.empty())
        {
            return false;
        }
    }
    return true;
}

int FoliageChunk::getTotalInstanceCount() const
{
    int count = static_cast<int>(m_scatter.size() + m_trees.size());
    for (const auto& [typeId, instances] : m_foliage)
    {
        count += static_cast<int>(instances.size());
    }
    return count;
}

// --- Serialization ---

nlohmann::json FoliageChunk::serialize() const
{
    nlohmann::json j;
    j["gridX"] = m_gridX;
    j["gridZ"] = m_gridZ;

    // Foliage
    nlohmann::json foliageJson = nlohmann::json::object();
    for (const auto& [typeId, instances] : m_foliage)
    {
        nlohmann::json arr = nlohmann::json::array();
        for (const auto& inst : instances)
        {
            arr.push_back({
                {"pos", {inst.position.x, inst.position.y, inst.position.z}},
                {"rot", inst.rotation},
                {"scale", inst.scale},
                {"tint", {inst.colorTint.x, inst.colorTint.y, inst.colorTint.z}}
            });
        }
        foliageJson[std::to_string(typeId)] = std::move(arr);
    }
    j["foliage"] = std::move(foliageJson);

    // Scatter
    nlohmann::json scatterArr = nlohmann::json::array();
    for (const auto& inst : m_scatter)
    {
        scatterArr.push_back({
            {"pos", {inst.position.x, inst.position.y, inst.position.z}},
            {"rot", {inst.rotation.w, inst.rotation.x, inst.rotation.y, inst.rotation.z}},
            {"scale", inst.scale},
            {"meshIdx", inst.meshIndex}
        });
    }
    j["scatter"] = std::move(scatterArr);

    // Trees
    nlohmann::json treeArr = nlohmann::json::array();
    for (const auto& inst : m_trees)
    {
        treeArr.push_back({
            {"pos", {inst.position.x, inst.position.y, inst.position.z}},
            {"rot", inst.rotation},
            {"scale", inst.scale},
            {"species", inst.speciesIndex}
        });
    }
    j["trees"] = std::move(treeArr);

    return j;
}

int FoliageChunk::deserialize(const nlohmann::json& j)
{
    m_foliage.clear();
    m_scatter.clear();
    m_trees.clear();

    SkippedEntries skipped;
    addFrom(j, skipped);
    return skipped.count();
}

void FoliageChunk::addFrom(const nlohmann::json& j, SkippedEntries& skipped)
{
    const std::string where = "foliage chunk (" + std::to_string(m_gridX) + ", "
                            + std::to_string(m_gridZ) + ")";

    if (j.contains("foliage"))
    {
        if (!j["foliage"].is_object())
        {
            skipped.add(where + ", foliage: not a table of types");
        }
        else
        {
            for (const auto& [key, list] : j["foliage"].items())
            {
                uint32_t typeId = 0;
                if (!readTypeId(key, typeId))
                {
                    skipped.add(where + ", foliage type '" + key + "': not a type number");
                    continue;
                }
                std::vector<FoliageInstance>& instances = m_foliage[typeId];
                readInstances(list, where + ", foliage type " + key, instances, skipped);
                if (instances.empty())
                {
                    m_foliage.erase(typeId);
                }
            }
        }
    }
    if (j.contains("scatter"))
    {
        readInstances(j["scatter"], where + ", scatter", m_scatter, skipped);
    }
    if (j.contains("trees"))
    {
        readInstances(j["trees"], where + ", trees", m_trees, skipped);
    }

    recomputeYRange();
}

} // namespace Vestige
