// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file scatter_palette.cpp
/// @brief ScatterPalette implementation.
#include "environment/scatter_palette.h"

#include "core/logger.h"
#include "environment/foliage_chunk.h"
#include "renderer/material.h"
#include "resource/model.h"
#include "resource/resource_manager.h"
#include "utils/asset_path.h"

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <array>
#include <utility>

namespace Vestige
{

namespace
{

/// One suffix per distance level, nearest first. The simpler models are made by
/// tools/asset_prep/make_scatter_lods.py.
using LevelSuffixes = std::array<const char*, 4>;

/// The models of one type, nearest first: the files called @a stem plus each suffix.
std::vector<std::shared_ptr<Model>> loadLevels(ResourceManager& resources,
                                               const std::string& assetPath,
                                               const std::string& stem,
                                               const LevelSuffixes& suffixes)
{
    std::vector<std::shared_ptr<Model>> models;
    for (const char* suffix : suffixes)
    {
        const std::string path =
            AssetPath::resolve(assetPath, "models/nature/gameready/" + stem + suffix + ".gltf").string();
        auto model = resources.loadModel(path);
        if (!model)
        {
            Logger::warning("Scatter model missing: " + path);
            break;  // the ones found so far stand in for the rest
        }
        models.push_back(std::move(model));
    }
    return models;
}

} // namespace

ScatterPalette::ScatterPalette() = default;
ScatterPalette::~ScatterPalette() = default;

void ScatterPalette::loadBuiltInTypes(ResourceManager& resources, const std::string& assetPath)
{
    m_isLoaded = true;

    struct BuiltIn
    {
        const char* stem;
        LevelSuffixes suffixes;
        float size;  // meters at scale 1
    };
    static constexpr LevelSuffixes FULL = {"", "_lod1", "_lod2", "_lod3"};
    // Painted by the hundred and small on screen, so never the full model.
    static constexpr LevelSuffixes PEBBLE = {"_lod2", "_lod2", "_lod2", "_lod3"};
    // In the order of the panel's list: small rock, large rock, debris, pebbles.
    // TODO: revisit via Formula Workbench (sizes picked by eye).
    static constexpr BuiltIn BUILT_INS[] = {
        {"rocks/rock_moss_set_01_rock03", FULL, 0.4f},
        {"rocks/rock_moss_set_01_rock01", FULL, 1.6f},
        {"logs/dead_tree_trunk", FULL, 1.0f},
        {"rocks/rock_moss_set_01_pebble", PEBBLE, 0.12f},
    };
    uint32_t index = 0;
    for (const BuiltIn& builtIn : BUILT_INS)
    {
        const auto models = loadLevels(resources, assetPath, builtIn.stem, builtIn.suffixes);
        if (!models.empty())
        {
            setType(index, models, builtIn.size);
        }
        ++index;
    }
}

void ScatterPalette::setType(uint32_t meshIndex,
                             const std::vector<std::shared_ptr<Model>>& models, float size)
{
    if (meshIndex >= m_types.size())
    {
        m_types.resize(static_cast<size_t>(meshIndex) + 1);
    }
    Type& type = m_types[meshIndex];
    type = Type{};

    const glm::vec3 extent = models.front()->getBounds().getSize();
    const float longest = std::max({extent.x, extent.y, extent.z});
    if (longest <= 0.0f)
    {
        Logger::warning("Scatter model has no size: " + models.front()->getName());
        return;
    }
    const glm::mat4 toSize = glm::scale(glm::mat4(1.0f), glm::vec3(size / longest));
    for (const std::shared_ptr<Model>& model : models)
    {
        type.levels.push_back(makeLevel(model, toSize));
    }
    type.size = size;
}

ScatterPalette::Level ScatterPalette::makeLevel(std::shared_ptr<Model> model,
                                                const glm::mat4& toSize)
{
    Level level;
    for (const Model::PlacedPrimitive& placed : model->getPlacedPrimitives())
    {
        const ModelPrimitive& primitive = model->m_primitives[static_cast<size_t>(placed.index)];
        const Material* material = nullptr;
        if (primitive.materialIndex >= 0
            && primitive.materialIndex < static_cast<int>(model->m_materials.size()))
        {
            material = model->m_materials[static_cast<size_t>(primitive.materialIndex)].get();
        }
        if (material == nullptr)
        {
            if (!m_plainMaterial)
            {
                m_plainMaterial = std::make_unique<Material>();
            }
            material = m_plainMaterial.get();
        }
        level.parts.push_back({primitive.mesh.get(), material, toSize * placed.transform,
                               primitive.bounds});
    }
    level.model = std::move(model);
    return level;
}

void ScatterPalette::clear()
{
    m_types.clear();
    m_plainMaterial.reset();
    m_isLoaded = false;
}

void ScatterPalette::appendRenderItems(const std::vector<const FoliageChunk*>& chunks,
                                       const glm::vec3& cameraPos,
                                       std::vector<SceneRenderData::RenderItem>& out) const
{
    if (m_types.empty())
    {
        return;
    }
    for (const FoliageChunk* chunk : chunks)
    {
        for (const ScatterInstance& object : chunk->getScatter())
        {
            const bool isKnown = object.meshIndex < m_types.size()
                              && !m_types[object.meshIndex].levels.empty();
            const Type& type = m_types[isKnown ? object.meshIndex : 0];

            const float size = type.size * object.scale;
            const float distance = glm::distance(cameraPos, object.position) / size;  // in sizes
            if (type.levels.empty() || !(distance < DRAW_DISTANCE_IN_SIZES))
            {
                continue;
            }
            size_t level = 0;
            while (level + 1 < type.levels.size() && distance >= LEVEL_STARTS_IN_SIZES[level])
            {
                ++level;
            }
            const float fade = glm::clamp((DRAW_DISTANCE_IN_SIZES - distance)
                                              / (DRAW_DISTANCE_IN_SIZES * FADE_SHARE),
                                          0.0f, 1.0f);

            const glm::mat4 world = glm::translate(glm::mat4(1.0f), object.position)
                                  * glm::mat4_cast(object.rotation)
                                  * glm::scale(glm::mat4(1.0f), glm::vec3(object.scale * fade));
            for (const Part& part : type.levels[level].parts)
            {
                SceneRenderData::RenderItem item{};
                item.mesh = part.mesh;
                item.material = part.material;
                item.worldMatrix = world * part.transform;
                item.worldBounds = part.bounds.transformed(item.worldMatrix);
                item.castsShadow = distance < SHADOW_DISTANCE_IN_SIZES;
                item.notInReflections = size < SMALLEST_IN_REFLECTIONS;
                out.push_back(item);
            }
        }
    }
}

} // namespace Vestige
