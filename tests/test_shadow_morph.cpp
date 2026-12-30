// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_shadow_morph.cpp
/// @brief 3D_E-1837: the shadow of a mesh follows its blend shapes, in the
///        sun's pass and in a lamp's.
#include "core/event_bus.h"
#include "gl_test_fixture.h"
#include "renderer/camera.h"
#include "renderer/cascaded_shadow_map.h"
#include "renderer/debug_draw.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "renderer/point_shadow_map.h"
#include "renderer/renderer.h"
#include "scene/scene.h"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace Vestige::Test
{

namespace
{

/// A level square two metres wide. Its second blend shape draws every corner
/// in to the middle, so at weight 0.5 the square has a quarter of its area
/// and at 1 none.
Mesh shrinkingSquare()
{
    std::vector<Vertex> vertices(4);
    const std::vector<glm::vec2> corners{{-1, -1}, {-1, 1}, {1, 1}, {1, -1}};
    MorphTargetData shapes;
    shapes.vertexCount = 4;
    shapes.targets.resize(2);
    for (std::size_t i = 0; i < 4; ++i)
    {
        vertices[i].position = glm::vec3(corners[i].x, 0.0f, corners[i].y);
        vertices[i].normal = glm::vec3(0, 1, 0);
        // The first shape is never used; it only moves the second one along.
        shapes.targets[0].positionDeltas.emplace_back(0.0f, 50.0f, 0.0f);
        shapes.targets[1].positionDeltas.push_back(-vertices[i].position);
    }
    Mesh mesh;
    mesh.upload(vertices, {0, 1, 2, 0, 2, 3});
    mesh.uploadMorphTargets(shapes);
    return mesh;
}

class ShadowMorphTest : public GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        DebugDraw().flush(glm::mat4(1.0f));  // lines an earlier test queued
        const std::string shaders = VESTIGE_SHADER_DIR;
        m_renderer = std::make_unique<Renderer>(m_bus);
        ASSERT_TRUE(m_renderer->loadShaders(shaders.substr(0, shaders.rfind('/'))));
        m_renderer->initFramebuffers(128, 128, 1);
        m_mesh = std::make_unique<Mesh>(shrinkingSquare());
        m_material.setDoubleSided(true);

        SceneRenderData::RenderItem item{};
        item.mesh = m_mesh.get();
        item.material = &m_material;
        item.worldMatrix = glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, -2.0f, 0.0f));
        item.worldBounds = AABB{glm::vec3(-1.0f, -2.1f, -1.0f), glm::vec3(1.0f, -1.9f, 1.0f)};
        item.entityId = 1;
        item.morphWeights = &m_weights;
        m_scene.renderItems.push_back(item);
    }

    void TearDown() override
    {
        m_mesh.reset();
        m_renderer.reset();
    }

    /// Texels of layer @p layer that hold a caster, with the shrinking shape at @p weight.
    long shadowTexels(float weight, GLuint texture, int size, int layer)
    {
        m_weights[1] = weight;
        const Camera camera(glm::vec3(0.0f, 1.7f, 0.0f), -90.0f, 0.0f);
        m_renderer->beginFrame();
        m_renderer->renderScene(m_scene, camera, 1.0f);
        m_renderer->endFrame();
        std::vector<float> depth(static_cast<std::size_t>(size) * static_cast<std::size_t>(size));
        glGetTextureSubImage(texture, 0, 0, 0, layer, size, size, 1, GL_DEPTH_COMPONENT, GL_FLOAT,
                             static_cast<GLsizei>(depth.size() * sizeof(float)), depth.data());
        return static_cast<long>(
            std::count_if(depth.begin(), depth.end(), [](float d) { return d < 0.999f; }));
    }

    void expectShadowFollowsTheShape(GLuint texture, int size, int layer)
    {
        const long whole = shadowTexels(0.0f, texture, size, layer);
        ASSERT_GT(whole, 200) << "the square cast too little to measure";
        const long half = shadowTexels(0.5f, texture, size, layer);
        EXPECT_NEAR(static_cast<double>(half) / static_cast<double>(whole), 0.25, 0.08);
        EXPECT_EQ(shadowTexels(1.0f, texture, size, layer), 0);
        EXPECT_EQ(shadowTexels(0.0f, texture, size, layer), whole);
    }

    EventBus m_bus;
    std::unique_ptr<Renderer> m_renderer;
    std::unique_ptr<Mesh> m_mesh;
    Material m_material;
    std::vector<float> m_weights{0.0f, 0.0f};
    SceneRenderData m_scene;
};

} // namespace

TEST_F(ShadowMorphTest, TheSunsShadowFollowsTheBlendShape_1837)
{
    m_scene.hasDirectionalLight = true;
    m_scene.directionalLight.direction = glm::vec3(0.0f, -1.0f, 0.0f);
    const CascadedShadowMap* map = m_renderer->getCascadedShadowMap();
    ASSERT_NE(map, nullptr);
    // Cascade 0 is drawn every frame.
    expectShadowFollowsTheShape(map->depthTextureArray(), map->getConfig().resolution, 0);
}

TEST_F(ShadowMorphTest, ALampsShadowFollowsTheBlendShape_1837)
{
    PointLight lamp;
    lamp.position = glm::vec3(0.0f);
    lamp.castsShadow = true;
    m_scene.pointLights.push_back(lamp);
    const PointShadowMap* map = m_renderer->getPointShadowMap(0);
    ASSERT_NE(map, nullptr);
    constexpr int minusY = 3;
    expectShadowFollowsTheShape(map->depthCubemap(), map->getConfig().resolution, minusY);
}

// A mesh without shapes drawn after one with them keeps its own form.
TEST_F(ShadowMorphTest, TheNextMeshIsNotMorphed_1837)
{
    Mesh plain = Mesh::createPlane(2.0f);
    PointLight lamp;
    lamp.position = glm::vec3(0.0f);
    lamp.castsShadow = true;
    m_scene.pointLights.push_back(lamp);
    const PointShadowMap* map = m_renderer->getPointShadowMap(0);
    ASSERT_NE(map, nullptr);
    constexpr int minusY = 3;
    SceneRenderData::RenderItem second = m_scene.renderItems[0];
    second.mesh = &plain;
    second.morphWeights = nullptr;
    second.entityId = 2;
    m_scene.renderItems.push_back(second);
    const int size = map->getConfig().resolution;
    const long whole = shadowTexels(0.0f, map->depthCubemap(), size, minusY);
    ASSERT_GT(whole, 200);
    EXPECT_EQ(shadowTexels(1.0f, map->depthCubemap(), size, minusY), whole);
}

} // namespace Vestige::Test
