// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file navigation_system.cpp
/// @brief NavigationSystem implementation.
#include "systems/navigation_system.h"
#include "core/engine.h"
#include "core/logger.h"
#include "core/system_events.h"

#include <optional>
#include <utility>

namespace Vestige
{

bool NavigationSystem::initialize(Engine& engine)
{
    m_engine = &engine;
    // onSceneUnload() cannot tell leaving Play, which puts the same scene back,
    // from a scene that goes away.
    m_sceneUnloadedSub = engine.getEventBus().subscribe<SceneUnloadedEvent>(
        [this](const SceneUnloadedEvent& event)
        {
            if (event.restoring)
            {
                return;
            }
            if (event.scene == m_bakeScene)
            {
                m_bakeJob.cancel();
            }
            if (event.scene == m_navMeshScene)
            {
                clearNavMesh();
            }
        });
    Logger::info("[NavigationSystem] Initialized");
    return true;
}

void NavigationSystem::shutdown()
{
    m_bakeJob.cancel();
    if (m_engine)
    {
        m_engine->getEventBus().unsubscribe(m_sceneUnloadedSub);
    }
    m_query.shutdown();
    m_builder.clear();
    m_engine = nullptr;
    Logger::info("[NavigationSystem] Shut down");
}

void NavigationSystem::update(float /*deltaTime*/)
{
    if (std::optional<NavMeshBuildResult> result = m_bakeJob.takeResult())
    {
        m_bakeFailed = !install(std::move(*result), m_bakeScene);
    }
}

void NavigationSystem::drawDebug()
{
    // Future: render navmesh wireframe via DebugDraw
}

bool NavigationSystem::startBakeNavMesh(Scene& scene, const NavMeshBuildConfig& config)
{
    if (!m_engine || m_bakeJob.isActive())
    {
        return false;
    }
    NavMeshGeometry geometry = collectNavMeshGeometry(scene);
    m_bakeFailed = geometry.instances.empty();
    if (m_bakeFailed)
    {
        Logger::warning("[NavigationSystem] Nothing to bake: the scene has no meshes");
        return false;
    }
    m_bakeScene = &scene;
    return m_bakeJob.start(std::move(geometry), config, m_engine->getJobSystem());
}

bool NavigationSystem::bakeNavMesh(Scene& scene, const NavMeshBuildConfig& config)
{
    m_bakeJob.cancel();
    return install(buildNavMesh(collectNavMeshGeometry(scene), config), &scene);
}

bool NavigationSystem::install(NavMeshBuildResult result, const Scene* scene)
{
    if (!m_builder.install(std::move(result)))
    {
        return false;
    }
    m_navMeshScene = scene;

    // Initialize query with the new navmesh
    if (!m_query.initialize(m_builder.getNavMesh()))
    {
        Logger::error("[NavigationSystem] Failed to initialize query after bake");
        return false;
    }

    // Publish event
    if (m_engine)
    {
        NavMeshBakedEvent event(m_builder.getPolyCount(),
                                 m_builder.getLastBuildTimeMs());
        m_engine->getEventBus().publish(event);
    }

    return true;
}

void NavigationSystem::clearNavMesh()
{
    m_query.shutdown();
    m_builder.clear();
    m_navMeshScene = nullptr;
}

std::vector<glm::vec3> NavigationSystem::findPath(const glm::vec3& start,
                                                    const glm::vec3& end)
{
    return m_query.findPath(start, end);
}

glm::vec3 NavigationSystem::findNearestPoint(const glm::vec3& point)
{
    return m_query.findNearestPoint(point);
}

} // namespace Vestige
