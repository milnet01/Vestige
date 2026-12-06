// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file gi_bake_setup.cpp
/// @brief SH probe grid sizing for the editor bake.
#include "renderer/gi_bake_setup.h"

#include <algorithm>

namespace Vestige
{

bool sceneRenderBounds(const SceneRenderData& data, AABB& outBounds)
{
    bool any = false;
    auto add = [&](const AABB& b)
    {
        if (!any)
        {
            outBounds = b;
            any = true;
            return;
        }
        outBounds.min = glm::min(outBounds.min, b.min);
        outBounds.max = glm::max(outBounds.max, b.max);
    };
    for (const auto& item : data.renderItems)
    {
        add(item.worldBounds);
    }
    for (const auto& item : data.transparentItems)
    {
        add(item.worldBounds);
    }
    return any;
}

SHGridConfig makeSHGridConfigForBounds(const AABB& bounds)
{
    SHGridConfig config;
    config.worldMin = bounds.min - glm::vec3(kGiBakeProbeSpacing);
    config.worldMax = bounds.max + glm::vec3(kGiBakeProbeSpacing);
    const glm::vec3 size = config.worldMax - config.worldMin;
    auto probes = [](float extent)
    {
        const int n = static_cast<int>(extent / kGiBakeProbeSpacing);
        return std::clamp(n, 2, kGiBakeMaxProbesPerAxis);
    };
    config.resolution = glm::ivec3(probes(size.x), probes(size.y), probes(size.z));
    return config;
}

} // namespace Vestige
