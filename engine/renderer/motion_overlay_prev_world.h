// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file motion_overlay_prev_world.h
/// @brief Prev-frame world-matrix cache update for the motion-vector overlay.
///
/// `Renderer::buildInstanceBatches` reads each entity's prev-frame world
/// matrix from `m_prevWorldMatrices` keyed by `entityId` (the per-object
/// overlay pass that once did this no longer exists). Before R10 the cache was cleared + populated only inside
/// the `if (isTaa)` end-of-frame block, so non-TAA modes (MSAA / SMAA /
/// None) carried stale entries from a prior TAA session forever — the
/// motion overlay then read those stale matrices on a subsequent TAA
/// toggle-back, blending current geometry against a possibly-different
/// mesh's old transform (entityIds get reused).
///
/// `updateMotionOverlayPrevWorld` lifts the bracket pattern into a
/// template free function so the clear-vs-populate contract is unit-
/// testable without a GL context (production passes `RenderItem`
/// vectors; tests pass mock item types with the same `entityId` /
/// `worldMatrix` fields).
///
/// In TAA mode entries are updated in place and only entities that left
/// the frame are erased, so a steady scene allocates nothing per frame
/// (3D_E-1207); clearing and refilling freed and allocated a node per
/// entity every frame.
#pragma once

#include <glm/glm.hpp>

#include <cstdint>
#include <unordered_map>

namespace Vestige
{

/// @brief One entity's world matrix from the previous frame.
struct PrevWorldEntry
{
    glm::mat4 world{1.0f};
    /// Set while the current frame's items are applied; entries left
    /// unset belong to entities that are gone and are erased.
    bool seen = false;
};

/// @brief The renderer's prev-frame matrix cache, keyed by entity id.
using PrevWorldCache = std::unordered_map<uint32_t, PrevWorldEntry>;

/// @brief Refresh the prev-world-matrix cache at end-of-frame.
///
/// @tparam Cache `PrevWorldCache`, or the same map with another
///         allocator (tests count allocations through one).
/// @tparam ItemRange Any iterable whose elements have `uint32_t entityId`
///         and `glm::mat4 worldMatrix` fields. In production this is
///         `std::vector<SceneRenderData::RenderItem>`; tests pass any
///         duck-typed container.
///
/// @param cache The renderer's prev-frame matrix cache.
/// @param isTaa Whether TAA is the active anti-aliasing mode this
///        frame. The cache is read by `Renderer::buildInstanceBatches`
///        (there is no separate overlay pass any more). Population
///        runs only in TAA mode; non-TAA modes need only the clear.
/// @param renderItems Current-frame opaque scene items.
/// @param transparentItems Current-frame transparent scene items.
///
/// Contract:
/// - Afterwards the cache holds exactly this frame's entities: no entry
///   survives from an earlier frame (the R10 fix — closes the
///   cross-mode-switch staleness window).
/// - Population runs only when `isTaa` is true; otherwise the cache is
///   cleared.
/// - Items with `entityId == 0` are skipped (sentinel for "no entity").
template <typename Cache, typename ItemRange>
void updateMotionOverlayPrevWorld(
    Cache& cache,
    bool isTaa,
    const ItemRange& renderItems,
    const ItemRange& transparentItems)
{
    if (!isTaa)
    {
        cache.clear();
        return;
    }

    auto apply = [&cache](const ItemRange& items)
    {
        for (const auto& item : items)
        {
            if (item.entityId != 0)
            {
                PrevWorldEntry& entry = cache[item.entityId];
                entry.world = item.worldMatrix;
                entry.seen = true;
            }
        }
    };
    apply(renderItems);
    apply(transparentItems);

    for (auto it = cache.begin(); it != cache.end();)
    {
        if (!it->second.seen)
        {
            it = cache.erase(it);
        }
        else
        {
            it->second.seen = false;
            ++it;
        }
    }
}

} // namespace Vestige
