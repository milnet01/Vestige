// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ground_query.cpp
/// @brief Ground lookups shared by the editor's placement tools.
#include "environment/ground_query.h"
#include "editor/tools/brush_tool.h"
#include "environment/terrain.h"

namespace Vestige
{

bool groundUnderRay(const Ray& ray, const Terrain* terrain, GroundHit& outHit)
{
    if (terrain != nullptr && terrain->raycast(ray, outHit.point))
    {
        outHit.normal = terrain->getNormal(outHit.point.x, outHit.point.z);
        return true;
    }
    outHit.normal = glm::vec3(0.0f, 1.0f, 0.0f);
    return BrushTool::rayGroundIntersect(ray, outHit.point);
}

float groundHeightAt(const Terrain* terrain, float worldX, float worldZ)
{
    return terrain != nullptr && terrain->contains(worldX, worldZ)
        ? terrain->getHeight(worldX, worldZ) : 0.0f;
}

glm::vec3 groundNormalAt(const Terrain* terrain, float worldX, float worldZ)
{
    return terrain != nullptr && terrain->contains(worldX, worldZ)
        ? terrain->getNormal(worldX, worldZ) : glm::vec3(0.0f, 1.0f, 0.0f);
}

} // namespace Vestige
