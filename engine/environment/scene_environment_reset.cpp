// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

#include "environment/scene_environment_reset.h"

#include "core/system_events.h"
#include "environment/foliage_manager.h"
#include "environment/terrain.h"
#include "physics/physics_world.h"
#include "renderer/grass_renderer.h"

namespace Vestige
{

SceneEnvironmentReset::SceneEnvironmentReset(EventBus& bus, FoliageManager* foliage,
                                             Terrain* terrain, GrassRenderer* grass,
                                             PhysicsWorld* physics, JPH::BodyID* terrainBody)
    : m_bus(bus)
{
    m_subscription = m_bus.subscribe<SceneUnloadedEvent>(
        [foliage, terrain, grass, physics, terrainBody](const SceneUnloadedEvent& event)
        {
            // Leaving Play puts the same scene back; its world stays (3D_E-1367).
            if (event.restoring)
            {
                return;
            }
            if (foliage)
            {
                foliage->clear();  // chunks: foliage, scatter and trees
            }
            if (terrain && terrain->isInitialized())
            {
                terrain->shutdown();
            }
            if (physics && terrainBody)
            {
                physics->destroyBody(*terrainBody);  // ignores an invalid id
                *terrainBody = JPH::BodyID();
            }
            if (grass)
            {
                grass->clearField();
            }
        });
}

SceneEnvironmentReset::~SceneEnvironmentReset()
{
    m_bus.unsubscribe(m_subscription);
}

}  // namespace Vestige
