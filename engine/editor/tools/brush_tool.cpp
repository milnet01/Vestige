// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file brush_tool.cpp
/// @brief BrushTool implementation — mouse ray intersection, stamp logic, undo.
#include "editor/tools/brush_tool.h"
#include "editor/commands/paint_foliage_command.h"
#include "editor/commands/paint_scatter_command.h"
#include "editor/commands/place_tree_command.h"
#include "editor/commands/composite_command.h"
#include "editor/commands/density_paint_command.h"
#include "editor/command_history.h"
#include "environment/ground_query.h"
#include "renderer/camera.h"

#include <cmath>
#include <random>

namespace Vestige
{

static std::mt19937& getRng()
{
    static std::mt19937 rng(std::random_device{}());
    return rng;
}

static float randomFloat(float minVal, float maxVal)
{
    std::uniform_real_distribution<float> dist(minVal, maxVal);
    return dist(getRng());
}

void BrushTool::setEnabled(bool enabled, FoliageManager& manager, CommandHistory& history)
{
    if (!enabled && m_painting)
    {
        endStroke(manager, history);
    }
    m_enabled = enabled;
}

bool BrushTool::processInput(const Ray& mouseRay, bool mouseDown, float deltaTime,
                              FoliageManager& manager, CommandHistory& history,
                              const Terrain* terrain)
{
    (void)deltaTime;

    if (!m_enabled)
    {
        return false;
    }

    GroundHit ground;
    m_hasHit = groundUnderRay(mouseRay, terrain, ground);
    if (!m_hasHit)
    {
        if (m_painting)
        {
            endStroke(manager, history);
        }
        return false;
    }
    m_currentHitPoint = ground.point;
    m_currentHitNormal = ground.normal;

    if (mouseDown)
    {
        if (!m_painting)
        {
            beginStroke();
            // Stamp immediately at the starting position
            stampAt(m_currentHitPoint, manager, terrain);
            m_lastStampPos = m_currentHitPoint;
        }
        else
        {
            // Check stamp spacing
            float minDist = radius * stampSpacing;
            float dist = glm::distance(m_currentHitPoint, m_lastStampPos);
            if (dist >= minDist)
            {
                stampAt(m_currentHitPoint, manager, terrain);
                m_lastStampPos = m_currentHitPoint;
            }
        }
        return true;
    }
    else
    {
        if (m_painting)
        {
            endStroke(manager, history);
        }
        return false;
    }
}

bool BrushTool::getHitPoint(glm::vec3& outPoint, glm::vec3& outNormal) const
{
    if (!m_hasHit || !m_enabled)
    {
        return false;
    }
    outPoint = m_currentHitPoint;
    outNormal = m_currentHitNormal;
    return true;
}

bool BrushTool::rayGroundIntersect(const Ray& ray, glm::vec3& outPoint)
{
    // Intersect with y=0 plane
    if (std::abs(ray.direction.y) < 1e-6f)
    {
        return false;  // Ray is parallel to ground
    }

    float t = -ray.origin.y / ray.direction.y;
    if (t < 0.0f)
    {
        return false;  // Ground is behind camera
    }

    outPoint = ray.origin + ray.direction * t;
    return true;
}

Ray BrushTool::createRay(const Camera& camera, float screenX, float screenY,
                          float aspectRatio)
{
    // Convert screen coords (0..1) to NDC (-1..1)
    float ndcX = screenX * 2.0f - 1.0f;
    float ndcY = 1.0f - screenY * 2.0f;  // Flip Y

    glm::mat4 proj = camera.getProjectionMatrix(aspectRatio);
    glm::mat4 view = camera.getViewMatrix();
    glm::mat4 invVP = glm::inverse(proj * view);

    glm::vec4 nearPoint = invVP * glm::vec4(ndcX, ndcY, -1.0f, 1.0f);
    glm::vec4 farPoint = invVP * glm::vec4(ndcX, ndcY, 1.0f, 1.0f);

    nearPoint /= nearPoint.w;
    farPoint /= farPoint.w;

    Ray ray;
    ray.origin = glm::vec3(nearPoint);
    ray.direction = glm::normalize(glm::vec3(farPoint - nearPoint));
    return ray;
}

glm::vec3 BrushTool::pointAtDepth(const Camera& camera, float screenX, float screenY,
                                  float aspectRatio, float depth)
{
    const glm::mat4 viewProj = camera.getProjectionMatrix(aspectRatio) * camera.getViewMatrix();
    const glm::vec4 point = glm::inverse(viewProj)
        * glm::vec4(screenX * 2.0f - 1.0f, 1.0f - screenY * 2.0f, depth, 1.0f);
    return glm::vec3(point) / point.w;
}

void BrushTool::beginStroke()
{
    m_painting = true;
    // The panel can change `mode` while a stroke is open; the stroke keeps
    // the mode it started with, so its undo entry matches what it painted.
    m_strokeMode = mode;
    m_strokeAdded.clear();
    m_strokeRemoved.clear();
    m_scatterAdded.clear();
    m_scatterRemoved.clear();
    m_treesAdded.clear();
    m_treesRemoved.clear();
    m_densityBefore.clear();
    if (mode == Mode::DENSITY && densityMap)
    {
        m_densityBefore = densityMap->snapshot();
    }
}

void BrushTool::endStroke(FoliageManager& manager, CommandHistory& history)
{
    m_painting = false;

    // A density stroke changes the map, not the instance lists.
    if (!m_densityBefore.empty() && densityMap)
    {
        std::vector<float> after = densityMap->snapshot();
        if (after != m_densityBefore)
        {
            history.execute(std::make_unique<DensityPaintCommand>(
                *densityMap, m_densityBefore, after));
        }
        m_densityBefore.clear();
        return;
    }

    // Phase 10.9 Slice 12 Ed8: collect every sub-command produced by the
    // stroke and push as a single CompositeCommand so one Ctrl+Z reverts
    // the whole stroke. Pre-Ed8 the eraser mode pushed up to three
    // separate commands (foliage / scatter / trees), forcing the user
    // to press undo three times to fully revert one drag — and the
    // history-panel listing showed three separate steps for what was
    // logically one user action.
    std::vector<std::unique_ptr<EditorCommand>> subCommands;

    if (m_strokeMode == Mode::ERASER)
    {
        if (!m_strokeRemoved.empty())
        {
            subCommands.push_back(std::make_unique<PaintFoliageCommand>(
                manager, std::vector<FoliageInstanceRef>{}, std::move(m_strokeRemoved)));
        }
        if (!m_scatterRemoved.empty())
        {
            subCommands.push_back(std::make_unique<PaintScatterCommand>(
                manager, std::vector<ScatterInstanceRef>{},
                convertScatterRefs(m_scatterRemoved)));
        }
        if (!m_treesRemoved.empty())
        {
            subCommands.push_back(std::make_unique<PlaceTreeCommand>(
                manager, std::vector<TreeInstanceRef>{},
                convertTreeRefs(m_treesRemoved)));
        }
    }
    // A stroke adds what its mode paints; a biome stroke adds all three kinds.
    if (!m_strokeAdded.empty())
    {
        subCommands.push_back(std::make_unique<PaintFoliageCommand>(
            manager, std::move(m_strokeAdded), std::vector<FoliageInstanceRef>{}));
    }
    if (!m_scatterAdded.empty())
    {
        subCommands.push_back(std::make_unique<PaintScatterCommand>(
            manager, convertScatterRefs(m_scatterAdded),
            std::vector<ScatterInstanceRef>{}));
    }
    if (!m_treesAdded.empty())
    {
        subCommands.push_back(std::make_unique<PlaceTreeCommand>(
            manager, convertTreeRefs(m_treesAdded),
            std::vector<TreeInstanceRef>{}));
    }

    // Single sub-command path: skip the wrapper to keep the history
    // listing unchanged (one stroke → one entry, no nesting overhead).
    // Multi sub-command path: wrap in CompositeCommand so the whole
    // stroke is one undo step. Empty strokes (e.g. eraser over nothing)
    // produce no entry at all.
    if (subCommands.size() == 1)
    {
        history.execute(std::move(subCommands.front()));
    }
    else if (subCommands.size() > 1)
    {
        const char* desc = (m_strokeMode == Mode::ERASER) ? "Erase brush stroke"
                                                          : "Brush stroke";
        history.execute(std::make_unique<CompositeCommand>(
            desc, std::move(subCommands)));
    }

    m_strokeAdded.clear();
    m_strokeRemoved.clear();
    m_scatterAdded.clear();
    m_scatterRemoved.clear();
    m_treesAdded.clear();
    m_treesRemoved.clear();
}

void BrushTool::stampAt(const glm::vec3& position, FoliageManager& manager,
                        const Terrain* terrain)
{
    if (m_strokeMode == Mode::ERASER)
    {
        auto removedFoliage = manager.eraseAllFoliage(position, radius);
        m_strokeRemoved.insert(m_strokeRemoved.end(), removedFoliage.begin(), removedFoliage.end());

        auto removedScatter = manager.eraseScatter(position, radius);
        m_scatterRemoved.insert(m_scatterRemoved.end(), removedScatter.begin(), removedScatter.end());

        auto removedTrees = manager.eraseTrees(position, radius);
        m_treesRemoved.insert(m_treesRemoved.end(), removedTrees.begin(), removedTrees.end());
    }
    else if (m_strokeMode == Mode::FOLIAGE)
    {
        stampFoliage(selectedTypeId, density, position, manager, terrain);
    }
    else if (m_strokeMode == Mode::SCATTER)
    {
        stampScatter(selectedTypeId, density, position, manager, terrain);
    }
    else if (m_strokeMode == Mode::TREE)
    {
        // One tree per stamp, where the cursor is.
        stampTree(selectedSpeciesId, position, manager);
    }
    else if (m_strokeMode == Mode::BIOME)
    {
        for (const FoliageLayer& layer : biome.foliageLayers)
        {
            stampFoliage(layer.typeId, layer.density, position, manager, terrain);
        }
        for (const ScatterLayer& layer : biome.scatterLayers)
        {
            stampScatter(layer.typeId, layer.density, position, manager, terrain);
        }
        for (const TreeLayer& layer : biome.treeLayers)
        {
            stampTreeLayer(layer, position, manager, terrain);
        }
    }
    else if (m_strokeMode == Mode::DENSITY && densityMap)
    {
        densityMap->paint(position, radius, densityPaintValue,
                          densityPaintStrength, falloff);
    }
}

void BrushTool::stampFoliage(uint32_t typeId, float layerDensity, const glm::vec3& position,
                             FoliageManager& manager, const Terrain* terrain)
{
    const auto added = manager.paintFoliage(typeId, position, radius, layerDensity, falloff,
                                            foliageConfig, densityMap, terrain);
    m_strokeAdded.insert(m_strokeAdded.end(), added.begin(), added.end());
}

void BrushTool::stampScatter(uint32_t typeId, float layerDensity, const glm::vec3& position,
                             FoliageManager& manager, const Terrain* terrain)
{
    const auto added = manager.paintScatter(scatterConfig, typeId, position, radius, layerDensity,
                                            falloff, densityMap, terrain);
    m_scatterAdded.insert(m_scatterAdded.end(), added.begin(), added.end());
}

void BrushTool::stampTree(uint32_t speciesId, const glm::vec3& position, FoliageManager& manager)
{
    TreeInstance tree;
    tree.position = position;
    tree.rotation = randomFloat(0.0f, glm::two_pi<float>());
    tree.scale = randomFloat(treeConfig.minScale, treeConfig.maxScale);
    tree.speciesIndex = speciesId;

    const auto placed = manager.placeTree(tree, treeConfig.minSpacing);
    m_treesAdded.insert(m_treesAdded.end(), placed.begin(), placed.end());
}

void BrushTool::stampTreeLayer(const TreeLayer& layer, const glm::vec3& position,
                               FoliageManager& manager, const Terrain* terrain)
{
    // Trees are sparse, so a stamp often covers only part of one: the left-over
    // part is the chance of one more tree.
    const float expected = layer.density * glm::pi<float>() * radius * radius;
    const int count = static_cast<int>(expected + randomFloat(0.0f, 1.0f));
    for (int i = 0; i < count; ++i)
    {
        const float angle = randomFloat(0.0f, glm::two_pi<float>());
        const float distance = radius * std::sqrt(randomFloat(0.0f, 1.0f));
        glm::vec3 spot = position + distance * glm::vec3(std::cos(angle), 0.0f, std::sin(angle));
        if (densityMap != nullptr && randomFloat(0.0f, 1.0f) >= densityMap->sample(spot.x, spot.z))
        {
            continue;
        }
        spot.y = groundHeightAt(terrain, spot.x, spot.z);
        stampTree(layer.speciesId, spot, manager);
    }
}

std::vector<ScatterInstanceRef> BrushTool::convertScatterRefs(
    const std::vector<std::pair<uint64_t, ScatterInstance>>& refs)
{
    std::vector<ScatterInstanceRef> result;
    result.reserve(refs.size());
    for (const auto& [key, inst] : refs)
    {
        result.push_back({key, inst});
    }
    return result;
}

std::vector<TreeInstanceRef> BrushTool::convertTreeRefs(
    const std::vector<std::pair<uint64_t, TreeInstance>>& refs)
{
    std::vector<TreeInstanceRef> result;
    result.reserve(refs.size());
    for (const auto& [key, inst] : refs)
    {
        result.push_back({key, inst});
    }
    return result;
}

} // namespace Vestige
