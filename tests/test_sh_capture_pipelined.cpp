// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_sh_capture_pipelined.cpp
/// @brief 3D_E-1156 — the SH probe bake keeps several probe readbacks in
///        flight, and the baked grid is identical to waiting after every probe.
///
/// A small grid is baked twice through the real Renderer on one scene: once
/// with one readback in flight (the old map-after-every-probe behaviour) and
/// once with several. Each probe's nine coefficients must match exactly; a
/// probe projected into the wrong cell would show as a mismatch, because the
/// scene's emissive panels make neighbouring probes see different light.
#include "core/event_bus.h"
#include "core/system_events.h"
#include "gl_test_fixture.h"
#include "renderer/camera.h"
#include "renderer/light_probe_manager.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "renderer/renderer.h"
#include "renderer/sh_probe_grid.h"
#include "scene/scene.h"
#include "shader_parity_helpers.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

#include <memory>
#include <set>
#include <string>
#include <tuple>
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

class SHCapturePipelinedTest : public GLTestFixture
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

        m_red.setEmissive(glm::vec3(1.0f, 0.1f, 0.1f));
        m_red.setEmissiveStrength(4.0f);
        m_green.setEmissive(glm::vec3(0.1f, 1.0f, 0.1f));
        m_green.setEmissiveStrength(4.0f);
        m_floor.setAlbedo(glm::vec3(0.6f));
    }

    void TearDown() override
    {
        m_plane.reset();
        m_renderer.reset();
    }

    SceneRenderData scene() const
    {
        SceneRenderData data;
        data.hasDirectionalLight = true;
        data.directionalLight.direction = glm::normalize(glm::vec3(0.3f, -1.0f, 0.2f));
        auto add = [&](const Material* material, const glm::mat4& world, uint32_t id)
        {
            SceneRenderData::RenderItem item{};
            item.mesh = m_plane.get();
            item.material = material;
            item.worldMatrix = world;
            item.worldBounds = AABB{glm::vec3(-6.0f, -1.0f, -6.0f), glm::vec3(6.0f, 4.0f, 6.0f)};
            item.entityId = id;
            data.renderItems.push_back(item);
        };
        // A wide grey floor, a red panel to one side and a green one overhead.
        add(&m_floor, glm::scale(glm::mat4(1.0f), glm::vec3(10.0f, 1.0f, 10.0f)), 1);
        add(&m_red, glm::translate(glm::mat4(1.0f), glm::vec3(-2.5f, 1.0f, 0.0f))
                     * glm::rotate(glm::mat4(1.0f), glm::radians(-90.0f), glm::vec3(0, 0, 1))
                     * glm::scale(glm::mat4(1.0f), glm::vec3(2.0f)), 2);
        add(&m_green, glm::translate(glm::mat4(1.0f), glm::vec3(1.0f, 3.0f, 1.0f))
                       * glm::rotate(glm::mat4(1.0f), glm::radians(180.0f), glm::vec3(1, 0, 0))
                       * glm::scale(glm::mat4(1.0f), glm::vec3(1.5f)), 3);
        return data;
    }

    /// Bakes the grid with this many readbacks in flight; returns every
    /// probe's coefficients in x, y, z order.
    std::vector<glm::vec3> bake(int inFlight)
    {
        SHProbeGrid* grid = m_renderer->getSHProbeGrid();
        SHGridConfig config;
        config.worldMin = glm::vec3(-2.0f, 0.5f, -2.0f);
        config.worldMax = glm::vec3(2.0f, 2.5f, 2.0f);
        config.resolution = kRes;
        EXPECT_TRUE(grid->initialize(config));
        // Mark every probe, so that one the bake skipped shows.
        const glm::vec3 marker[9] = {glm::vec3(kMarker), glm::vec3(kMarker), glm::vec3(kMarker),
                                     glm::vec3(kMarker), glm::vec3(kMarker), glm::vec3(kMarker),
                                     glm::vec3(kMarker), glm::vec3(kMarker), glm::vec3(kMarker)};
        for (int z = 0; z < kRes.z; ++z)
            for (int y = 0; y < kRes.y; ++y)
                for (int x = 0; x < kRes.x; ++x)
                    grid->setProbeIrradiance(x, y, z, marker);

        m_renderer->setSHCaptureReadbacksInFlight(inFlight);
        const SceneRenderData data = scene();
        Camera camera(glm::vec3(0.0f, 1.5f, 4.0f), -90.0f, 0.0f);
        m_renderer->captureSHGrid(data, camera, 1.0f, 8);

        std::vector<glm::vec3> out;
        for (int z = 0; z < kRes.z; ++z)
        {
            for (int y = 0; y < kRes.y; ++y)
            {
                for (int x = 0; x < kRes.x; ++x)
                {
                    glm::vec3 coeffs[9];
                    grid->getProbeIrradiance(x, y, z, coeffs);
                    EXPECT_NE(coeffs[0], glm::vec3(kMarker))
                        << "probe (" << x << "," << y << "," << z << ") was not baked";
                    out.insert(out.end(), coeffs, coeffs + 9);
                }
            }
        }
        return out;
    }

    static constexpr glm::ivec3 kRes{3, 2, 3};
    static constexpr float kMarker = -1234.5f;

    EventBus m_bus;
    std::unique_ptr<Renderer> m_renderer;
    std::unique_ptr<Mesh> m_plane;
    Material m_floor;
    Material m_red;
    Material m_green;
};

} // namespace

TEST_F(SHCapturePipelinedTest, ReadbacksInFlightBakeTheSameGridAsOneAtATime)
{
    const std::vector<glm::vec3> serial = bake(1);
    const std::vector<glm::vec3> pipelined = bake(4);
    // The largest ring: the eighteen probes wrap it twice.
    const std::vector<glm::vec3> allQueued = bake(Renderer::kMaxSHCaptureReadbacks);
    ASSERT_EQ(serial.size(), static_cast<size_t>(kRes.x * kRes.y * kRes.z * 9));
    ASSERT_EQ(pipelined.size(), serial.size());
    ASSERT_EQ(allQueued.size(), serial.size());

    // The scene must light probes differently, or a probe baked into the
    // wrong cell would go unseen.
    std::set<std::tuple<float, float, float>> distinctDc;
    for (size_t p = 0; p < serial.size(); p += 9)
    {
        distinctDc.insert({serial[p].r, serial[p].g, serial[p].b});
    }
    ASSERT_GE(distinctDc.size(), serial.size() / 9 / 2)
        << "too few probes differ for a misplaced probe to show";

    for (size_t i = 0; i < serial.size(); ++i)
    {
        const size_t probe = i / 9;
        EXPECT_EQ(pipelined[i], serial[i]) << "probe " << probe << " coefficient " << i % 9
            << " differs with 4 readbacks in flight";
        EXPECT_EQ(allQueued[i], serial[i]) << "probe " << probe << " coefficient " << i % 9
            << " differs with every readback in flight";
        if (HasFailure())
        {
            return;
        }
    }
}

TEST_F(SHCapturePipelinedTest, LeavingASceneDropsItsBakedLight_1652)
{
    bake(4);
    SHProbeGrid* grid = m_renderer->getSHProbeGrid();
    LightProbeManager* probes = m_renderer->getLightProbeManager();
    probes->addProbe(glm::vec3(0.0f), AABB{glm::vec3(-1.0f), glm::vec3(1.0f)});
    ASSERT_TRUE(grid->isReady());
    ASSERT_EQ(probes->getProbeCount(), 1);

    // Stopping a play test puts the same scene back, light and all.
    m_bus.publish(SceneUnloadedEvent(nullptr, /*isRestoring=*/true));
    EXPECT_TRUE(grid->isReady());
    EXPECT_EQ(probes->getProbeCount(), 1);

    m_bus.publish(SceneUnloadedEvent(nullptr));
    EXPECT_FALSE(grid->isReady());
    EXPECT_FALSE(grid->isInitialized());
    EXPECT_EQ(probes->getProbeCount(), 0);
}

TEST_F(SHCapturePipelinedTest, ASecondBakeStartsFromDarkness_1652)
{
    bake(4);
    SHProbeGrid* grid = m_renderer->getSHProbeGrid();
    ASSERT_TRUE(grid->isReady());

    SHGridConfig config;
    config.resolution = kRes;
    ASSERT_TRUE(grid->initialize(config));
    EXPECT_FALSE(grid->isReady()) << "the first capture would be lit by the last bake";
    glm::vec3 coeffs[9];
    grid->getProbeIrradiance(1, 1, 1, coeffs);
    EXPECT_EQ(coeffs[0], glm::vec3(0.0f));
}

class SHGridLookupTest : public GLTestFixture {};

TEST_F(SHGridLookupTest, ASurfaceAtAProbeGetsThatProbesLight_1651)
{
    // u_shTex takes SHProbeGrid::FIRST_TEXTURE_UNIT and the six after it.
    Vestige::Test::ShaderProgram lookup(
        "#version 450 core\n"
        "layout(location = 0) out vec4 outColor;\n"
        "layout(binding = 17) uniform sampler3D u_shTex[7];\n"
        "uniform vec3 u_shGridWorldMin;\n"
        "uniform vec3 u_shGridWorldMax;\n"
        "uniform float u_shNormalBias;\n"
        "uniform vec3 u_position;\n"
        + Vestige::Test::extractGlslFunction(Vestige::Test::readShaderFile("scene.frag.glsl"),
                                             "evaluateSHGridIrradiance")
        + "\nvoid main() { outColor = vec4(evaluateSHGridIrradiance("
          "u_position, vec3(0.0, 1.0, 0.0)), 1.0); }\n");
    ASSERT_TRUE(lookup.valid());

    SHGridConfig config;
    config.worldMin = glm::vec3(-3.0f, 0.0f, 10.0f);
    config.worldMax = glm::vec3(3.0f, 4.0f, 16.0f);
    config.resolution = glm::ivec3(4, 2, 3);
    SHProbeGrid grid;
    ASSERT_TRUE(grid.initialize(config));
    const auto light = [](int x, int y, int z, glm::vec3 (&coeffs)[9])
    {
        coeffs[0] = glm::vec3(1.0f + static_cast<float>(x * x), 1.0f + 5.0f * static_cast<float>(y),
                              1.0f + 3.0f * static_cast<float>(z * z));
    };
    const auto forEachProbe = [&config](const auto& visit)
    {
        for (int z = 0; z < config.resolution.z; ++z)
            for (int y = 0; y < config.resolution.y; ++y)
                for (int x = 0; x < config.resolution.x; ++x)
                    visit(x, y, z);
    };
    forEachProbe([&](int x, int y, int z)
    {
        glm::vec3 coeffs[9] = {};
        light(x, y, z, coeffs);
        grid.setProbeIrradiance(x, y, z, coeffs);
    });
    grid.upload();
    grid.bind();

    // Where Renderer::captureSHGrid stands to bake each probe.
    const glm::vec3 step = (config.worldMax - config.worldMin)
        / glm::vec3(config.resolution - 1);
    forEachProbe([&](int x, int y, int z)
    {
        glm::vec3 coeffs[9] = {};
        light(x, y, z, coeffs);
        const glm::vec3 expected =
            SHProbeGrid::evaluateIrradianceCpu(coeffs, glm::vec3(0.0f, 1.0f, 0.0f));
        const glm::vec3 position = config.worldMin + step * glm::vec3(x, y, z);
        const glm::vec4 got = lookup.run({{"u_shGridWorldMin", config.worldMin},
                                          {"u_shGridWorldMax", config.worldMax},
                                          {"u_shNormalBias", 0.0f}, {"u_position", position}});
        for (int c = 0; c < 3; ++c)
        {
            EXPECT_NEAR(got[c], expected[c], 0.01f * expected[c])
                << "probe (" << x << ", " << y << ", " << z << ") channel " << c;
        }
    });
}
