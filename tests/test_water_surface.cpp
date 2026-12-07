// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_water_surface.cpp
/// @brief Unit tests for WaterSurfaceConfig and WaterSurfaceComponent.
///
/// @note Tests run without an active GL context — any VAO/buffer/mesh upload
///       operations on WaterSurfaceComponent are skipped or short-circuit on a
///       null context. Only CPU-side state (config defaults, animation phase,
///       displacement math) is exercised here.
#include "scene/water_surface.h"
#include "utils/frustum.h"

#include <gtest/gtest.h>
#include <limits>
#include <glm/glm.hpp>
#include <glm/gtc/constants.hpp>
#include <glm/gtc/matrix_transform.hpp>

using namespace Vestige;

// ---------------------------------------------------------------------------
// WaterSurfaceConfig tests
// ---------------------------------------------------------------------------

TEST(WaterSurfaceConfigTest, DefaultValues)
{
    WaterSurfaceConfig config;

    EXPECT_FLOAT_EQ(config.width, 10.0f);
    EXPECT_FLOAT_EQ(config.depth, 10.0f);
    EXPECT_EQ(config.gridResolution, 128);
    EXPECT_EQ(config.numWaves, 2);
    EXPECT_EQ(WaterSurfaceConfig::MAX_WAVES, 4);
}

TEST(WaterSurfaceConfigTest, DefaultWaveParameters)
{
    WaterSurfaceConfig config;

    // First wave
    EXPECT_FLOAT_EQ(config.waves[0].amplitude, 0.02f);
    EXPECT_FLOAT_EQ(config.waves[0].wavelength, 2.0f);
    EXPECT_FLOAT_EQ(config.waves[0].speed, 0.5f);
    EXPECT_FLOAT_EQ(config.waves[0].direction, 0.0f);

    // Second wave
    EXPECT_FLOAT_EQ(config.waves[1].amplitude, 0.01f);
    EXPECT_FLOAT_EQ(config.waves[1].wavelength, 1.5f);
    EXPECT_FLOAT_EQ(config.waves[1].speed, 0.3f);
    EXPECT_FLOAT_EQ(config.waves[1].direction, 45.0f);
}

TEST(WaterSurfaceConfigTest, DefaultColors)
{
    WaterSurfaceConfig config;

    EXPECT_FLOAT_EQ(config.shallowColor.r, 0.1f);
    EXPECT_FLOAT_EQ(config.shallowColor.g, 0.4f);
    EXPECT_FLOAT_EQ(config.shallowColor.b, 0.5f);
    EXPECT_FLOAT_EQ(config.shallowColor.a, 0.8f);

    EXPECT_FLOAT_EQ(config.deepColor.r, 0.0f);
    EXPECT_FLOAT_EQ(config.deepColor.g, 0.1f);
    EXPECT_FLOAT_EQ(config.deepColor.b, 0.2f);
    EXPECT_FLOAT_EQ(config.deepColor.a, 1.0f);
}

TEST(WaterSurfaceConfigTest, DefaultSurfaceParameters)
{
    WaterSurfaceConfig config;

    EXPECT_FLOAT_EQ(config.depthDistance, 5.0f);
    EXPECT_FLOAT_EQ(config.refractionStrength, 0.02f);
    EXPECT_FLOAT_EQ(config.normalStrength, 1.0f);
    EXPECT_FLOAT_EQ(config.dudvStrength, 0.02f);
    EXPECT_FLOAT_EQ(config.flowSpeed, 0.3f);
    EXPECT_FLOAT_EQ(config.specularPower, 128.0f);
    EXPECT_FLOAT_EQ(config.reflectionResolutionScale, 0.25f);
    EXPECT_EQ(config.reflectionMode, WaterReflectionMode::PLANAR);
    EXPECT_TRUE(config.refractionEnabled);

    // Slice 18 Ts2: previously-untested caustic + qualityTier defaults.
    EXPECT_TRUE(config.causticsEnabled);
    EXPECT_FLOAT_EQ(config.causticsIntensity, 0.15f);
    EXPECT_FLOAT_EQ(config.causticsScale, 0.1f);
    EXPECT_EQ(config.qualityTier, 0);
}

// Slice 18 Ts1 cleanup: renamed from `WaveCountClamped` — the body
// never attempts an out-of-range write, so the clamp half of the
// contract is unpinned. `numWaves` is a plain public int with no
// runtime clamp; this test verifies only the in-range round-trip.
TEST(WaterSurfaceConfigTest, WaveCountInRangeRoundTrips)
{
    WaterSurfaceConfig config;

    config.numWaves = 4;
    EXPECT_LE(config.numWaves, WaterSurfaceConfig::MAX_WAVES);

    config.numWaves = 0;
    EXPECT_GE(config.numWaves, 0);
}

TEST(WaterSurfaceConfigTest, WaveDirectionDegrees)
{
    WaterSurfaceConfig config;

    // Verify direction is in degrees (not radians)
    config.waves[0].direction = 90.0f;
    EXPECT_FLOAT_EQ(config.waves[0].direction, 90.0f);

    // Conversion to radians should be done at render time
    float radians = config.waves[0].direction * glm::pi<float>() / 180.0f;
    EXPECT_NEAR(radians, glm::half_pi<float>(), 0.001f);
}

TEST(WaterSurfaceConfigTest, ModifyAllWaves)
{
    WaterSurfaceConfig config;
    config.numWaves = 4;

    for (int i = 0; i < WaterSurfaceConfig::MAX_WAVES; ++i)
    {
        config.waves[i].amplitude = 0.1f * (i + 1);
        config.waves[i].wavelength = 1.0f * (i + 1);
        config.waves[i].speed = 0.2f * (i + 1);
        config.waves[i].direction = 45.0f * i;
    }

    EXPECT_FLOAT_EQ(config.waves[2].amplitude, 0.3f);
    EXPECT_FLOAT_EQ(config.waves[3].direction, 135.0f);
}

// ---------------------------------------------------------------------------
// WaterSurfaceComponent tests (no OpenGL context — mesh tests are skipped)
// ---------------------------------------------------------------------------

TEST(WaterSurfaceComponentTest, DefaultConfig)
{
    WaterSurfaceComponent comp;
    const auto& config = comp.getConfig();

    EXPECT_FLOAT_EQ(config.width, 10.0f);
    EXPECT_FLOAT_EQ(config.depth, 10.0f);
    EXPECT_EQ(config.gridResolution, 128);
}

TEST(WaterSurfaceComponentTest, ConfigIsModifiable)
{
    WaterSurfaceComponent comp;
    comp.getConfig().width = 20.0f;
    comp.getConfig().depth = 15.0f;
    comp.getConfig().numWaves = 3;

    EXPECT_FLOAT_EQ(comp.getConfig().width, 20.0f);
    EXPECT_FLOAT_EQ(comp.getConfig().depth, 15.0f);
    EXPECT_EQ(comp.getConfig().numWaves, 3);
}

TEST(WaterSurfaceComponentTest, LocalWaterYIsZero)
{
    WaterSurfaceComponent comp;
    EXPECT_FLOAT_EQ(comp.getLocalWaterY(), 0.0f);
}

TEST(WaterSurfaceComponentTest, NoMeshWithoutGLContext)
{
    WaterSurfaceComponent comp;
    // Without an OpenGL context, VAO is 0 and index count is 0
    EXPECT_EQ(comp.getVao(), 0u);
    EXPECT_EQ(comp.getIndexCount(), 0);
}

TEST(WaterSurfaceComponentTest, EnableDisable)
{
    WaterSurfaceComponent comp;
    EXPECT_TRUE(comp.isEnabled());

    comp.setEnabled(false);
    EXPECT_FALSE(comp.isEnabled());

    comp.setEnabled(true);
    EXPECT_TRUE(comp.isEnabled());
}

TEST(WaterSurfaceComponentTest, ClonePreservesConfig)
{
    WaterSurfaceComponent comp;
    comp.getConfig().width = 25.0f;
    comp.getConfig().depth = 30.0f;
    comp.getConfig().numWaves = 3;
    comp.getConfig().waves[0].amplitude = 0.05f;
    comp.getConfig().shallowColor = {0.2f, 0.5f, 0.6f, 0.9f};
    comp.setEnabled(false);

    auto cloned = comp.clone();
    auto* clonedWater = dynamic_cast<WaterSurfaceComponent*>(cloned.get());
    ASSERT_NE(clonedWater, nullptr);

    const auto& clonedConfig = clonedWater->getConfig();
    EXPECT_FLOAT_EQ(clonedConfig.width, 25.0f);
    EXPECT_FLOAT_EQ(clonedConfig.depth, 30.0f);
    EXPECT_EQ(clonedConfig.numWaves, 3);
    EXPECT_FLOAT_EQ(clonedConfig.waves[0].amplitude, 0.05f);
    EXPECT_FLOAT_EQ(clonedConfig.shallowColor.r, 0.2f);
    EXPECT_FALSE(clonedWater->isEnabled());
}

// ---------------------------------------------------------------------------
// waterSurfaceWorldBounds + reflection-pass culling (3D_E-0028)
// ---------------------------------------------------------------------------
//
// The reflection and refraction passes each re-render the whole scene into an
// off-screen FBO, so the render loop skips both when no water surface lies in
// the camera frustum. These lock the two halves of that decision: the bounds
// must cover the mesh the component actually builds, and the frustum test must
// reject a pond behind the camera while accepting one in front.

TEST(WaterSurfaceBoundsTest, CoversMeshExtentAtIdentity)
{
    WaterSurfaceConfig config;   // 10 x 10, 2 waves @ 0.02 + 0.01 amplitude
    const AABB bounds = waterSurfaceWorldBounds(config, glm::mat4(1.0f));

    // Spans the full mesh footprint: buildMesh lays vertices over +/- width/2
    // in X and +/- depth/2 in Z.
    EXPECT_FLOAT_EQ(bounds.min.x, -5.0f);
    EXPECT_FLOAT_EQ(bounds.max.x, 5.0f);
    EXPECT_FLOAT_EQ(bounds.min.z, -5.0f);
    EXPECT_FLOAT_EQ(bounds.max.z, 5.0f);

    // Vertically inflated by the summed wave crest plus the fixed margin, so a
    // surface is never culled while a wave peak could still rasterise.
    EXPECT_GT(bounds.max.y, 0.03f);
    EXPECT_LT(bounds.min.y, -0.03f);
    EXPECT_FLOAT_EQ(bounds.max.y, -bounds.min.y);
}

TEST(WaterSurfaceBoundsTest, FollowsWorldTransform)
{
    WaterSurfaceConfig config;
    const glm::mat4 world = glm::translate(glm::mat4(1.0f), glm::vec3(100.0f, 7.0f, -40.0f));
    const AABB bounds = waterSurfaceWorldBounds(config, world);

    EXPECT_NEAR(bounds.getCenter().x, 100.0f, 1e-4f);
    EXPECT_NEAR(bounds.getCenter().y, 7.0f, 1e-4f);
    EXPECT_NEAR(bounds.getCenter().z, -40.0f, 1e-4f);
}

TEST(WaterSurfaceBoundsTest, ClampsOutOfRangeWaveCount)
{
    // numWaves is a plain int on a serialized config, so a bad scene file can
    // put it outside [0, MAX_WAVES]. Neither extreme may read past the array.
    WaterSurfaceConfig tooMany;
    tooMany.numWaves = 99;
    const AABB high = waterSurfaceWorldBounds(tooMany, glm::mat4(1.0f));

    WaterSurfaceConfig negative;
    negative.numWaves = -3;
    const AABB low = waterSurfaceWorldBounds(negative, glm::mat4(1.0f));

    EXPECT_GT(high.max.y, 0.0f);
    EXPECT_GT(low.max.y, 0.0f);
    EXPECT_GE(high.max.y, low.max.y);
}

TEST(WaterSurfaceCullTest, PondInFrontIsVisibleAndPondBehindIsCulled)
{
    // Mirrors the render loop's gate: a 20 x 20 pond 30 m along -Z, a camera at
    // the origin. Facing the pond it must render; turned 180 degrees away it
    // must be culled -- that turn is what the open_meadow visual-test viewpoint
    // exercises in-engine.
    WaterSurfaceConfig config;
    config.width = 20.0f;
    config.depth = 20.0f;
    const glm::mat4 pondWorld =
        glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -30.0f));
    const AABB pond = waterSurfaceWorldBounds(config, pondWorld);

    const glm::mat4 proj = glm::perspective(glm::radians(60.0f), 16.0f / 9.0f, 0.1f, 500.0f);

    const glm::mat4 lookAtPond =
        glm::lookAt(glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    EXPECT_TRUE(isAabbInFrustum(pond, extractFrustumPlanes(proj * lookAtPond)));

    const glm::mat4 lookAway =
        glm::lookAt(glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, 1.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    EXPECT_FALSE(isAabbInFrustum(pond, extractFrustumPlanes(proj * lookAway)));
}

TEST(WaterSurfaceCullTest, PondBeyondFarPlaneIsCulled)
{
    WaterSurfaceConfig config;
    config.width = 20.0f;
    config.depth = 20.0f;
    const AABB farPond = waterSurfaceWorldBounds(
        config, glm::translate(glm::mat4(1.0f), glm::vec3(0.0f, 0.0f, -4000.0f)));

    const glm::mat4 proj = glm::perspective(glm::radians(60.0f), 16.0f / 9.0f, 0.1f, 500.0f);
    const glm::mat4 view =
        glm::lookAt(glm::vec3(0.0f), glm::vec3(0.0f, 0.0f, -1.0f), glm::vec3(0.0f, 1.0f, 0.0f));

    EXPECT_FALSE(isAabbInFrustum(farPond, extractFrustumPlanes(proj * view)));
}

// ---------------------------------------------------------------------------
// waterAbsorptionCoefficients (turbidity)
// ---------------------------------------------------------------------------

TEST(WaterTurbidityTest, ZeroTurbidityKeepsClearWaterCoefficients)
{
    // Default must reproduce the values the shader used before turbidity
    // existed, so every water surface that does not opt in looks unchanged.
    const glm::vec3 c = waterAbsorptionCoefficients(0.0f);
    EXPECT_FLOAT_EQ(c.r, 0.4f);
    EXPECT_FLOAT_EQ(c.g, 0.2f);
    EXPECT_FLOAT_EQ(c.b, 0.1f);
}

TEST(WaterTurbidityTest, ClearWaterAbsorbsRedFastestAndBlueSlowest)
{
    // The ordering that makes deep clear water read blue.
    const glm::vec3 c = waterAbsorptionCoefficients(0.0f);
    EXPECT_GT(c.r, c.g);
    EXPECT_GT(c.g, c.b);
}

TEST(WaterTurbidityTest, TurbidWaterAbsorbsBlueFastest)
{
    // Silt and dissolved organics absorb hardest at short wavelengths, which
    // is what turns a murky pond green-brown instead of blue. At full turbidity
    // the blue channel must have overtaken the others.
    const glm::vec3 c = waterAbsorptionCoefficients(1.0f);
    EXPECT_GT(c.b, c.g);
    EXPECT_GT(c.b, c.r);
}

TEST(WaterTurbidityTest, TurbidWaterTransmitsGreenBest)
{
    // The reason a murky pond reads GREEN rather than brown or blue: silt and
    // algae leave a transmission window around 550 nm, so green must be the
    // least-absorbed channel once turbidity is up. An earlier revision absorbed
    // green harder than red, and the water came out blue-brown no matter what
    // the deep colour was set to — this pins the ordering that fixed it.
    const glm::vec3 c = waterAbsorptionCoefficients(0.6f);
    EXPECT_LT(c.g, c.r);
    EXPECT_LT(c.g, c.b);
}

TEST(WaterTurbidityTest, AbsorptionRisesMonotonicallyWithTurbidity)
{
    float prevSum = -1.0f;
    for (float t = 0.0f; t <= 1.0f; t += 0.1f)
    {
        const glm::vec3 c = waterAbsorptionCoefficients(t);
        const float sum = c.r + c.g + c.b;
        EXPECT_GT(sum, prevSum);
        prevSum = sum;
    }
}

TEST(WaterTurbidityTest, ClampsOutOfRangeTurbidity)
{
    // Serialized scenes and editor sliders can both deliver out-of-range values;
    // absorption must never go negative (which would amplify light instead of
    // attenuating it) or run away past the fully-turbid case.
    EXPECT_FLOAT_EQ(waterAbsorptionCoefficients(-5.0f).r,
                    waterAbsorptionCoefficients(0.0f).r);
    EXPECT_FLOAT_EQ(waterAbsorptionCoefficients(7.0f).b,
                    waterAbsorptionCoefficients(1.0f).b);
}

// --- 3D_E-0814: the reflection mode and refraction switch take effect ---------

namespace
{

WaterSurfaceConfig waterConfig(WaterReflectionMode mode, bool refraction, float scale = 0.25f)
{
    WaterSurfaceConfig config;
    config.reflectionMode = mode;
    config.refractionEnabled = refraction;
    config.reflectionResolutionScale = scale;
    return config;
}

} // namespace

TEST(WaterPlanarPasses, OnlyAPlanarSurfaceAsksForTheReflectionRender)
{
    WaterPlanarPasses passes;
    passes.add(waterConfig(WaterReflectionMode::NONE, false));
    passes.add(waterConfig(WaterReflectionMode::CUBEMAP, false));
    EXPECT_FALSE(passes.reflection);
    EXPECT_FALSE(passes.refraction);

    passes.add(waterConfig(WaterReflectionMode::PLANAR, false));
    EXPECT_TRUE(passes.reflection);
    EXPECT_FALSE(passes.refraction);
}

TEST(WaterPlanarPasses, OneSurfaceAskingForRefractionIsEnough)
{
    WaterPlanarPasses passes;
    passes.add(waterConfig(WaterReflectionMode::NONE, false));
    passes.add(waterConfig(WaterReflectionMode::NONE, true));
    EXPECT_TRUE(passes.refraction);
}

TEST(WaterPlanarPasses, SharpestPlanarScaleWinsAndOtherModesDoNotCount)
{
    WaterPlanarPasses passes;
    passes.add(waterConfig(WaterReflectionMode::PLANAR, true, 0.5f));
    passes.add(waterConfig(WaterReflectionMode::PLANAR, true, 0.25f));
    passes.add(waterConfig(WaterReflectionMode::CUBEMAP, true, 1.0f));
    EXPECT_FLOAT_EQ(passes.reflectionScale, 0.5f);
}

TEST(WaterSurfaceSources, NoneSamplesNoReflectionEvenWhenBothExist)
{
    const auto s = waterSurfaceSources(waterConfig(WaterReflectionMode::NONE, true),
                                       true, true, true);
    EXPECT_FALSE(s.reflectionTexture);
    EXPECT_FALSE(s.environmentMap);
    EXPECT_TRUE(s.refractionTexture);
}

TEST(WaterSurfaceSources, CubemapUsesTheEnvironmentNotAnotherSurfacesPlanarTexture)
{
    const auto s = waterSurfaceSources(waterConfig(WaterReflectionMode::CUBEMAP, true),
                                       true, true, true);
    EXPECT_FALSE(s.reflectionTexture);
    EXPECT_TRUE(s.environmentMap);
}

TEST(WaterSurfaceSources, PlanarUsesItsTextureAndKeepsTheEnvironmentFallback)
{
    const auto s = waterSurfaceSources(waterConfig(WaterReflectionMode::PLANAR, true),
                                       true, true, true);
    EXPECT_TRUE(s.reflectionTexture);
    EXPECT_TRUE(s.environmentMap);

    const auto noTexture = waterSurfaceSources(waterConfig(WaterReflectionMode::PLANAR, true),
                                               false, true, true);
    EXPECT_FALSE(noTexture.reflectionTexture);
    EXPECT_TRUE(noTexture.environmentMap);
}

TEST(WaterSurfaceSources, RefractionOffIgnoresAnotherSurfacesRefractionTexture)
{
    const auto s = waterSurfaceSources(waterConfig(WaterReflectionMode::PLANAR, false),
                                       true, true, true);
    EXPECT_FALSE(s.refractionTexture);
}

TEST(WaterSurfaceSources, MissingTexturesAreNeverSampled)
{
    const auto s = waterSurfaceSources(waterConfig(WaterReflectionMode::CUBEMAP, true),
                                       false, false, false);
    EXPECT_FALSE(s.reflectionTexture);
    EXPECT_FALSE(s.environmentMap);
    EXPECT_FALSE(s.refractionTexture);
}

TEST(WaterSurfaceConfigTest, ClampWavelengthRejectsZeroAndNegative_C088)
{
    EXPECT_FLOAT_EQ(WaterSurfaceConfig::clampWavelength(0.0f), WaterSurfaceConfig::MIN_WAVELENGTH);
    EXPECT_FLOAT_EQ(WaterSurfaceConfig::clampWavelength(-2.0f), WaterSurfaceConfig::MIN_WAVELENGTH);
    EXPECT_FLOAT_EQ(WaterSurfaceConfig::clampWavelength(std::numeric_limits<float>::quiet_NaN()),
                    WaterSurfaceConfig::MIN_WAVELENGTH);
    EXPECT_FLOAT_EQ(WaterSurfaceConfig::clampWavelength(3.0f), 3.0f);
}
