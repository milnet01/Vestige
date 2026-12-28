// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_tree_instance_streams.cpp
/// @brief 3D_E-1635 — tree draws read the tree renderer's own per-instance
///        buffers after the same mesh was batch-drawn as ordinary objects.
///
/// ResourceManager hands out one cached Model per file, so a species' meshes
/// and VAOs are shared with every entity placed from that file. The scene's
/// batched draw points a VAO's instance inputs at its own buffers. The test
/// does the same to a loaded tree mesh, draws the tree again, and reads back
/// where the VAO's inputs come from.
#include "environment/foliage_chunk.h"
#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "renderer/camera.h"
#include "renderer/mesh.h"
#include "renderer/tree_renderer.h"
#include "resource/model.h"
#include "resource/resource_manager.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <gtest/gtest.h>

#include <memory>
#include <string>
#include <vector>

using namespace Vestige;
using Vestige::Test::GLTestFixture;

namespace
{

/// The assets directory: VESTIGE_SHADER_DIR is <source>/assets/shaders.
std::string assetDir()
{
    std::string shaders = VESTIGE_SHADER_DIR;
    return shaders.substr(0, shaders.rfind('/'));
}

/// Where a VAO's instance matrix (binding 1) and fade (attribute 12) come from.
struct InstanceStreams
{
    GLint matrixBuffer = 0;
    GLint fadeBinding = 0;
    GLint fadeComponents = 0;

    bool operator==(const InstanceStreams& o) const
    {
        return matrixBuffer == o.matrixBuffer && fadeBinding == o.fadeBinding
            && fadeComponents == o.fadeComponents;
    }
};

InstanceStreams streamsOf(GLuint vao)
{
    InstanceStreams s;
    glGetVertexArrayIndexediv(vao, 1, GL_VERTEX_BINDING_BUFFER, &s.matrixBuffer);
    glGetVertexArrayIndexediv(vao, 12, GL_VERTEX_ATTRIB_BINDING, &s.fadeBinding);
    glGetVertexArrayIndexediv(vao, 12, GL_VERTEX_ATTRIB_ARRAY_SIZE, &s.fadeComponents);
    return s;
}

class TreeInstanceStreamsTest : public GLTestFixture
{
};

} // namespace

TEST_F(TreeInstanceStreamsTest, TreeDrawsTakeTheirInputsBackFromAnObjectBatch)
{
    Vestige::Test::ScopedLeakCheckDisable noLeakCheck;  // llvmpipe's first-draw state
    ResourceManager resources;
    TreeRenderer trees;
    ASSERT_TRUE(trees.init(assetDir()));

    TreeSpeciesConfig species;
    species.name = "shared";
    species.meshPath = assetDir() + "/models/nature/tree_default.glb";
    trees.loadSpecies({species}, resources);
    ASSERT_EQ(trees.getSpeciesCount(), 1u);
    const std::shared_ptr<Model> model = resources.loadModel(species.meshPath);
    ASSERT_TRUE(model);
    ASSERT_FALSE(model->m_primitives.empty());
    const Mesh& mesh = *model->m_primitives.front().mesh;

    FoliageChunk chunk(0, 0);
    chunk.addTree(TreeInstance{});
    const std::vector<const FoliageChunk*> chunks = {&chunk};
    const Camera camera(glm::vec3(0.0f, 2.0f, 8.0f), -90.0f, 0.0f);

    const InstanceStreams trees0 = streamsOf(mesh.getVao());
    ASSERT_NE(trees0.matrixBuffer, 0);
    ASSERT_EQ(trees0.fadeComponents, 1);

    // What the scene's batched draw does to the VAO of a mesh it draws.
    GLuint sceneBuffer = 0;
    glCreateBuffers(1, &sceneBuffer);
    glNamedBufferStorage(sceneBuffer, 4 * sizeof(glm::mat4), nullptr, 0);
    const auto batchDrawAsObjects = [&]()
    {
        mesh.setupInstanceAttributes(sceneBuffer);
        mesh.setupPrevInstanceAttributes(sceneBuffer);
        ASSERT_FALSE(streamsOf(mesh.getVao()) == trees0) << "the batch changed nothing";
    };

    batchDrawAsObjects();
    trees.render(chunks, camera, glm::mat4(1.0f), 0.0f);
    EXPECT_TRUE(streamsOf(mesh.getVao()) == trees0)
        << "the visible trees were drawn from the object batch's buffer";

    batchDrawAsObjects();
    trees.prepareShadowCasters(chunks, camera);
    // A light volume of 2 km that holds the tree.
    trees.renderShadow(glm::mat4(glm::vec4(0.001f, 0.0f, 0.0f, 0.0f),
                                 glm::vec4(0.0f, 0.001f, 0.0f, 0.0f),
                                 glm::vec4(0.0f, 0.0f, 0.001f, 0.0f),
                                 glm::vec4(0.0f, 0.0f, 0.0f, 1.0f)),
                       0.0f, glm::vec3(1.0f), glm::vec3(0.0f, -1.0f, 0.0f));
    EXPECT_TRUE(streamsOf(mesh.getVao()) == trees0)
        << "the tree shadows were drawn from the object batch's buffer";

    glDeleteBuffers(1, &sceneBuffer);
}
