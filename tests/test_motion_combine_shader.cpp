// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_motion_combine_shader.cpp
/// @brief The motion pass's shader (motion_vectors.frag.glsl) gives what its CPU
///        copy in motion_vector_math.h gives (3D_E-1724).
///
/// Each case runs the engine's own shader for one pixel.
#include "gl_pass_helpers.h"
#include "gl_test_fixture.h"
#include "shader_parity_helpers.h"

#include "renderer/camera.h"
#include "renderer/motion_vector_math.h"

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

#include <memory>

namespace Vestige::Test
{

namespace
{

/// The matrices of a frame and the one before it.
struct Views
{
    glm::mat4 current;
    glm::mat4 previous;
    glm::mat4 currentSky;   ///< The sky's own, where the view is orthographic.
    glm::mat4 previousSky;
    float depthTolerance;
};

/// As the renderer sets them (Renderer::endFrame).
Views viewsOf(const glm::mat4& projection, const glm::mat4& view, const glm::mat4& previousView)
{
    const glm::mat4 sky = skyProjection(projection);
    return {projection * view, projection * previousView, sky * view, sky * previousView,
            motionDepthTolerance(projection)};
}

/// Depth 1 at the near plane and 0 at the far one, as the engine draws.
glm::mat4 orthographic()
{
    return glm::orthoRH_ZO(-8.0f, 8.0f, -8.0f, 8.0f, 100.0f, 0.1f);
}

glm::vec2 uvOf(const glm::vec4& clip)
{
    return glm::vec2(clip) / clip.w * 0.5f + 0.5f;
}

class MotionCombineShaderTest : public GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        m_shader = std::make_unique<ShaderProgram>(
            withInputAsUniform(readShaderFile("motion_vectors.frag.glsl"), "vec2", "v_texCoord"));
        ASSERT_TRUE(m_shader->valid());
    }

    void TearDown() override { m_shader.reset(); }

    /// The motion the shader gives the pixel at @a uv.
    /// @param written What the scene pass left there: motion, coverage, depth.
    glm::vec2 run(const Views& views, const glm::vec2& uv, float depth, const glm::vec4& written)
    {
        const FloatTexture depthTexture(1, 1, {depth});
        const RgbaTexture sceneMotion(1, 1, {written});
        depthTexture.bind(0);
        sceneMotion.bind(1);
        return glm::vec2(m_shader->run({
            {"u_depthTexture", 0},
            {"u_sceneMotion", 1},
            {"v_texCoord", uv},
            {"u_currentInvViewProjection", glm::inverse(views.current)},
            {"u_prevViewProjection", views.previous},
            {"u_currentInvSkyViewProjection", glm::inverse(views.currentSky)},
            {"u_prevSkyViewProjection", views.previousSky},
            {"u_depthTolerance", views.depthTolerance},
        }));
    }

    /// Compares the two for a point of the world.
    void expectPoint(const Views& views, const glm::vec3& point, const glm::vec4& written)
    {
        const glm::vec4 clip = views.current * glm::vec4(point, 1.0f);
        const float depth = clip.z / clip.w;
        const glm::vec2 camera = computeMotionVectorUV(glm::mat4(1.0f), glm::mat4(1.0f),
                                                       views.current, views.previous, point);
        const glm::vec2 expected = combineMotion(written.b, glm::vec2(written), written.a, depth,
                                                 camera, views.depthTolerance);
        const glm::vec2 drawn = run(views, uvOf(clip), depth, written);
        EXPECT_NEAR(drawn.x, expected.x, 1e-4f);
        EXPECT_NEAR(drawn.y, expected.y, 1e-4f);
    }

    std::unique_ptr<ShaderProgram> m_shader;
};

const glm::vec4 NOTHING_WRITTEN(0.3f, 0.2f, 0.0f, 1.0f);  // no coverage: the rest is stale

} // namespace

TEST_F(MotionCombineShaderTest, TheGroundMovesWithTheCamera)
{
    const Camera now(glm::vec3(0.5f, 1.0f, 6.0f), -95.0f, -5.0f);
    const Camera before(glm::vec3(0.0f, 1.2f, 6.5f), -90.0f, -8.0f);
    for (const glm::mat4& projection : {now.getProjectionMatrix(1.0f), orthographic()})
    {
        SCOPED_TRACE(projection[2][3]);
        const Views views = viewsOf(projection, now.getViewMatrix(), before.getViewMatrix());
        const glm::vec3 point(0.8f, -0.4f, -1.0f);
        const glm::vec2 motion = computeMotionVectorUV(glm::mat4(1.0f), glm::mat4(1.0f),
                                                       views.current, views.previous, point);
        ASSERT_GT(glm::length(motion), 0.01f);
        expectPoint(views, point, NOTHING_WRITTEN);
    }
}

TEST_F(MotionCombineShaderTest, AnObjectsOwnMotionHoldsUntilSomethingIsDrawnInFrontOfIt)
{
    const Camera now(glm::vec3(0.5f, 1.0f, 6.0f), -95.0f, -5.0f);
    const Camera before(glm::vec3(0.0f, 1.2f, 6.5f), -90.0f, -8.0f);
    const Views views = viewsOf(now.getProjectionMatrix(1.0f), now.getViewMatrix(),
                                before.getViewMatrix());
    const glm::vec3 point(0.8f, -0.4f, -1.0f);
    const glm::vec4 clip = views.current * glm::vec4(point, 1.0f);
    const float depth = clip.z / clip.w;
    const glm::vec2 own(0.3f, 0.2f);
    EXPECT_LT(glm::distance(run(views, uvOf(clip), depth, glm::vec4(own, 1.0f, depth)), own), 1e-6f);
    expectPoint(views, point, glm::vec4(own, 1.0f, depth));
    // Grass in front of an object two percent further away.
    EXPECT_GT(glm::distance(run(views, uvOf(clip), depth, glm::vec4(own, 1.0f, depth / 1.02f)), own),
              0.1f);
    expectPoint(views, point, glm::vec4(own, 1.0f, depth / 1.02f));
}

// The sky turns with the camera and does not shift when it walks; under an
// orthographic view it has a camera of its own.
TEST_F(MotionCombineShaderTest, TheSkyOnlyTurns)
{
    const Camera now(glm::vec3(3.0f, 1.0f, 6.0f), -95.0f, -5.0f);
    const Camera before(glm::vec3(0.0f, 2.0f, 9.0f), -90.0f, -8.0f);
    for (const glm::mat4& projection : {now.getProjectionMatrix(1.0f), orthographic()})
    {
        SCOPED_TRACE(projection[2][3]);
        const Views views = viewsOf(projection, now.getViewMatrix(), before.getViewMatrix());
        const glm::vec4 direction(0.1f, 0.05f, -1.0f, 0.0f);
        const glm::vec2 uv = uvOf(views.currentSky * direction);
        const glm::vec2 expected = uv - uvOf(views.previousSky * direction);
        ASSERT_GT(glm::length(expected), 0.01f);
        const glm::vec2 drawn = run(views, uv, 0.0f, NOTHING_WRITTEN);
        EXPECT_NEAR(drawn.x, expected.x, 1e-4f);
        EXPECT_NEAR(drawn.y, expected.y, 1e-4f);
    }
}

TEST_F(MotionCombineShaderTest, WhatWasBehindTheCameraHasNoPlaceOnItsScreen)
{
    const Camera now(glm::vec3(0.0f), -90.0f, 0.0f);
    const Camera before(glm::vec3(0.0f), 90.0f, 0.0f);
    const Views views = viewsOf(now.getProjectionMatrix(1.0f), now.getViewMatrix(),
                                before.getViewMatrix());
    const glm::vec3 point(0.2f, 0.1f, -5.0f);
    expectPoint(views, point, NOTHING_WRITTEN);
    EXPECT_EQ(run(views, glm::vec2(0.5f), 0.0f, NOTHING_WRITTEN), OFF_SCREEN_MOTION);
}

} // namespace Vestige::Test
