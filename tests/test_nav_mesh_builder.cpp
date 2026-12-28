// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_nav_mesh_builder.cpp
/// @brief Baking a navmesh from a scene's meshes reads their real vertex
///        positions back from the GPU (3D_E-0874).
///
/// Contract: a 20 m x 20 m floor on a MeshRenderer bakes to a navmesh lying
/// on that floor (y = 0) and reaching close to its edges. The walkable area
/// stops one agent radius short of each edge, so "close" allows 2 m.

#include "core/logger.h"
#include "gl_test_fixture.h"
#include "navigation/nav_mesh_builder.h"
#include "navigation/nav_mesh_overlay_cache.h"
#include "renderer/mesh.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"

#include <DetourAlloc.h>
#include <DetourNavMesh.h>
#include <glad/gl.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <vector>

using namespace Vestige;
using Vestige::Test::GLTestFixture;

class NavMeshBuilderTest : public GLTestFixture
{
};

namespace
{

/// A square floor at the origin, `halfSize` metres from middle to edge.
NavMeshGeometry floorGeometry(float halfSize)
{
    NavMeshGeometry geometry;
    NavMeshGeometry::MeshData mesh;
    mesh.positions = {{-halfSize, 0.0f, -halfSize}, {-halfSize, 0.0f, halfSize},
                      {halfSize, 0.0f, halfSize}, {halfSize, 0.0f, -halfSize}};
    mesh.indices = {0, 1, 2, 0, 2, 3};
    geometry.meshes.push_back(mesh);
    geometry.instances.push_back({0, glm::mat4(1.0f)});
    return geometry;
}

/// True when the bake was refused with a reason, before Recast ran.
bool isRefused(const NavMeshGeometry& geometry, const NavMeshBuildConfig& config)
{
    Logger::clearEntries();
    if (buildNavMesh(geometry, config).navMesh)
    {
        return false;
    }
    const auto entries = Logger::getEntries();
    return std::any_of(entries.begin(), entries.end(), [](const LogEntry& entry)
    {
        return entry.level == LogLevel::Error
            && entry.message.find("Not built: ") != std::string::npos;
    });
}

} // namespace

TEST(NavMeshSettings, UnusableSettingsAreRefused_1531)
{
    const NavMeshGeometry floor = floorGeometry(5.0f);
    ASSERT_TRUE(buildNavMesh(floor, NavMeshBuildConfig{}).navMesh);

    const auto refusedWith = [&floor](auto NavMeshBuildConfig::*setting, auto value)
    {
        NavMeshBuildConfig config;
        config.*setting = value;
        return isRefused(floor, config);
    };
    constexpr float NOT_A_NUMBER = std::numeric_limits<float>::quiet_NaN();
    EXPECT_TRUE(refusedWith(&NavMeshBuildConfig::cellSize, 0.0f));
    EXPECT_TRUE(refusedWith(&NavMeshBuildConfig::cellSize, -0.3f));
    EXPECT_TRUE(refusedWith(&NavMeshBuildConfig::cellHeight, 0.0f));
    EXPECT_TRUE(refusedWith(&NavMeshBuildConfig::agentHeight, NOT_A_NUMBER));
    EXPECT_TRUE(refusedWith(&NavMeshBuildConfig::agentHeight, 1.0e9f));
    EXPECT_TRUE(refusedWith(&NavMeshBuildConfig::agentRadius, 100.0f));
    EXPECT_TRUE(refusedWith(&NavMeshBuildConfig::regionMinSize, 1.0e6f));
    EXPECT_TRUE(refusedWith(&NavMeshBuildConfig::vertsPerPoly, 2));
    EXPECT_TRUE(refusedWith(&NavMeshBuildConfig::vertsPerPoly, 7));
}

TEST(NavMeshSettings, SceneTooLargeForTheCellSizeIsRefused_1531)
{
    NavMeshGeometry strayObject = floorGeometry(5.0f);
    strayObject.instances.push_back(
        {0, glm::translate(glm::mat4(1.0f), glm::vec3(100000.0f, 0.0f, 100000.0f))});
    EXPECT_TRUE(isRefused(strayObject, NavMeshBuildConfig{}));

    NavMeshGeometry notANumber = floorGeometry(5.0f);
    notANumber.meshes[0].positions[1].x = std::numeric_limits<float>::infinity();
    EXPECT_TRUE(isRefused(notANumber, NavMeshBuildConfig{}));
}

TEST_F(NavMeshBuilderTest, FloorMeshBakesToNavmeshCoveringTheFloor)
{
    constexpr float HALF_SIZE = 10.0f;

    Scene scene;
    Entity* floor = scene.createEntity("Floor");
    auto* renderer = floor->addComponent<MeshRenderer>();
    renderer->setMesh(std::make_shared<Mesh>(Mesh::createPlane(HALF_SIZE)));

    NavMeshBuilder builder;
    ASSERT_TRUE(builder.buildFromScene(scene));
    ASSERT_GT(builder.getPolyCount(), 0);

    std::vector<glm::vec3> edges;
    builder.extractPolygonEdges(edges);
    ASSERT_FALSE(edges.empty());

    glm::vec3 lo(std::numeric_limits<float>::max());
    glm::vec3 hi(std::numeric_limits<float>::lowest());
    for (const glm::vec3& p : edges)
    {
        lo = glm::min(lo, p);
        hi = glm::max(hi, p);
    }

    EXPECT_LT(lo.x, -(HALF_SIZE - 2.0f));
    EXPECT_GT(hi.x, HALF_SIZE - 2.0f);
    EXPECT_LT(lo.z, -(HALF_SIZE - 2.0f));
    EXPECT_GT(hi.z, HALF_SIZE - 2.0f);
    EXPECT_GE(lo.x, -HALF_SIZE);
    EXPECT_LE(hi.x, HALF_SIZE);
    EXPECT_GE(lo.z, -HALF_SIZE);
    EXPECT_LE(hi.z, HALF_SIZE);
    EXPECT_NEAR(lo.y, 0.0f, 0.5f);
    EXPECT_NEAR(hi.y, 0.0f, 0.5f);
}

// Detour takes ownership of tile data only once the tile is added, so data it
// rejects is still the caller's. initNavMeshTakingData must free it; under
// ASan a leak here fails the run at exit (3D_E-0874).
TEST(NavMeshInit, RejectedTileDataIsFreed)
{
    auto* data = static_cast<unsigned char*>(
        dtAlloc(sizeof(dtMeshHeader), DT_ALLOC_PERM));
    ASSERT_NE(data, nullptr);
    std::memset(data, 0, sizeof(dtMeshHeader));  // magic 0: Detour rejects it

    dtNavMesh* navMesh = dtAllocNavMesh();
    ASSERT_NE(navMesh, nullptr);
    EXPECT_FALSE(initNavMeshTakingData(*navMesh, data,
                                       static_cast<int>(sizeof(dtMeshHeader))));
    dtFreeNavMesh(navMesh);
}


// The overlay re-walks the navmesh only when it changed or the lift moved
// (3D_E-1202). Each rebuild must follow a bake or a clear, or the overlay
// draws a mesh that is gone.
TEST_F(NavMeshBuilderTest, OverlayCacheRebuildsOnlyWhenTheMeshOrLiftChanges)
{
    Scene scene;
    Entity* floor = scene.createEntity("Floor");
    auto* renderer = floor->addComponent<MeshRenderer>();
    renderer->setMesh(std::make_shared<Mesh>(Mesh::createPlane(10.0f)));

    NavMeshBuilder builder;
    ASSERT_TRUE(builder.buildFromScene(scene));

    NavMeshOverlayCache cache;
    const size_t edgeCount = cache.segments(builder, 0.05f).size();
    EXPECT_GT(edgeCount, 0u);
    EXPECT_EQ(cache.segments(builder, 0.05f).size(), edgeCount);
    EXPECT_EQ(cache.getRebuildCount(), 1);

    cache.segments(builder, 0.2f);  // the lift moved
    EXPECT_EQ(cache.getRebuildCount(), 2);

    builder.clear();
    EXPECT_TRUE(cache.segments(builder, 0.2f).empty());
    EXPECT_EQ(cache.getRebuildCount(), 3);

    ASSERT_TRUE(builder.buildFromScene(scene));
    EXPECT_EQ(cache.segments(builder, 0.2f).size(), edgeCount);
    EXPECT_EQ(cache.getRebuildCount(), 4);
}

/// A flat square floor of 20 m at @a position.
static Entity* addFloor(Scene& scene, const std::shared_ptr<Mesh>& mesh, const glm::vec3& position)
{
    Entity* floor = scene.createEntity("Floor");
    floor->transform.position = position;
    floor->addComponent<MeshRenderer>()->setMesh(mesh);
    return floor;
}

TEST_F(NavMeshBuilderTest, ExtractPolygonEdgesAppendsRatherThanClears)
{
    Scene scene;
    addFloor(scene, std::make_shared<Mesh>(Mesh::createPlane(10.0f)), glm::vec3(0.0f));
    NavMeshBuilder builder;
    ASSERT_TRUE(builder.buildFromScene(scene));

    std::vector<glm::vec3> segments = {glm::vec3(1.0f), glm::vec3(2.0f)};
    builder.extractPolygonEdges(segments);
    ASSERT_GT(segments.size(), 2u);
    EXPECT_EQ(segments[0], glm::vec3(1.0f));
    EXPECT_EQ(segments[1], glm::vec3(2.0f));
}

// Reading a mesh back waits for the GPU, so entities that share one must not
// each read it (C-625). Each still stands where it is.
TEST_F(NavMeshBuilderTest, ASharedMeshIsReadOnce)
{
    Scene scene;
    const auto mesh = std::make_shared<Mesh>(Mesh::createPlane(10.0f));
    addFloor(scene, mesh, glm::vec3(0.0f));
    addFloor(scene, mesh, glm::vec3(20.0f, 0.0f, 0.0f));
    scene.update(0.0f);

    const NavMeshGeometry geometry = collectNavMeshGeometry(scene);
    EXPECT_EQ(geometry.meshes.size(), 1u);
    ASSERT_EQ(geometry.instances.size(), 2u);

    NavMeshBuilder builder;
    ASSERT_TRUE(builder.install(buildNavMesh(geometry, {})));
    std::vector<glm::vec3> edges;
    builder.extractPolygonEdges(edges);
    float farthest = 0.0f;
    for (const glm::vec3& p : edges)
    {
        farthest = std::max(farthest, p.x);
    }
    EXPECT_GT(farthest, 28.0f) << "the second floor is missing";
}

// The bake runs between frames of a renderer that keeps its own bindings
// (C-654).
TEST_F(NavMeshBuilderTest, ReadingMeshesKeepsTheGlBindings)
{
    Scene scene;
    addFloor(scene, std::make_shared<Mesh>(Mesh::createPlane(10.0f)), glm::vec3(0.0f));
    GLuint vao = 0;
    GLuint vbo = 0;
    glGenVertexArrays(1, &vao);
    glGenBuffers(1, &vbo);
    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);

    collectNavMeshGeometry(scene);

    GLint boundVao = 0;
    GLint boundVbo = 0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &boundVao);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &boundVbo);
    EXPECT_EQ(static_cast<GLuint>(boundVao), vao);
    EXPECT_EQ(static_cast<GLuint>(boundVbo), vbo);
    glBindVertexArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, 0);
    glDeleteVertexArrays(1, &vao);
    glDeleteBuffers(1, &vbo);
}
