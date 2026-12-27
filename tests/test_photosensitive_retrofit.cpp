// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_photosensitive_retrofit.cpp
/// @brief Phase 10.7 slice C — regression tests for the photosensitive
///        consumer retrofits. Covers the particle-emitter flicker
///        clamp (C2) through its public `getCoupledLight` surface.
///
/// The bloom retrofit (C1) is validated indirectly through the
/// underlying `limitBloomIntensity` helper's existing tests in
/// `test_photosensitive_safety.cpp`; its renderer wire-up is a
/// one-line clamp at the uniform-upload site that would need a live
/// GL context to test directly, which is outside the unit-test
/// budget.

#include <gtest/gtest.h>

#include "accessibility/photosensitive_safety.h"
#include "scene/particle_emitter.h"
#include "scene/particle_presets.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

using namespace Vestige;

namespace
{

// Build a minimal fire emitter with one live particle so
// `getCoupledLight` returns a value instead of nullopt.
ParticleEmitterComponent makeLivingFireEmitter(float flickerSpeed,
                                                float lightIntensity = 1.0f)
{
    ParticleEmitterComponent emitter;
    auto& cfg = emitter.getConfig();
    cfg.emitsLight     = true;
    cfg.flickerSpeed   = flickerSpeed;
    cfg.lightColor     = glm::vec3(1.0f);
    cfg.lightIntensity = lightIntensity;
    cfg.lightRange     = 5.0f;
    // Run one update tick with a positive emission rate so the
    // emitter spawns at least one particle. That gives `m_data.count
    // > 0` and `getCoupledLight` returns a value.
    cfg.emissionRate = 10.0f;
    cfg.maxParticles = 16;
    // update() spawns particles; ensure the data container is
    // pre-sized.
    for (int i = 0; i < 4; ++i)
    {
        emitter.update(0.1f);
    }
    return emitter;
}

constexpr float SAMPLE_RATE = 60.0f;

/// The red channel of the coupled light, once per frame for 30 seconds.
std::vector<float> lightSignal(const ParticleEmitterConfig& config, bool safeMode,
                               const PhotosensitiveLimits& limits)
{
    ParticleEmitterComponent emitter;
    emitter.getConfig() = config;
    std::vector<float> signal;
    for (int i = 0; i < 1800; ++i)
    {
        emitter.update(1.0f / SAMPLE_RATE);
        if (const auto light = emitter.getCoupledLight(glm::vec3(0.0f), safeMode, limits))
        {
            signal.push_back(light->diffuse.r);
        }
    }
    return signal;
}

/// How strongly @a signal swings at @a hz, as a part of its average level.
/// A Hann window keeps a strong slow swing from leaking into other rates.
double swingAt(const std::vector<float>& signal, double hz)
{
    constexpr double TWO_PI = 6.283185307179586;
    const double count = static_cast<double>(signal.size());
    double mean = 0.0;
    for (const float value : signal)
    {
        mean += static_cast<double>(value) / count;
    }
    double re = 0.0;
    double im = 0.0;
    double weights = 0.0;
    for (std::size_t i = 0; i < signal.size(); ++i)
    {
        const double n = static_cast<double>(i);
        const double weight = 0.5 - 0.5 * std::cos(TWO_PI * n / count);
        const double angle = TWO_PI * hz * n / static_cast<double>(SAMPLE_RATE);
        re += weight * (static_cast<double>(signal[i]) - mean) * std::cos(angle);
        im += weight * (static_cast<double>(signal[i]) - mean) * std::sin(angle);
        weights += weight;
    }
    return 2.0 * std::sqrt(re * re + im * im) / weights / mean;
}

/// The strongest swing above @a hz, up to 14 Hz.
double strongestSwingAbove(const std::vector<float>& signal, double hz)
{
    double strongest = 0.0;
    for (double f = hz + 0.2; f < 14.0; f += 0.05)
    {
        strongest = std::max(strongest, swingAt(signal, f));
    }
    return strongest;
}

} // namespace

// -- C2: particle-emitter flicker clamp --

TEST(PhotosensitiveFlicker, DisabledModeReturnsCoupledLightUnchanged)
{
    // With safe mode off the flicker signal comes out exactly as the
    // pre-retrofit implementation would have produced it. The easiest
    // way to verify this is to compare two calls: safe-mode-off vs.
    // safe-mode-on with limits so wide they are inert. Both should
    // produce identical diffuse colour.
    const float flickerSpeed = 3.0f; // fastest part ~2.8 Hz, under the fixed 3 Hz
    auto emitter = makeLivingFireEmitter(flickerSpeed);

    auto lightOff = emitter.getCoupledLight(glm::vec3(0.0f), false);
    PhotosensitiveLimits openLimits;
    openLimits.maxStrobeHz = 1000.0f; // inert ceiling
    auto lightOnOpen =
        emitter.getCoupledLight(glm::vec3(0.0f), true, openLimits);

    ASSERT_TRUE(lightOff.has_value());
    ASSERT_TRUE(lightOnOpen.has_value());
    EXPECT_FLOAT_EQ(lightOff->diffuse.r, lightOnOpen->diffuse.r);
}

TEST(PhotosensitiveFlicker, SafeModeClampsAboveCeilingEmitter)
{
    // Authored flicker well above the 2 Hz default ceiling: 20 / (2π) ≈
    // 3.18 Hz at its slowest rate. Safe mode should therefore slow it.
    // We verify behaviourally: at a pinned phase the clamped flicker
    // must differ from the unclamped one.
    auto emitterA = makeLivingFireEmitter(20.0f, 2.0f);
    auto emitterB = makeLivingFireEmitter(20.0f, 2.0f);

    PhotosensitiveLimits limits;
    limits.maxStrobeHz = 2.0f;

    // Pin the comparison at a guaranteed-difference phase rather than the
    // incidental m_elapsedTime the setup ticks happen to leave behind (where
    // the two signals could coincidentally match). At 0.25 s the slowed
    // flicker is above its middle level and the authored one below, so the two
    // values cannot coincide. restart() clears the setup time so the
    // single update lands the phase exactly; it also re-spawns particles,
    // keeping count > 0 for getCoupledLight.
    const float quarterSecond = 0.25f;
    emitterA.restart();
    emitterB.restart();
    emitterA.update(quarterSecond);
    emitterB.update(quarterSecond);

    auto lightOff = emitterA.getCoupledLight(glm::vec3(0.0f), false);
    auto lightOn  = emitterB.getCoupledLight(glm::vec3(0.0f), true, limits);

    ASSERT_TRUE(lightOff.has_value());
    ASSERT_TRUE(lightOn.has_value());
    EXPECT_NE(lightOff->diffuse.r, lightOn->diffuse.r);
}

TEST(PhotosensitiveFlicker, SafeModeBelowCeilingIsIdentityPass)
{
    // At flickerSpeed 2 even the fastest part of the flicker is ≈ 1.85 Hz,
    // below the 2 Hz default cap. Safe mode on should produce the *same*
    // light as safe mode off.
    const float flickerSpeed = 2.0f;
    auto emitterA = makeLivingFireEmitter(flickerSpeed);
    auto emitterB = makeLivingFireEmitter(flickerSpeed);

    auto lightOff = emitterA.getCoupledLight(glm::vec3(0.0f), false);
    auto lightOn  = emitterB.getCoupledLight(glm::vec3(0.0f), true);

    ASSERT_TRUE(lightOff.has_value());
    ASSERT_TRUE(lightOn.has_value());
    EXPECT_FLOAT_EQ(lightOff->diffuse.r, lightOn->diffuse.r);
}

TEST(PhotosensitiveFlicker, CoupledLightStillEmittedWhenClamped)
{
    // Safe-mode clamp should not suppress the coupled light entirely
    // — only slow its flicker. The returned light must still be
    // non-empty and have non-zero diffuse intensity.
    auto emitter = makeLivingFireEmitter(20.0f, 5.0f);
    PhotosensitiveLimits limits;
    limits.maxStrobeHz = 2.0f;

    auto light = emitter.getCoupledLight(glm::vec3(0.0f), true, limits);
    ASSERT_TRUE(light.has_value());
    EXPECT_GT(light->diffuse.r, 0.0f);
}

// 3D_E-1504: the light is a product of three sines, so it also swings at up to
// 5.8 times the base rate. Safe mode must hold every one of them.
TEST(PhotosensitiveFlicker, SafeModeHoldsEveryPartOfTheFlickerUnderTheCeiling_1504)
{
    const PhotosensitiveLimits limits;
    const double ceiling = static_cast<double>(limits.maxStrobeHz);
    const std::pair<const char*, ParticleEmitterConfig> presets[] = {
        {"torch", ParticlePresets::torchFire()},
        {"candle", ParticlePresets::candleFlame()},
        {"campfire", ParticlePresets::campfire()},
    };
    for (const auto& [name, config] : presets)
    {
        const auto normal = lightSignal(config, false, limits);
        const auto safe = lightSignal(config, true, limits);
        ASSERT_GT(safe.size(), 1700u) << name;  // none before the first particle
        // The measure does see the fast parts when nothing holds them.
        EXPECT_GT(strongestSwingAbove(normal, ceiling), 0.01) << name;
        EXPECT_LT(strongestSwingAbove(safe, ceiling), 0.001) << name;
    }
}

// -- Sanity for the Hz conversion used in the retrofit --

TEST(PhotosensitiveFlicker, AuthoredSpeedConvertsToExpectedHz)
{
    // Sanity-check that clampStrobeHz with the same conversion
    // reproduces the expected cap. flickerSpeed=20 → 3.18 Hz →
    // clamp at 2 Hz → effective flickerSpeed = 2 * 2π ≈ 12.566.
    static constexpr float TWO_PI = 6.28318530717958647692f;
    const float authoredSpeed = 20.0f;
    const float authoredHz    = authoredSpeed / TWO_PI;

    PhotosensitiveLimits limits;
    limits.maxStrobeHz = 2.0f;

    const float safeHz    = clampStrobeHz(authoredHz, true, limits);
    const float safeSpeed = safeHz * TWO_PI;

    EXPECT_NEAR(authoredHz, 3.18309886f, 1e-4f);
    EXPECT_FLOAT_EQ(safeHz, 2.0f);
    EXPECT_NEAR(safeSpeed, 12.566371f, 1e-4f);
}
