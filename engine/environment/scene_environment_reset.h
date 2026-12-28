// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT
#pragma once

#include "core/event_bus.h"

#include <Jolt/Jolt.h>
#include <Jolt/Physics/Body/BodyID.h>

namespace Vestige
{

class FoliageManager;
class GrassRenderer;
class PhysicsWorld;
class Terrain;

/// @file scene_environment_reset.h
/// @brief Empties the renderer-owned world when the scene is replaced (3D_E-1067).
///
/// Terrain, foliage, trees and the grass field belong to the renderer, not to
/// the scene's entities. Without this, "Start empty", New from Template and a
/// scene open keep drawing the previous scene's meadow, and its ground stays
/// solid with nothing to see: a 2D player would stand on it over every pit.
///
/// Listens for `SceneUnloadedEvent`. A scene that carries its own terrain and
/// foliage restores them after the unload (the loader fills the scene once the
/// replacement is open), so loading is unaffected. An unload marked `restoring`
/// is skipped: leaving Play puts the same scene back, and its world stays
/// (3D_E-1367).
class SceneEnvironmentReset
{
public:
    /// @brief Subscribes to @p bus. Any pointer may be null; all it is given
    ///        must outlive this object.
    /// @param terrainBody The terrain's body in @p physics; made invalid when it
    ///        goes with the terrain.
    SceneEnvironmentReset(EventBus& bus, FoliageManager* foliage, Terrain* terrain,
                          GrassRenderer* grass, PhysicsWorld* physics, JPH::BodyID* terrainBody);
    ~SceneEnvironmentReset();

    SceneEnvironmentReset(const SceneEnvironmentReset&) = delete;
    SceneEnvironmentReset& operator=(const SceneEnvironmentReset&) = delete;

private:
    EventBus& m_bus;
    SubscriptionId m_subscription = 0;
};

}  // namespace Vestige
