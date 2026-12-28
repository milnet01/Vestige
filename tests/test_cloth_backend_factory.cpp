// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_cloth_backend_factory.cpp
/// @brief Unit tests for the CPU↔GPU cloth-backend auto-select factory.

#include <gtest/gtest.h>

#include <limits>

#include "gl_test_fixture.h"
#include "physics/cloth_backend_factory.h"
#include "physics/cloth_component.h"
#include "physics/cloth_presets.h"
#include "physics/gpu_cloth_simulator.h"
#include "physics/cloth_simulator.h"  // For ClothConfig

#include <GLFW/glfw3.h>

using namespace Vestige;

TEST(ClothBackendFactory, ChooseAutoBelowThresholdIsCpu)
{
    ClothConfig cfg;
    cfg.width = 16;   // 16x16 = 256 particles, below threshold
    cfg.height = 16;
    EXPECT_EQ(chooseClothBackend(cfg, ClothBackendPolicy::AUTO, /*gpuSupported=*/true),
              ClothBackendChoice::CPU);
}

TEST(ClothBackendFactory, ChooseAutoAtOrAboveThresholdIsGpu)
{
    ClothConfig cfg;
    cfg.width = 32;   // 32x32 = 1024 particles, == threshold
    cfg.height = 32;
    EXPECT_EQ(chooseClothBackend(cfg, ClothBackendPolicy::AUTO, /*gpuSupported=*/true),
              ClothBackendChoice::GPU);

    cfg.width = 64;   // 64x64 = 4096 particles, well above threshold
    cfg.height = 64;
    EXPECT_EQ(chooseClothBackend(cfg, ClothBackendPolicy::AUTO, /*gpuSupported=*/true),
              ClothBackendChoice::GPU);
}

TEST(ClothBackendFactory, ChooseAutoFallsBackToCpuWhenGpuUnsupported)
{
    ClothConfig cfg;
    cfg.width = 100;  // 10000 particles, way above threshold
    cfg.height = 100;
    EXPECT_EQ(chooseClothBackend(cfg, ClothBackendPolicy::AUTO, /*gpuSupported=*/false),
              ClothBackendChoice::CPU);
}

TEST(ClothBackendFactory, ForceCpuAlwaysReturnsCpu)
{
    ClothConfig cfg;
    cfg.width = 200;
    cfg.height = 200;
    EXPECT_EQ(chooseClothBackend(cfg, ClothBackendPolicy::FORCE_CPU, /*gpuSupported=*/true),
              ClothBackendChoice::CPU);
}

TEST(ClothBackendFactory, ForceGpuRespectsCallerEvenWhenSmall)
{
    ClothConfig cfg;
    cfg.width = 4;
    cfg.height = 4;
    EXPECT_EQ(chooseClothBackend(cfg, ClothBackendPolicy::FORCE_GPU, /*gpuSupported=*/true),
              ClothBackendChoice::GPU);
}

// 3D_E-0874: FORCE_GPU returned GPU even with
// no compute support, so the factory built a GpuClothSimulator that could not
// run, and its "falling back to CPU" warning was unreachable.
TEST(ClothBackendFactory, ForceGpuFallsBackToCpuWithoutCompute)
{
    ClothConfig cfg;
    cfg.width = 100;
    cfg.height = 100;
    EXPECT_EQ(chooseClothBackend(cfg, ClothBackendPolicy::FORCE_GPU, /*gpuSupported=*/false),
              ClothBackendChoice::CPU);
}

TEST(ClothBackendFactory, CreateReturnsCpuWhenNoGlContext)
{
    // The test binary usually holds a live GL context (gl_test_fixture), so
    // release it for this call: with none current, isSupported() is false and
    // a cloth big enough for the GPU must still get the CPU solver.
    struct ReleaseContext
    {
        GLFWwindow* previous = glfwGetCurrentContext();
        ReleaseContext() { if (previous) glfwMakeContextCurrent(nullptr); }
        ~ReleaseContext() { if (previous) glfwMakeContextCurrent(previous); }
    } released;
    ASSERT_FALSE(GpuClothSimulator::isSupported());

    ClothConfig cfg;
    cfg.width = 100;
    cfg.height = 100;
    auto backend = createClothSolverBackend(cfg, ClothBackendPolicy::AUTO,
                                              /*shaderPath=*/"unused");
    ASSERT_NE(backend.get(), nullptr);
    EXPECT_NE(dynamic_cast<ClothSimulator*>(backend.get()), nullptr)
        << "AUTO picked a GPU solver with no GL context";
}

TEST(ClothBackendFactory, CreateForceCpuYieldsCpuBackendThatInitializes)
{
    ClothConfig cfg;
    cfg.width = 4;
    cfg.height = 4;
    cfg.spacing = 0.1f;
    auto backend = createClothSolverBackend(cfg, ClothBackendPolicy::FORCE_CPU, "");
    ASSERT_NE(backend.get(), nullptr);
    backend->initialize(cfg);
    EXPECT_TRUE(backend->isInitialized());
    EXPECT_EQ(backend->getParticleCount(), 16u);
}

TEST(ClothBackendFactory, ThresholdConstantMatchesDoc)
{
    // Sanity-pin so a refactor that bumps the threshold without updating
    // the design doc fails loudly.
    EXPECT_EQ(GPU_AUTO_SELECT_THRESHOLD, 1024u);
}

TEST(ClothBackendFactory, ChooseAutoCountsParticlesWithoutWrapping)
{
    ClothConfig cfg;
    cfg.width = 65536;   // 65536 x 65536 wraps to 0 in 32 bits
    cfg.height = 65536;
    EXPECT_EQ(chooseClothBackend(cfg, ClothBackendPolicy::AUTO, /*gpuSupported=*/true),
              ClothBackendChoice::GPU);
}

// 3D_E-0874: initialize() never checked whether the
// solver accepted the config, so a refused one still reported isReady().
TEST(ClothComponentInit, RefusedConfigLeavesTheComponentNotReady)
{
    ClothConfig cfg;
    cfg.width = 1;   // under the 2x2 minimum: the solver refuses it
    cfg.height = 1;
    ClothComponent component;
    component.setBackendPolicy(ClothBackendPolicy::FORCE_CPU);
    component.initialize(cfg, nullptr);
    EXPECT_FALSE(component.isReady());
}

// 3D_E-0874: the GPU backend dropped a sphere
// of radius 0 or less while the CPU backend clamped it to 1 mm and kept it.
// Both now refuse a radius that is not positive and finite.
TEST(ClothColliderParity, BothBackendsRefuseADegenerateSphere)
{
    const float nan = std::numeric_limits<float>::quiet_NaN();
    ClothSimulator cpu;
    GpuClothSimulator gpu;  // adding a collider needs no GL context
    for (float radius : {0.0f, -1.0f, nan})
    {
        cpu.addSphereCollider(glm::vec3(0.0f), radius);
        gpu.addSphereCollider(glm::vec3(0.0f), radius);
    }
    EXPECT_EQ(cpu.getSphereColliderCount(), 0u);
    EXPECT_EQ(gpu.getSphereColliderCount(), 0u);
    cpu.addSphereCollider(glm::vec3(0.0f), 0.5f);
    gpu.addSphereCollider(glm::vec3(0.0f), 0.5f);
    EXPECT_EQ(cpu.getSphereColliderCount(), 1u);
    EXPECT_EQ(gpu.getSphereColliderCount(), 1u);
}

// C-032 (3D_E-1080): no production code gave a ClothComponent a shader
// directory, so the factory always replaced the GPU choice with the CPU
// solver. Engine::initialize now sets the process-wide default that every
// component without its own path uses; this test sets it the same way and
// gives the component no path of its own, as the engine's scene setup does.
class ClothComponentGpuTest : public ::Vestige::Test::GLTestFixture
{
protected:
    void TearDown() override
    {
        ClothComponent::setDefaultShaderPath("");
    }
};

TEST_F(ClothComponentGpuTest, LargeClothRunsOnTheGpuWithTheDefaultShaderDirectory)
{
    if (!GpuClothSimulator::isSupported())
    {
        GTEST_SKIP() << "no GL 4.5 compute in this environment";
    }
    ClothComponent::setDefaultShaderPath(VESTIGE_SHADER_DIR);

    ClothConfig cfg;
    cfg.width = 32;   // 1024 particles: the AUTO threshold
    cfg.height = 32;
    cfg.spacing = 0.05f;
    ClothComponent cloth;
    cloth.initialize(cfg, nullptr);
    ASSERT_TRUE(cloth.isReady());

    auto* gpu = dynamic_cast<GpuClothSimulator*>(&cloth.getSimulator());
    ASSERT_NE(gpu, nullptr) << "a 32x32 cloth under AUTO must get the GPU backend";
    EXPECT_TRUE(gpu->hasShaders());

    // The GPU solver drives the drawn mesh: an unpinned cloth falls.
    const float startMinY = cloth.getMesh().getLocalBounds().min.y;
    for (int frame = 0; frame < 30; ++frame)
    {
        cloth.update(1.0f / 60.0f);
    }
    EXPECT_LT(cloth.getMesh().getLocalBounds().min.y, startMinY - 0.1f);
}

// A GPU cloth whose compute shaders fail to load never moves (simulate()
// returns early), so the component falls back to the CPU solver instead.
TEST_F(ClothComponentGpuTest, LargeClothFallsBackToTheCpuWhenItsShadersDoNotLoad)
{
    if (!GpuClothSimulator::isSupported())
    {
        GTEST_SKIP() << "no GL 4.5 compute in this environment";
    }
    ClothComponent::setDefaultShaderPath(std::string(VESTIGE_SHADER_DIR) + "/no_such_folder");

    ClothConfig cfg;
    cfg.width = 32;   // 1024 particles: the AUTO threshold
    cfg.height = 32;
    cfg.spacing = 0.05f;
    ClothComponent cloth;
    cloth.initialize(cfg, nullptr);
    ASSERT_TRUE(cloth.isReady());

    EXPECT_EQ(dynamic_cast<GpuClothSimulator*>(&cloth.getSimulator()), nullptr)
        << "a GPU backend with no shaders must be replaced by the CPU solver";
    const float startMinY = cloth.getMesh().getLocalBounds().min.y;
    for (int frame = 0; frame < 30; ++frame)
    {
        cloth.update(1.0f / 60.0f);
    }
    EXPECT_LT(cloth.getMesh().getLocalBounds().min.y, startMinY - 0.1f);
}

// C-484: applying a preset set mass, stiffness, damping and wind but left the
// friction where it was.
class ClothComponentPresetTest : public ::Vestige::Test::GLTestFixture {};

TEST_F(ClothComponentPresetTest, PresetSetsFriction)
{
    ClothConfig cfg;
    cfg.width = 8;
    cfg.height = 8;
    cfg.spacing = 0.1f;
    ClothComponent cloth;
    cloth.setBackendPolicy(ClothBackendPolicy::FORCE_CPU);
    cloth.initialize(cfg, nullptr);
    ASSERT_TRUE(cloth.isReady());

    cloth.getSimulator().setFriction(0.9f, 0.8f);
    cloth.applyPreset(ClothPresetType::BANNER);

    const ClothPresetConfig banner = ClothPresets::banner();
    EXPECT_FLOAT_EQ(cloth.getSimulator().getStaticFriction(), banner.staticFriction);
    EXPECT_FLOAT_EQ(cloth.getSimulator().getKineticFriction(), banner.kineticFriction);
}

// 3D_E-1502: at zero strength the direction was lost, and the preset's wind
// blew along +Z.
TEST_F(ClothComponentPresetTest, PresetKeepsTheWindDirection_1502)
{
    ClothConfig cfg;
    cfg.width = 8;
    cfg.height = 8;
    cfg.spacing = 0.1f;
    ClothComponent cloth;
    cloth.setBackendPolicy(ClothBackendPolicy::FORCE_CPU);
    cloth.initialize(cfg, nullptr);
    ASSERT_TRUE(cloth.isReady());

    const glm::vec3 west(-1.0f, 0.0f, 0.0f);
    cloth.getSimulator().setWind(west, 0.0f);
    cloth.applyPreset(ClothPresetType::BANNER);
    EXPECT_EQ(cloth.getSimulator().getWindDirection(), west);

    cloth.getSimulator().setWind(glm::vec3(0.0f), 0.0f);
    cloth.applyPreset(ClothPresetType::BANNER);
    EXPECT_EQ(cloth.getSimulator().getWindDirection(), glm::vec3(0.0f, 0.0f, 1.0f))
        << "with no direction to keep";
}
