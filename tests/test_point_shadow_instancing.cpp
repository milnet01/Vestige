// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_point_shadow_instancing.cpp
/// @brief 3D_E-1211 — the point-light shadow pass uploads each instanced
///        batch's matrices once, not once per cube face; 3D_E-1210 — it
///        draws a batch only into the faces that can see it.
///
/// The pass draws every batch into six faces. It used to upload the batch's
/// matrices again before each face, so one shadow-casting light sent six
/// copies a frame. The test renders a frame of two instanced planes with and
/// without such a light, through the real Renderer, and counts the instances
/// the frame claimed from the instance buffer: the light may add one copy.
#include "core/event_bus.h"
#include "gl_test_fixture.h"
#include "renderer/camera.h"
#include "renderer/instance_buffer.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "renderer/renderer.h"
#include "scene/scene.h"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

#include <memory>
#include <string>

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

class PointShadowInstancingTest : public GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        m_renderer = std::make_unique<Renderer>(m_bus);
        ASSERT_TRUE(m_renderer->loadShaders(assetDir()));
        m_renderer->initFramebuffers(256, 256, 1);
        m_plane = std::make_unique<Mesh>(Mesh::createPlane(1.0f));
    }

    void TearDown() override
    {
        m_plane.reset();
        m_renderer.reset();
    }

    /// Two planes of one mesh and material (one instanced batch) two units
    /// below the origin, with or without a shadow-casting point light at
    /// @p lightPos. No sun, so no cascade pass.
    SceneRenderData twoPlanes(bool withShadowLight, const glm::vec3& lightPos) const
    {
        SceneRenderData data;
        for (int i = 0; i < 2; ++i)
        {
            SceneRenderData::RenderItem item{};
            item.mesh = m_plane.get();
            item.material = &m_material;
            item.worldMatrix = glm::translate(glm::mat4(1.0f), glm::vec3(0.5f * i - 0.25f, -2.0f, 0.0f));
            item.worldBounds = AABB{glm::vec3(-0.75f, -2.1f, -0.5f), glm::vec3(0.75f, -1.9f, 0.5f)};
            item.entityId = static_cast<uint32_t>(i + 1);
            data.renderItems.push_back(item);
        }
        if (withShadowLight)
        {
            PointLight light;
            light.position = lightPos;
            light.castsShadow = true;
            data.pointLights.push_back(light);
        }
        return data;
    }

    /// Instances one frame of twoPlanes() claims from the instance buffer.
    size_t instancesUploadedInAFrame(bool withShadowLight)
    {
        const SceneRenderData data = twoPlanes(withShadowLight, glm::vec3(0.0f, 2.0f, 0.0f));
        Camera camera(glm::vec3(0.0f, 3.0f, 3.0f), -90.0f, -45.0f);

        const InstanceBuffer* buffer = m_renderer->getInstanceBuffer();
        const size_t before = buffer->getCursor();
        m_renderer->renderScene(data, camera, 1.0f);
        const size_t after = buffer->getCursor();
        // The buffer holds 256 instances at least, far more than these frames
        // use, but a warm-up frame may still leave it near the end.
        EXPECT_GE(after, before) << "the instance buffer wrapped mid-frame; the count is lost";
        return after - before;
    }

    /// Draw calls in one frame of twoPlanes() with the light at the origin.
    int drawCallsInAFrame(bool withShadowLight)
    {
        const SceneRenderData data = twoPlanes(withShadowLight, glm::vec3(0.0f));
        Camera camera(glm::vec3(0.0f, 3.0f, 3.0f), -90.0f, -45.0f);
        m_renderer->renderScene(data, camera, 1.0f);
        return m_renderer->getCullingStats().drawCalls;
    }

    EventBus m_bus;
    std::unique_ptr<Renderer> m_renderer;
    std::unique_ptr<Mesh> m_plane;
    Material m_material;
};

} // namespace

TEST_F(PointShadowInstancingTest, OneShadowLightUploadsEachBatchOnce)
{
    instancesUploadedInAFrame(true);  // warm-up: the buffer's first growth
    const size_t without = instancesUploadedInAFrame(false);
    const size_t with = instancesUploadedInAFrame(true);
    ASSERT_GT(without, 0u) << "the planes were not drawn instanced, so nothing was tested";
    EXPECT_EQ(with - without, 2u)
        << "the shadow light added " << (with - without)
        << " uploaded instances for a batch of two; six faces each uploading is 12";
}

TEST_F(PointShadowInstancingTest, ABatchIsDrawnOnlyIntoTheFacesThatSeeIt)
{
    // The planes lie straight below the light, inside the -Y face's view
    // and outside the other five.
    drawCallsInAFrame(true);  // warm-up
    const int without = drawCallsInAFrame(false);
    const int with = drawCallsInAFrame(true);
    EXPECT_EQ(with - without, 1)
        << "the shadow light added " << (with - without)
        << " draws for one batch below it; drawing into every face is 6";
}
