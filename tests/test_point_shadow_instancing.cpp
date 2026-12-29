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
///
/// 3D_E-1209 — a face whose light and casters have not changed since it was
/// last drawn keeps its contents and is not drawn again. Tests that count a
/// light's work therefore move the light a little each frame, so every face
/// it reaches is drawn.
#include "core/event_bus.h"
#include "gl_test_fixture.h"
#include "renderer/camera.h"
#include "renderer/instance_buffer.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "renderer/point_shadow_map.h"
#include "renderer/renderer.h"
#include "renderer/texture.h"
#include "scene/scene.h"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

#include <algorithm>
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
    /// below the origin, the first shifted by @p shift along X, with or
    /// without a shadow-casting point light at @p lightPos. No sun, so no
    /// cascade pass.
    SceneRenderData twoPlanes(bool withShadowLight, const glm::vec3& lightPos,
                              float shift = 0.0f) const
    {
        SceneRenderData data;
        for (int i = 0; i < 2; ++i)
        {
            SceneRenderData::RenderItem item{};
            item.mesh = m_plane.get();
            item.material = &m_material;
            const float x = 0.5f * i - 0.25f + (i == 0 ? shift : 0.0f);
            item.worldMatrix = glm::translate(glm::mat4(1.0f), glm::vec3(x, -2.0f, 0.0f));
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

    /// A light position new to every call, so the light's faces are redrawn.
    glm::vec3 movedLight(const glm::vec3& base)
    {
        ++m_lightMoves;
        return base + glm::vec3(0.0f, 0.001f * static_cast<float>(m_lightMoves), 0.0f);
    }

    /// Instances one frame of twoPlanes() claims from the instance buffer.
    size_t instancesUploadedInAFrame(bool withShadowLight)
    {
        return instancesUploaded(twoPlanes(withShadowLight, movedLight(glm::vec3(0.0f, 2.0f, 0.0f))));
    }

    /// Instances one frame of @p data claims from the instance buffer.
    size_t instancesUploaded(const SceneRenderData& data)
    {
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

    /// Draw calls in one frame of twoPlanes() with the light near the origin.
    int drawCallsInAFrame(bool withShadowLight)
    {
        return drawCalls(twoPlanes(withShadowLight, movedLight(glm::vec3(0.0f))));
    }

    /// Draw calls in one frame of @p data.
    int drawCalls(const SceneRenderData& data)
    {
        Camera camera(glm::vec3(0.0f, 3.0f, 3.0f), -90.0f, -45.0f);
        m_renderer->renderScene(data, camera, 1.0f);
        return m_renderer->getCullingStats().drawCalls;
    }

    EventBus m_bus;
    std::unique_ptr<Renderer> m_renderer;
    std::unique_ptr<Mesh> m_plane;
    Material m_material;
    int m_lightMoves = 0;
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

// 3D_E-1631: two maps serve a row of lamps, so walking along it hands them on.
TEST_F(PointShadowInstancingTest, WalkingPastARowOfLampsDrawsOnlyTheNewcomersFaces_1631)
{
    // One item without bounds is drawn once into every face that is redrawn.
    SceneRenderData data = twoPlanes(false, glm::vec3(0.0f));
    data.renderItems.resize(1);
    data.renderItems[0].worldBounds = AABB{glm::vec3(0.0f), glm::vec3(0.0f)};
    constexpr int lamps = 4;
    constexpr float apart = 4.0f;
    for (int i = 0; i < lamps; ++i)
    {
        PointLight lamp;
        lamp.position = glm::vec3(apart * static_cast<float>(i), 2.0f, 0.0f);
        lamp.castsShadow = true;
        data.pointLights.push_back(lamp);
    }
    const auto facesDrawnAt = [&](float x)
    {
        m_renderer->renderScene(data, Camera(glm::vec3(x, 2.0f, 0.0f), -90.0f, 0.0f), 1.0f);
        constexpr int mainViewDraws = 1;
        return m_renderer->getCullingStats().drawCalls - mainViewDraws;
    };

    ASSERT_EQ(facesDrawnAt(0.0f), 12) << "both maps are drawn the first time";
    int total = 0;
    for (float x = 0.25f; x <= apart * (lamps - 1); x += 0.25f)
    {
        const int drawn = facesDrawnAt(x);
        EXPECT_LE(drawn, 6) << "a lamp that stayed chosen was drawn again at x = " << x;
        total += drawn;
    }
    EXPECT_EQ(total, 12) << "two lamps came into reach, six faces each";

    // Halfway between the first lamp and the third, which are equally far.
    facesDrawnAt(apart);
    for (const float step : {0.1f, -0.1f, 0.1f, -0.1f})
    {
        EXPECT_EQ(facesDrawnAt(apart + step), 0) << "at " << step << " from the middle";
    }
}

TEST_F(PointShadowInstancingTest, AnUnchangedLightAndSceneRedrawNothing)
{
    const glm::vec3 light(0.0f);
    const size_t uploadsFirst = instancesUploaded(twoPlanes(true, light));  // draws the light's faces once
    const int drawsFirst = m_renderer->getCullingStats().drawCalls;
    const int without = drawCalls(twoPlanes(false, light));
    const size_t uploadsWithout = instancesUploaded(twoPlanes(false, light));
    ASSERT_GT(drawsFirst, without) << "the light's first frame drew no face, so nothing was tested";
    ASSERT_GT(uploadsFirst, uploadsWithout) << "the light's first frame uploaded nothing, so nothing was tested";
    const int again = drawCalls(twoPlanes(true, light));
    const size_t uploadsAgain = instancesUploaded(twoPlanes(true, light));
    EXPECT_EQ(again - without, 0)
        << "nothing moved, yet the shadow light drew " << (again - without) << " batches again";
    EXPECT_EQ(uploadsAgain - uploadsWithout, 0u)
        << "nothing moved, yet the shadow light uploaded " << (uploadsAgain - uploadsWithout)
        << " instances again";
}

TEST_F(PointShadowInstancingTest, AMovedCasterRedrawsTheFaceThatSeesIt)
{
    const glm::vec3 light(0.0f);
    drawCalls(twoPlanes(true, light, 0.0f));
    const int without = drawCalls(twoPlanes(false, light, 0.1f));
    const int moved = drawCalls(twoPlanes(true, light, 0.1f));
    EXPECT_EQ(moved - without, 1)
        << "a plane moved below the light; its one face must be drawn again";
}

TEST_F(PointShadowInstancingTest, AMeshUploadedAgainRedrawsTheFaceThatSeesIt)
{
    // Same Mesh object, same matrices, new geometry: only the upload changed.
    const glm::vec3 light(0.0f);
    drawCalls(twoPlanes(true, light));
    *m_plane = Mesh::createPlane(1.5f);
    const int without = drawCalls(twoPlanes(false, light));
    const int reuploaded = drawCalls(twoPlanes(true, light));
    EXPECT_EQ(reuploaded - without, 1)
        << "the mesh's geometry changed; the face that sees it must be drawn again";
}

TEST_F(PointShadowInstancingTest, ANewBonePoseRedrawsTheFaceThatSeesIt)
{
    // Same matrices, new pose: only the bones changed. Four bones, so the
    // plane's default bone ids stay inside the palette.
    std::vector<glm::mat4> bones(4, glm::mat4(1.0f));
    const glm::vec3 light(0.0f);
    SceneRenderData posed = twoPlanes(true, light);
    posed.renderItems[0].boneMatrices = &bones;
    drawCalls(posed);
    SceneRenderData posedWithout = twoPlanes(false, light);
    posedWithout.renderItems[0].boneMatrices = &bones;
    const int without = drawCalls(posedWithout);
    bones[0] = glm::scale(glm::mat4(1.0f), glm::vec3(0.5f));
    const int repose = drawCalls(posed);
    // A posed plane never batches, so the face below the light holds two
    // batches, and a face is cleared and redrawn whole: two draws.
    EXPECT_EQ(repose - without, 2)
        << "the plane's pose changed; the face that sees it must be drawn again";
}

TEST_F(PointShadowInstancingTest, ANewTextureFilterRedrawsTheFaceThatSeesIt)
{
    // The filter changes which texels of a cut-out are discarded.
    auto texture = std::make_shared<Texture>();
    texture->createSolidColor(255, 255, 255);
    m_material.setDiffuseTexture(texture);
    m_material.setAlphaMode(AlphaMode::MASK);
    texture->setFilterMode(TextureFilterMode::TRILINEAR);
    const glm::vec3 light(0.0f);
    drawCalls(twoPlanes(true, light));
    const int without = drawCalls(twoPlanes(false, light));
    texture->setFilterMode(TextureFilterMode::NEAREST);
    const int refiltered = drawCalls(twoPlanes(true, light));
    EXPECT_EQ(refiltered - without, 1)
        << "the cut-out texture's filter changed; the face that sees it must be drawn again";
}

TEST_F(PointShadowInstancingTest, AReloadedCutOutTextureRedrawsTheFaceThatSeesIt)
{
    // A cut-out's texture decides which texels cast. Reloading it may hand
    // back the same GL texture id, so only the texture's upload changed.
    auto texture = std::make_shared<Texture>();
    texture->createSolidColor(255, 255, 255);
    m_material.setDiffuseTexture(texture);
    m_material.setAlphaMode(AlphaMode::MASK);
    const glm::vec3 light(0.0f);
    drawCalls(twoPlanes(true, light));
    const int without = drawCalls(twoPlanes(false, light));
    texture->createSolidColor(0, 0, 0);
    const int reloaded = drawCalls(twoPlanes(true, light));
    EXPECT_EQ(reloaded - without, 1)
        << "the cut-out texture was reloaded; the face that sees it must be drawn again";
}

// 3D_E-1612: a two-sided plane casts whichever side faces the lamp, and
// ticking or unticking the setting must redraw a lamp's kept shadow.
TEST_F(PointShadowInstancingTest, TickingTwoSidedAddsAndRemovesALampsShadow)
{
    // Below the planes, so the lamp sees only their backs, in its +Y face.
    const SceneRenderData scene = twoPlanes(true, glm::vec3(0.0f, -4.0f, 0.0f));
    const auto shadowTexels = [&]()
    {
        drawCalls(scene);
        const PointShadowMap* map = m_renderer->getPointShadowMap(0);
        const int size = map->getConfig().resolution;
        std::vector<float> depth(static_cast<size_t>(size) * static_cast<size_t>(size), 1.0f);
        constexpr int plusY = 2;
        glGetTextureSubImage(map->depthCubemap(), 0, 0, 0, plusY, size, size, 1,
                             GL_DEPTH_COMPONENT, GL_FLOAT,
                             static_cast<GLsizei>(depth.size() * sizeof(float)), depth.data());
        return std::count_if(depth.begin(), depth.end(), [](float d) { return d < 0.999f; });
    };

    ASSERT_NE(m_renderer->getPointShadowMap(0), nullptr);
    ASSERT_EQ(shadowTexels(), 0) << "a one-sided plane's back cast, so nothing was tested";
    m_material.setDoubleSided(true);
    EXPECT_GT(shadowTexels(), 0) << "ticking two-sided left the lamp's old, empty shadow";
    m_material.setDoubleSided(false);
    EXPECT_EQ(shadowTexels(), 0) << "unticking two-sided left the shadow behind";
}
