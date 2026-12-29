// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file demo_street.h
/// @brief The market street demo: people who walk among stalls and step round
///        each other (3D_E-1843).
#pragma once

#include "navigation/nav_mesh_config.h"

namespace Vestige
{

class DemoFlythrough;
class ResourceManager;
class Scene;

/// @brief Builds a street along X with houses, stalls, a gate and a sun, and puts
///        @a peopleCount figures in it. While the scene plays they go from stall
///        to stall, half of them through the gate, once the scene's navmesh has
///        been baked with streetNavMeshConfig().
void buildStreetDemo(Scene& scene, ResourceManager& resources, int peopleCount);

/// @brief How to bake the street's navmesh: for people as wide as these, and fine
///        enough that the gate keeps its width.
NavMeshBuildConfig streetNavMeshConfig();

/// @brief The camera path down the street: about 25 seconds, with most of the
///        people in view all the way, so that runs with a different number of
///        them can be compared.
void addStreetFlythrough(DemoFlythrough& flythrough);

} // namespace Vestige
