// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file sprite_system.cpp
/// @brief SpriteSystem implementation.
#include "systems/sprite_system.h"
#include "core/engine.h"
#include "core/logger.h"
#include "renderer/sprite_atlas.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"
#include "scene/sprite_component.h"
#include "scene/tilemap_component.h"
#include "renderer/tilemap_renderer.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>

namespace Vestige
{

namespace
{
/// @brief Remaps a normalised sort position (0..1) into the depth range
/// sprites occupy in the shared depth buffer. Depth is reversed (near plane
/// = 1, cleared to 0 at the far plane, nearer wins), so [0.99, 0.999] sits
/// almost at the near plane: sprites draw in front of the 3D scene.
constexpr float kSpriteDepthMin = 0.99f;
constexpr float kSpriteDepthMax = 0.999f;

/// @brief Builds the 2x3 affine rows used by the shader from a world
/// matrix + per-sprite pivot / flips / scale. The sprite mesh is a unit
/// quad at origin; this transform moves the quad to the entity pose and
/// stretches it to the frame's pixel size divided by pixelsPerUnit.
void composeAffine(const glm::mat4& world,
                   const SpriteComponent& sc,
                   const glm::vec2& sizeUnits,
                   SpriteInstance& out)
{
    // World rotation + scale are the upper-left 2x2 of the model matrix.
    // Multiply by sprite size so the unit quad stretches to world size.
    glm::mat2 basis = glm::mat2(world[0].x, world[0].y,
                                world[1].x, world[1].y);
    glm::vec2 sx = basis[0] * (sc.flipX ? -sizeUnits.x : sizeUnits.x);
    glm::vec2 sy = basis[1] * (sc.flipY ? -sizeUnits.y : sizeUnits.y);

    // Pivot shifts the centred unit quad so the entity's origin lands at
    // the artist's pivot. The vertex shader centres on (0.5, 0.5) already,
    // so the pivot offset is (pivot - 0.5) in local sprite space.
    glm::vec2 pivotOffset = (sc.pivot - glm::vec2(0.5f, 0.5f)) * sizeUnits;
    if (sc.flipX) { pivotOffset.x = -pivotOffset.x; }
    if (sc.flipY) { pivotOffset.y = -pivotOffset.y; }
    glm::vec2 pivotWorld = basis * pivotOffset;

    glm::vec2 translation = glm::vec2(world[3].x, world[3].y) - pivotWorld;

    out.transformRow0 = glm::vec4(sx.x, sy.x, translation.x, 0.0f);
    out.transformRow1 = glm::vec4(sx.y, sy.y, translation.y, 0.0f);
}

/// @brief Appends an entry for each layer of a tilemap, from the smallest zOrder
/// to the largest. @p entry holds what they take from the entity.
void addTilemapLayers(const TilemapComponent& tilemap, SpriteDrawEntry entry,
                      std::vector<SpriteDrawEntry>& out)
{
    entry.tilemap = &tilemap;
    entry.sortingLayer = tilemap.sortingLayer;
    entry.orderInLayer = tilemap.orderInLayer;
    const auto first = static_cast<std::ptrdiff_t>(out.size());
    for (std::size_t i = 0; i < tilemap.layers.size(); ++i)
    {
        entry.tilemapLayer = i;
        out.push_back(entry);
    }
    std::sort(out.begin() + first, out.end(),
              [&tilemap](const SpriteDrawEntry& a, const SpriteDrawEntry& b)
              {
                  const int za = tilemap.layers[a.tilemapLayer].zOrder;
                  const int zb = tilemap.layers[b.tilemapLayer].zOrder;
                  return za != zb ? za < zb : a.tilemapLayer < b.tilemapLayer;
              });
}

} // namespace

bool SpriteSystem::initialize(Engine& engine)
{
    m_engine = &engine;
    // The asset root, as UISystem and the renderer use (3D_E-0874; this was
    // "assets" under the working directory). Headless tests skip initialize().
    if (!m_renderer.initialize(engine.getAssetPath()))
    {
        Logger::warning("[SpriteSystem] Renderer init failed — running "
                        "headless (no sprite pass).");
    }
    Logger::info("[SpriteSystem] Initialized");
    return true;
}

void SpriteSystem::shutdown()
{
    m_renderer.shutdown();
}

void SpriteSystem::update(float /*deltaTime*/)
{
    // SpriteComponent::update drives animation per-entity, invoked during
    // Scene::update's traversal. No additional per-system work here.
}

void SpriteSystem::render(const glm::mat4& viewProj)
{
    if (!m_renderer.isInitialized() || !m_engine)
    {
        return;
    }
    Scene* scene = m_engine->getSceneManager().getActiveScene();
    if (!scene)
    {
        return;
    }

    // The lists are members, so their memory serves every frame.
    m_entriesScratch.clear();
    collectVisible(*scene, m_entriesScratch);
    sortDrawList(m_entriesScratch);
    buildBatches(m_entriesScratch, m_batchesScratch);
    if (m_batchesScratch.empty())
    {
        return;
    }

    m_renderer.begin(viewProj);
    for (const auto& batch : m_batchesScratch)
    {
        const auto* atlas = static_cast<const SpriteAtlas*>(batch.atlas);
        if (!atlas)
        {
            continue;
        }
        m_renderer.drawBatch(*atlas, batch.instances,
                             batch.pass == SpritePass::Transparent);
    }
    m_renderer.end();
}

std::size_t SpriteSystem::collectVisible(const Scene& scene,
                                         std::vector<SpriteDrawEntry>& out)
{
    const std::size_t before = out.size();
    scene.forEachEntity([&out](const Entity& e) {
        const auto* sc = e.getComponent<SpriteComponent>();
        const auto* tm = e.getComponent<TilemapComponent>();
        const bool hasSprite = sc && sc->isEnabled() && sc->atlas;
        const bool hasTiles = tm && tm->isEnabled() && tm->atlas;
        if ((!hasSprite && !hasTiles) || !e.isShownInScene())
        {
            return;
        }
        SpriteDrawEntry entry;
        entry.worldMatrix = e.getWorldMatrix();
        entry.yForSort = entry.worldMatrix[3].y;
        entry.entityId = e.getId();
        if (hasTiles)
        {
            addTilemapLayers(*tm, entry, out);
        }
        if (hasSprite)
        {
            entry.component = sc;
            entry.sortingLayer = sc->sortingLayer;
            entry.orderInLayer = sc->orderInLayer;
            out.push_back(entry);
        }
    });
    return out.size() - before;
}

void SpriteSystem::sortDrawList(std::vector<SpriteDrawEntry>& entries)
{
    std::stable_sort(entries.begin(), entries.end(),
        [](const SpriteDrawEntry& a, const SpriteDrawEntry& b)
        {
            if (a.sortingLayer != b.sortingLayer) return a.sortingLayer < b.sortingLayer;
            if (a.orderInLayer != b.orderInLayer) return a.orderInLayer < b.orderInLayer;

            if ((a.tilemap != nullptr) != (b.tilemap != nullptr))
            {
                return a.tilemap != nullptr;  // tiles behind sprites
            }
            if (a.tilemap)
            {
                return false;  // as collected: by map, then by its zOrder
            }

            // Sprites that do not sort by height lie behind those that do. Were
            // a mixed pair ordered by id, three sprites could compare in a circle.
            const bool aByY = a.component && a.component->sortByY;
            const bool bByY = b.component && b.component->sortByY;
            if (aByY != bByY)
            {
                return bByY;
            }
            if (aByY)
            {
                // Larger y = farther back = earlier. A height that is no number
                // compares with nothing, so it counts as the farthest.
                const auto heightOf = [](const SpriteDrawEntry& entry)
                {
                    return std::isnan(entry.yForSort) ? std::numeric_limits<float>::infinity()
                                                      : entry.yForSort;
                };
                if (heightOf(a) != heightOf(b))
                {
                    return heightOf(a) > heightOf(b);
                }
            }

            return a.entityId < b.entityId;
        });
}

void SpriteSystem::buildBatches(const std::vector<SpriteDrawEntry>& entries,
                                std::vector<Batch>& outBatches)
{
    // The batches of the frame before are filled again, so that their instance
    // lists keep their memory.
    std::size_t used = 0;

    // A new batch starts whenever (atlas, pass) changes. The entries are in draw
    // order, so this only groups runs.
    const auto batchFor = [&](const SpriteAtlas* atlas, SpritePass pass) -> Batch&
    {
        if (used > 0 && outBatches[used - 1].atlas == atlas && outBatches[used - 1].pass == pass)
        {
            return outBatches[used - 1];
        }
        if (used == outBatches.size())
        {
            outBatches.emplace_back();
        }
        Batch& batch = outBatches[used++];
        batch.atlas = atlas;
        batch.pass = pass;
        batch.instances.clear();
        return batch;
    };

    // Map draw position (index within entries) → depth value in
    // [kSpriteDepthMin, kSpriteDepthMax]. Earlier entries (at the back) get the
    // smaller depth and later (front) ones the larger: under the engine's
    // reverse-Z GEQUAL depth test a larger depth is nearer, so a later entry
    // draws over an earlier.
    const float denom = static_cast<float>(std::max<std::size_t>(entries.size(), 2) - 1);

    for (std::size_t i = 0; i < entries.size(); ++i)
    {
        const auto& e = entries[i];
        const float depth = kSpriteDepthMin
            + static_cast<float>(i) / denom * (kSpriteDepthMax - kSpriteDepthMin);
        if (e.tilemap)
        {
            Batch& batch = batchFor(e.tilemap->atlas.get(), SpritePass::Transparent);
            buildTilemapInstances(*e.tilemap, e.tilemapLayer, e.worldMatrix, depth,
                                  batch.instances);
            continue;
        }
        if (!e.component || !e.component->atlas)
        {
            continue;
        }
        const auto* atlas = e.component->atlas.get();
        Batch& batch = batchFor(atlas, e.component->isTransparent ? SpritePass::Transparent
                                                                 : SpritePass::Opaque);

        const auto* frame = atlas->find(e.component->frameName);
        if (!frame)
        {
            // Missing frame — skip but don't fail the batch; keeps the
            // render loop robust against stale frame names (e.g. during
            // asset hot-reload).
            continue;
        }

        const glm::vec2 sizeUnits = frame->sourceSize / e.component->pixelsPerUnit;
        SpriteInstance inst{};
        composeAffine(e.worldMatrix, *e.component, sizeUnits, inst);
        inst.uvRect = frame->uv;
        inst.tint   = e.component->tint;
        inst.depth  = depth;
        batch.instances.push_back(inst);
    }
    outBatches.resize(used);
}

std::vector<SpriteSystem::Batch> SpriteSystem::buildBatches(
    const std::vector<SpriteDrawEntry>& entries)
{
    // Backward-compatible by-value form for tests + any external caller.
    std::vector<Batch> batches;
    buildBatches(entries, batches);
    return batches;
}

} // namespace Vestige
