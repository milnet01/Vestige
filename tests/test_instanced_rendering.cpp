// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_instanced_rendering.cpp
/// @brief Unit tests for instanced rendering batch-building logic.
#include "gl_test_fixture.h"

#include "renderer/indirect_buffer.h"
#include "renderer/instance_buffer.h"
#include "renderer/tree_renderer.h"

#include <gtest/gtest.h>

#include <array>
#include <glm/glm.hpp>

#include "renderer/renderer.h"
#include "scene/scene.h"

using namespace Vestige;

// Helper: create a RenderItem with dummy pointer values (never dereferenced during batching)
static SceneRenderData::RenderItem makeItem(uintptr_t meshId, uintptr_t matId,
                                             const glm::mat4& matrix = glm::mat4(1.0f))
{
    SceneRenderData::RenderItem item;
    item.mesh = reinterpret_cast<const Mesh*>(meshId);
    item.material = reinterpret_cast<const Material*>(matId);
    item.worldMatrix = matrix;
    item.worldBounds = {};
    return item;
}

// =============================================================================
// Batch building tests
// =============================================================================

TEST(InstanceBatchTest, EmptyItemsProducesNoBatches)
{
    std::vector<SceneRenderData::RenderItem> items;
    auto batches = Renderer::buildInstanceBatchesStatic(items);
    EXPECT_TRUE(batches.empty());
}

TEST(InstanceBatchTest, SingleItemProducesSingleBatch)
{
    std::vector<SceneRenderData::RenderItem> items = {makeItem(1, 1)};
    auto batches = Renderer::buildInstanceBatchesStatic(items);
    ASSERT_EQ(batches.size(), 1u);
    EXPECT_EQ(batches[0].modelMatrices.size(), 1u);
}

// 3D_E-1001: a batch is drawn with one front face, so a mirrored instance
// (negative determinant) never shares a batch with an unmirrored one.
TEST(InstanceBatchTest, MirroredInstancesBatchApartFromUnmirrored)
{
    const glm::mat4 mirrorX = glm::scale(glm::mat4(1.0f), glm::vec3(-1.0f, 1.0f, 1.0f));
    const glm::mat4 mirrorAll = glm::scale(glm::mat4(1.0f), glm::vec3(-2.0f));
    const glm::mat4 twoFlips = glm::scale(glm::mat4(1.0f), glm::vec3(-1.0f, -1.0f, 1.0f));

    std::vector<SceneRenderData::RenderItem> items = {
        makeItem(1, 1), makeItem(1, 1, mirrorX), makeItem(1, 1, mirrorAll),
        makeItem(1, 1, twoFlips)};
    auto batches = Renderer::buildInstanceBatchesStatic(items);

    ASSERT_EQ(batches.size(), 2u);
    EXPECT_FALSE(batches[0].mirrored);
    EXPECT_EQ(batches[0].modelMatrices.size(), 2u) << "two flips are a rotation, not a mirror";
    EXPECT_TRUE(batches[1].mirrored);
    EXPECT_EQ(batches[1].modelMatrices.size(), 2u);
}

TEST(InstanceBatchTest, SameMeshMaterialGroupsTogether)
{
    glm::mat4 m1 = glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    glm::mat4 m2 = glm::translate(glm::mat4(1.0f), glm::vec3(2.0f, 0.0f, 0.0f));
    glm::mat4 m3 = glm::translate(glm::mat4(1.0f), glm::vec3(3.0f, 0.0f, 0.0f));

    std::vector<SceneRenderData::RenderItem> items = {
        makeItem(1, 1, m1),
        makeItem(1, 1, m2),
        makeItem(1, 1, m3),
    };

    auto batches = Renderer::buildInstanceBatchesStatic(items);
    ASSERT_EQ(batches.size(), 1u);
    EXPECT_EQ(batches[0].modelMatrices.size(), 3u);
}

TEST(InstanceBatchTest, DifferentMeshesSeparateBatches)
{
    std::vector<SceneRenderData::RenderItem> items = {
        makeItem(1, 1),
        makeItem(2, 1),  // Different mesh, same material
    };

    auto batches = Renderer::buildInstanceBatchesStatic(items);
    EXPECT_EQ(batches.size(), 2u);
}

TEST(InstanceBatchTest, DifferentMaterialsSeparateBatches)
{
    std::vector<SceneRenderData::RenderItem> items = {
        makeItem(1, 1),
        makeItem(1, 2),  // Same mesh, different material
    };

    auto batches = Renderer::buildInstanceBatchesStatic(items);
    EXPECT_EQ(batches.size(), 2u);
}

TEST(InstanceBatchTest, BatchPreservesAllMatrices)
{
    glm::mat4 m1 = glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 0.0f, 0.0f));
    glm::mat4 m2 = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 2.0f, 0.0f));

    std::vector<SceneRenderData::RenderItem> items = {
        makeItem(1, 1, m1),
        makeItem(1, 1, m2),
    };

    auto batches = Renderer::buildInstanceBatchesStatic(items);
    ASSERT_EQ(batches.size(), 1u);
    ASSERT_EQ(batches[0].modelMatrices.size(), 2u);

    // Verify matrices are preserved (column 3 = translation)
    EXPECT_FLOAT_EQ(batches[0].modelMatrices[0][3][0], 1.0f);
    EXPECT_FLOAT_EQ(batches[0].modelMatrices[1][3][1], 2.0f);
}

TEST(InstanceBatchTest, MixedItemsProduceCorrectBatchCount)
{
    // 3 unique (mesh, material) pairs
    std::vector<SceneRenderData::RenderItem> items = {
        makeItem(1, 1),
        makeItem(2, 2),
        makeItem(1, 1),  // Groups with first
        makeItem(3, 3),
        makeItem(2, 2),  // Groups with second
        makeItem(1, 1),  // Groups with first
    };

    auto batches = Renderer::buildInstanceBatchesStatic(items);
    EXPECT_EQ(batches.size(), 3u);

    // Find batch for mesh=1, mat=1
    size_t totalInstances = 0;
    for (const auto& batch : batches)
    {
        totalInstances += batch.modelMatrices.size();
    }
    EXPECT_EQ(totalInstances, 6u);
}

// =============================================================================
// Threshold tests
// =============================================================================

// These two tests pin the batch size against MIN_INSTANCE_BATCH_SIZE — the
// constant the draw loop consults to choose the instanced vs non-instanced
// path (renderer.cpp: `count >= MIN_INSTANCE_BATCH_SIZE`). The path itself
// needs a GL context: test_renderer_frame_inputs.cpp draws a scene through it.
// Here the sizes are compared with the live constant: if either the
// batch size or the threshold value drifts, these fail. (Asserting against a
// bare literal `2` would silently pass if the constant changed.)
TEST(InstanceBatchTest, SingleInstanceBelowThreshold)
{
    std::vector<SceneRenderData::RenderItem> items = {makeItem(1, 1)};
    auto batches = Renderer::buildInstanceBatchesStatic(items);
    ASSERT_EQ(batches.size(), 1u);
    const int count = static_cast<int>(batches[0].modelMatrices.size());
    EXPECT_LT(count, Renderer::MIN_INSTANCE_BATCH_SIZE);
}

TEST(InstanceBatchTest, TwoInstancesMeetsThreshold)
{
    std::vector<SceneRenderData::RenderItem> items = {
        makeItem(1, 1),
        makeItem(1, 1),
    };
    auto batches = Renderer::buildInstanceBatchesStatic(items);
    ASSERT_EQ(batches.size(), 1u);
    const int count = static_cast<int>(batches[0].modelMatrices.size());
    EXPECT_GE(count, Renderer::MIN_INSTANCE_BATCH_SIZE);
}

// =============================================================================
// Hash correctness
// =============================================================================

TEST(InstanceBatchTest, SamePointersProduceSameBatch)
{
    // Same mesh+material should always end up in one batch
    std::vector<SceneRenderData::RenderItem> items;
    for (int i = 0; i < 100; i++)
    {
        items.push_back(makeItem(42, 99));
    }

    auto batches = Renderer::buildInstanceBatchesStatic(items);
    ASSERT_EQ(batches.size(), 1u);
    EXPECT_EQ(batches[0].modelMatrices.size(), 100u);
}

TEST(InstanceBatchTest, ManyUniquePairsAllSeparate)
{
    std::vector<SceneRenderData::RenderItem> items;
    for (uintptr_t i = 1; i <= 50; i++)
    {
        items.push_back(makeItem(i, i));
    }

    auto batches = Renderer::buildInstanceBatchesStatic(items);
    EXPECT_EQ(batches.size(), 50u);
}

// =============================================================================
// Slice R2 — skinned/morphed items must never coalesce into an instanced batch
// (the instanced path forces u_hasBones=false ⇒ bind pose). §9.3 routing fix.
// =============================================================================

TEST(InstanceBatchTest, SkinnedMeshNeverInstanceBatched_R2)
{
    // Two items with the SAME mesh+material pointer, both skinned (non-null
    // boneMatrices). Under R1 they would group into one instanced batch and render at
    // bind pose; R2 must keep them as two single-instance batches.
    static const std::vector<glm::mat4> palette(4, glm::mat4(1.0f));

    auto a = makeItem(1, 1);
    auto b = makeItem(1, 1, glm::translate(glm::mat4(1.0f), glm::vec3(2, 0, 0)));
    a.boneMatrices = &palette;
    b.boneMatrices = &palette;

    std::vector<SceneRenderData::RenderItem> items = {a, b};
    auto batches = Renderer::buildInstanceBatchesStatic(items);

    ASSERT_EQ(batches.size(), 2u) << "shared-mesh skinned items must not merge";
    for (const auto& batch : batches)
    {
        // Each is a single-instance batch → below the instancing threshold → routed
        // through the per-item skinning draw with u_hasBones=true.
        EXPECT_EQ(batch.modelMatrices.size(), 1u);
        EXPECT_LT(static_cast<int>(batch.modelMatrices.size()),
                  Renderer::MIN_INSTANCE_BATCH_SIZE);
        ASSERT_EQ(batch.boneMatrixPtrs.size(), 1u);
        EXPECT_NE(batch.boneMatrixPtrs[0], nullptr);
    }
}

TEST(InstanceBatchTest, MorphedMeshNeverInstanceBatched_R2)
{
    // Same as above but driven by morph weights instead of bones.
    static const std::vector<float> weights = {1.0f, 0.0f};

    auto a = makeItem(2, 2);
    auto b = makeItem(2, 2, glm::translate(glm::mat4(1.0f), glm::vec3(3, 0, 0)));
    a.morphWeights = &weights;
    b.morphWeights = &weights;

    std::vector<SceneRenderData::RenderItem> items = {a, b};
    auto batches = Renderer::buildInstanceBatchesStatic(items);

    ASSERT_EQ(batches.size(), 2u) << "shared-mesh morphed items must not merge";
    for (const auto& batch : batches)
    {
        EXPECT_EQ(batch.modelMatrices.size(), 1u);
    }
}

TEST(InstanceBatchTest, StaticMeshesStillGroupAfterRoutingFix_R2)
{
    // Regression guard: non-skinned, non-morphed shared-mesh items still coalesce
    // (the routing fix must not break ordinary instancing).
    std::vector<SceneRenderData::RenderItem> items = {makeItem(3, 3), makeItem(3, 3)};
    auto batches = Renderer::buildInstanceBatchesStatic(items);
    ASSERT_EQ(batches.size(), 1u);
    EXPECT_EQ(batches[0].modelMatrices.size(), 2u);
}

TEST(DynamicGiPredicateTest, EveryConditionIsRequired)
{
    EXPECT_TRUE(Renderer::dynamicGiActive(true, true, true, true, true));
    EXPECT_FALSE(Renderer::dynamicGiActive(false, true, true, true, true));
    // Low quality turns the heavy passes off: the scene must not read the cache.
    EXPECT_FALSE(Renderer::dynamicGiActive(true, false, true, true, true));
    EXPECT_FALSE(Renderer::dynamicGiActive(true, true, false, true, true));
    EXPECT_FALSE(Renderer::dynamicGiActive(true, true, true, false, true));
    EXPECT_FALSE(Renderer::dynamicGiActive(true, true, true, true, false));
}

// 3D_E-0795. An exact-fit buffer was recreated each time one more object of a
// kind came into view: the meadow flythrough's batch sizes went 19, 20, 21 ...
// 26, one new buffer and one slow frame each.
TEST(InstanceBufferCapacityTest, GrowthLeavesRoomForTheNextFewInstances)
{
    size_t capacity = 0;
    int reallocations = 0;
    for (size_t needed : {2u, 7u, 8u, 19u, 22u, 25u, 57u, 20u, 21u, 59u, 22u, 23u, 24u, 25u, 26u})
    {
        if (needed > capacity)
        {
            capacity = InstanceBuffer::grownCapacity(needed, capacity);
            ++reallocations;
        }
        ASSERT_GE(capacity, needed);
    }
    EXPECT_EQ(reallocations, 1);
    EXPECT_EQ(capacity, InstanceBuffer::MIN_CAPACITY);
}

TEST(InstanceBufferCapacityTest, GrowthAtLeastDoublesAndAlwaysFits)
{
    EXPECT_EQ(InstanceBuffer::grownCapacity(257, 256), 512u);
    EXPECT_EQ(InstanceBuffer::grownCapacity(5000, 256), 5000u);
    EXPECT_EQ(InstanceBuffer::grownCapacity(1, 0), InstanceBuffer::MIN_CAPACITY);
}

// 3D_E-0975. Every tree tier used to write its instances at the start of one
// shared buffer, over data the draw before it might still be reading, and the
// driver waited for the graphics card each time. Tiers now claim one range
// each; ranges may only be reused after a wrap, which discards the buffer.
TEST(TreeInstanceRangeTest, RangesDoNotOverlapUntilAWrap)
{
    const int capacity = 64;
    int cursor = 0;
    int endOfPrevious = 0;
    int wraps = 0;
    for (int count : {8, 8, 3, 20, 20, 8, 1, 30, 30})
    {
        bool wrapped = false;
        const int first = TreeRenderer::claimInstanceRange(cursor, count, capacity, wrapped);
        if (wrapped)
        {
            ++wraps;
            EXPECT_EQ(first, 0);
        }
        else
        {
            EXPECT_EQ(first, endOfPrevious);
        }
        ASSERT_LE(first + count, capacity);
        EXPECT_EQ(cursor, first + count);
        endOfPrevious = first + count;
    }
    // 8+8+3+20+20 = 59 fit; the next 8 do not, and neither does the last 30.
    EXPECT_EQ(wraps, 2);
}

TEST(TreeInstanceRangeTest, AClaimThatExactlyFillsTheBufferDoesNotWrap)
{
    int cursor = 40;
    bool wrapped = true;
    EXPECT_EQ(TreeRenderer::claimInstanceRange(cursor, 24, 64, wrapped), 40);
    EXPECT_FALSE(wrapped);
    EXPECT_EQ(cursor, 64);
}

// 3D_E-0973. IndirectBuffer allocated each of its three buffers at an exact
// fit, so one more draw command or instance deleted and recreated them, as
// InstanceBuffer did before 3D_E-0795.
class IndirectBufferCapacityTest : public Vestige::Test::GLTestFixture {};

TEST_F(IndirectBufferCapacityTest, OneMoreCommandReusesAllThreeBuffers)
{
    auto sizes = [](const IndirectBuffer& buffer)
    {
        std::array<GLint64, 3> out{};
        glGetNamedBufferParameteri64v(buffer.getCommandBuffer(), GL_BUFFER_SIZE, &out[0]);
        glGetNamedBufferParameteri64v(buffer.getMatrixSsbo(), GL_BUFFER_SIZE, &out[1]);
        glGetNamedBufferParameteri64v(buffer.getPrevMatrixSsbo(), GL_BUFFER_SIZE, &out[2]);
        return out;
    };
    const MeshPoolEntry entry{0, 0, 3};
    const std::vector<glm::mat4> one(1, glm::mat4(1.0f));

    IndirectBuffer buffer;
    buffer.addCommand(entry, one, one);
    buffer.upload();
    const auto before = sizes(buffer);
    ASSERT_GE(before[0], static_cast<GLint64>(sizeof(DrawElementsIndirectCommand)));
    ASSERT_GE(before[1], static_cast<GLint64>(sizeof(glm::mat4)));

    buffer.clear();
    buffer.addCommand(entry, one, one);
    buffer.addCommand(entry, one, one);
    buffer.upload();
    EXPECT_EQ(sizes(buffer), before);
}

// 3D_E-1157. Every instanced batch in a pass uploaded to offset 0 of one
// buffer while the batch before it might still be drawing from there, which
// makes radeonsi flush and wait. Each upload now claims its own range.
class InstanceBufferRangeTest : public Vestige::Test::GLTestFixture {};

TEST_F(InstanceBufferRangeTest, ASecondUploadLeavesTheFirstInPlace)
{
    const std::vector<glm::mat4> first(3, glm::mat4(1.0f));
    const std::vector<glm::mat4> second(5, glm::mat4(2.0f));

    InstanceBuffer buffer;
    buffer.upload(first);
    buffer.upload(second);

    std::vector<glm::mat4> start(first.size());
    glGetNamedBufferSubData(buffer.getHandle(), 0,
                            static_cast<GLsizeiptr>(start.size() * sizeof(glm::mat4)),
                            start.data());
    EXPECT_EQ(start, first);
}
