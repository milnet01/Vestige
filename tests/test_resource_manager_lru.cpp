// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_resource_manager_lru.cpp
/// @brief Phase 10.9 Slice 13 Pe5 — pin LRU eviction + cache-limit contract.
///
/// The LRU helpers (`touchCache`, `insertAndEnforceCache`,
/// `enforceCacheLimit`) live in `engine/resource/lru_cache.h` so that
/// the eviction logic can be exercised against a non-GL value type
/// (the tests use `int` as a stand-in for `Mesh` / `Texture` /
/// `Model`, which all need a live OpenGL context for `upload()`).
///
/// Also covers the public ResourceManager setters/getters (limits and
/// `clearAll`) that don't touch the asset payload.

#include <gtest/gtest.h>
#include "resource/resource_manager.h"
#include "resource/lru_cache.h"
#include "resource/model.h"
#include "gl_test_fixture.h"
#include "test_helpers.h"

#include <stb_image_write.h>

#include <cstdint>
#include <filesystem>
#include <fstream>

namespace Vestige::ResourceManagerLru::Test
{

// -- Public ResourceManager surface (no GL needed) --------------------------

// Slice 18 Ts4: dropped `DefaultLimitsAreSetFromConstants` — it
// asserted a thin accessor returned its named-constant initialiser;
// no failure mode short of someone changing the constant itself.
// Numeric-value pin (catching drift in the constants) lives in
// `DefaultLimitsAreReasonable` below.

TEST(ResourceManagerLruTest, DefaultLimitsAreReasonable)
{
    ResourceManager rm;
    // Pin the actual numeric defaults so a constant drift is visible
    // in the test diff, not just deferred to the next observer.
    EXPECT_EQ(rm.getTextureCacheLimit(), 1024u);
    EXPECT_EQ(rm.getMeshCacheLimit(),     512u);
    EXPECT_EQ(rm.getModelCacheLimit(),    128u);
}

TEST(ResourceManagerLruTest, SetCacheLimitRoundTrips)
{
    ResourceManager rm;
    rm.setTextureCacheLimit(7);
    rm.setMeshCacheLimit(11);
    rm.setModelCacheLimit(13);
    EXPECT_EQ(rm.getTextureCacheLimit(), 7u);
    EXPECT_EQ(rm.getMeshCacheLimit(),    11u);
    EXPECT_EQ(rm.getModelCacheLimit(),   13u);
}

// -- LRU helper template (Cache<int> as stand-in for Mesh/Texture/Model) ---

namespace
{
struct LruFixture
{
    Cache<int> cache;
    std::list<std::string> order;
};

// Convenience: insert key=value with limit, return the shared_ptr stored.
std::shared_ptr<int> insert(LruFixture& f, const std::string& key, int v, size_t limit)
{
    auto p = std::make_shared<int>(v);
    insertAndEnforceCache(f.cache, f.order, key, p, limit);
    return p;
}
}  // namespace

TEST(LruCacheHelpers, BelowLimitNoEviction)
{
    LruFixture f;
    auto a = insert(f, "a", 1, 8);
    auto b = insert(f, "b", 2, 8);
    auto c = insert(f, "c", 3, 8);
    EXPECT_EQ(f.cache.size(), 3u);
    EXPECT_TRUE(f.cache.count("a"));
    EXPECT_TRUE(f.cache.count("b"));
    EXPECT_TRUE(f.cache.count("c"));
}

TEST(LruCacheHelpers, OverLimitEvictsLeastRecentlyUsed)
{
    LruFixture f;
    // Insert two; cap = 2.
    insert(f, "a", 1, 2);   // dropped immediately → use_count goes to 1.
    insert(f, "b", 2, 2);
    EXPECT_EQ(f.cache.size(), 2u);

    // Inserting "c" pushes size to 3 → eviction loop fires → "a" (LRU)
    // is evictable (use_count == 1) → cache size returns to 2.
    insert(f, "c", 3, 2);
    EXPECT_EQ(f.cache.size(), 2u);
    EXPECT_FALSE(f.cache.count("a"));  // Evicted.
    EXPECT_TRUE (f.cache.count("b"));
    EXPECT_TRUE (f.cache.count("c"));
}

TEST(LruCacheHelpers, EvictionSkipsHeldEntries_SoftCap)
{
    LruFixture f;
    auto a = insert(f, "a", 1, 1);  // Held externally.
    auto b = insert(f, "b", 2, 1);  // Held externally.
    auto c = insert(f, "c", 3, 1);  // Held externally.

    // Cap is 1 but every entry has use_count > 1 → soft-cap exceeded.
    EXPECT_EQ(f.cache.size(), 3u);
    EXPECT_TRUE(f.cache.count("a"));
    EXPECT_TRUE(f.cache.count("b"));
    EXPECT_TRUE(f.cache.count("c"));
}

TEST(LruCacheHelpers, CacheHitTouchBumpsRecency)
{
    LruFixture f;
    insert(f, "a", 1, 2);  // dropped — refcount 1.
    insert(f, "b", 2, 2);  // dropped.

    // Touch "a" → moves to MRU. Now "b" is LRU.
    {
        auto it = f.cache.find("a");
        ASSERT_NE(it, f.cache.end());
        touchCache(f.cache, f.order, it);
    }

    // Insert "c" → eviction kicks in. LRU is now "b" (because we touched a).
    insert(f, "c", 3, 2);

    EXPECT_EQ(f.cache.size(), 2u);
    EXPECT_TRUE (f.cache.count("a"));   // Saved by the touch.
    EXPECT_FALSE(f.cache.count("b"));   // Evicted.
    EXPECT_TRUE (f.cache.count("c"));
}

TEST(LruCacheHelpers, EnforceCacheLimitTightensRetroactively)
{
    LruFixture f;
    insert(f, "a", 1, 8);
    insert(f, "b", 2, 8);
    insert(f, "c", 3, 8);
    EXPECT_EQ(f.cache.size(), 3u);

    enforceCacheLimit(f.cache, f.order, 1);
    EXPECT_EQ(f.cache.size(), 1u);
    // The MRU entry survives ("c" was the last inserted).
    EXPECT_TRUE(f.cache.count("c"));
}

TEST(LruCacheHelpers, ReinsertExistingKeyDoesNotEvict)
{
    LruFixture f;
    // No handle is kept, so an eviction could take either.
    insert(f, "a", 1, 2);
    insert(f, "b", 2, 2);

    // Re-inserting "a" replaces its value and makes it the most recent. A
    // second place in the order list would let a later eviction drop it early.
    insert(f, "a", 99, 2);
    EXPECT_EQ(f.order, (std::list<std::string>{"a", "b"}));
    EXPECT_EQ(f.cache.size(), 2u);
    EXPECT_TRUE(f.cache.count("a"));
    EXPECT_TRUE(f.cache.count("b"));
    EXPECT_EQ(*f.cache["a"].value, 99);
}

// -- ResourceManager setter retroactive eviction (no GL — empty cache) ----

// Slice 18 Ts1 cleanup: renamed from `*IsNoOp` — without a GL context
// these tests can't populate the cache, so the *retroactive-eviction*
// half of the setter contract is exercised at engine launch. Here we
// pin only that the setters / clearAll don't crash on a fresh manager.
TEST(ResourceManagerLruTest, SetterOnEmptyCacheDoesNotCrash)
{
    ResourceManager rm;
    rm.setTextureCacheLimit(0);
    rm.setMeshCacheLimit(0);
    rm.setModelCacheLimit(0);
    EXPECT_EQ(rm.getTextureCount(), 0u);
    EXPECT_EQ(rm.getMeshCount(), 0u);
}

TEST(ResourceManagerLruTest, ClearAllOnEmptyCacheDoesNotCrash)
{
    ResourceManager rm;
    rm.clearAll();
    EXPECT_EQ(rm.getTextureCount(), 0u);
    EXPECT_EQ(rm.getMeshCount(), 0u);
}

// 3D_E-0874 — the plane cache key was the size cut to a whole number, so a
// 0.5 plane and a 0.9 plane were one mesh. Needs a GL context: a mesh uploads.
class ResourceManagerPlaneMeshTest : public ::Vestige::Test::GLTestFixture {};

TEST_F(ResourceManagerPlaneMeshTest, PlanesOfDifferentSizeAreDifferentMeshes_0874)
{
    ResourceManager rm;
    const auto half = rm.getPlaneMesh(0.5f);
    const auto most = rm.getPlaneMesh(0.9f);
    ASSERT_NE(half, nullptr);
    ASSERT_NE(most, nullptr);
    EXPECT_NE(half, most) << "a 0.9 plane was served the cached 0.5 plane";
    EXPECT_EQ(rm.getPlaneMesh(0.5f), half) << "the same size missed the cache";

    // A saved scene names a mesh by its key: the key must lead back to it.
    EXPECT_EQ(rm.getMeshByKey(rm.findMeshKey(most)), most);
    // Whole sizes keep the key older scenes saved.
    EXPECT_EQ(rm.findMeshKey(rm.getPlaneMesh(30.0f)), "__builtin_plane_30");
}

TEST_F(ResourceManagerPlaneMeshTest, PlaneKeyWithAnUnusableSizeGivesTheDefaultPlane)
{
    ResourceManager rm;
    const auto usual = rm.getPlaneMesh();
    for (const char* size : {"nan", "inf", "-5", "0"})
    {
        EXPECT_EQ(rm.getMeshByKey(std::string("__builtin_plane_") + size), usual) << size;
    }
}

// findMeshKey answers from a table built on its first call after a change.
TEST_F(ResourceManagerPlaneMeshTest, MeshKeysFollowEveryChangeOfTheCache)
{
    ResourceManager rm;
    const auto cube = rm.getCubeMesh();
    EXPECT_EQ(rm.findMeshKey(cube), "__builtin_cube");
    const auto wedge = rm.getWedgeMesh();
    EXPECT_EQ(rm.findMeshKey(wedge), "__builtin_wedge") << "added after the first lookup";
    rm.clearAll();
    EXPECT_EQ(rm.findMeshKey(cube), "") << "no longer in the cache";
    EXPECT_EQ(rm.findMeshKey(nullptr), "");
}

namespace
{

/// The same address, owning nothing, so that a cache may evict what it names.
template <typename T>
std::shared_ptr<T> addressOf(const std::shared_ptr<T>& held)
{
    return std::shared_ptr<T>(std::shared_ptr<void>(), held.get());
}

/// Writes a one-pixel PNG.
bool writePixel(const std::filesystem::path& file)
{
    const std::uint8_t pixel[4] = {128, 128, 128, 255};
    return stbi_write_png(file.string().c_str(), 1, 1, 4, pixel, 4) != 0;
}

/// Writes a glTF file with one triangle.
void writeTriangleModel(const std::filesystem::path& file)
{
    std::ofstream{file} << R"({
        "asset": {"version": "2.0"},
        "buffers": [{"byteLength": 44, "uri": "data:application/octet-stream;base64,AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAABAAIAAAA="}],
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

}  // namespace

// Each test looks something up, changes the cache one way, and looks again.
TEST_F(ResourceManagerPlaneMeshTest, TextureKeysFollowATextureLoadedLater)
{
    const Testing::ScopedTempDir dir("lru_texture");
    ASSERT_TRUE(writePixel(dir.path() / "a.png"));
    ASSERT_TRUE(writePixel(dir.path() / "b.png"));
    ResourceManager rm;
    const auto first = rm.loadTexture((dir.path() / "a.png").string());
    EXPECT_NE(rm.findTexturePath(first).find("a.png"), std::string::npos);

    const auto second = rm.loadTexture((dir.path() / "b.png").string());

    EXPECT_NE(rm.findTexturePath(second).find("b.png"), std::string::npos);
}

TEST_F(ResourceManagerPlaneMeshTest, MeshKeysFollowAModelLoadedLater)
{
    const Testing::ScopedTempDir dir("lru_model");
    writeTriangleModel(dir.path() / "tri.gltf");
    ResourceManager rm;
    EXPECT_EQ(rm.findMeshKey(rm.getCubeMesh()), "__builtin_cube");

    const auto model = rm.loadModel((dir.path() / "tri.gltf").string());

    ASSERT_NE(model, nullptr);
    ASSERT_EQ(model->m_primitives.size(), 1u);
    EXPECT_NE(rm.findMeshKey(model->m_primitives[0].mesh).find("tri.gltf"), std::string::npos);
}

TEST_F(ResourceManagerPlaneMeshTest, TextureKeysFollowASmallerLimit)
{
    const Testing::ScopedTempDir dir("lru_texture_limit");
    ASSERT_TRUE(writePixel(dir.path() / "a.png"));
    ResourceManager rm;
    const auto evicted = addressOf(rm.loadTexture((dir.path() / "a.png").string()));
    ASSERT_NE(rm.findTexturePath(evicted), "");

    rm.setTextureCacheLimit(0);

    ASSERT_EQ(rm.getTextureCount(), 0u);
    EXPECT_EQ(rm.findTexturePath(evicted), "");
}

TEST_F(ResourceManagerPlaneMeshTest, MeshKeysFollowASmallerMeshLimit)
{
    ResourceManager rm;
    const auto evicted = addressOf(rm.getCubeMesh());
    ASSERT_NE(rm.findMeshKey(evicted), "");

    rm.setMeshCacheLimit(0);

    ASSERT_EQ(rm.getMeshCount(), 0u);
    EXPECT_EQ(rm.findMeshKey(evicted), "");
}

TEST_F(ResourceManagerPlaneMeshTest, MeshKeysFollowASmallerModelLimit)
{
    const Testing::ScopedTempDir dir("lru_model_limit");
    writeTriangleModel(dir.path() / "tri.gltf");
    ResourceManager rm;
    auto model = rm.loadModel((dir.path() / "tri.gltf").string());
    ASSERT_NE(model, nullptr);
    ASSERT_EQ(model->m_primitives.size(), 1u);
    const auto part = addressOf(model->m_primitives[0].mesh);
    model.reset();
    ASSERT_NE(rm.findMeshKey(part), "");

    rm.setModelCacheLimit(0);

    EXPECT_EQ(rm.findMeshKey(part), "");
}

// 3D_E-1432: a scene holds a model's mesh, not the model. Dropping the model
// left the mesh without a key, and the next save lost it.
TEST_F(ResourceManagerPlaneMeshTest, AModelWhoseMeshIsInUseKeepsItsKey_1432)
{
    const Testing::ScopedTempDir dir("lru_model_in_use");
    writeTriangleModel(dir.path() / "used.gltf");
    writeTriangleModel(dir.path() / "next.gltf");
    ResourceManager rm;
    rm.setModelCacheLimit(1);
    auto part = rm.loadModel((dir.path() / "used.gltf").string())->m_primitives[0].mesh;

    const auto next = rm.loadModel((dir.path() / "next.gltf").string());

    ASSERT_NE(next, nullptr);
    EXPECT_NE(rm.findMeshKey(part).find("used.gltf"), std::string::npos);

    const auto address = addressOf(part);
    part.reset();
    rm.setModelCacheLimit(1);
    EXPECT_EQ(rm.findMeshKey(address), "") << "unused, it makes room as before";
}

}  // namespace Vestige::ResourceManagerLru::Test
