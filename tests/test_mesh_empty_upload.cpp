// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_mesh_empty_upload.cpp
/// @brief Mesh::upload and DynamicMesh::create with empty input raise no GL
///        error, and a mesh re-uploaded empty does not keep its old bounds.
#include "gl_test_fixture.h"
#include "renderer/dynamic_mesh.h"
#include "renderer/mesh.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

using namespace Vestige;
using Vestige::Test::GLTestFixture;

namespace
{

class MeshEmptyUploadTest : public GLTestFixture {};

std::vector<Vertex> triangle()
{
    std::vector<Vertex> v(3);
    v[0].position = glm::vec3(-1.0f, 0.0f, 0.0f);
    v[1].position = glm::vec3(1.0f, 0.0f, 0.0f);
    v[2].position = glm::vec3(0.0f, 5.0f, 0.0f);
    return v;
}

void drainGlErrors()
{
    while (glGetError() != GL_NO_ERROR) {}
}

} // namespace

// 3D_E-1288 C-510: a size-0 glNamedBufferStorage is GL_INVALID_VALUE.
TEST_F(MeshEmptyUploadTest, EmptyUploadRaisesNoGlError)
{
    Mesh mesh;
    drainGlErrors();
    mesh.upload({}, {});
    EXPECT_EQ(glGetError(), static_cast<GLenum>(GL_NO_ERROR));
    EXPECT_EQ(mesh.getIndexCount(), 0u);
}

// 3D_E-1288 C-510: the bounds of the earlier geometry survived an empty re-upload.
TEST_F(MeshEmptyUploadTest, EmptyReuploadClearsTheOldBounds)
{
    Mesh mesh;
    mesh.upload(triangle(), {0, 1, 2});
    ASSERT_FLOAT_EQ(mesh.getLocalBounds().max.y, 5.0f);
    mesh.upload({}, {});
    EXPECT_EQ(mesh.getLocalBounds().min, glm::vec3(0.0f));
    EXPECT_EQ(mesh.getLocalBounds().max, glm::vec3(0.0f)) << "the earlier triangle's bounds were kept";
    drainGlErrors();
}

// 3D_E-1288 C-510: DynamicMesh::create had the same size-0 storage call.
TEST_F(MeshEmptyUploadTest, DynamicMeshEmptyCreateRaisesNoGlError)
{
    DynamicMesh mesh;
    drainGlErrors();
    mesh.create({}, {});
    EXPECT_EQ(glGetError(), static_cast<GLenum>(GL_NO_ERROR));
    EXPECT_EQ(mesh.getIndexCount(), 0u);
}

// 3D_E-1288 review: an empty update of an empty DynamicMesh passed the size
// guard and set inverted bounds (min FLT_MAX, max lowest).
TEST_F(MeshEmptyUploadTest, DynamicMeshEmptyUpdateKeepsEmptyBounds)
{
    DynamicMesh mesh;
    mesh.create({}, {});
    mesh.updateVertices({});
    EXPECT_EQ(mesh.getLocalBounds().min, glm::vec3(0.0f));
    EXPECT_EQ(mesh.getLocalBounds().max, glm::vec3(0.0f)) << "an empty update set inverted bounds";
    drainGlErrors();
}

// 3D_E-1381: a draw would have read a vertex buffer with no storage.
TEST_F(MeshEmptyUploadTest, IndicesWithoutVerticesDrawNothing)
{
    Mesh mesh;
    mesh.upload({}, {0, 1, 2});
    EXPECT_EQ(mesh.getIndexCount(), 0u);

    DynamicMesh dynamicMesh;
    dynamicMesh.create({}, {0, 1, 2});
    EXPECT_EQ(dynamicMesh.getIndexCount(), 0u);
}
