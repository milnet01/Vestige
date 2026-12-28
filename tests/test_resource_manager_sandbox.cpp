// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_resource_manager_sandbox.cpp
/// @brief Phase 10.9 Slice 5 D1 — pin ResourceManager's path-sandbox choke-point.
///
/// The tests that load a file need a GL context, because an accepted file is
/// uploaded; the others do not.

#include <gtest/gtest.h>

#include <stdexcept>
#include "resource/resource_manager.h"

#include <filesystem>
#include <fstream>
#include <string>

#include "gl_test_fixture.h"
#include "test_helpers.h"

namespace fs = std::filesystem;

namespace Vestige::ResourceManagerSandbox::Test
{

class ResourceManagerSandboxTest : public ::testing::Test
{
protected:
    fs::path m_root;

    void SetUp() override
    {
        // Unique per-process + per-test so parallel `ctest -j` runs
        // don't collide on the temp dir.
        m_root = fs::temp_directory_path()
               / ("vestige_rm_sandbox_test_" + Testing::vestigeTestStamp());
        std::error_code ec;
        fs::remove_all(m_root, ec);
        fs::create_directories(m_root / "assets");
        std::ofstream{m_root / "assets" / "ok.txt"} << "ok";
    }

    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(m_root, ec);
    }
};

TEST_F(ResourceManagerSandboxTest, GetSandboxRootsStartsEmpty_D1)
{
    ResourceManager rm;
    EXPECT_TRUE(rm.getSandboxRoots().empty());
}

TEST_F(ResourceManagerSandboxTest, SetSandboxRootsRecordsRoots_D1)
{
    ResourceManager rm;
    rm.setSandboxRoots({m_root / "assets"});
    ASSERT_EQ(rm.getSandboxRoots().size(), 1u);
    EXPECT_EQ(rm.getSandboxRoots()[0], m_root / "assets");
}

/// Needs GL: only a file that loads when it is allowed shows that the sandbox,
/// and not the loader, refused it.
class ResourceManagerSandboxLoadTest : public ::Vestige::Test::GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        for (const char* folder : {"assets", "outside"})
        {
            fs::create_directories(m_temp.path() / folder);
            std::ofstream{m_temp.path() / folder / "triangle.obj"}
                << "v 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n";
            std::ofstream{m_temp.path() / folder / "scene.gltf"}
                << R"({"asset": {"version": "2.0"}, "nodes": [{"name": "Root"}],
                       "scenes": [{"nodes": [0]}], "scene": 0})";
        }
        m_resources.setSandboxRoots({m_temp.path() / "assets"});
    }

    std::string pathOf(const char* folder, const char* name) const
    {
        return (m_temp.path() / folder / name).string();
    }

    Testing::ScopedTempDir m_temp{"rm_sandbox_load"};
    ResourceManager m_resources;
};

TEST_F(ResourceManagerSandboxLoadTest, MeshLoadsOnlyFromInsideTheRoot_D1)
{
    EXPECT_NE(m_resources.loadMesh(pathOf("assets", "triangle.obj")), nullptr);
    EXPECT_EQ(m_resources.loadMesh(pathOf("outside", "triangle.obj")), nullptr);
}

TEST_F(ResourceManagerSandboxLoadTest, ModelLoadsOnlyFromInsideTheRoot_D1)
{
    EXPECT_NE(m_resources.loadModel(pathOf("assets", "scene.gltf")), nullptr);
    EXPECT_EQ(m_resources.loadModel(pathOf("outside", "scene.gltf")), nullptr);
}

// Slice 18 Ts1 cleanup: renamed from `NoSandboxConfiguredAcceptsAnyPath_D1`
// — the body cannot distinguish "sandbox accepted then loader rejected"
// from "sandbox rejected" because both yield nullptr. This test pins
// only that the no-sandbox state is preserved across a load attempt.
TEST_F(ResourceManagerSandboxTest, NoSandboxConfiguredPreservesEmptyRoots_D1)
{
    ResourceManager rm;
    EXPECT_TRUE(rm.getSandboxRoots().empty());
    auto mesh = rm.loadMesh((m_root / "assets" / "ok.txt").string());
    EXPECT_EQ(mesh, nullptr);
    EXPECT_TRUE(rm.getSandboxRoots().empty());
}

// No red run: the symptom is the harm, a scene key that allocates until memory
// runs out. This locks the bound instead.
TEST(BuiltinMeshKey, SegmentCountIsBounded)
{
    EXPECT_EQ(ResourceManager::parseBuiltinSegmentCount("32"), 32u);
    EXPECT_EQ(ResourceManager::parseBuiltinSegmentCount("1"), 1u);
    EXPECT_EQ(ResourceManager::parseBuiltinSegmentCount("1024"), 1024u);
    EXPECT_THROW(ResourceManager::parseBuiltinSegmentCount("0"), std::out_of_range);
    EXPECT_THROW(ResourceManager::parseBuiltinSegmentCount("-1"), std::out_of_range);
    EXPECT_THROW(ResourceManager::parseBuiltinSegmentCount("1025"), std::out_of_range);
    EXPECT_THROW(ResourceManager::parseBuiltinSegmentCount("99999999999"), std::out_of_range);
    EXPECT_THROW(ResourceManager::parseBuiltinSegmentCount("wide"), std::invalid_argument);
}

}  // namespace Vestige::ResourceManagerSandbox::Test
