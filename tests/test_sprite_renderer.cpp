// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_sprite_renderer.cpp
/// @brief Unit tests for SpriteSystem's sort + batch logic (Phase 9F-1).
///
/// These tests drive the headless helpers (`sortDrawList`, `buildBatches`)
/// that the render path uses. GL-side tests are covered by the visual
/// smoke check in the workbench executable — here we validate the CPU
/// ordering, batching, and instance packing.
#include "renderer/sprite_atlas.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/sprite_component.h"
#include "scene/tilemap_component.h"
#include "sprite_test_helpers.h"
#include "systems/sprite_system.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <limits>
#include <memory>
#include <vector>

using namespace Vestige;

namespace
{

std::shared_ptr<SpriteAtlas> makeAtlas(const std::string& tag)
{
    const std::string content =
        std::string(R"JSON({
      "frames": [
        { "filename": "main", "frame": {"x":0,"y":0,"w":32,"h":32},
          "sourceSize": {"w":32,"h":32} }
      ],
      "meta": { "image": ")JSON") + tag + R"JSON(.png", "size": {"w":32,"h":32} }
    })JSON";
    const std::string path = ::Vestige::Testing::writeAtlasJsonScratch(
        "sprite_renderer", "atlas_" + tag + ".json", content);
    return SpriteAtlas::loadFromJson(path);
}

SpriteDrawEntry makeEntry(SpriteComponent& sc, uint32_t id,
                          int layer, int order, float y = 0.0f)
{
    sc.sortingLayer = layer;
    sc.orderInLayer = order;
    SpriteDrawEntry e;
    e.component = &sc;
    e.worldMatrix = glm::mat4(1.0f);
    e.worldMatrix[3].y = y;
    e.sortingLayer = layer;
    e.orderInLayer = order;
    e.yForSort = y;
    e.entityId = id;
    return e;
}

/// Gives an entity a sprite that shows.
SpriteComponent* addSprite(Entity& entity, const std::shared_ptr<SpriteAtlas>& atlas)
{
    auto* sprite = entity.addComponent<SpriteComponent>();
    sprite->atlas = atlas;
    sprite->frameName = "main";
    return sprite;
}

/// Gives an entity a map with one tile on each of @p layers layers.
TilemapComponent* addTiles(Entity& entity, const std::shared_ptr<SpriteAtlas>& atlas, int layers)
{
    auto* map = entity.addComponent<TilemapComponent>();
    map->atlas = atlas;
    map->tileDefs = {{}, {"main", false, 0}};
    for (int i = 0; i < layers; ++i)
    {
        map->layers[map->addLayer("layer", 1, 1)].set(0, 0, 1);
    }
    return map;
}

std::vector<SpriteDrawEntry> drawListOf(const Scene& scene)
{
    std::vector<SpriteDrawEntry> entries;
    SpriteSystem::collectVisible(scene, entries);
    SpriteSystem::sortDrawList(entries);
    return entries;
}

} // namespace

// 3D_E-1582: only the entity's own switches were read, not its parents'.
TEST(SpriteSystem, HidingAGroupHidesItsSpritesAndTiles)
{
    const auto atlas = makeAtlas("group");
    ASSERT_TRUE(atlas);
    Scene scene("s");
    Entity* group = scene.createEntity("Group");
    auto middle = std::make_unique<Entity>("Middle");
    auto child = std::make_unique<Entity>("Child");
    addSprite(*child, atlas);
    addTiles(*child, atlas, 1);
    middle->addChild(std::move(child));
    group->addChild(std::move(middle));

    EXPECT_EQ(drawListOf(scene).size(), 2u);
    group->setVisible(false);
    EXPECT_EQ(drawListOf(scene).size(), 0u) << "hidden";
    group->setVisible(true);
    group->setActive(false);
    EXPECT_EQ(drawListOf(scene).size(), 0u) << "switched off";
}

// 3D_E-1582: every tilemap was drawn before every sprite.
TEST(SpriteSystem, AForegroundTilemapCoversASprite)
{
    const auto atlas = makeAtlas("foreground");
    ASSERT_TRUE(atlas);
    Scene scene("s");
    // In the scene the front map comes first, so only its keys put it in front.
    Entity* front = scene.createEntity("Front");
    auto* frontMap = addTiles(*front, atlas, 1);
    frontMap->sortingLayer = 5;
    Entity* back = scene.createEntity("Back");
    auto* backMap = addTiles(*back, atlas, 1);
    backMap->orderInLayer = -1;
    Entity* hero = scene.createEntity("Hero");
    auto* sprite = addSprite(*hero, atlas);

    const auto entries = drawListOf(scene);
    ASSERT_EQ(entries.size(), 3u);
    EXPECT_EQ(entries[0].tilemap, backMap);
    EXPECT_EQ(entries[1].component, sprite);
    EXPECT_EQ(entries[2].tilemap, frontMap);

    const auto batches = SpriteSystem::buildBatches(entries);
    ASSERT_EQ(batches.size(), 1u) << "one atlas, one draw";
    ASSERT_EQ(batches[0].instances.size(), 3u);
    EXPECT_GT(batches[0].instances[2].depth, batches[0].instances[1].depth) << "nearer";

    frontMap->sortingLayer = 0;
    EXPECT_EQ(drawListOf(scene).back().component, sprite) << "equal keys: tiles are behind";
}

TEST(SpriteSystem, ATilemapsLayersDrawByTheirZOrder)
{
    const auto atlas = makeAtlas("zorder");
    ASSERT_TRUE(atlas);
    Scene scene("s");
    auto* map = addTiles(*scene.createEntity("Map"), atlas, 3);
    map->layers[0].zOrder = 2;
    map->layers[1].zOrder = -1;
    map->layers[2].zOrder = 2;

    const auto entries = drawListOf(scene);
    ASSERT_EQ(entries.size(), 3u);
    EXPECT_EQ(entries[0].tilemapLayer, 1u);
    EXPECT_EQ(entries[1].tilemapLayer, 0u);
    EXPECT_EQ(entries[2].tilemapLayer, 2u);
}

TEST(SpriteSystem, SortByLayerThenOrder)
{
    auto atlas = makeAtlas("a");
    ASSERT_TRUE(atlas);

    SpriteComponent c0; c0.atlas = atlas; c0.frameName = "main";
    SpriteComponent c1; c1.atlas = atlas; c1.frameName = "main";
    SpriteComponent c2; c2.atlas = atlas; c2.frameName = "main";

    std::vector<SpriteDrawEntry> entries = {
        makeEntry(c2, 1, /*layer*/ 5, /*order*/ 1),
        makeEntry(c0, 3, /*layer*/ 0, /*order*/ 2),
        makeEntry(c1, 2, /*layer*/ 5, /*order*/ 0),
    };

    SpriteSystem::sortDrawList(entries);
    // Against the order of the ids, which break ties.
    EXPECT_EQ(entries[0].entityId, 3u);  // layer 0
    EXPECT_EQ(entries[1].entityId, 2u);  // layer 5, order 0
    EXPECT_EQ(entries[2].entityId, 1u);  // layer 5, order 1
}

TEST(SpriteSystem, SortByYWhenOptedIn)
{
    auto atlas = makeAtlas("y");
    ASSERT_TRUE(atlas);

    SpriteComponent front;  front.atlas = atlas; front.frameName = "main"; front.sortByY = true;
    SpriteComponent back;   back.atlas  = atlas; back.frameName  = "main"; back.sortByY  = true;

    // Same layer + order; larger y draws first (appears further back).
    std::vector<SpriteDrawEntry> entries = {
        makeEntry(front, 1, 0, 0, /*y*/ -2.0f),  // closer to camera — draws last
        makeEntry(back,  2, 0, 0, /*y*/  3.0f),  // further away — draws first
    };
    SpriteSystem::sortDrawList(entries);
    EXPECT_EQ(entries[0].entityId, 2u);
    EXPECT_EQ(entries[1].entityId, 1u);
}

TEST(SpriteSystem, SortByYIgnoredWhenFlagOff)
{
    auto atlas = makeAtlas("y2");
    ASSERT_TRUE(atlas);

    // sortByY defaults to false on both.
    SpriteComponent a;  a.atlas = atlas;  a.frameName = "main";
    SpriteComponent b;  b.atlas = atlas;  b.frameName = "main";

    std::vector<SpriteDrawEntry> entries = {
        makeEntry(a, 10, 0, 0, /*y*/ -2.0f),
        makeEntry(b, 11, 0, 0, /*y*/ 3.0f),
    };
    SpriteSystem::sortDrawList(entries);
    // Fallback to entityId, 10 < 11; by y, 11 would be first.
    EXPECT_EQ(entries[0].entityId, 10u);
    EXPECT_EQ(entries[1].entityId, 11u);
}

TEST(SpriteSystem, SortsAMixOfHeightAndIdOneWay_1833)
{
    auto atlas = makeAtlas("mix");
    ASSERT_TRUE(atlas);

    // Were 2 ordered by its id against both others, it would be after 1 and
    // before 3, which by height is before 1.
    SpriteComponent low;   low.atlas = atlas;   low.sortByY = true;
    SpriteComponent plain; plain.atlas = atlas;
    SpriteComponent high;  high.atlas = atlas;  high.sortByY = true;
    SpriteComponent lost;  lost.atlas = atlas;  lost.sortByY = true;
    const float noNumber = std::numeric_limits<float>::quiet_NaN();
    const std::vector<SpriteDrawEntry> sprites = {
        makeEntry(low, 1, 0, 0, 0.0f), makeEntry(plain, 2, 0, 0, 1.0f),
        makeEntry(high, 3, 0, 0, 5.0f), makeEntry(lost, 4, 0, 0, noNumber)};

    std::vector<size_t> start = {0, 1, 2, 3};
    do
    {
        std::vector<SpriteDrawEntry> entries;
        for (const size_t i : start)
        {
            entries.push_back(sprites[i]);
        }
        SpriteSystem::sortDrawList(entries);
        std::vector<uint32_t> order;
        for (const SpriteDrawEntry& entry : entries)
        {
            order.push_back(entry.entityId);
        }
        EXPECT_EQ(order, (std::vector<uint32_t>{2u, 4u, 3u, 1u}))
            << "from " << start[0] << start[1] << start[2] << start[3];
    } while (std::next_permutation(start.begin(), start.end()));
}

TEST(SpriteSystem, BatchesByAtlasAndPass)
{
    auto atlasA = makeAtlas("ba");
    auto atlasB = makeAtlas("bb");
    ASSERT_TRUE(atlasA);
    ASSERT_TRUE(atlasB);

    SpriteComponent opaqueA;    opaqueA.atlas = atlasA;  opaqueA.frameName = "main";
    opaqueA.isTransparent = false;
    SpriteComponent transA;     transA.atlas  = atlasA;  transA.frameName  = "main";
    transA.isTransparent = true;
    SpriteComponent transB;     transB.atlas  = atlasB;  transB.frameName  = "main";
    transB.isTransparent = true;

    std::vector<SpriteDrawEntry> entries = {
        makeEntry(opaqueA, 1, 0, 0),
        makeEntry(transA,  2, 0, 1),
        makeEntry(transA,  3, 0, 2),
        makeEntry(transB,  4, 0, 3),
    };
    SpriteSystem::sortDrawList(entries);
    auto batches = SpriteSystem::buildBatches(entries);
    ASSERT_EQ(batches.size(), 3u);
    EXPECT_EQ(batches[0].pass, SpritePass::Opaque);
    EXPECT_EQ(batches[0].atlas, atlasA.get());
    EXPECT_EQ(batches[0].instances.size(), 1u);
    EXPECT_EQ(batches[1].pass, SpritePass::Transparent);
    EXPECT_EQ(batches[1].atlas, atlasA.get());
    EXPECT_EQ(batches[1].instances.size(), 2u);
    EXPECT_EQ(batches[2].pass, SpritePass::Transparent);
    EXPECT_EQ(batches[2].atlas, atlasB.get());
    EXPECT_EQ(batches[2].instances.size(), 1u);
}

// Slice 18 Ts3: renamed from `InstancePackingWritesUvAndTint` —
// the uv-rect pin lives canonically in `test_sprite_atlas.cpp` (atlas
// is the SUT that turns pixel rects into normalised UVs). Kept the
// tint check here because `SpriteSystem::buildBatches` is the SUT
// that propagates `SpriteComponent.tint` into the packed instance.
TEST(SpriteSystem, InstancePackingPropagatesTint)
{
    auto atlas = makeAtlas("pack");
    ASSERT_TRUE(atlas);

    SpriteComponent sc;
    sc.atlas = atlas;
    sc.frameName = "main";
    sc.tint = glm::vec4(0.5f, 0.25f, 0.75f, 1.0f);

    std::vector<SpriteDrawEntry> entries = { makeEntry(sc, 7, 0, 0) };
    auto batches = SpriteSystem::buildBatches(entries);
    ASSERT_EQ(batches.size(), 1u);
    ASSERT_EQ(batches[0].instances.size(), 1u);
    const auto& inst = batches[0].instances[0];

    EXPECT_FLOAT_EQ(inst.tint.x, 0.5f);
    EXPECT_FLOAT_EQ(inst.tint.y, 0.25f);
    EXPECT_FLOAT_EQ(inst.tint.z, 0.75f);
    EXPECT_FLOAT_EQ(inst.tint.w, 1.0f);
}

TEST(SpriteSystem, InstanceDepthMonotonic)
{
    auto atlas = makeAtlas("depth");
    ASSERT_TRUE(atlas);

    // Five sprites on distinct orderInLayer — after sort, depth should be
    // strictly non-decreasing.
    std::vector<SpriteComponent> comps(5);
    for (auto& c : comps) { c.atlas = atlas; c.frameName = "main"; }

    std::vector<SpriteDrawEntry> entries;
    for (int i = 0; i < 5; ++i)
    {
        entries.push_back(makeEntry(comps[static_cast<std::size_t>(i)],
                                    static_cast<uint32_t>(100 + i),
                                    /*layer*/ 0, /*order*/ i));
    }
    SpriteSystem::sortDrawList(entries);
    auto batches = SpriteSystem::buildBatches(entries);
    ASSERT_EQ(batches.size(), 1u);
    const auto& batch = batches[0];
    ASSERT_EQ(batch.instances.size(), 5u);
    for (std::size_t i = 1; i < batch.instances.size(); ++i)
    {
        EXPECT_GE(batch.instances[i].depth, batch.instances[i - 1].depth);
    }
    // All within the sprite depth band documented in the shader.
    EXPECT_GE(batch.instances.front().depth, 0.98f);
    EXPECT_LE(batch.instances.back().depth, 1.0f);
}

TEST(SpriteSystem, MissingFrameIsSkippedNotFailed)
{
    auto atlas = makeAtlas("missing");
    ASSERT_TRUE(atlas);

    SpriteComponent valid;   valid.atlas   = atlas; valid.frameName   = "main";
    SpriteComponent stale;   stale.atlas   = atlas; stale.frameName   = "renamed_in_asset";

    std::vector<SpriteDrawEntry> entries = {
        makeEntry(valid, 1, 0, 0),
        makeEntry(stale, 2, 0, 1),
    };
    auto batches = SpriteSystem::buildBatches(entries);
    ASSERT_EQ(batches.size(), 1u);
    // Stale frame dropped, valid one survives.
    EXPECT_EQ(batches[0].instances.size(), 1u);
}

TEST(SpriteSystem, ClonedComponentHasIndependentAnimation)
{
    auto atlas = makeAtlas("clone");
    ASSERT_TRUE(atlas);

    SpriteComponent original;
    original.atlas = atlas;
    original.frameName = "main";
    original.animation = std::make_shared<SpriteAnimation>();
    SpriteAnimationClip clip;
    clip.name = "idle";
    clip.frames = {{"main", 50.0f}, {"main", 50.0f}};
    original.animation->addClip(clip);
    original.animation->play("idle");

    auto cloned = original.clone();
    ASSERT_TRUE(cloned);
    auto* sc = static_cast<SpriteComponent*>(cloned.get());
    // The animation pointer is cloned, not shared — advancing one should
    // not advance the other.
    ASSERT_TRUE(sc->animation);
    EXPECT_NE(sc->animation.get(), original.animation.get());

    original.animation->tick(0.060f);
    EXPECT_EQ(original.animation->currentFrameIndex(), 1);
    EXPECT_EQ(sc->animation->currentFrameIndex(), 0);
}

// 3D_E-1784: the batches were made anew each frame, their instance lists too.
TEST(SpriteSystem, ABatchKeepsItsMemoryForTheNextFrame)
{
    const auto atlas = makeAtlas("memory");
    ASSERT_TRUE(atlas);
    SpriteComponent sprite;
    sprite.atlas = atlas;
    sprite.frameName = "main";
    std::vector<SpriteDrawEntry> entries;
    for (uint32_t id = 1; id <= 100; ++id)
    {
        entries.push_back(makeEntry(sprite, id, 0, 0));
    }
    std::vector<SpriteSystem::Batch> batches;
    SpriteSystem::buildBatches(entries, batches);
    entries.resize(1);
    SpriteSystem::buildBatches(entries, batches);
    ASSERT_EQ(batches.size(), 1u);
    EXPECT_EQ(batches[0].instances.size(), 1u) << "the frame before is still in it";
    EXPECT_GE(batches[0].instances.capacity(), 100u);
}

// ---------------------------------------------------------------------------
// Phase 10.9 Slice 13 Pe2 — out-parameter overload of buildBatches.
// Pins that the new render-side path produces the same result as the
// by-value form, that calling it twice with different inputs clears the
// previous frame's batches, and that the outer vector's capacity is
// preserved across calls.
// ---------------------------------------------------------------------------

TEST(SpriteSystem, BuildBatchesOutParamMatchesByValue_Pe2)
{
    auto atlasA = makeAtlas("A");
    auto atlasB = makeAtlas("B");
    ASSERT_TRUE(atlasA && atlasB);

    SpriteComponent a;
    a.atlas = atlasA;
    a.frameName = "main";
    a.isTransparent = true;

    SpriteComponent b;
    b.atlas = atlasB;
    b.frameName = "main";
    b.isTransparent = true;

    std::vector<SpriteDrawEntry> entries = {
        makeEntry(a, 1, 0, 0),
        makeEntry(b, 2, 0, 1),
    };
    SpriteSystem::sortDrawList(entries);

    const auto byValue = SpriteSystem::buildBatches(entries);
    std::vector<SpriteSystem::Batch> outParam;
    SpriteSystem::buildBatches(entries, outParam);

    ASSERT_EQ(byValue.size(), outParam.size());
    for (std::size_t i = 0; i < byValue.size(); ++i)
    {
        EXPECT_EQ(byValue[i].atlas,             outParam[i].atlas);
        EXPECT_EQ(byValue[i].pass,              outParam[i].pass);
        EXPECT_EQ(byValue[i].instances.size(),  outParam[i].instances.size());
    }
}

TEST(SpriteSystem, BuildBatchesOutParamClearsBeforeRefilling_Pe2)
{
    auto atlas = makeAtlas("solo");
    ASSERT_TRUE(atlas);

    SpriteComponent sc;
    sc.atlas = atlas;
    sc.frameName = "main";

    std::vector<SpriteDrawEntry> entriesA = { makeEntry(sc, 1, 0, 0) };
    std::vector<SpriteDrawEntry> entriesB; // empty — second pass has no sprites

    std::vector<SpriteSystem::Batch> out;
    SpriteSystem::buildBatches(entriesA, out);
    EXPECT_EQ(out.size(), 1u);

    // Second invocation with an empty input must zero the batch list. A
    // pre-Pe2 caller-side `auto batches = buildBatches(...)` would have
    // produced a fresh empty vector; the out-parameter form must mirror
    // that rather than appending to the prior frame's contents.
    SpriteSystem::buildBatches(entriesB, out);
    EXPECT_TRUE(out.empty());
}

TEST(SpriteSystem, BuildBatchesOutParamPreservesOuterCapacity_Pe2)
{
    auto atlas = makeAtlas("cap");
    ASSERT_TRUE(atlas);

    SpriteComponent t1; t1.atlas = atlas; t1.frameName = "main"; t1.isTransparent = false;
    SpriteComponent t2; t2.atlas = atlas; t2.frameName = "main"; t2.isTransparent = true;

    std::vector<SpriteDrawEntry> wide = {
        makeEntry(t1, 1, 0, 0),
        makeEntry(t2, 2, 0, 1),  // forces a second batch (pass changes)
    };
    SpriteSystem::sortDrawList(wide);

    std::vector<SpriteSystem::Batch> out;
    SpriteSystem::buildBatches(wide, out);
    const std::size_t fatCapacity = out.capacity();
    ASSERT_GE(out.size(), 2u);

    // Smaller subsequent frame (1 entry → 1 batch). Vector capacity should
    // not shrink — the headline contract of Pe2 is monotonic capacity
    // growth so per-frame allocations converge to zero.
    std::vector<SpriteDrawEntry> narrow = { makeEntry(t1, 3, 0, 0) };
    SpriteSystem::buildBatches(narrow, out);
    EXPECT_EQ(out.size(), 1u);
    EXPECT_GE(out.capacity(), fatCapacity);
}
