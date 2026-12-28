// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file tilemap_renderer.cpp
/// @brief TilemapRenderer helper — tilemap → SpriteInstance list.
#include "renderer/tilemap_renderer.h"
#include "renderer/sprite_atlas.h"
#include "scene/tilemap_component.h"

#include <cmath>

namespace Vestige
{

namespace
{

/// Where a cell is in a line of @a count cells after moving by @a shift cells
/// and wrapping round, from 0 to below count.
float wrapCell(int cell, float shift, int count)
{
    if (shift == 0.0f)
    {
        return static_cast<float>(cell);
    }
    const float size = static_cast<float>(count);
    const float moved = static_cast<float>(cell) + shift;
    const float wrapped = moved - std::floor(moved / size) * size;
    return wrapped < size ? wrapped : 0.0f;  // rounding can give size itself
}

} // namespace

const SpriteAtlas* buildTilemapInstances(
    const TilemapComponent& tilemap,
    std::size_t layerIndex,
    const glm::mat4& worldMatrix,
    float depth,
    std::vector<SpriteInstance>& outInstances)
{
    const SpriteAtlas* atlas = tilemap.atlas.get();
    if (!atlas)
    {
        return nullptr;
    }

    const float tileSize = tilemap.tileWorldSize;
    const glm::vec3 origin(worldMatrix[3]);
    const glm::vec4 tint(1.0f);
    const glm::vec2 shift = tilemap.scrollOffset / tileSize;  // in cells

    const TilemapLayer& layer = tilemap.layers[layerIndex];
    std::size_t addedBefore = outInstances.size();

    tilemap.forEachVisibleTile(layerIndex,
        [&](int col, int row, const std::string& frame)
        {
            const auto* f = atlas->find(frame);
            if (!f)
            {
                return true;  // skip unresolved tile name; keep iterating
            }

            // Each tile is a unit-size quad in world space. The sprite
            // shader centres on (0.5, 0.5), so the affine translates the
            // tile's centre to (origin + (col + 0.5) * tileSize, origin + (row + 0.5) * tileSize).
            const float cx = origin.x + (wrapCell(col, shift.x, layer.width) + 0.5f) * tileSize;
            const float cy = origin.y + (wrapCell(row, shift.y, layer.height) + 0.5f) * tileSize;

            SpriteInstance inst{};
            // Scale = tileSize in X and Y, no rotation, centre at (cx, cy).
            inst.transformRow0 = glm::vec4(tileSize, 0.0f, cx, 0.0f);
            inst.transformRow1 = glm::vec4(0.0f, tileSize, cy, 0.0f);
            inst.uvRect = f->uv;
            inst.tint = tint;
            inst.depth = depth;
            outInstances.push_back(inst);
            return true;
        });

    return addedBefore == outInstances.size() ? nullptr : atlas;
}

} // namespace Vestige
