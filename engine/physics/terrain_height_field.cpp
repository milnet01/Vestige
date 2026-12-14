// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file terrain_height_field.cpp
/// @brief Implementation of createTerrainHeightFieldShape (see terrain_height_field.h).

#include "physics/terrain_height_field.h"

#include "core/logger.h"
#include "physics/physics_world.h"

#include <Jolt/Physics/Collision/Shape/HeightFieldShape.h>

#include <algorithm>
#include <cmath>
#include <string>

namespace Vestige
{

JPH::ShapeRefC createTerrainHeightFieldShape(const TerrainHeightFieldDesc& desc)
{
    // Jolt needs at least two samples per side; its own sample-count rounding
    // pads anything that is not a multiple of the block size (257 → 258).
    const size_t expected = static_cast<size_t>(desc.sampleCount) *
                            static_cast<size_t>(desc.sampleCount);
    if (desc.sampleCount < 2 || desc.heights01.size() != expected)
    {
        Logger::warning("Terrain collider: malformed heightmap (" +
                        std::to_string(desc.heights01.size()) + " samples for side " +
                        std::to_string(desc.sampleCount) + ")");
        return nullptr;
    }

    // Heights, spacing and scale come from files. Jolt is not asked to cope
    // with a value that is not finite, or a spacing or scale that is not
    // positive.
    const auto finite = [](float v) { return std::isfinite(v); };
    const bool valid = std::all_of(desc.heights01.begin(), desc.heights01.end(), finite)
        && finite(desc.origin.x) && finite(desc.origin.z)
        && desc.spacingX > 0.0f && finite(desc.spacingX)
        && desc.spacingZ > 0.0f && finite(desc.spacingZ)
        && desc.heightScale > 0.0f && finite(desc.heightScale);
    if (!valid)
    {
        Logger::warning("Terrain collider: heights, spacing or height scale are not usable");
        return nullptr;
    }

    // Jolt's surface is offset + scale * (x, sample, z), so the normalised
    // samples go in unchanged and heightScale goes in the scale's Y.
    const JPH::HeightFieldShapeSettings settings(
        desc.heights01.data(),
        JPH::Vec3(desc.origin.x, 0.0f, desc.origin.z),
        JPH::Vec3(desc.spacingX, desc.heightScale, desc.spacingZ),
        static_cast<JPH::uint32>(desc.sampleCount));

    JPH::ShapeSettings::ShapeResult result = settings.Create();
    if (result.HasError())
    {
        Logger::warning("Terrain collider: Jolt refused the height field: " +
                        std::string(result.GetError().c_str()));  // JPH::String has its own allocator
        return nullptr;
    }
    return result.Get();
}

SurfaceMaterial dominantTerrainMaterial(const glm::dvec4& splatTotals)
{
    constexpr SurfaceMaterial kChannelMaterial[4] = {
        SurfaceMaterial::Grass, SurfaceMaterial::Stone, SurfaceMaterial::Dirt, SurfaceMaterial::Sand};
    // The heaviest channel wins; a tie goes to the earlier channel.
    SurfaceMaterial best = SurfaceMaterial::Default;
    double bestWeight = 0.0;
    for (int c = 0; c < 4; ++c)
    {
        if (splatTotals[c] > bestWeight)
        {
            bestWeight = splatTotals[c];
            best = kChannelMaterial[c];
        }
    }
    return best;
}

void TerrainSurfaceTag::tag(PhysicsWorld& world, JPH::BodyID body, std::uint64_t splatRevision,
                            const glm::dvec4& splatTotals)
{
    m_sync.markBuilt(splatRevision);
    world.setBodyTags(body, 0, dominantTerrainMaterial(splatTotals));
}

bool TerrainSurfaceTag::update(PhysicsWorld& world, JPH::BodyID body, std::uint64_t splatRevision,
                               const std::function<glm::dvec4()>& splatTotals)
{
    if (!m_sync.shouldRebuild(splatRevision))
    {
        return false;
    }
    tag(world, body, splatRevision, splatTotals());
    return true;
}

} // namespace Vestige
