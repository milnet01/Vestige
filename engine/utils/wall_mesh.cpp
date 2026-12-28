// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file wall_mesh.cpp
/// @brief A wall's mesh on sloping or uneven ground.
#include "utils/wall_mesh.h"

#include <cmath>
#include <memory>

namespace Vestige
{

ProceduralMeshData generateWallMesh(const MeshRecipe& wall)
{
    if (wall.rise == 0.0f && wall.footing == 0.0f)
    {
        return ProceduralMeshBuilder::generateWallWithOpenings(wall.width, wall.height,
                                                               wall.thickness, wall.openings);
    }

    // The builder's walls stand level on y = 0, so build one that is taller by
    // the footing, then lower it and lean every level line along the rise.
    // Openings keep their place above the ground line.
    std::vector<WallOpening> openings = wall.openings;
    for (WallOpening& opening : openings)
    {
        opening.yOffset += wall.footing;
    }
    ProceduralMeshData mesh = ProceduralMeshBuilder::generateWallWithOpenings(
        wall.width, wall.height + wall.footing, wall.thickness, openings);

    const float slope = wall.rise / wall.width;
    for (Vertex& vertex : mesh.vertices)
    {
        vertex.position.y += vertex.position.x * slope - wall.footing;
        if (std::abs(vertex.normal.y) > 0.5f)
        {
            vertex.normal = glm::normalize(glm::vec3(-slope, 1.0f, 0.0f)) * vertex.normal.y;
        }
    }
    calculateTangents(mesh.vertices, mesh.indices);
    return mesh;
}

Mesh buildWallMesh(const MeshRecipe& wall)
{
    const ProceduralMeshData data = generateWallMesh(wall);
    Mesh mesh;
    mesh.upload(data.vertices, data.indices);
    mesh.setRecipe(std::make_shared<const MeshRecipe>(wall));
    return mesh;
}

} // namespace Vestige
