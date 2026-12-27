// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file texel_rect.h
/// @brief The part of a texel map an edit changed, so that an undo step keeps
///        only that part.
#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

namespace Vestige
{

/// @brief A rectangle of texels in a row-major map. Empty when it has no width.
struct TexelRect
{
    int x = 0;
    int z = 0;
    int width = 0;
    int depth = 0;

    bool isEmpty() const { return width <= 0 || depth <= 0; }
};

/// @brief The smallest rectangle holding every texel that differs between two
///        maps of the same size.
template <typename Texel>
TexelRect changedRect(const std::vector<Texel>& before, const std::vector<Texel>& after,
                      int mapWidth)
{
    if (mapWidth <= 0 || before.size() != after.size())
    {
        return {};
    }
    const int mapDepth = static_cast<int>(before.size() / static_cast<std::size_t>(mapWidth));
    int minX = mapWidth;
    int maxX = -1;
    int minZ = mapDepth;
    int maxZ = -1;
    std::size_t texel = 0;
    for (int z = 0; z < mapDepth; ++z)
    {
        for (int x = 0; x < mapWidth; ++x, ++texel)
        {
            if (before[texel] != after[texel])
            {
                minX = std::min(minX, x);
                maxX = std::max(maxX, x);
                minZ = std::min(minZ, z);
                maxZ = z;
            }
        }
    }
    return maxX < 0 ? TexelRect{} : TexelRect{minX, minZ, maxX - minX + 1, maxZ - minZ + 1};
}

/// @brief The texels of @p rect, row-major. It must lie inside the map.
template <typename Texel>
std::vector<Texel> copyRect(const std::vector<Texel>& map, int mapWidth, const TexelRect& rect)
{
    std::vector<Texel> texels;
    texels.reserve(static_cast<std::size_t>(rect.width) * static_cast<std::size_t>(rect.depth));
    for (int z = rect.z; z < rect.z + rect.depth; ++z)
    {
        const auto row = map.begin()
            + static_cast<std::ptrdiff_t>(z) * static_cast<std::ptrdiff_t>(mapWidth) + rect.x;
        texels.insert(texels.end(), row, row + rect.width);
    }
    return texels;
}

} // namespace Vestige
