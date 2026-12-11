// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_particle_texture_cache.cpp
/// @brief 3D_E-1285 (C-296) — a particle texture that fails to load is
///        tried once, not on every draw.
///
/// ParticleRenderer cached only successful loads, so an emitter naming a
/// missing texture hit the disk and logged a warning every frame it had live
/// particles.
#include "core/logger.h"
#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "renderer/camera.h"
#include "renderer/particle_renderer.h"
#include "scene/particle_emitter.h"
#include "test_helpers.h"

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

class ParticleTextureCacheTest : public GLTestFixture {};

} // namespace

TEST_F(ParticleTextureCacheTest, AMissingTextureWarnsOnceAcrossDraws)
{
    ParticleRenderer renderer;
    ASSERT_TRUE(renderer.init(assetDir()));

    ParticleEmitterComponent emitter;
    emitter.getConfig().emissionRate = 20.0f;
    emitter.getConfig().texturePath =
        "textures/vestige_missing_particle_" + Testing::vestigeTestStamp() + ".png";
    emitter.update(0.5f);
    ASSERT_GT(emitter.getData().count, 0) << "the emitter spawned nothing, so nothing was drawn";

    const std::vector<std::pair<const ParticleEmitterComponent*, glm::mat4>> emitters = {
        {&emitter, glm::mat4(1.0f)}};
    Camera camera(glm::vec3(0.0f, 0.0f, 10.0f), -90.0f, 0.0f);

    Logger::clearEntries();
    {
        Vestige::Test::ScopedLeakCheckDisable noLeakCheck;  // llvmpipe's first-draw state
        renderer.render(emitters, camera, glm::mat4(1.0f));
        renderer.render(emitters, camera, glm::mat4(1.0f));
        renderer.render(emitters, camera, glm::mat4(1.0f));
    }

    int warnings = 0;
    for (const LogEntry& entry : Logger::getEntries())
    {
        if (entry.message.find("Failed to load particle texture") != std::string::npos)
        {
            ++warnings;
        }
    }
    EXPECT_EQ(warnings, 1) << "three draws of an emitter with a missing texture";
}
