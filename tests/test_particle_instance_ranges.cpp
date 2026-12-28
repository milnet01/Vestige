// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_particle_instance_ranges.cpp
/// @brief What ParticleRenderer hands the graphics card for each emitter: its
///        own range of the instance buffers (3D_E-1208), farthest particle
///        first when alpha-blended, and a texture on every sampler (3D_E-1507).
///
/// Every emitter used to upload its particles to the start of the same four
/// buffers, while the emitter before it might still be drawing from there,
/// which makes the driver wait or copy. The test draws two emitters and reads
/// the position buffer back: the first emitter's particles must still be at
/// its start once the second has drawn.
#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "renderer/camera.h"
#include "renderer/particle_renderer.h"
#include "scene/particle_emitter.h"

#include <glm/glm.hpp>
#include <gtest/gtest.h>

#include <algorithm>
#include <string>
#include <utility>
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

class ParticleInstanceRangeTest : public GLTestFixture {};

} // namespace

TEST_F(ParticleInstanceRangeTest, ASecondEmitterLeavesTheFirstEmittersParticlesInPlace)
{
    ParticleRenderer renderer;
    ASSERT_TRUE(renderer.init(assetDir()));

    ParticleEmitterComponent first;
    ParticleEmitterComponent second;
    first.getConfig().emissionRate = 20.0f;
    second.getConfig().emissionRate = 30.0f;
    first.update(0.5f);
    second.update(0.5f);
    const ParticleData& data = first.getData();
    ASSERT_GT(data.count, 0) << "the first emitter spawned nothing, so nothing was tested";
    ASSERT_GT(second.getData().count, 0);

    const std::vector<std::pair<const ParticleEmitterComponent*, glm::mat4>> emitters = {
        {&first, glm::mat4(1.0f)}, {&second, glm::mat4(1.0f)}};
    Camera camera(glm::vec3(0.0f, 0.0f, 10.0f), -90.0f, 0.0f);
    {
        Vestige::Test::ScopedLeakCheckDisable noLeakCheck;  // llvmpipe's first-draw state
        renderer.render(emitters, camera, glm::mat4(1.0f));
    }

    std::vector<glm::vec3> start(static_cast<size_t>(data.count));
    glGetNamedBufferSubData(renderer.getInstancePositionBuffer(), 0,
                            static_cast<GLsizeiptr>(start.size() * sizeof(glm::vec3)),
                            start.data());
    const std::vector<glm::vec3> expected(data.positions.begin(),
                                          data.positions.begin() + data.count);
    EXPECT_EQ(start, expected);
}

// 3D_E-1507: "over" blending is only right when far particles draw first.
TEST_F(ParticleInstanceRangeTest, AlphaBlendedParticlesDrawFarthestFirst)
{
    ParticleRenderer renderer;
    ASSERT_TRUE(renderer.init(assetDir()));

    ParticleEmitterComponent smoke;
    smoke.getConfig().emissionRate = 60.0f;
    smoke.getConfig().blendMode = ParticleEmitterConfig::BlendMode::ALPHA_BLEND;
    smoke.getConfig().startSizeMin = 0.1f;
    smoke.getConfig().startSizeMax = 2.0f;
    smoke.update(0.5f);
    const ParticleData& data = smoke.getData();
    ASSERT_GT(data.count, 4);

    // Looks straight down, so the lowest particle is the farthest.
    const Camera camera(glm::vec3(0.0f, 50.0f, 0.0f), -90.0f, -89.0f);
    const glm::mat4 view = camera.getViewMatrix();
    const auto viewZ = [&view](const glm::vec3& p) { return (view * glm::vec4(p, 1.0f)).z; };
    const auto farFirst = [&viewZ](const glm::vec3& a, const glm::vec3& b)
    { return viewZ(a) < viewZ(b); };
    ASSERT_FALSE(std::is_sorted(data.positions.begin(), data.positions.begin() + data.count,
                                farFirst))
        << "the particles spawned in order, so nothing was tested";

    {
        Vestige::Test::ScopedLeakCheckDisable noLeakCheck;  // llvmpipe's first-draw state
        renderer.render({{&smoke, glm::mat4(1.0f)}}, camera, glm::mat4(1.0f));
    }

    std::vector<glm::vec3> drawn(static_cast<size_t>(data.count));
    glGetNamedBufferSubData(renderer.getInstancePositionBuffer(), 0,
                            static_cast<GLsizeiptr>(drawn.size() * sizeof(glm::vec3)),
                            drawn.data());
    for (size_t i = 1; i < drawn.size(); ++i)
    {
        EXPECT_LE(viewZ(drawn[i - 1]), viewZ(drawn[i]) + 1e-4f)
            << "particle " << i << " is farther than the one drawn before it";
    }

    // Each particle must take its own size with it, not its neighbour's.
    std::vector<float> drawnSizes(drawn.size());
    glGetNamedBufferSubData(renderer.getInstanceSizeBuffer(), 0,
                            static_cast<GLsizeiptr>(drawnSizes.size() * sizeof(float)),
                            drawnSizes.data());
    const auto sizesEnd = data.sizes.begin() + data.count;
    ASSERT_LT(*std::min_element(data.sizes.begin(), sizesEnd),
              *std::max_element(data.sizes.begin(), sizesEnd))
        << "every particle has one size, so nothing was tested";
    for (size_t slot = 0; slot < drawn.size(); ++slot)
    {
        const auto source = std::find(data.positions.begin(),
                                      data.positions.begin() + data.count, drawn[slot]);
        ASSERT_NE(source, data.positions.begin() + data.count) << "slot " << slot;
        EXPECT_EQ(drawnSizes[slot], data.sizes[static_cast<size_t>(source - data.positions.begin())])
            << "slot " << slot << " drew another particle's size";
    }
}

// 3D_E-1507: Mesa rejects a draw whose shader declares a sampler with no
// texture on its unit, even when the shader never reads it.
TEST_F(ParticleInstanceRangeTest, AnUntexturedHardParticleDrawHasATextureOnBothSamplers)
{
    ParticleRenderer renderer;
    ASSERT_TRUE(renderer.init(assetDir()));
    ParticleEmitterComponent emitter;
    emitter.getConfig().emissionRate = 20.0f;
    emitter.update(0.5f);
    ASSERT_GT(emitter.getData().count, 0);

    glBindTextureUnit(0, 0);
    glBindTextureUnit(1, 0);
    while (glGetError() != GL_NO_ERROR) {}
    const Camera camera(glm::vec3(0.0f, 0.0f, 10.0f), -90.0f, 0.0f);
    {
        Vestige::Test::ScopedLeakCheckDisable noLeakCheck;  // llvmpipe's first-draw state
        renderer.render({{&emitter, glm::mat4(1.0f)}}, camera, glm::mat4(1.0f));
    }
    EXPECT_EQ(glGetError(), static_cast<GLenum>(GL_NO_ERROR));
    for (GLuint unit = 0; unit < 2; ++unit)
    {
        GLint bound = 0;
        glActiveTexture(GL_TEXTURE0 + unit);
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &bound);
        EXPECT_NE(bound, 0) << "no texture on unit " << unit;
    }
    glActiveTexture(GL_TEXTURE0);
}
