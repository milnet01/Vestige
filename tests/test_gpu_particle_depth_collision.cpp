// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_gpu_particle_depth_collision.cpp
/// @brief 3D_E-1285 (C-167) — GPU particle depth collision compares a
///        particle's depth with the scene depth in the same space.
///
/// The renderer draws reverse-Z with glClipControl(GL_ZERO_TO_ONE), so a
/// point's NDC z already is its stored depth. The simulate shader remapped it
/// with z * 0.5 + 0.5, which put every particle in [0.5, 1]: a particle behind
/// a wall never collided, and kill-on-collision never fired.
#include "renderer/camera.h"
#include "renderer/gpu_particle_system.h"

#include "gl_test_fixture.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <gtest/gtest.h>

#include <vector>

using namespace Vestige;

namespace
{

constexpr uint32_t MAX_PARTICLES = 16;
constexpr int DEPTH_SIZE = 4;

class GpuParticleDepthCollisionTest : public ::Vestige::Test::GLTestFixture
{
protected:
    void TearDown() override
    {
        if (!::Vestige::Test::GLTestEnvironment::wasInitialized())
        {
            return;
        }
        if (m_depthTexture != 0)
        {
            glDeleteTextures(1, &m_depthTexture);
            m_depthTexture = 0;
        }
    }

    /// Runs one particle at the origin for one frame, with a kill-on-collision
    /// behaviour and a scene depth buffer holding a flat wall @a wallDistance
    /// metres from a camera 10 m away. Returns the alive count afterwards.
    uint32_t aliveAfterOneFrame(float wallDistance)
    {
        const Camera camera(glm::vec3(0.0f, 0.0f, 10.0f), -90.0f, 0.0f);
        const glm::mat4 viewProjection =
            camera.getProjectionMatrix(1.0f) * camera.getViewMatrix();

        // The wall's stored depth: its NDC z under the engine's projection.
        const glm::vec4 wallClip =
            viewProjection * glm::vec4(0.0f, 0.0f, 10.0f - wallDistance, 1.0f);
        const std::vector<float> depth(DEPTH_SIZE * DEPTH_SIZE, wallClip.z / wallClip.w);

        glCreateTextures(GL_TEXTURE_2D, 1, &m_depthTexture);
        glTextureStorage2D(m_depthTexture, 1, GL_DEPTH_COMPONENT32F, DEPTH_SIZE, DEPTH_SIZE);
        glTextureSubImage2D(m_depthTexture, 0, 0, 0, DEPTH_SIZE, DEPTH_SIZE,
                            GL_DEPTH_COMPONENT, GL_FLOAT, depth.data());
        glTextureParameteri(m_depthTexture, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTextureParameteri(m_depthTexture, GL_TEXTURE_MAG_FILTER, GL_NEAREST);

        GPUParticleSystem sys;
        EXPECT_TRUE(sys.init(VESTIGE_SHADER_DIR, MAX_PARTICLES))
            << "particle compute shaders failed to load";
        sys.setDepthCollision(m_depthTexture, viewProjection,
                              glm::vec2(DEPTH_SIZE, DEPTH_SIZE), DEFAULT_NEAR_PLANE);

        EmissionParams params;
        params.shapeType = 0;  // point, at the origin
        params.startLifetimeMin = 10.0f;
        params.startLifetimeMax = 10.0f;
        params.startSpeedMin = 0.0f;
        params.startSpeedMax = 0.0f;

        BehaviorBlock behaviors;
        behaviors.behaviors[0].type = ParticleBehaviorType::KILL_ON_COLLISION;
        behaviors.behaviorCount = 1;

        sys.beginFrame();
        sys.emit(1, params);
        sys.simulate(0.01f, behaviors, 0.01f);
        sys.compact();
        glMemoryBarrier(GL_BUFFER_UPDATE_BARRIER_BIT);
        return sys.readAliveCount();
    }

    GLuint m_depthTexture = 0;
};

} // namespace

TEST_F(GpuParticleDepthCollisionTest, ParticleBehindTheSceneDepthIsKilled)
{
    EXPECT_EQ(aliveAfterOneFrame(5.0f), 0u)
        << "a particle 10 m away behind a wall at 5 m must collide";
}

TEST_F(GpuParticleDepthCollisionTest, ParticleInFrontOfTheSceneDepthLives)
{
    EXPECT_EQ(aliveAfterOneFrame(15.0f), 1u)
        << "a particle 10 m away in front of a wall at 15 m must not collide";
}
