// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file room_estimate.cpp
/// @brief estimateRoom implementation.
#include "audio/room_estimate.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace Vestige
{

namespace
{

constexpr int kRayCount = 1024;
constexpr double kPi = 3.14159265358979323846;

// TODO: revisit via Formula Workbench — both multiples are hand-picked; fit
// them against rooms of known volume with openings of known size.
constexpr double kNextRoomDistance = 4.0;  ///< Times the median: farther is another room.
constexpr double kSkyDistance = 2.0;  ///< Times the median: where the open sky is put.

/// Where a ray met a wall.
struct WallHit
{
    float distance = 0.0f;
    float cosine = 0.0f;  ///< Of the angle between the ray and the wall's normal.
    float absorption = 0.0f;
};

/// Direction @a i of kRayCount spread evenly over a sphere (Fibonacci lattice).
glm::vec3 rayDirection(int i)
{
    constexpr double GOLDEN_ANGLE = 2.39996322972865332;
    const double y = 1.0 - (2.0 * i + 1.0) / kRayCount;
    const double ring = std::sqrt(1.0 - y * y);
    const double turn = GOLDEN_ANGLE * i;
    return glm::vec3(static_cast<float>(ring * std::cos(turn)), static_cast<float>(y),
                     static_cast<float>(ring * std::sin(turn)));
}

/// The nearest triangle along a ray, whichever way it is wound (Möller and
/// Trumbore 1997). False when there is none.
bool nearestWall(const std::vector<BakeTriangle>& tris, const glm::vec3& from,
                 const glm::vec3& direction, WallHit& hit)
{
    // Lets a ray along the seam of two triangles meet one of them.
    constexpr float EDGE = 1e-5f;
    const BakeTriangle* nearest = nullptr;
    float distance = 0.0f;
    for (const BakeTriangle& t : tris)
    {
        const glm::vec3 e1 = t.v1 - t.v0;
        const glm::vec3 e2 = t.v2 - t.v0;
        const glm::vec3 p = glm::cross(direction, e2);
        const float det = glm::dot(e1, p);
        if (std::abs(det) < 1e-9f)
        {
            continue;
        }
        const glm::vec3 s = from - t.v0;
        const float u = glm::dot(s, p) / det;
        const glm::vec3 q = glm::cross(s, e1);
        const float v = glm::dot(direction, q) / det;
        const float along = glm::dot(e2, q) / det;
        if (u < -EDGE || v < -EDGE || u + v > 1.0f + EDGE || along <= 1e-4f)
        {
            continue;
        }
        if (nearest == nullptr || along < distance)
        {
            nearest = &t;
            distance = along;
        }
    }
    if (nearest == nullptr)
    {
        return false;
    }
    const glm::vec3 normal =
        glm::normalize(glm::cross(nearest->v1 - nearest->v0, nearest->v2 - nearest->v0));
    hit.distance = distance;
    hit.cosine = std::abs(glm::dot(normal, direction));
    hit.absorption = surfaceMaterialAbsorption(nearest->material);
    return true;
}

} // namespace

RoomAcoustics estimateRoom(const std::vector<BakeTriangle>& tris, const glm::vec3& probePos)
{
    std::vector<WallHit> hits;
    hits.reserve(kRayCount);
    int toSky = 0;
    for (int i = 0; i < kRayCount; ++i)
    {
        WallHit hit;
        if (nearestWall(tris, probePos, rayDirection(i), hit))
        {
            hits.push_back(hit);
        }
        else
        {
            ++toSky;
        }
    }
    if (hits.empty())
    {
        return {};
    }

    std::vector<float> distances;
    distances.reserve(hits.size());
    for (const WallHit& hit : hits)
    {
        distances.push_back(hit.distance);
    }
    const auto middle = distances.begin() + static_cast<std::ptrdiff_t>(distances.size() / 2);
    std::nth_element(distances.begin(), middle, distances.end());
    const double median = *middle;

    // A ray's share of the volume goes with its distance cubed; its share of
    // the wall with the distance squared, more the flatter it meets the wall.
    const double skyArea = kSkyDistance * median * kSkyDistance * median;
    double cubes      = toSky * median * median * median;
    double wall       = toSky * skyArea;
    double absorption = toSky * skyArea;
    int counted = toSky;
    for (const WallHit& hit : hits)
    {
        const double d = hit.distance;
        if (d > kNextRoomDistance * median)
        {
            continue;
        }
        constexpr double FLATTEST = 0.02;  // keeps one grazing ray from outweighing the rest
        const double area = d * d / std::max(static_cast<double>(hit.cosine), FLATTEST);
        cubes += d * d * d;
        wall += area;
        absorption += area * static_cast<double>(hit.absorption);
        ++counted;
    }

    const double share = 4.0 * kPi / counted;
    RoomAcoustics room;
    room.volumeM3     = static_cast<float>(cubes * share / 3.0);
    room.surfaceM2    = static_cast<float>(wall * share);
    room.absorptionM2 = static_cast<float>(absorption * share);
    return room;
}

} // namespace Vestige
