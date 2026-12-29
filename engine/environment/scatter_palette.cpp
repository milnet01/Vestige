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
#include <utility>

namespace Vestige
{

ScatterPalette::ScatterPalette() = default;
ScatterPalette::~ScatterPalette() = default;

void ScatterPalette::loadBuiltInTypes(ResourceManager& resources, const std::string& assetPath)
{
    m_isLoaded = true;

    struct BuiltIn
    {
        const char* file;
        float size;  // meters at scale 1
    };
    // In the order of the panel's list: small rock, large rock, debris, pebbles.
    // TODO: revisit via Formula Workbench (sizes picked by eye).
    static constexpr BuiltIn BUILT_INS[] = {
        {"gameready/rocks/rock_moss_set_01_rock03.gltf", 0.4f},
        {"gameready/rocks/rock_moss_set_01_rock01.gltf", 1.6f},
        {"gameready/logs/dead_tree_trunk.gltf", 1.0f},
        {"rock_smallA.glb", 0.12f},  // painted by the hundred, so a simple shape
    };
    uint32_t index = 0;
    for (const BuiltIn& builtIn : BUILT_INS)
    {
        const std::string path =
            AssetPath::resolve(assetPath, std::string("models/nature/") + builtIn.file).string();
        if (auto model = resources.loadModel(path))
        {
            setType(index, std::move(model), builtIn.size);
        }
        else
        {
            Logger::warning("Scatter model missing: " + path);
        }
        ++index;
    }
}

void ScatterPalette::setType(uint32_t meshIndex, std::shared_ptr<Model> model, float size)
{
    if (meshIndex >= m_types.size())
    {
        m_types.resize(static_cast<size_t>(meshIndex) + 1);
    }
    Type& type = m_types[meshIndex];
    type = Type{};

    const glm::vec3 extent = model->getBounds().getSize();
    const float longest = std::max({extent.x, extent.y, extent.z});
    if (longest <= 0.0f)
    {
        Logger::warning("Scatter model has no size: " + model->getName());
        return;
    }
    const glm::mat4 toSize = glm::scale(glm::mat4(1.0f), glm::vec3(size / longest));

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
        type.parts.push_back({primitive.mesh.get(), material, toSize * placed.transform,
                              primitive.bounds});
    }
    type.model = std::move(model);
    type.size = size;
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
                              && !m_types[object.meshIndex].parts.empty();
            const Type& type = m_types[isKnown ? object.meshIndex : 0];

            const float drawDistance = type.size * object.scale * DRAW_DISTANCE_IN_SIZES;
            const glm::vec3 toCamera = cameraPos - object.position;
            if (glm::dot(toCamera, toCamera) > drawDistance * drawDistance)
            {
                continue;
            }

            const glm::mat4 world = glm::translate(glm::mat4(1.0f), object.position)
                                  * glm::mat4_cast(object.rotation)
                                  * glm::scale(glm::mat4(1.0f), glm::vec3(object.scale));
            for (const Part& part : type.parts)
            {
                SceneRenderData::RenderItem item{};
                item.mesh = part.mesh;
                item.material = part.material;
                item.worldMatrix = world * part.transform;
                item.worldBounds = part.bounds.transformed(item.worldMatrix);
                out.push_back(item);
            }
        }
    }
}

} // namespace Vestige
