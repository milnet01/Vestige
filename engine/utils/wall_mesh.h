// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file wall_mesh.h
/// @brief Builds a wall that stands on sloping or uneven ground (3D_E-1798).
#pragma once

#include "renderer/mesh.h"
#include "utils/mesh_recipe.h"
#include "utils/procedural_mesh.h"

namespace Vestige
{

/// @brief The geometry of a WALL recipe: ProceduralMeshBuilder's wall, with
///        its foot taken down by the footing and its height rising along +X.
ProceduralMeshData generateWallMesh(const MeshRecipe& wall);

/// @brief Uploads generateWallMesh(), stamped with the recipe. Requires a GL
///        context.
Mesh buildWallMesh(const MeshRecipe& wall);

} // namespace Vestige
