// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_gltf_bounds_checks.cpp
/// @brief Phase 10.9 Slice 5 D10 — pin glTF loader bounds checks for
///        node-children indices and scene-root-node indices.
///
/// The loader takes ownership of out-of-range indices defensively: it
/// drops them with a `Logger::warning` rather than storing them and
/// letting downstream traversal walk off the end of `m_nodes`.
///
/// Tests drive minimal glTF files (asset + scenes + nodes only — no
/// meshes or images) so `ResourceManager::loadTexture` and `Mesh::upload`
/// are not exercised; this lets the test run on the headless CI runner
/// without an OpenGL context.

#include <gtest/gtest.h>
#include "utils/gltf_loader.h"
#include "resource/model.h"
#include "resource/resource_manager.h"

#include <glad/gl.h>
#include <stb_image_write.h>

#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "gl_test_fixture.h"
#include "test_helpers.h"

namespace fs = std::filesystem;

namespace Vestige::GltfBoundsChecks::Test
{

class GltfBoundsChecksTest : public ::testing::Test
{
protected:
    fs::path m_root;
    fs::path m_gltfPath;

    void SetUp() override
    {
        m_root = fs::temp_directory_path()
               / ("vestige_gltf_bounds_test_" + Testing::vestigeTestStamp());
        std::error_code ec;
        fs::remove_all(m_root, ec);
        fs::create_directories(m_root);
        m_gltfPath = m_root / "test.gltf";
    }

    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(m_root, ec);
    }

    void writeGltf(const std::string& json)
    {
        std::ofstream{m_gltfPath} << json;
    }
};

TEST_F(GltfBoundsChecksTest, ValidGraphLoadsCleanly_D10)
{
    // Control: 2 nodes, scene roots = [0], node 0 has child 1.
    writeGltf(R"({
        "asset": {"version": "2.0"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [
            {"name": "root", "children": [1]},
            {"name": "child"}
        ]
    })");

    ResourceManager rm;
    auto model = GltfLoader::load(m_gltfPath.string(), rm);
    ASSERT_NE(model, nullptr);
    EXPECT_EQ(model->getNodeCount(), 2u);
    ASSERT_EQ(model->m_rootNodes.size(), 1u);
    EXPECT_EQ(model->m_rootNodes[0], 0);
    ASSERT_EQ(model->m_nodes[0].childIndices.size(), 1u);
    EXPECT_EQ(model->m_nodes[0].childIndices[0], 1);
}

TEST_F(GltfBoundsChecksTest, OutOfRangeChildIndexIsDropped_D10)
{
    // Node 0 references child 99 — only 1 node exists.
    // Pre-D10 the loader stored 99; downstream traversal would index
    // m_nodes[99]. Post-D10 the loader drops + warns.
    writeGltf(R"({
        "asset": {"version": "2.0"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [
            {"name": "lone", "children": [99]}
        ]
    })");

    ResourceManager rm;
    auto model = GltfLoader::load(m_gltfPath.string(), rm);
    ASSERT_NE(model, nullptr);
    EXPECT_EQ(model->getNodeCount(), 1u);
    EXPECT_TRUE(model->m_nodes[0].childIndices.empty());
}

TEST_F(GltfBoundsChecksTest, NegativeChildIndexIsDropped_D10)
{
    writeGltf(R"({
        "asset": {"version": "2.0"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [
            {"name": "lone", "children": [-1]}
        ]
    })");

    ResourceManager rm;
    auto model = GltfLoader::load(m_gltfPath.string(), rm);
    ASSERT_NE(model, nullptr);
    EXPECT_TRUE(model->m_nodes[0].childIndices.empty());
}

TEST_F(GltfBoundsChecksTest, OutOfRangeRootNodeIndexIsDropped_D10)
{
    // scene.nodes references node 99 alongside valid 0.
    writeGltf(R"({
        "asset": {"version": "2.0"},
        "scene": 0,
        "scenes": [{"nodes": [0, 99]}],
        "nodes": [
            {"name": "valid"}
        ]
    })");

    ResourceManager rm;
    auto model = GltfLoader::load(m_gltfPath.string(), rm);
    ASSERT_NE(model, nullptr);
    EXPECT_EQ(model->getNodeCount(), 1u);
    ASSERT_EQ(model->m_rootNodes.size(), 1u);
    EXPECT_EQ(model->m_rootNodes[0], 0);
}

TEST_F(GltfBoundsChecksTest, NegativeRootNodeIndexIsDropped_D10)
{
    writeGltf(R"({
        "asset": {"version": "2.0"},
        "scene": 0,
        "scenes": [{"nodes": [-5, 0]}],
        "nodes": [
            {"name": "valid"}
        ]
    })");

    ResourceManager rm;
    auto model = GltfLoader::load(m_gltfPath.string(), rm);
    ASSERT_NE(model, nullptr);
    ASSERT_EQ(model->m_rootNodes.size(), 1u);
    EXPECT_EQ(model->m_rootNodes[0], 0);
}

TEST_F(GltfBoundsChecksTest, OutOfRangeDefaultSceneFallsBackToZero_D10)
{
    // scene = 7 but only one scene exists. Loader falls back to scene 0
    // (existing behaviour, pinned here so the bounds-check helpers don't
    // accidentally regress it).
    writeGltf(R"({
        "asset": {"version": "2.0"},
        "scene": 7,
        "scenes": [{"nodes": [0]}],
        "nodes": [
            {"name": "valid"}
        ]
    })");

    ResourceManager rm;
    auto model = GltfLoader::load(m_gltfPath.string(), rm);
    ASSERT_NE(model, nullptr);
    ASSERT_EQ(model->m_rootNodes.size(), 1u);
    EXPECT_EQ(model->m_rootNodes[0], 0);
}

// -- Phase 10.9 Slice 18 Ts2 — D12 extensionsRequired allowlist pin.
//
// Vestige's loader implements zero glTF extensions (tinygltf parses
// some on the parse side, but our material/mesh paths ignore extension
// data entirely). Per glTF 2.0 §3.12, a file declaring a required
// extension our loader doesn't support must be REJECTED, not silently
// rendered with missing data. The kSupportedRequiredExtensions
// allowlist in `engine/utils/gltf_loader.cpp:1594` is deliberately
// empty, so every required extension is unknown.

TEST_F(GltfBoundsChecksTest, RequiredExtensionUnknownToLoaderIsRejected_D12)
{
    writeGltf(R"({
        "asset": {"version": "2.0"},
        "extensionsRequired": ["KHR_pretend_unsupported"],
        "scenes": [{"nodes": [0]}],
        "nodes": [
            {"name": "root"}
        ]
    })");

    ResourceManager rm;
    auto model = GltfLoader::load(m_gltfPath.string(), rm);
    EXPECT_EQ(model, nullptr)
        << "loader must reject required extensions not on its allowlist";
}

TEST_F(GltfBoundsChecksTest, FileWithoutRequiredExtensionsLoads_D12)
{
    // Positive control: no extensionsRequired → loader proceeds.
    writeGltf(R"({
        "asset": {"version": "2.0"},
        "scenes": [{"nodes": [0]}],
        "nodes": [
            {"name": "root"}
        ]
    })");

    ResourceManager rm;
    auto model = GltfLoader::load(m_gltfPath.string(), rm);
    EXPECT_NE(model, nullptr);
}

// -- Accessor regions. The offsets and the count come straight from the file, so
// sums and products over them can wrap and pass a bounds check. A rejected
// POSITION accessor skips the primitive before any GL upload, so these need no
// context. The buffer is twelve zero bytes.

static std::string gltfWithPositionAccessor(const std::string& bufferViewFields,
                                            const std::string& accessorFields)
{
    return R"({
        "asset": {"version": "2.0"},
        "buffers": [{"byteLength": 12,
                     "uri": "data:application/octet-stream;base64,AAAAAAAAAAAAAAAA"}],
        "bufferViews": [{"buffer": 0, "byteLength": 12, )" + bufferViewFields + R"(}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "type": "VEC3", )"
        + accessorFields + R"(}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0}}]}],
        "nodes": [{"mesh": 0}],
        "scenes": [{"nodes": [0]}],
        "scene": 0
    })";
}

TEST_F(GltfBoundsChecksTest, AccessorOffsetSumThatWrapsIsRejected)
{
    // 8 + (2^64 - 8) wraps to 0, which looks like the start of the buffer.
    writeGltf(gltfWithPositionAccessor(
        R"("byteOffset": 8)", R"("byteOffset": 18446744073709551608, "count": 1)"));

    ResourceManager rm;
    auto model = GltfLoader::load(m_gltfPath.string(), rm);
    ASSERT_NE(model, nullptr);
    EXPECT_TRUE(model->m_primitives.empty());
}

TEST_F(GltfBoundsChecksTest, AccessorCountThatWrapsTheSizeIsRejected)
{
    // (2^60 + 1 - 1) * 16 wraps to 0, so the region appears to be one element.
    writeGltf(gltfWithPositionAccessor(
        R"("byteOffset": 0, "byteStride": 16)", R"("count": 1152921504606846977)"));

    ResourceManager rm;
    auto model = GltfLoader::load(m_gltfPath.string(), rm);
    ASSERT_NE(model, nullptr);
    EXPECT_TRUE(model->m_primitives.empty());
}

TEST_F(GltfBoundsChecksTest, BufferViewOffsetPastTheBufferIsRejected)
{
    // The view's offset is checked alone first: subtracting it from the buffer
    // size would otherwise wrap to a huge "remaining" size.
    writeGltf(gltfWithPositionAccessor(R"("byteOffset": 16)", R"("byteOffset": 0, "count": 1)"));

    ResourceManager rm;
    auto model = GltfLoader::load(m_gltfPath.string(), rm);
    ASSERT_NE(model, nullptr);
    EXPECT_TRUE(model->m_primitives.empty());
}

TEST_F(GltfBoundsChecksTest, AccessorOneElementPastTheBufferIsRejected)
{
    writeGltf(gltfWithPositionAccessor(R"("byteOffset": 0)", R"("byteOffset": 4, "count": 1)"));

    ResourceManager rm;
    auto model = GltfLoader::load(m_gltfPath.string(), rm);
    ASSERT_NE(model, nullptr);
    EXPECT_TRUE(model->m_primitives.empty());
}

// -- A skin attribute may name an accessor that does not exist. The loader must
// check the index before it reads the accessor to pick an element size.

static std::string gltfWithSkinAttribute(const std::string& attribute)
{
    return R"({
        "asset": {"version": "2.0"},
        "buffers": [{"byteLength": 12,
                     "uri": "data:application/octet-stream;base64,AAAAAAAAAAAAAAAA"}],
        "bufferViews": [{"buffer": 0, "byteLength": 12}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "type": "VEC3", "count": 1}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0, ")" + attribute + R"(": 99}}]}],
        "nodes": [{"mesh": 0}],
        "scenes": [{"nodes": [0]}],
        "scene": 0
    })";
}

class GltfSkinIndexTest : public ::Vestige::Test::GLTestFixture
{
protected:
    fs::path m_path;

    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped()) { return; }
        m_path = fs::temp_directory_path()
               / ("vestige_gltf_skin_" + Testing::vestigeTestStamp() + ".gltf");
    }

    void TearDown() override
    {
        std::error_code ec;
        fs::remove(m_path, ec);
    }
};

TEST_F(GltfSkinIndexTest, JointsAccessorIndexOutOfRangeIsIgnored)
{
    std::ofstream{m_path} << gltfWithSkinAttribute("JOINTS_0");
    ResourceManager rm;
    auto model = GltfLoader::load(m_path.string(), rm);
    EXPECT_NE(model, nullptr);
}

TEST_F(GltfSkinIndexTest, WeightsAccessorIndexOutOfRangeIsIgnored)
{
    std::ofstream{m_path} << gltfWithSkinAttribute("WEIGHTS_0");
    ResourceManager rm;
    auto model = GltfLoader::load(m_path.string(), rm);
    EXPECT_NE(model, nullptr);
}

// -- An index naming a vertex the primitive does not have would make the GPU read
// past the vertex buffer. The primitive is rejected before upload. The buffer is
// three zero VEC3 positions, then UNSIGNED_SHORT indices 0, 1, 7.

static std::string gltfTriangleWithIndices(const std::string& base64)
{
    return R"({
        "asset": {"version": "2.0"},
        "buffers": [{"byteLength": 44, "uri": "data:application/octet-stream;base64,)"
        + base64 + R"("}],
        "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": 36},
                        {"buffer": 0, "byteOffset": 36, "byteLength": 6}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "type": "VEC3", "count": 3},
                      {"bufferView": 1, "componentType": 5123, "type": "SCALAR", "count": 3}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "indices": 1}]}],
        "nodes": [{"mesh": 0}],
        "scenes": [{"nodes": [0]}],
        "scene": 0
    })";
}

class GltfIndexRangeTest : public GltfSkinIndexTest {};

TEST_F(GltfIndexRangeTest, IndexPastTheLastVertexRejectsThePrimitive)
{
    std::ofstream{m_path} << gltfTriangleWithIndices(
        "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAABAAcAAAA=");
    ResourceManager rm;
    auto model = GltfLoader::load(m_path.string(), rm);
    ASSERT_NE(model, nullptr);
    EXPECT_TRUE(model->m_primitives.empty());
}

TEST_F(GltfIndexRangeTest, IndicesInsideTheVerticesLoad)
{
    // Same file with indices 0, 1, 2: the control, so the test above fails
    // only on the bad index.
    std::ofstream{m_path} << gltfTriangleWithIndices(
        "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAABAAIAAAA=");
    ResourceManager rm;
    auto model = GltfLoader::load(m_path.string(), rm);
    ASSERT_NE(model, nullptr);
    EXPECT_EQ(model->m_primitives.size(), 1u);
}

// -- 3D_E-1029: glTF requires a strict tree. A node listed twice, by itself, or
// by a second parent made instantiation fan out (children [0, 0] doubles per level).

TEST_F(GltfBoundsChecksTest, ChildClaimedTwiceOrBySelfIsKeptOnce)
{
    writeGltf(R"({
        "asset": {"version": "2.0"},
        "scene": 0,
        "scenes": [{"nodes": [0]}],
        "nodes": [
            {"name": "root", "children": [0, 1, 1, 2]},
            {"name": "a", "children": [2]},
            {"name": "b"}
        ]
    })");

    ResourceManager rm;
    auto model = GltfLoader::load(m_gltfPath.string(), rm);
    ASSERT_NE(model, nullptr);
    EXPECT_EQ(model->m_nodes[0].childIndices, (std::vector<int>{1, 2}));
    EXPECT_TRUE(model->m_nodes[1].childIndices.empty());
}

// -- 3D_E-1025: JOINTS_0 values index the bone buffer in the skinning shaders
// unchecked, so one past the skin's joints is dropped. The weights still sum to
// one, or the vertex would be pulled to the model's origin (3D_E-1603).

TEST(GltfBoneInfluence, JointIndexPastTheSkinIsDroppedAndTheWeightsStillSumToOne)
{
    glm::ivec4 ids(1, 200, 3, 127);
    glm::vec4 weights(0.25f);
    GltfLoader::sanitizeBoneInfluences(ids, weights, 4);
    EXPECT_EQ(ids, glm::ivec4(1, 0, 3, 0));
    EXPECT_EQ(weights, glm::vec4(0.5f, 0.0f, 0.5f, 0.0f));

    glm::ivec4 negative(-1, 0, 0, 0);
    glm::vec4 w2(1.0f, 0.0f, 0.0f, 0.0f);
    GltfLoader::sanitizeBoneInfluences(negative, w2, 4);
    EXPECT_EQ(negative, glm::ivec4(0));
    EXPECT_EQ(w2, glm::vec4(1.0f, 0.0f, 0.0f, 0.0f)) << "none left: it follows joint 0";

    // Nothing is lost with an index that has no weight, and a model without a
    // skin has no joint to follow.
    glm::ivec4 unweighted(2, 99, 0, 0);
    glm::vec4 w3(0.9f, 0.0f, 0.0f, 0.0f);
    GltfLoader::sanitizeBoneInfluences(unweighted, w3, 4);
    EXPECT_EQ(w3, glm::vec4(0.9f, 0.0f, 0.0f, 0.0f));
    glm::vec4 w4(1.0f, 0.0f, 0.0f, 0.0f);
    GltfLoader::sanitizeBoneInfluences(negative, w4, 0);
    EXPECT_EQ(w4, glm::vec4(0.0f));
}

TEST_F(GltfBoundsChecksTest, ASkinTheFirstCannotStandInForIsNamed_1603)
{
    const auto load = [this](const std::string& skins)
    {
        writeGltf(R"({"asset": {"version": "2.0"}, "nodes": [{"name": "a"}, {"name": "b"}],
            "skins": [)" + skins + R"(], "scenes": [{"nodes": [0, 1]}], "scene": 0})");
        ResourceManager rm;
        return GltfLoader::load(m_gltfPath.string(), rm) != nullptr;
    };
    const std::string warning = "only the first of the model's 2 skins is used";
    const auto before = Testing::countWarningsContaining(warning);
    ASSERT_TRUE(load(R"({"joints": [0, 1]}, {"joints": [0, 1]})"));
    EXPECT_EQ(Testing::countWarningsContaining(warning), before);
    ASSERT_TRUE(load(R"({"joints": [0, 1]}, {"joints": [1, 0]})"));
    EXPECT_EQ(Testing::countWarningsContaining(warning), before + 1);

    // The same joints, bound with matrices that differ in one number.
    std::array<float, 32> matrices{};
    matrices[16] = 1.0f;
    {
        std::ofstream out{m_root / "bind.bin", std::ios::binary};
        out.write(reinterpret_cast<const char*>(matrices.data()), sizeof(matrices));
    }
    const auto loadBound = [this](int second)
    {
        writeGltf(R"({"asset": {"version": "2.0"}, "nodes": [{"name": "a"}],
            "buffers": [{"uri": "bind.bin", "byteLength": 128}],
            "bufferViews": [{"buffer": 0, "byteLength": 128}],
            "accessors": [{"bufferView": 0, "componentType": 5126, "type": "MAT4", "count": 1},
                          {"bufferView": 0, "byteOffset": 64, "componentType": 5126,
                           "type": "MAT4", "count": 1}],
            "skins": [{"joints": [0], "inverseBindMatrices": 0},
                      {"joints": [0], "inverseBindMatrices": )" + std::to_string(second) + R"(}],
            "scenes": [{"nodes": [0]}], "scene": 0})");
        ResourceManager rm;
        return GltfLoader::load(m_gltfPath.string(), rm) != nullptr;
    };
    ASSERT_TRUE(loadBound(0));
    EXPECT_EQ(Testing::countWarningsContaining(warning), before + 1);
    ASSERT_TRUE(loadBound(1));
    EXPECT_EQ(Testing::countWarningsContaining(warning), before + 2);
}

TEST_F(GltfBoundsChecksTest, AnimationsWithoutASkeletonAreNamed_1369)
{
    const std::string warning = "1 animation channel(s) move a node that is no joint of a skeleton";
    const auto before = Testing::countWarningsContaining(warning);
    const auto load = [this](const std::string& more)
    {
        writeGltf(R"({"asset": {"version": "2.0"}, "nodes": [{"name": "door"}])" + more + "}");
        ResourceManager rm;
        return GltfLoader::load(m_gltfPath.string(), rm) != nullptr;
    };
    ASSERT_TRUE(load(""));
    EXPECT_EQ(Testing::countWarningsContaining(warning), before);
    ASSERT_TRUE(load(R"(, "animations": [{"channels": [{"sampler": 0,
        "target": {"node": 0, "path": "translation"}}], "samplers": [{"input": 0, "output": 0}]}])"));
    EXPECT_EQ(Testing::countWarningsContaining(warning), before + 1);
}

// -- 3D_E-1037: three primitives share one 3-vertex accessor, so per-accessor
// bounds checks pass while the model holds 9 vertices and 9 indices.

static std::string gltfThreePrimitivesSharingOneAccessor()
{
    return R"({
        "asset": {"version": "2.0"},
        "buffers": [{"byteLength": 44, "uri": "data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAABAAIAAAA="}],
        "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": 36},
                        {"buffer": 0, "byteOffset": 36, "byteLength": 6}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "type": "VEC3", "count": 3},
                      {"bufferView": 1, "componentType": 5123, "type": "SCALAR", "count": 3}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "indices": 1},
                                   {"attributes": {"POSITION": 0}, "indices": 1},
                                   {"attributes": {"POSITION": 0}, "indices": 1}]}],
        "nodes": [{"mesh": 0}],
        "scenes": [{"nodes": [0]}],
        "scene": 0
    })";
}

TEST_F(GltfIndexRangeTest, ModelPastTheVertexBudgetIsRefused)
{
    std::ofstream{m_path} << gltfThreePrimitivesSharingOneAccessor();
    ResourceManager rm;
    GltfLoadLimits limits;
    limits.maxTotalVertices = 8;
    EXPECT_EQ(GltfLoader::load(m_path.string(), rm, limits), nullptr);
    limits.maxTotalVertices = 9;
    EXPECT_NE(GltfLoader::load(m_path.string(), rm, limits), nullptr);
}

TEST_F(GltfIndexRangeTest, ModelPastTheIndexBudgetIsRefused)
{
    std::ofstream{m_path} << gltfThreePrimitivesSharingOneAccessor();
    ResourceManager rm;
    GltfLoadLimits limits;
    limits.maxTotalIndices = 8;
    EXPECT_EQ(GltfLoader::load(m_path.string(), rm, limits), nullptr);
    limits.maxTotalIndices = 9;
    EXPECT_NE(GltfLoader::load(m_path.string(), rm, limits), nullptr);
}

// A triangle with @p targetCount morph targets, all naming one accessor that has
// no data of its own but the moved vertices in @p sparse. The buffer holds the
// positions (36 bytes), the indices 0 1 2 (6), at 44 the byte 2 and at 48 the
// vector (0.5, 0, 0).
static std::string gltfTriangleWithSparseMorph(size_t targetCount, const std::string& sparse)
{
    std::string targets;
    for (size_t i = 0; i < targetCount; ++i)
    {
        targets += (i == 0 ? "" : ",") + std::string(R"({"POSITION": 2})");
    }
    return R"({
        "asset": {"version": "2.0"},
        "buffers": [{"byteLength": 60, "uri": "data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAABAAIAAAACAAAAAAAAPwAAAAAAAAAA"}],
        "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": 36},
                        {"buffer": 0, "byteOffset": 36, "byteLength": 6},
                        {"buffer": 0, "byteOffset": 44, "byteLength": 1},
                        {"buffer": 0, "byteOffset": 48, "byteLength": 12}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "type": "VEC3", "count": 3},
                      {"bufferView": 1, "componentType": 5123, "type": "SCALAR", "count": 3},
                      {"componentType": 5126, "type": "VEC3", "count": 3, "sparse": )" + sparse + R"(}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "indices": 1,
                                    "targets": [)" + targets + R"(]}]}],
        "nodes": [{"mesh": 0}],
        "scenes": [{"nodes": [0]}],
        "scene": 0
    })";
}

static const char* const kGoodSparse = R"({"count": 1,
    "indices": {"bufferView": 2, "componentType": 5121}, "values": {"bufferView": 3}})";

/// Where a morph target moves a vertex, read back from the GPU: the loaded
/// model keeps no copy.
static glm::vec3 uploadedMove(const Mesh& mesh, int target, int vertex)
{
    glm::vec4 move(-1.0f);
    glGetNamedBufferSubData(mesh.getMorphSSBO(),
        static_cast<GLintptr>(target * mesh.getMorphVertexCount() + vertex)
            * static_cast<GLintptr>(sizeof(glm::vec4)),
        sizeof(move), &move);
    return glm::vec3(move);
}

TEST_F(GltfIndexRangeTest, MorphTargetsPastWhatAMeshKeepsAreNotRead)
{
    std::ofstream{m_path} << gltfTriangleWithSparseMorph(70, kGoodSparse);
    ResourceManager rm;
    const auto model = GltfLoader::load(m_path.string(), rm);
    ASSERT_NE(model, nullptr);
    ASSERT_EQ(model->m_primitives.size(), 1u);
    const MorphTargetData& morphs = model->m_primitives[0].morphTargets;
    ASSERT_EQ(morphs.targets.size(), static_cast<size_t>(Mesh::MAX_MORPH_TARGETS));
    const Mesh& mesh = *model->m_primitives[0].mesh;
    ASSERT_EQ(mesh.getMorphTargetCount(), Mesh::MAX_MORPH_TARGETS);
    EXPECT_EQ(uploadedMove(mesh, 63, 1), glm::vec3(0.0f));
    EXPECT_EQ(uploadedMove(mesh, 63, 2), glm::vec3(0.5f, 0.0f, 0.0f));
}

TEST_F(GltfIndexRangeTest, LoadedModelKeepsNoCopyOfTheUploadedMorphMoves)
{
    std::string gltf = gltfTriangleWithSparseMorph(1, kGoodSparse);
    const std::string onlyPosition = R"({"POSITION": 2})";
    ASSERT_NE(gltf.find(onlyPosition), std::string::npos);
    gltf.replace(gltf.find(onlyPosition), onlyPosition.size(),
                 R"({"POSITION": 2, "NORMAL": 2, "TANGENT": 2})");
    std::ofstream{m_path} << gltf;
    ResourceManager rm;
    const auto model = GltfLoader::load(m_path.string(), rm);
    ASSERT_NE(model, nullptr);
    ASSERT_EQ(model->m_primitives.size(), 1u);
    const auto& targets = model->m_primitives[0].morphTargets.targets;
    ASSERT_EQ(targets.size(), 1u);
    EXPECT_EQ(targets[0].name, "target_0");
    EXPECT_EQ(targets[0].positionDeltas.capacity(), 0u);
    EXPECT_EQ(targets[0].normalDeltas.capacity(), 0u);
    EXPECT_EQ(targets[0].tangentDeltas.capacity(), 0u);
}

// Each target costs the file a few bytes, whatever its vertex count.
TEST_F(GltfIndexRangeTest, MorphTargetsPastTheBudgetAreLeftOutAndTheMeshKept)
{
    std::ofstream{m_path} << gltfTriangleWithSparseMorph(2, kGoodSparse);
    ResourceManager rm;
    GltfLoadLimits limits;
    limits.maxTotalMorphDeltas = 5;  // two targets of three vertices need six
    auto model = GltfLoader::load(m_path.string(), rm, limits);
    ASSERT_NE(model, nullptr);
    ASSERT_EQ(model->m_primitives.size(), 1u);
    EXPECT_TRUE(model->m_primitives[0].morphTargets.empty());
    EXPECT_EQ(model->m_primitives[0].mesh->getMorphTargetCount(), 0);

    limits.maxTotalMorphDeltas = 6;
    model = GltfLoader::load(m_path.string(), rm, limits);
    ASSERT_NE(model, nullptr);
    EXPECT_EQ(model->m_primitives[0].morphTargets.targets.size(), 2u);
}

TEST_F(GltfIndexRangeTest, MalformedSparseMorphDataIsIgnored)
{
    const char* const kBad[] = {
        // More moved vertices than the mesh has.
        R"({"count": 4, "indices": {"bufferView": 0, "componentType": 5121}, "values": {"bufferView": 0}})",
        // An index past the last vertex: byte 51 of the buffer is 0x3F.
        R"({"count": 1, "indices": {"bufferView": 3, "byteOffset": 3, "componentType": 5121}, "values": {"bufferView": 3}})",
        // Indices that are floats.
        R"({"count": 1, "indices": {"bufferView": 2, "componentType": 5126}, "values": {"bufferView": 3}})",
        // Values, then indices, that start past the end of the buffer.
        R"({"count": 1, "indices": {"bufferView": 2, "componentType": 5121}, "values": {"bufferView": 3, "byteOffset": 9999}})",
        R"({"count": 1, "indices": {"bufferView": 2, "byteOffset": 9999, "componentType": 5121}, "values": {"bufferView": 3}})",
        // Buffer views that do not exist.
        R"({"count": 1, "indices": {"bufferView": 99, "componentType": 5121}, "values": {"bufferView": 3}})",
        R"({"count": 1, "indices": {"bufferView": 2, "componentType": 5121}, "values": {"bufferView": 99}})",
    };
    for (const char* sparse : kBad)
    {
        std::ofstream{m_path} << gltfTriangleWithSparseMorph(1, sparse);
        ResourceManager rm;
        const auto model = GltfLoader::load(m_path.string(), rm);
        ASSERT_NE(model, nullptr) << sparse;
        ASSERT_EQ(model->m_primitives.size(), 1u) << sparse;
        const Mesh& mesh = *model->m_primitives[0].mesh;
        ASSERT_EQ(mesh.getMorphTargetCount(), 1) << sparse;
        for (int vertex = 0; vertex < 3; ++vertex)
        {
            EXPECT_EQ(uploadedMove(mesh, 0, vertex), glm::vec3(0.0f)) << sparse;
        }
    }
}

// -- 3D_E-1126: blend shape weights are single numbers, one per key and target.
// A model with one joint whose clip has three keys. The file beside it holds the
// key times and then the channel's values.

class GltfClipValuesTest : public GltfSkinIndexTest
{
protected:
    /// Loads a clip of one channel. Null when the model does not load.
    /// @param accessor The values' accessor: its type, component type and count.
    /// @param meshTargets Blend shapes of the mesh on node 0, which has none at 0.
    template <typename T>
    std::unique_ptr<Model> loadChannel(const std::vector<T>& values, const std::string& accessor,
                                       const std::string& target,
                                       const std::string& interpolation, int meshTargets = 0,
                                       const GltfLoadLimits& limits = {},
                                       const std::string& secondTarget = {})
    {
        const fs::path bin = fs::path(m_path).replace_extension(".bin");
        const std::array<float, 3> times = {0.0f, 1.0f, 2.0f};
        const size_t valueBytes = values.size() * sizeof(T);
        {
            std::ofstream out{bin, std::ios::binary};
            out.write(reinterpret_cast<const char*>(times.data()), 12);
            out.write(reinterpret_cast<const char*>(values.data()),
                      static_cast<std::streamsize>(valueBytes));
        }
        const Testing::ScopedTempFiles cleanup({bin.string()});

        std::string targets;
        for (int i = 0; i < meshTargets; ++i)
        {
            targets += i == 0 ? "{}" : ",{}";
        }
        // The mesh has no positions, so only its number of targets is used.
        const std::string mesh = meshTargets == 0 ? std::string()
            : R"("meshes": [{"primitives": [{"attributes": {}, "targets": [)" + targets + "]}]}],";
        const std::string secondChannel = secondTarget.empty() ? std::string()
            : R"(, {"sampler": 0, "target": {)" + secondTarget + "}}";
        std::ofstream{m_path} << R"({
            "asset": {"version": "2.0"},
            "buffers": [{"byteLength": )" << 12 + valueBytes << R"(, "uri": ")"
                << bin.filename().string() << R"("}],
            "bufferViews": [{"buffer": 0, "byteLength": 12},
                            {"buffer": 0, "byteOffset": 12, "byteLength": )"
                << valueBytes << R"(}],
            "accessors": [{"bufferView": 0, "componentType": 5126, "type": "SCALAR", "count": 3},
                          {"bufferView": 1, )" << accessor << R"(}],
            )" << mesh << R"(
            "nodes": [{"name": "face")" << (meshTargets == 0 ? "" : R"(, "mesh": 0)")
                << R"(}, {"name": "joint"}],
            "skins": [{"joints": [1]}],
            "animations": [{"name": "talk",
                "channels": [{"sampler": 0, "target": {)" << target << R"(}})"
                    << secondChannel << R"(],
                "samplers": [{"input": 0, "output": 1, "interpolation": ")"
                << interpolation << R"("}]}],
            "scenes": [{"nodes": [0, 1]}],
            "scene": 0
        })";
        ResourceManager rm;
        return GltfLoader::load(m_path.string(), rm, limits);
    }

    std::unique_ptr<Model> loadWeights(const std::vector<float>& weights,
                                       const std::string& interpolation, int meshTargets = 0)
    {
        return loadChannel(weights, R"("componentType": 5126, "type": "SCALAR", "count": )"
            + std::to_string(weights.size()), kWeights, interpolation, meshTargets);
    }

    /// The values of the model's one channel, or none when its clip was dropped.
    static std::vector<float> channelValues(const std::unique_ptr<Model>& model)
    {
        if (!model || model->m_animationClips.empty())
        {
            return {};
        }
        return model->m_animationClips[0]->m_channels.at(0).values;
    }

    static constexpr const char* kWeights = R"("node": 0, "path": "weights")";
};

TEST_F(GltfClipValuesTest, WeightsOfSeveralTargetsAreReadWhole)
{
    const std::vector<float> twoTargets = {0.0f, 0.1f, 0.2f, 0.3f, 0.4f, 0.5f};
    EXPECT_EQ(channelValues(loadWeights(twoTargets, "LINEAR")), twoTargets);

    // A cubic key holds three numbers for each target.
    const std::vector<float> cubic(3 * 3 * 2, 0.25f);
    EXPECT_EQ(channelValues(loadWeights(cubic, "CUBICSPLINE")), cubic);
}

TEST_F(GltfClipValuesTest, WeightsThatDoNotShareOutOverTheKeysAreLeftOut)
{
    const std::string dropped = "does not move the blend shapes: ";
    const auto before = Testing::countWarningsContaining(dropped);
    const auto cubicBefore = Testing::countWarningsContaining("a cubic key needs three numbers");
    auto model = loadWeights(std::vector<float>(5, 0.25f), "LINEAR");
    ASSERT_NE(model, nullptr);
    EXPECT_TRUE(model->m_animationClips.empty());
    // Too few for the two targets of the mesh.
    model = loadWeights(std::vector<float>(5, 0.25f), "LINEAR", 2);
    ASSERT_NE(model, nullptr);
    EXPECT_TRUE(model->m_animationClips.empty());
    EXPECT_EQ(Testing::countWarningsContaining("a cubic key needs three numbers"), cubicBefore);

    // Enough for a linear clip of two targets, too few for a cubic one.
    model = loadWeights(std::vector<float>(6, 0.25f), "CUBICSPLINE");
    ASSERT_NE(model, nullptr);
    EXPECT_TRUE(model->m_animationClips.empty());
    EXPECT_EQ(Testing::countWarningsContaining(dropped), before + 3);
    EXPECT_EQ(Testing::countWarningsContaining("a cubic key needs three numbers"),
              cubicBefore + 1);
}

TEST_F(GltfClipValuesTest, LeftoverWeightsAreIgnoredWhenTheMeshHasEnough)
{
    const auto before = Testing::countWarningsContaining("has leftover weights");
    EXPECT_EQ(channelValues(loadWeights({0.1f, 0.2f, 0.3f, 0.4f, 0.5f}, "LINEAR", 1)),
              (std::vector<float>{0.1f, 0.2f, 0.3f}));
    EXPECT_EQ(channelValues(loadWeights({0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f}, "STEP", 2)),
              (std::vector<float>{0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f}));
    EXPECT_EQ(channelValues(loadWeights(std::vector<float>(10, 0.25f), "CUBICSPLINE", 1)),
              std::vector<float>(9, 0.25f));
    EXPECT_EQ(Testing::countWarningsContaining("has leftover weights"), before + 3);
}

// glTF stores rotations and weights as floats or as normalised integers.
TEST_F(GltfClipValuesTest, NormalisedIntegersAreReadAsTheFractionsTheyStandFor)
{
    const auto accessor = [](int componentType, const std::string& type)
    {
        return R"("normalized": true, "count": 3, "type": ")" + type
            + R"(", "componentType": )" + std::to_string(componentType);
    };
    const std::string rotation = R"("node": 1, "path": "rotation")";

    const std::vector<int16_t> shorts = {0, 0, 0, 32767, 32767, 0, 0, 0, 0, -32768, 0, 0};
    EXPECT_EQ(channelValues(loadChannel(shorts, accessor(5122, "VEC4"), rotation, "LINEAR")),
              (std::vector<float>{0, 0, 0, 1, 1, 0, 0, 0, 0, -1, 0, 0}));
    const std::vector<int8_t> bytes = {0, 0, 0, 127, 127, 0, 0, 0, 0, -128, 0, 0};
    EXPECT_EQ(channelValues(loadChannel(bytes, accessor(5120, "VEC4"), rotation, "LINEAR")),
              (std::vector<float>{0, 0, 0, 1, 1, 0, 0, 0, 0, -1, 0, 0}));

    const std::vector<float> weights = {0.0f, 0.2f, 1.0f};
    EXPECT_EQ(channelValues(loadChannel(std::vector<uint8_t>{0, 51, 255},
                                        accessor(5121, "SCALAR"), kWeights, "LINEAR")), weights);
    EXPECT_EQ(channelValues(loadChannel(std::vector<uint16_t>{0, 13107, 65535},
                                        accessor(5123, "SCALAR"), kWeights, "LINEAR")), weights);
}

TEST_F(GltfClipValuesTest, WholeNumbersThatAreNotNormalisedAreRefused)
{
    const auto before = Testing::countWarningsContaining("neither floats nor normalised");
    // Twelve bytes, so that reading them as three floats would fit.
    const auto model = loadChannel(std::vector<uint8_t>(12, 1),
        R"("componentType": 5121, "type": "SCALAR", "count": 3)", kWeights, "LINEAR");
    ASSERT_NE(model, nullptr);
    EXPECT_TRUE(model->m_animationClips.empty());
    EXPECT_EQ(Testing::countWarningsContaining("neither floats nor normalised"), before + 1);
}

// -- What a material's textures ask for and the engine does not have is named.

TEST_F(GltfBoundsChecksTest, TextureSettingsTheEngineIgnoresAreNamed)
{
    const auto load = [this](const std::string& sampler, const std::string& material)
    {
        writeGltf(R"({"asset": {"version": "2.0"}, "samplers": [)" + sampler
            + R"(], "textures": [{"sampler": 0}], "materials": [)" + material
            + R"(], "nodes": [{"name": "n"}], "scenes": [{"nodes": [0]}], "scene": 0})");
        ResourceManager rm;
        return GltfLoader::load(m_gltfPath.string(), rm) != nullptr;
    };
    const std::string plainSampler =
        R"({"magFilter": 9729, "minFilter": 9987, "wrapS": 10497, "wrapT": 10497})";
    const std::string plainMaterial = R"({"normalTexture": {"index": 0}})";
    const struct
    {
        std::string sampler;
        std::string material;
        std::string named;
    } cases[] = {
        {R"({"wrapT": 33071})", plainMaterial, "clamped or mirrored texture edges"},
        {R"({"magFilter": 9728})", plainMaterial, "nearest texture filtering"},
        {plainSampler, R"({"emissiveTexture": {"index": 0, "texCoord": 1}})", "a second UV set"},
        {plainSampler, R"({"normalTexture": {"index": 0, "scale": 0.5}})", "a normal map scale"},
        {plainSampler, R"({"occlusionTexture": {"index": 0, "strength": 0.5}})",
         "an occlusion strength"},
        {plainSampler, R"({"normalTexture": {"index": 0, "extensions": {
                              "KHR_texture_transform": {"scale": [4, 4]}}}})",
         "a texture transform"},
    };
    for (const auto& c : cases)
    {
        const std::string warning = "the engine ignores " + c.named;
        const auto before = Testing::countWarningsContaining(warning);
        ASSERT_TRUE(load(c.sampler, c.material)) << c.named;
        EXPECT_EQ(Testing::countWarningsContaining(warning), before + 1) << c.named;
    }

    const auto before = Testing::countWarningsContaining("the engine ignores");
    ASSERT_TRUE(load(plainSampler, plainMaterial));
    ASSERT_TRUE(load("{}", plainMaterial));
    ASSERT_TRUE(load(R"({"magFilter": 9729, "minFilter": 9986})", plainMaterial));
    EXPECT_EQ(Testing::countWarningsContaining("the engine ignores"), before);
}

// -- Images. Buffer 1 is a 4 x 4 RGBA PNG (75 bytes), and buffer view 2 is the
// part of it that an image names.

static const char* const kPngBase64 =
    "iVBORw0KGgoAAAANSUhEUgAAAAQAAAAECAYAAACp8Z5+AAAAEklEQVR42mM4oaHx"
    "HxkzkC4AAGw4IXGxLAXgAAAAAElFTkSuQmCC";

static std::string gltfWithImages(const std::string& images, const std::string& imageView)
{
    return R"({
        "asset": {"version": "2.0"},
        "buffers": [{"byteLength": 44, "uri": "data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAABAAIAAAA="},
                    {"byteLength": 75, "uri": "data:application/octet-stream;base64,)" + std::string(kPngBase64) + R"("}],
        "bufferViews": [{"buffer": 0, "byteOffset": 0, "byteLength": 36},
                        {"buffer": 0, "byteOffset": 36, "byteLength": 6},
                        )" + imageView + R"(],
        "accessors": [{"bufferView": 0, "componentType": 5126, "type": "VEC3", "count": 3},
                      {"bufferView": 1, "componentType": 5123, "type": "SCALAR", "count": 3}],
        "images": [)" + images + R"(],
        "textures": [{"source": 0}],
        "materials": [{"pbrMetallicRoughness": {"baseColorTexture": {"index": 0}}}],
        "meshes": [{"primitives": [{"attributes": {"POSITION": 0}, "indices": 1, "material": 0}]}],
        "nodes": [{"mesh": 0}],
        "scenes": [{"nodes": [0]}],
        "scene": 0
    })";
}

static const char* const kWholePng = R"({"buffer": 1, "byteLength": 75})";
static const char* const kEmbedded = R"({"bufferView": 2, "mimeType": "image/png"})";

// 3D_E-1600.
TEST_F(GltfIndexRangeTest, EmbeddedImageOutsideItsBufferGetsTheDefaultTexture_1600)
{
    const char* const kBadViews[] = {
        R"({"buffer": 1, "byteOffset": 75, "byteLength": 16})",
        R"({"buffer": 1, "byteOffset": 8, "byteLength": 75})",
        R"({"buffer": 1, "byteOffset": 1073741824, "byteLength": 16})",
        R"({"buffer": 1, "byteOffset": 18446744073709551608, "byteLength": 16})",
        R"({"buffer": 9, "byteLength": 16})",
    };
    for (const char* view : kBadViews)
    {
        std::ofstream{m_path} << gltfWithImages(kEmbedded, view);
        ResourceManager rm;
        const auto model = GltfLoader::load(m_path.string(), rm);
        ASSERT_NE(model, nullptr) << view;
        ASSERT_EQ(model->m_textures.size(), 1u) << view;
        EXPECT_EQ(model->m_textures[0], rm.getDefaultTexture()) << view;
        EXPECT_EQ(model->getMeshCount(), 1u) << view;
    }
}

TEST_F(GltfIndexRangeTest, ModelWithOneUnreadableImageLoadsTheRest_1600)
{
    const std::string corrupt = R"({"uri": "data:image/png;base64,AAAAAAAAAAAAAAAA"}, )";
    const std::string inJson =
        R"(, {"uri": "data:image/png;base64,)" + std::string(kPngBase64) + R"("})";
    std::ofstream{m_path} << gltfWithImages(corrupt + kEmbedded + inJson, kWholePng);
    ResourceManager rm;
    const auto warningsBefore = Testing::countWarningsContaining("glTF");
    const auto model = GltfLoader::load(m_path.string(), rm);
    ASSERT_NE(model, nullptr);
    EXPECT_EQ(Testing::countWarningsContaining("glTF"), warningsBefore + 1);
    ASSERT_EQ(model->m_textures.size(), 3u);
    EXPECT_EQ(model->m_textures[0], rm.getDefaultTexture());
    for (const std::size_t i : {1u, 2u})
    {
        EXPECT_NE(model->m_textures[i], rm.getDefaultTexture()) << i;
        EXPECT_EQ(model->m_textures[i]->getWidth(), 4) << i;
    }
}

TEST_F(GltfIndexRangeTest, ImagesPastTheBudgetGetTheDefaultTexture_1600)
{
    // One of each kind: a file beside the model, in the buffer, in the JSON.
    const fs::path png = fs::path(m_path).replace_extension(".png");
    const std::string beside = R"({"uri": ")" + png.filename().string() + R"("}, )";
    const std::string inJson =
        R"(, {"uri": "data:image/png;base64,)" + std::string(kPngBase64) + R"("})";
    std::ofstream{m_path} << gltfWithImages(beside + kEmbedded + inJson, kWholePng);
    const std::array<unsigned char, 4 * 4 * 4> pixels{};
    ASSERT_NE(stbi_write_png(png.string().c_str(), 4, 4, 4, pixels.data(), 16), 0);
    const Testing::ScopedTempFiles cleanup({png.string()});

    // Each image is 4 x 4 x 4 = 64 bytes.
    for (const std::size_t fits : {0u, 1u, 2u, 3u})
    {
        ResourceManager rm;
        GltfLoadLimits limits;
        limits.maxTotalImageBytes = 64 * fits + 63;
        const auto model = GltfLoader::load(m_path.string(), rm, limits);
        ASSERT_NE(model, nullptr) << fits;
        ASSERT_EQ(model->m_textures.size(), 3u) << fits;
        for (std::size_t i = 0; i < 3; ++i)
        {
            EXPECT_EQ(model->m_textures[i] == rm.getDefaultTexture(), i >= fits)
                << "room for " << fits << ", image " << i;
        }
    }
}


// -- 3D_E-1601: a small model file must not make the loader read, recurse or
// place without bound.

TEST_F(GltfBoundsChecksTest, BufferFilesPastTheSizeLimitsRefuseTheModel_1601)
{
    std::ofstream{m_root / "a.bin", std::ios::binary} << std::string(64, 'x');
    const auto load = [this](int buffers, std::size_t perPicture, std::size_t total)
    {
        std::string list;
        for (int i = 0; i < buffers; ++i)
        {
            list += (i == 0 ? "" : ",") + std::string(R"({"uri": "a.bin", "byteLength": 64})");
        }
        writeGltf(R"({"asset": {"version": "2.0"}, "buffers": [)" + list + "]}");
        ResourceManager rm;
        GltfLoadLimits limits;
        limits.maxImageFileBytes = perPicture;
        limits.maxTotalExternalBytes = total;
        return GltfLoader::load(m_gltfPath.string(), rm, limits) != nullptr;
    };
    const std::string refused = "left out a.bin (64 bytes)";
    const auto before = Testing::countWarningsContaining(refused);
    EXPECT_TRUE(load(3, 64, 192));
    EXPECT_EQ(Testing::countWarningsContaining(refused), before);
    EXPECT_TRUE(load(1, 63, 64)) << "the limit for one file is for pictures";
    EXPECT_FALSE(load(3, 64, 191)) << "one file read three times";
    EXPECT_EQ(Testing::countWarningsContaining(refused), before + 1);
}

TEST_F(GltfBoundsChecksTest, DeeplyNestedJsonIsRefused_1601)
{
    // Brackets inside a string, after an escaped quote, are not nesting.
    const auto nested = [](std::size_t levels)
    {
        return R"({"asset": {"version": "2.0"}, "extras": {"text": "\"[[[[", "deep": )"
            + std::string(levels, '[') + std::string(levels, ']') + "}}";
    };
    const auto loadGlb = [this](std::string json)
    {
        json.resize((json.size() + 3) / 4 * 4, ' ');
        const auto jsonSize = static_cast<std::uint32_t>(json.size());
        const std::array<std::uint32_t, 5> header = {
            0x46546C67u, 2u, 20u + jsonSize, jsonSize, 0x4E4F534Au};
        const fs::path path = m_root / "test.glb";
        {
            std::ofstream out{path, std::ios::binary};
            out.write(reinterpret_cast<const char*>(header.data()), sizeof(header));
            out << json;
        }
        ResourceManager rm;
        return GltfLoader::load(path.string(), rm) != nullptr;
    };
    const auto loadGltf = [this](const std::string& json)
    {
        writeGltf(json);
        ResourceManager rm;
        return GltfLoader::load(m_gltfPath.string(), rm) != nullptr;
    };
    // The two objects round the arrays are two of the 512 levels.
    EXPECT_TRUE(loadGltf(nested(510)));
    EXPECT_TRUE(loadGlb(nested(510)));
    EXPECT_FALSE(loadGltf(nested(511)));
    EXPECT_FALSE(loadGlb(nested(511)));
}

TEST_F(GltfBoundsChecksTest, ANodeIsPlacedOnceHoweverOftenTheSceneListsIt_1601)
{
    writeGltf(R"({
        "asset": {"version": "2.0"},
        "scene": 0,
        "scenes": [{"nodes": [0, 0, 1, 2, 0]}],
        "nodes": [
            {"name": "root", "children": [1]},
            {"name": "child"},
            {"name": "second root"}
        ]
    })");
    const std::string skipped = "lists 3 node(s) already placed";
    const auto before = Testing::countWarningsContaining(skipped);
    ResourceManager rm;
    const auto model = GltfLoader::load(m_gltfPath.string(), rm);
    ASSERT_NE(model, nullptr);
    EXPECT_EQ(model->m_rootNodes, (std::vector<int>{0, 2}));
    EXPECT_EQ(Testing::countWarningsContaining(skipped), before + 1);
}

TEST_F(GltfIndexRangeTest, ImageFilesPastTheSizeLimitsGetTheDefaultTexture_1601)
{
    const fs::path png = fs::path(m_path).replace_extension(".png");
    const std::array<unsigned char, 4 * 4 * 4> pixels{};
    ASSERT_NE(stbi_write_png(png.string().c_str(), 4, 4, 4, pixels.data(), 16), 0);
    const Testing::ScopedTempFiles cleanup({png.string()});
    const std::string image = R"({"uri": ")" + png.filename().string() + R"("})";
    // Named twice in one colour space, so a second naming must not get past the limit.
    std::ofstream{m_path} << gltfWithImages(kEmbedded + (", " + image + ", " + image), kWholePng);

    const std::size_t bytes = fs::file_size(png);
    GltfLoadLimits room;
    room.maxTotalExternalBytes = bytes;
    room.maxImageFileBytes = bytes;
    GltfLoadLimits noRoomTogether = room;
    noRoomTogether.maxTotalExternalBytes = bytes - 1;
    GltfLoadLimits noRoomForOne = room;
    noRoomForOne.maxImageFileBytes = bytes - 1;
    for (const GltfLoadLimits& limits : {room, noRoomTogether, noRoomForOne})
    {
        const bool fits = limits.maxTotalExternalBytes == bytes
            && limits.maxImageFileBytes == bytes;
        ResourceManager rm;
        const auto model = GltfLoader::load(m_path.string(), rm, limits);
        ASSERT_NE(model, nullptr);
        ASSERT_EQ(model->m_textures.size(), 3u);
        EXPECT_EQ(model->m_textures[1] != rm.getDefaultTexture(), fits);
        EXPECT_EQ(model->m_textures[2] != rm.getDefaultTexture(), fits);
    }
}


// 3D_E-1757: tinygltf refuses the whole file for an image whose data URI is empty.
TEST_F(GltfIndexRangeTest, UnreadableDataUriImagesGetTheDefaultTexture_1757)
{
    const std::string images = std::string(kEmbedded)
        + R"(, {"uri": "data:image/png;base64,"})"
        + R"(, {"uri": "data:image/png;base64,A"})"
        + R"(, {"uri": "data:image/webp;base64,UklGRgAAAABXRUJQ"})"
        + R"(, {"uri": "data:image/png,plain"})";
    std::ofstream{m_path} << gltfWithImages(images, kWholePng);
    ResourceManager rm;
    const std::string unreadable = "is written in the file as text that is empty or of a kind";
    const auto before = Testing::countWarningsContaining(unreadable);
    const auto model = GltfLoader::load(m_path.string(), rm);
    ASSERT_NE(model, nullptr);
    EXPECT_EQ(Testing::countWarningsContaining(unreadable), before + 4);
    ASSERT_EQ(model->m_textures.size(), 5u);
    EXPECT_EQ(model->m_textures[0]->getWidth(), 4);
    for (std::size_t i = 1; i < 5; ++i)
    {
        EXPECT_EQ(model->m_textures[i], rm.getDefaultTexture()) << i;
    }
}

TEST_F(GltfBoundsChecksTest, AnEmptyDataUriBufferStillRefusesTheModel_1757)
{
    writeGltf(R"({"asset": {"version": "2.0"}, "buffers": [
        {"uri": "data:application/octet-stream;base64,", "byteLength": 4}]})");
    ResourceManager rm;
    EXPECT_EQ(GltfLoader::load(m_gltfPath.string(), rm), nullptr);
}


// 3D_E-1599.
TEST_F(GltfIndexRangeTest, AnEscapedImageFileNameIsDecodedBeforeTheSandboxCheck_1599)
{
    const Testing::ScopedTempDir dir("gltf_uri");
    const fs::path model = dir.path() / "model";
    fs::create_directories(model);
    const std::array<unsigned char, 4 * 4 * 4> pixels{};
    for (const fs::path& png : {model / "Base Color+100%.png", dir.path() / "outside.png"})
    {
        ASSERT_NE(stbi_write_png(png.string().c_str(), 4, 4, 4, pixels.data(), 16), 0);
    }
    std::ofstream{model / "test.gltf"} << gltfWithImages(
        R"({"uri": "Base%20Color+100%.png"}, {"uri": "%2e%2E%2foutside.png"})", kWholePng);

    ResourceManager rm;
    const auto escapes = Testing::countWarningsContaining("URI escapes asset directory");
    const auto loaded = GltfLoader::load((model / "test.gltf").string(), rm);
    ASSERT_NE(loaded, nullptr);
    ASSERT_EQ(loaded->m_textures.size(), 2u);
    EXPECT_NE(loaded->m_textures[0], rm.getDefaultTexture());
    EXPECT_EQ(loaded->m_textures[1], rm.getDefaultTexture());
    EXPECT_EQ(Testing::countWarningsContaining("URI escapes asset directory"), escapes + 1);
}


// -- 3D_E-1604: glTF shades a mesh without normals flat. A cube of eight shared
// vertices, whose one morph target moves each vertex by its own position.

static std::vector<Vertex> uploadedVertices(const Mesh& mesh)
{
    GLint vbo = 0;
    GLint bytes = 0;
    glGetVertexArrayIndexediv(mesh.getVao(), 0, GL_VERTEX_BINDING_BUFFER, &vbo);
    glGetNamedBufferParameteriv(static_cast<GLuint>(vbo), GL_BUFFER_SIZE, &bytes);
    std::vector<Vertex> vertices(static_cast<std::size_t>(bytes) / sizeof(Vertex));
    glGetNamedBufferSubData(static_cast<GLuint>(vbo), 0, bytes, vertices.data());
    return vertices;
}

class GltfFlatNormalsTest : public GltfSkinIndexTest
{
protected:
    /// Loads @a data as a mesh. The attributes and accessors are JSON; buffer
    /// view 0 is the whole of @a data.
    template <typename T>
    std::unique_ptr<Model> loadMesh(const std::vector<T>& data, const std::string& primitive,
                                    const std::string& accessors, const GltfLoadLimits& limits)
    {
        const fs::path bin = fs::path(m_path).replace_extension(".bin");
        const std::size_t bytes = data.size() * sizeof(T);
        {
            std::ofstream out{bin, std::ios::binary};
            out.write(reinterpret_cast<const char*>(data.data()),
                      static_cast<std::streamsize>(bytes));
        }
        const Testing::ScopedTempFiles cleanup({bin.string()});
        std::ofstream{m_path} << R"({
            "asset": {"version": "2.0"},
            "buffers": [{"byteLength": )" << bytes << R"(, "uri": ")"
                << bin.filename().string() << R"("}],
            "bufferViews": [{"buffer": 0, "byteLength": )" << bytes << R"(}],
            "accessors": [)" << accessors << R"(],
            "meshes": [{"primitives": [{)" << primitive << R"(}]}],
            "nodes": [{"mesh": 0}],
            "scenes": [{"nodes": [0]}],
            "scene": 0
        })";
        ResourceManager rm;
        return GltfLoader::load(m_path.string(), rm, limits);
    }

    std::unique_ptr<Model> loadCube(const GltfLoadLimits& limits)
    {
        // Floats throughout, so the indices are the bits of a float.
        std::vector<float> data;
        for (int corner = 0; corner < 8; ++corner)
        {
            for (int axis = 0; axis < 3; ++axis)
            {
                data.push_back((corner >> axis & 1) != 0 ? 1.0f : -1.0f);
            }
        }
        const std::array<std::uint32_t, 36> indices = {
            0, 2, 1, 1, 2, 3,  4, 5, 6, 5, 7, 6,  0, 1, 4, 1, 5, 4,
            2, 6, 3, 3, 6, 7,  0, 4, 2, 2, 4, 6,  1, 3, 5, 3, 7, 5};
        for (const std::uint32_t index : indices)
        {
            float bits = 0.0f;
            std::memcpy(&bits, &index, sizeof(bits));
            data.push_back(bits);
        }
        return loadMesh(data,
            R"("attributes": {"POSITION": 0}, "indices": 1, "targets": [{"POSITION": 0}])",
            R"({"bufferView": 0, "componentType": 5126, "type": "VEC3", "count": 8},
               {"bufferView": 0, "byteOffset": 96, "componentType": 5125, "type": "SCALAR",
                "count": 36})", limits);
    }
};

TEST_F(GltfFlatNormalsTest, ACubeWithoutNormalsHasThreeAtEachCorner_1604)
{
    const auto model = loadCube(GltfLoadLimits{});
    ASSERT_NE(model, nullptr);
    ASSERT_EQ(model->m_primitives.size(), 1u);
    const Mesh& mesh = *model->m_primitives[0].mesh;
    const std::vector<Vertex> vertices = uploadedVertices(mesh);
    ASSERT_EQ(vertices.size(), 36u);
    ASSERT_EQ(mesh.getMorphVertexCount(), 36);

    std::map<std::array<float, 3>, std::set<std::array<float, 3>>> normalsAtCorner;
    for (std::size_t i = 0; i < vertices.size(); ++i)
    {
        const glm::vec3& p = vertices[i].position;
        const glm::vec3& n = vertices[i].normal;
        EXPECT_FLOAT_EQ(glm::dot(n, p), 1.0f) << "faces outwards, square to its face";
        normalsAtCorner[{p.x, p.y, p.z}].insert({n.x + 0.0f, n.y + 0.0f, n.z + 0.0f});
        EXPECT_EQ(uploadedMove(mesh, 0, static_cast<int>(i)), p) << "the move of another vertex";
    }
    ASSERT_EQ(normalsAtCorner.size(), 8u);
    for (const auto& corner : normalsAtCorner)
    {
        EXPECT_EQ(corner.second.size(), 3u);
    }
}

TEST_F(GltfFlatNormalsTest, AMeshWithNoRoomForFlatNormalsIsShadedSmooth_1604)
{
    const std::string smooth = "too many triangles to shade flat";
    const auto before = Testing::countWarningsContaining(smooth);
    GltfLoadLimits vertexLimit;
    vertexLimit.maxTotalVertices = 35;
    GltfLoadLimits morphLimit;
    morphLimit.maxTotalMorphDeltas = 35;
    for (const GltfLoadLimits& limits : {vertexLimit, morphLimit})
    {
        const auto model = loadCube(limits);
        ASSERT_NE(model, nullptr);
        ASSERT_EQ(model->m_primitives.size(), 1u);
        EXPECT_EQ(uploadedVertices(*model->m_primitives[0].mesh).size(), 8u);
    }
    EXPECT_EQ(Testing::countWarningsContaining(smooth), before + 2);
}


// 3D_E-1646: the shaders divide by a normal's length.
TEST_F(GltfFlatNormalsTest, AFileNormalWithNoDirectionIsReplaced_1646)
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    const std::vector<float> data = {
        0, 0, 0,  1, 0, 0,  0, 1, 0,  0, 0, 0,  1, 0, 0,  0, 1, 0,   // positions
        0, 0, 0,  nan, 0, 1,  0, 0.6f, 0.8f,  0, 0, 0,  inf, 0, 0,   // one normal short
    };
    const auto model = loadMesh(data, R"("attributes": {"POSITION": 0, "NORMAL": 1})",
        R"({"bufferView": 0, "componentType": 5126, "type": "VEC3", "count": 6},
           {"bufferView": 0, "byteOffset": 72, "componentType": 5126, "type": "VEC3",
            "count": 5})", GltfLoadLimits{});
    ASSERT_NE(model, nullptr);
    ASSERT_EQ(model->m_primitives.size(), 1u);
    const std::vector<Vertex> vertices = uploadedVertices(*model->m_primitives[0].mesh);
    ASSERT_EQ(vertices.size(), 6u);
    for (std::size_t i = 0; i < vertices.size(); ++i)
    {
        const glm::vec3 want = i == 2 ? glm::vec3(0.0f, 0.6f, 0.8f) : glm::vec3(0.0f, 0.0f, 1.0f);
        EXPECT_EQ(vertices[i].normal, want) << i;
        EXPECT_NEAR(glm::length(vertices[i].tangent), 1.0f, 1e-5f) << i;
    }
}


// 3D_E-1369.
TEST_F(GltfClipValuesTest, AnimationOfANodeThatIsNoJointIsNamed_1369)
{
    const std::string warning = "1 animation channel(s) move a node that is no joint";
    const auto before = Testing::countWarningsContaining(warning);
    const std::string accessor = R"("componentType": 5126, "type": "VEC3", "count": 3)";
    const std::vector<float> moves(9, 1.0f);
    auto model = loadChannel(moves, accessor, R"("node": 1, "path": "translation")", "LINEAR");
    ASSERT_NE(model, nullptr);
    EXPECT_EQ(model->m_animationClips.size(), 1u);
    EXPECT_EQ(Testing::countWarningsContaining(warning), before);
    model = loadChannel(moves, accessor, R"("node": 0, "path": "translation")", "LINEAR");
    ASSERT_NE(model, nullptr);
    EXPECT_TRUE(model->m_animationClips.empty());
    EXPECT_EQ(Testing::countWarningsContaining(warning), before + 1);
}

/// Writes a .glb of this JSON and binary part, both at a multiple of four bytes.
static void writeGlb(const fs::path& path, std::string json, const std::string& binary)
{
    json.resize((json.size() + 3) / 4 * 4, ' ');
    const auto jsonSize = static_cast<std::uint32_t>(json.size());
    const auto binarySize = static_cast<std::uint32_t>(binary.size());
    const std::array<std::uint32_t, 5> header = {
        0x46546C67u, 2u, 28u + jsonSize + binarySize, jsonSize, 0x4E4F534Au};
    const std::array<std::uint32_t, 2> binaryHeader = {binarySize, 0x004E4942u};
    std::ofstream out{path, std::ios::binary};
    out.write(reinterpret_cast<const char*>(header.data()), sizeof(header));
    out << json;
    out.write(reinterpret_cast<const char*>(binaryHeader.data()), sizeof(binaryHeader));
    out << binary;
}

TEST_F(GltfBoundsChecksTest, AFileThatMakesTheLibraryThrowIsRefused_1601)
{
    const fs::path path = m_root / "test.glb";
    writeGlb(path, R"({"asset": {"version": "2.0"}, "buffers": [{"byteLength": 0}]})", "four");
    ResourceManager rm;
    std::unique_ptr<Model> model;
    EXPECT_NO_THROW(model = GltfLoader::load(path.string(), rm));
    EXPECT_EQ(model, nullptr);
}

TEST_F(GltfBoundsChecksTest, OnlyOneBufferMayBeTheBinaryPart_1601)
{
    const auto load = [this](const std::string& buffers)
    {
        const fs::path path = m_root / "test.glb";
        writeGlb(path, R"({"asset": {"version": "2.0"}, "buffers": [)" + buffers + "]}", "four");
        ResourceManager rm;
        return GltfLoader::load(path.string(), rm) != nullptr;
    };
    const std::string binary = R"({"byteLength": 4})";
    const std::string text =
        R"({"byteLength": 4, "uri": "data:application/octet-stream;base64,AAAAAA=="})";
    EXPECT_TRUE(load(binary + ", " + text));
    EXPECT_FALSE(load(binary + ", " + binary));
    EXPECT_FALSE(load(binary + R"(, {"byteLength": 4, "uri": ""})"));
}

/// A model of @a nodes nodes that all show one mesh of @a parts empty primitives.
static std::string gltfWithRepeatedMesh(std::size_t nodes, std::size_t parts)
{
    const auto repeat = [](const std::string& item, std::size_t count)
    {
        std::string list = item;
        for (std::size_t i = 1; i < count; ++i)
        {
            list += "," + item;
        }
        return list;
    };
    return R"({"asset": {"version": "2.0"}, "meshes": [{"primitives": [)"
        + repeat(R"({"attributes": {}})", parts) + R"(]}], "nodes": [)"
        + repeat(R"({"mesh": 0})", nodes) + "]}";
}

TEST_F(GltfBoundsChecksTest, AModelThatPlacesTooManyPartsIsRefused_1601)
{
    const auto load = [this](std::size_t nodes, std::size_t parts, const GltfLoadLimits& limits)
    {
        writeGltf(gltfWithRepeatedMesh(nodes, parts));
        ResourceManager rm;
        return GltfLoader::load(m_gltfPath.string(), rm, limits) != nullptr;
    };
    GltfLoadLimits limits;
    limits.maxPlacedParts = 12;
    EXPECT_TRUE(load(3, 3, limits)) << "3 nodes, and 3 parts on each";
    limits.maxPlacedParts = 11;
    EXPECT_FALSE(load(3, 3, limits));
    EXPECT_FALSE(load(1, 12, limits)) << "more parts than may be placed";
    // A file of 30 kB that would place 1,000,000.
    EXPECT_FALSE(load(1000, 1000, GltfLoadLimits{}));
}

TEST_F(GltfBoundsChecksTest, AFileOfTooManyListsIsRefusedBeforeItIsParsed_1601)
{
    writeGltf(gltfWithRepeatedMesh(3, 3));
    ResourceManager rm;
    GltfLoadLimits limits;
    // The file, its asset, four lists or objects round the parts and the nodes,
    // two for each part and one for each node.
    limits.maxJsonLists = 15;
    EXPECT_NE(GltfLoader::load(m_gltfPath.string(), rm, limits), nullptr);
    limits.maxJsonLists = 14;
    EXPECT_EQ(GltfLoader::load(m_gltfPath.string(), rm, limits), nullptr);
}

TEST_F(GltfBoundsChecksTest, AFileOfTooManyValuesIsRefusedBeforeItIsParsed_1601)
{
    // Four numbers, and commas in a text, which do not count.
    writeGltf(R"({"asset": {"version": "2.0", "extras": [0, 0, 0, 0], "copyright": ",\",,"}})");
    ResourceManager rm;
    GltfLoadLimits limits;
    limits.maxJsonCommas = 5;
    EXPECT_NE(GltfLoader::load(m_gltfPath.string(), rm, limits), nullptr);
    limits.maxJsonCommas = 4;
    EXPECT_EQ(GltfLoader::load(m_gltfPath.string(), rm, limits), nullptr);
}

TEST_F(GltfIndexRangeTest, IndicesOfSkippedPartsCountTowardsTheLimit_1601)
{
    // Three primitives share the indices 0, 1, 7 of a mesh of three vertices.
    std::string gltf = gltfTriangleWithIndices(
        "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAABAAcAAAA=");
    const std::string part = R"({"attributes": {"POSITION": 0}, "indices": 1})";
    ASSERT_NE(gltf.find(part), std::string::npos);
    gltf.insert(gltf.find(part), part + "," + part + ",");
    std::ofstream{m_path} << gltf;
    ResourceManager rm;
    GltfLoadLimits limits;
    limits.maxTotalIndices = 9;
    EXPECT_NE(GltfLoader::load(m_path.string(), rm, limits), nullptr);
    limits.maxTotalIndices = 8;
    EXPECT_EQ(GltfLoader::load(m_path.string(), rm, limits), nullptr);
}

TEST_F(GltfClipValuesTest, AnAnimationPastTheLimitDoesNotPlayAtAll_1601)
{
    const std::string warning = "1 animation(s) do not play";
    const auto before = Testing::countWarningsContaining(warning);
    for (const bool fits : {true, false})
    {
        GltfLoadLimits limits;
        // Two channels of three key times and three moves or sizes.
        limits.maxTotalAnimationNumbers = fits ? 24 : 23;
        const auto model = loadChannel(std::vector<float>(9, 1.0f),
            R"("componentType": 5126, "type": "VEC3", "count": 3)",
            R"("node": 1, "path": "translation")", "LINEAR", 0, limits,
            R"("node": 1, "path": "scale")");
        ASSERT_NE(model, nullptr);
        EXPECT_EQ(model->m_animationClips.size(), fits ? 1u : 0u);
    }
    EXPECT_EQ(Testing::countWarningsContaining(warning), before + 1);
}

TEST_F(GltfIndexRangeTest, AnExrFileIsMeasuredBeforeItIsDecoded_1601)
{
    // A real 2 x 3 image whose header is changed to say 4000 x 4000.
    std::string bytes;
    {
        std::ifstream in(std::string(VESTIGE_TEXTURE_FIXTURES_DIR) + "/hdr_2x3.exr",
                         std::ios::binary);
        bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    const std::string name("dataWindow\0box2i\0", 17);
    const std::size_t at = bytes.find(name);
    ASSERT_NE(at, std::string::npos);
    const std::array<std::int32_t, 4> window = {0, 0, 3999, 3999};
    std::memcpy(&bytes[at + name.size() + 4], window.data(), sizeof(window));

    const fs::path exr = fs::path(m_path).replace_extension(".exr");
    const Testing::ScopedTempFiles cleanup({exr.string()});
    std::ofstream(exr, std::ios::binary) << bytes;
    std::ofstream{m_path} << gltfWithImages(
        R"({"uri": ")" + exr.filename().string() + R"("})", kWholePng);

    const std::string leftOut = exr.filename().string() + " (4000x4000)";
    const auto before = Testing::countWarningsContaining(leftOut);
    ResourceManager rm;
    GltfLoadLimits limits;
    limits.maxTotalImageBytes = std::size_t{4000} * 4000 * 8 - 1;
    const auto model = GltfLoader::load(m_path.string(), rm, limits);
    ASSERT_NE(model, nullptr);
    ASSERT_EQ(model->m_textures.size(), 1u);
    EXPECT_EQ(model->m_textures[0], rm.getDefaultTexture());
    EXPECT_EQ(Testing::countWarningsContaining(leftOut), before + 1);
}

// JSON may write any character as a code, and a slash with a backslash before it.
TEST_F(GltfBoundsChecksTest, ADataUriWithEscapedSlashesIsNotEmpty_1757)
{
    // Four bytes of 255. An escaped quote in a name must not hide the URI.
    writeGltf(R"({"asset": {"version": "2.0"}, "buffers": [{"name": "a \" b", "byteLength": 4,
        "uri": "data:application\/octet-stream;base64,\/\/\/\/\/w=="}]})");
    ResourceManager rm;
    EXPECT_NE(GltfLoader::load(m_gltfPath.string(), rm), nullptr);
}

TEST_F(GltfIndexRangeTest, AnEmptyDataUriIsFoundHoweverItIsWritten_1757)
{
    std::string codes;
    for (const char c : std::string("data:image/png;base64,"))
    {
        std::array<char, 8> code{};
        std::snprintf(code.data(), code.size(), "\\u%04x", static_cast<unsigned int>(c));
        codes += code.data();
    }
    std::ofstream{m_path} << gltfWithImages(std::string(kEmbedded)
        + R"(, {"uri": "data:image\/png;base64,"}, {"uri": ")" + codes + R"("})", kWholePng);
    ResourceManager rm;
    const auto model = GltfLoader::load(m_path.string(), rm);
    ASSERT_NE(model, nullptr);
    ASSERT_EQ(model->m_textures.size(), 3u);
    EXPECT_NE(model->m_textures[0], rm.getDefaultTexture());
    EXPECT_EQ(model->m_textures[1], rm.getDefaultTexture());
    EXPECT_EQ(model->m_textures[2], rm.getDefaultTexture());
}

TEST_F(GltfBoundsChecksTest, ABufferFileNameKeepsItsPlus_1599)
{
    std::ofstream{m_root / "base +mesh.bin", std::ios::binary} << "four";
    writeGltf(R"({"asset": {"version": "2.0"},
        "buffers": [{"uri": "base%20+mesh.bin", "byteLength": 4}]})");
    ResourceManager rm;
    EXPECT_NE(GltfLoader::load(m_gltfPath.string(), rm), nullptr);
}

TEST_F(GltfBoundsChecksTest, ARootIsLeftOutOnlyWhenAnotherRootReachesIt_1601)
{
    const auto rootsOf = [this](const std::string& nodes, const std::string& scene)
    {
        writeGltf(R"({"asset": {"version": "2.0"}, "nodes": [)" + nodes
            + R"(], "scenes": [{"nodes": [)" + scene + "]}]}");
        ResourceManager rm;
        const auto model = GltfLoader::load(m_gltfPath.string(), rm);
        return model ? model->m_rootNodes : std::vector<int>{-1};
    };
    const std::string chain = R"({"children": [1]}, {"children": [2]}, {"name": "last"})";
    EXPECT_EQ(rootsOf(chain, "1"), std::vector<int>{1}) << "its parent is outside the scene";
    EXPECT_EQ(rootsOf(chain, "2, 1"), std::vector<int>{1});
    EXPECT_EQ(rootsOf(chain, "2, 0"), std::vector<int>{0}) << "reached through node 1";
    const std::string ring = R"({"children": [1]}, {"children": [0]})";
    EXPECT_EQ(rootsOf(ring, "0, 1"), std::vector<int>{0});
}

}  // namespace Vestige::GltfBoundsChecks::Test
