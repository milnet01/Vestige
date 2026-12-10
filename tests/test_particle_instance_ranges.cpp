// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_particle_instance_ranges.cpp
/// @brief 3D_E-1208 — each particle emitter draws from its own range of the
///        instance buffers.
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
