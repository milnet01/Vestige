// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_cloth_presets.cpp
/// @brief Unit tests for cloth presets and ClothSimulator live parameter updates.
#include <gtest/gtest.h>

#include "physics/cloth_presets.h"
#include "physics/cloth_simulator.h"
#include "cloth_test_helpers.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

using namespace Vestige;
using Vestige::Testing::clothLiveParamConfig;

// ---------------------------------------------------------------------------
// Preset validation
//
// /test-audit 2026-05-17 Ts19-PA1: the four "for each preset" tests below
// each copy-pasted the same 5-element initializer list. Adding a preset
// (CUSTOM was already missed in the mass/substeps/compliance checks)
// previously required four parallel edits; TEST_P over `ValuesIn(...)`
// makes the preset set the single source of truth.
// ---------------------------------------------------------------------------

// All real presets, including CUSTOM (which forwards to LINEN_CURTAIN
// defaults). The name-list test still iterates COUNT so it catches a
// new enum value that wasn't named at all.
static auto allClothPresetTypes()
{
    return ::testing::Values(
        ClothPresetType::LINEN_CURTAIN,
        ClothPresetType::TENT_FABRIC,
        ClothPresetType::BANNER,
        ClothPresetType::HEAVY_DRAPE,
        ClothPresetType::STIFF_FENCE,
        ClothPresetType::CUSTOM);
}

class ClothPresetParam : public ::testing::TestWithParam<ClothPresetType> {};

TEST_P(ClothPresetParam, HasPositiveMass)
{
    auto preset = ClothPresets::getPresetConfig(GetParam());
    EXPECT_GT(preset.solver.particleMass, 0.0f)
        << "Preset " << ClothPresets::getPresetName(GetParam())
        << " has non-positive mass";
}

TEST_P(ClothPresetParam, HasPositiveSubsteps)
{
    auto preset = ClothPresets::getPresetConfig(GetParam());
    EXPECT_GE(preset.solver.substeps, 1)
        << "Preset " << ClothPresets::getPresetName(GetParam())
        << " has invalid substeps";
}

TEST_P(ClothPresetParam, HasNonNegativeCompliance)
{
    auto preset = ClothPresets::getPresetConfig(GetParam());
    EXPECT_GE(preset.solver.stretchCompliance, 0.0f);
    EXPECT_GE(preset.solver.shearCompliance, 0.0f);
    EXPECT_GE(preset.solver.bendCompliance, 0.0f);
}

TEST_P(ClothPresetParam, CanInitializeSimulator)
{
    auto preset = ClothPresets::getPresetConfig(GetParam());
    // Set a small grid (don't use preset's default 20x20 — just verify it can init)
    preset.solver.width = 5;
    preset.solver.height = 5;

    ClothSimulator sim;
    sim.initialize(preset.solver);
    EXPECT_TRUE(sim.isInitialized())
        << "Preset " << ClothPresets::getPresetName(GetParam())
        << " failed to initialize";
    EXPECT_EQ(sim.getParticleCount(), 25u);
}

INSTANTIATE_TEST_SUITE_P(
    AllPresets, ClothPresetParam, allClothPresetTypes(),
    [](const ::testing::TestParamInfo<ClothPresetType>& info)
    {
        // GoogleTest param names must be alphanumeric + underscores;
        // spaces and dashes in the human-readable preset name are not
        // allowed, so strip them down to an ASCII identifier.
        std::string name = ClothPresets::getPresetName(info.param);
        for (char& c : name)
        {
            if (!std::isalnum(static_cast<unsigned char>(c))) c = '_';
        }
        return name;
    });

TEST(ClothPresets, PresetNamesAreNonEmpty)
{
    for (int i = 0; i < static_cast<int>(ClothPresetType::COUNT); ++i)
    {
        auto type = static_cast<ClothPresetType>(i);
        const char* name = ClothPresets::getPresetName(type);
        EXPECT_NE(name, nullptr);
        EXPECT_GT(std::strlen(name), 0u)
            << "Preset index " << i << " has empty name";
    }
}

TEST(ClothPresets, CustomReturnsLinenCurtainDefaults)
{
    auto custom = ClothPresets::getPresetConfig(ClothPresetType::CUSTOM);
    auto linen = ClothPresets::linenCurtain();
    EXPECT_FLOAT_EQ(custom.solver.particleMass, linen.solver.particleMass);
    EXPECT_FLOAT_EQ(custom.solver.bendCompliance, linen.solver.bendCompliance);
}

TEST(ClothPresets, PresetsHaveDifferentParameters)
{
    auto linen = ClothPresets::linenCurtain();
    auto tent = ClothPresets::tentFabric();
    auto banner = ClothPresets::banner();

    // They should have meaningfully different parameters
    EXPECT_NE(linen.solver.particleMass, tent.solver.particleMass);
    EXPECT_NE(linen.solver.bendCompliance, tent.solver.bendCompliance);
    EXPECT_NE(banner.windStrength, tent.windStrength);
}

// ---------------------------------------------------------------------------
// Live parameter updates
// ---------------------------------------------------------------------------

TEST(ClothSimulator, ResetRestoresPositions)
{
    ClothConfig cfg = clothLiveParamConfig(5, 5);
    cfg.particleMass = 0.1f;
    cfg.substeps = 3;

    ClothSimulator sim;
    sim.initialize(cfg);

    // Record initial positions
    uint32_t count = sim.getParticleCount();
    std::vector<glm::vec3> initialPos(sim.getPositions(),
                                       sim.getPositions() + count);

    // Simulate for several frames so particles move
    for (int i = 0; i < 10; ++i)
    {
        sim.simulate(1.0f / 60.0f);
    }

    // Verify particles actually moved
    bool anyMoved = false;
    for (uint32_t i = 0; i < count; ++i)
    {
        if (glm::length(sim.getPositions()[i] - initialPos[i]) > 0.001f)
        {
            anyMoved = true;
            break;
        }
    }
    EXPECT_TRUE(anyMoved) << "Particles should have moved after simulation";

    // Reset
    sim.reset();

    // Verify positions are restored
    for (uint32_t i = 0; i < count; ++i)
    {
        EXPECT_NEAR(sim.getPositions()[i].x, initialPos[i].x, 1e-5f);
        EXPECT_NEAR(sim.getPositions()[i].y, initialPos[i].y, 1e-5f);
        EXPECT_NEAR(sim.getPositions()[i].z, initialPos[i].z, 1e-5f);
    }
}

TEST(ClothSimulator, ResetPreservesPinPositions)
{
    ClothConfig cfg = clothLiveParamConfig(5, 5);
    cfg.particleMass = 0.1f;
    cfg.substeps = 3;

    ClothSimulator sim;
    sim.initialize(cfg);

    // Pin a particle at a custom position (different from initial)
    glm::vec3 pinPos(10.0f, 20.0f, 30.0f);
    sim.pinParticle(0, pinPos);

    // Simulate
    for (int i = 0; i < 5; ++i)
    {
        sim.simulate(1.0f / 60.0f);
    }

    // Reset
    sim.reset();

    // Pinned particle should be at pin position, not initial position
    EXPECT_NEAR(sim.getPositions()[0].x, pinPos.x, 1e-5f);
    EXPECT_NEAR(sim.getPositions()[0].y, pinPos.y, 1e-5f);
    EXPECT_NEAR(sim.getPositions()[0].z, pinPos.z, 1e-5f);
}

namespace
{

// Drapes a 5x5 cloth pinned at two corners for one second. @a live, when set,
// runs right after initialize(), as an editor change would.
std::vector<glm::vec3> drapeLive(const ClothConfig& cfg,
                                 const std::function<void(ClothSimulator&)>& live = {})
{
    ClothSimulator sim;
    sim.initialize(cfg, /*seed=*/1);
    if (live)
    {
        live(sim);
    }
    sim.pinParticle(0, sim.getPositions()[0]);
    sim.pinParticle(cfg.width - 1, sim.getPositions()[cfg.width - 1]);
    for (int i = 0; i < 60; ++i)
    {
        sim.simulate(1.0f / 60.0f);
    }
    const glm::vec3* p = sim.getPositions();
    return std::vector<glm::vec3>(p, p + sim.getParticleCount());
}

float largestGap(const std::vector<glm::vec3>& a, const std::vector<glm::vec3>& b)
{
    float worst = 0.0f;
    for (size_t i = 0; i < a.size() && i < b.size(); ++i)
    {
        worst = std::max(worst, glm::length(a[i] - b[i]));
    }
    return worst;
}

// A value set at run time must drape the cloth exactly as building with it
// does: the setter reaches every constraint (or particle), not just the
// stored config. The fixture check proves the value changes the drape.
void expectLiveMatchesBuilt(float ClothConfig::*field, float value,
                            const std::function<void(ClothSimulator&)>& setter)
{
    const ClothConfig baseCfg = clothLiveParamConfig(5, 5);
    ClothConfig builtCfg = baseCfg;
    builtCfg.*field = value;

    const auto base = drapeLive(baseCfg);
    const auto built = drapeLive(builtCfg);
    const auto live = drapeLive(baseCfg, setter);
    ASSERT_GT(largestGap(base, built), 1e-3f)
        << "fixture: the new value does not change the drape, so this test could not fail";
    EXPECT_LT(largestGap(live, built), 1e-5f)
        << "setting the value at run time drapes differently from building with it";
}

}  // namespace

TEST(ClothSimulator, LiveStretchComplianceUpdate)
{
    expectLiveMatchesBuilt(&ClothConfig::stretchCompliance, 0.005f,
                           [](ClothSimulator& s) { s.setStretchCompliance(0.005f); });
}

TEST(ClothSimulator, LiveShearComplianceUpdate)
{
    expectLiveMatchesBuilt(&ClothConfig::shearCompliance, 0.05f,
                           [](ClothSimulator& s) { s.setShearCompliance(0.05f); });
}

TEST(ClothSimulator, LiveBendComplianceUpdate)
{
    expectLiveMatchesBuilt(&ClothConfig::bendCompliance, 1.5f,
                           [](ClothSimulator& s) { s.setBendCompliance(1.5f); });
}

TEST(ClothSimulator, LiveMassUpdate)
{
    expectLiveMatchesBuilt(&ClothConfig::particleMass, 0.5f,
                           [](ClothSimulator& s) { s.setParticleMass(0.5f); });
}

TEST(ClothSimulator, LiveDampingUpdate)
{
    ClothConfig cfg = clothLiveParamConfig(3, 3);
    cfg.damping = 0.01f;

    ClothSimulator sim;
    sim.initialize(cfg);

    sim.setDamping(0.15f);
    EXPECT_FLOAT_EQ(sim.getConfig().damping, 0.15f);
}

TEST(ClothSimulator, DampingClampedToValidRange)
{
    ClothConfig cfg = clothLiveParamConfig(3, 3);

    ClothSimulator sim;
    sim.initialize(cfg);

    sim.setDamping(-0.5f);
    EXPECT_FLOAT_EQ(sim.getConfig().damping, 0.0f);

    sim.setDamping(5.0f);
    EXPECT_FLOAT_EQ(sim.getConfig().damping, 1.0f);
}

TEST(ClothSimulator, NegativeMassIgnored)
{
    ClothConfig cfg = clothLiveParamConfig(3, 3);
    cfg.particleMass = 0.1f;

    ClothSimulator sim;
    sim.initialize(cfg);

    sim.setParticleMass(-0.5f);
    // Should remain unchanged
    EXPECT_FLOAT_EQ(sim.getConfig().particleMass, 0.1f);
}

TEST(ClothSimulator, GetPinnedCount)
{
    ClothConfig cfg = clothLiveParamConfig(5, 5);

    ClothSimulator sim;
    sim.initialize(cfg);

    EXPECT_EQ(sim.getPinnedCount(), 0u);

    sim.pinParticle(0, glm::vec3(0.0f));
    sim.pinParticle(1, glm::vec3(1.0f));
    EXPECT_EQ(sim.getPinnedCount(), 2u);

    sim.unpinParticle(0);
    EXPECT_EQ(sim.getPinnedCount(), 1u);
}

TEST(ClothSimulator, GetConstraintCount)
{
    ClothConfig cfg = clothLiveParamConfig(3, 3);

    ClothSimulator sim;
    sim.initialize(cfg);

    // 3x3 grid: stretch=12, shear=8, bend=6 = 26 total
    EXPECT_GE(sim.getConstraintCount(), 26u);
}

TEST(ClothSimulator, WindDirectionAndStrengthGetters)
{
    ClothConfig cfg = clothLiveParamConfig(3, 3);

    ClothSimulator sim;
    sim.initialize(cfg);

    sim.setWind(glm::vec3(1.0f, 0.0f, 0.0f), 5.0f);
    EXPECT_NEAR(sim.getWindDirection().x, 1.0f, 1e-5f);
    EXPECT_NEAR(sim.getWindStrength(), 5.0f, 1e-5f);
    EXPECT_NEAR(sim.getDragCoefficient(), 1.0f, 1e-5f);  // default

    sim.setDragCoefficient(3.0f);
    EXPECT_NEAR(sim.getDragCoefficient(), 3.0f, 1e-5f);
}

TEST(ClothSimulator, MassUpdatePreservesPinnedParticles)
{
    ClothConfig cfg = clothLiveParamConfig(3, 3);
    cfg.particleMass = 0.1f;

    ClothSimulator sim;
    sim.initialize(cfg);

    // Pin particle 0
    sim.pinParticle(0, glm::vec3(0.0f));
    EXPECT_TRUE(sim.isParticlePinned(0));

    // Update mass — pinned particle should remain pinned
    sim.setParticleMass(0.5f);
    EXPECT_TRUE(sim.isParticlePinned(0));
}
