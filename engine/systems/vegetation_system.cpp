// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file vegetation_system.cpp
/// @brief VegetationSystem implementation.
#include "systems/vegetation_system.h"
#include "core/engine.h"
#include "core/logger.h"

#include <algorithm>

namespace Vestige
{

bool VegetationSystem::initialize(Engine& engine)
{
    m_engine = &engine;
    const std::string& assetPath = engine.getAssetPath();

    if (!m_foliageRenderer.init(assetPath))
    {
        Logger::warning("[VegetationSystem] Foliage renderer initialization failed "
                        "— foliage will be unavailable");
    }
    m_foliageRenderer.typeWinds = &m_foliageManager.getTypeWinds();

    if (!m_grassRenderer.init(assetPath))
    {
        Logger::warning("[VegetationSystem] Grass renderer initialization failed "
                        "— GPU grass will be unavailable");
    }

    if (!m_treeRenderer.init(assetPath))
    {
        Logger::warning("[VegetationSystem] Tree renderer initialization failed "
                        "— trees will be unavailable");
    }

    Logger::info("[VegetationSystem] Initialized");
    return true;
}

void VegetationSystem::shutdown()
{
    m_treeRenderer.shutdown();
    m_grassRenderer.shutdown();
    m_foliageRenderer.shutdown();
    m_scatterPalette.clear();
    m_engine = nullptr;
    Logger::info("[VegetationSystem] Shut down");
}

void VegetationSystem::collectScatter(const glm::vec3& cameraPos, SceneRenderData& renderData)
{
    m_foliageManager.getAllChunks(m_scatterChunks);
    m_scatterChunks.erase(std::remove_if(m_scatterChunks.begin(), m_scatterChunks.end(),
                                         [](const FoliageChunk* chunk)
                                         { return chunk->getScatter().empty(); }),
                          m_scatterChunks.end());
    if (m_scatterChunks.empty() || m_engine == nullptr)
    {
        return;
    }
    if (!m_scatterPalette.isLoaded())
    {
        m_scatterPalette.loadBuiltInTypes(m_engine->getResourceManager(), m_engine->getAssetPath());
    }
    m_scatterPalette.appendRenderItems(m_scatterChunks, cameraPos, renderData.renderItems);
}

void VegetationSystem::update(float /*deltaTime*/)
{
    // Vegetation rendering is driven by the render loop in engine.cpp
}

} // namespace Vestige
