// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_audio_doppler.cpp
/// @brief Phase 10 spatial-audio coverage for the Doppler-shift
///        module — verifies the sign conventions, the speed-of-sound
///        clamp, and the pass-through cases (zero velocity, disabled
///        factor, co-located endpoints).

#include <gtest/gtest.h>

#include "audio/audio_doppler.h"

#include <cmath>
#include <limits>

using namespace Vestige;

namespace
{
constexpr float kEps = 1e-4f;
constexpr float kSpeedOfSound = 343.3f;

DopplerParams defaultParams()
{
    DopplerParams p;
    p.speedOfSound = kSpeedOfSound;
    p.dopplerFactor = 1.0f;
    return p;
}

// Reference oracle — recomputes the ratio with the same formula the
// implementation uses, so tests cross-check expected magnitudes
// instead of hard-coding floats for every scenario.
float expectedRatio(float vLs, float vSs,
                    float dopplerFactor = 1.0f,
                    float speedOfSound  = kSpeedOfSound)
{
    return (speedOfSound - dopplerFactor * vLs) /
           (speedOfSound - dopplerFactor * vSs);
}
}

// -- Zero-velocity / no-op cases ------------------------------------

TEST(AudioDoppler, ZeroVelocitiesReturnUnity)
{
    DopplerParams p = defaultParams();
    EXPECT_NEAR(computeDopplerPitchRatio(p, {0, 0, 0}, {0, 0, 0},
                                            {10, 0, 0}, {0, 0, 0}),
                1.0f, kEps);
}

TEST(AudioDoppler, CoLocatedSourceListenerReturnsUnity)
{
    DopplerParams p = defaultParams();
    // Any velocity values — without a defined axis the effect collapses.
    EXPECT_NEAR(computeDopplerPitchRatio(p,
                                          {5, 5, 5}, {30, 0, 0},
                                          {5, 5, 5}, {10, 0, 0}),
                1.0f, kEps);
}

// Phase 10.9 Slice 18 Ts4 collapse: the three guard-disable tests
// (DopplerFactorZeroDisablesEffect, NegativeDopplerFactorTreatedAs
// Disabled, NonPositiveSpeedOfSoundReturnsUnity) all passed via the
// same root: `computeDopplerPitchRatio` short-circuits to 1.0 when
// `dopplerFactor <= 0 || speedOfSound <= 0`. Replaced by a single
// table-driven test that exercises every boundary.
TEST(AudioDoppler, NonPositiveDopplerOrSpeedOfSoundReturnsUnity)
{
    struct Case { float factor; float speed; const char* name; };
    const Case cases[] = {
        {  0.0f, 343.3f, "factor=0" },
        { -1.0f, 343.3f, "factor=-1" },
        {  1.0f,   0.0f, "speedOfSound=0" },
        {  1.0f,  -5.0f, "speedOfSound=-5" },
    };
    for (const Case& c : cases)
    {
        DopplerParams p = defaultParams();
        p.dopplerFactor = c.factor;
        p.speedOfSound  = c.speed;
        EXPECT_NEAR(computeDopplerPitchRatio(p,
                                              {0, 0, 0}, {200.0f, 0, 0},
                                              {10, 0, 0}, {-200.0f, 0, 0}),
                    1.0f, kEps) << "case: " << c.name;
    }
}

// -- Source motion along the source→listener axis ------------------

TEST(AudioDoppler, SourceApproachingListenerRaisesPitch)
{
    // Source at origin, listener on +X. Source velocity +X → toward
    // listener → vSs positive → denominator shrinks → ratio > 1.
    DopplerParams p = defaultParams();
    const glm::vec3 srcPos(0.0f), lisPos(10.0f, 0.0f, 0.0f);
    const glm::vec3 srcVel(30.0f, 0.0f, 0.0f);
    const float ratio = computeDopplerPitchRatio(p, srcPos, srcVel,
                                                   lisPos, {0, 0, 0});
    EXPECT_GT(ratio, 1.0f);
    EXPECT_NEAR(ratio, expectedRatio(0.0f, 30.0f), kEps);
}

TEST(AudioDoppler, SourceRecedingFromListenerLowersPitch)
{
    // Source velocity -X → away from listener → vSs negative → ratio < 1.
    DopplerParams p = defaultParams();
    const float ratio = computeDopplerPitchRatio(p,
                                                   {0, 0, 0}, {-30.0f, 0, 0},
                                                   {10, 0, 0}, {0, 0, 0});
    EXPECT_LT(ratio, 1.0f);
    EXPECT_NEAR(ratio, expectedRatio(0.0f, -30.0f), kEps);
}

// -- Listener motion along the source→listener axis ----------------

TEST(AudioDoppler, ListenerApproachingSourceRaisesPitch)
{
    // Listener at +10X with velocity -X → toward source → vLs < 0 →
    // numerator grows → ratio > 1.
    DopplerParams p = defaultParams();
    const float ratio = computeDopplerPitchRatio(p,
                                                   {0, 0, 0}, {0, 0, 0},
                                                   {10, 0, 0}, {-30.0f, 0, 0});
    EXPECT_GT(ratio, 1.0f);
    EXPECT_NEAR(ratio, expectedRatio(-30.0f, 0.0f), kEps);
}

TEST(AudioDoppler, ListenerRecedingFromSourceLowersPitch)
{
    DopplerParams p = defaultParams();
    const float ratio = computeDopplerPitchRatio(p,
                                                   {0, 0, 0}, {0, 0, 0},
                                                   {10, 0, 0}, {30.0f, 0, 0});
    EXPECT_LT(ratio, 1.0f);
    EXPECT_NEAR(ratio, expectedRatio(30.0f, 0.0f), kEps);
}

// -- Perpendicular motion → no Doppler effect ----------------------

TEST(AudioDoppler, PerpendicularMotionProducesNoShift)
{
    // Source and listener on the X axis; velocities purely along Y.
    // Projections onto the source→listener axis (+X) are zero.
    DopplerParams p = defaultParams();
    const float ratio = computeDopplerPitchRatio(p,
                                                   {0, 0, 0}, {0, 50.0f, 0},
                                                   {10, 0, 0}, {0, 25.0f, 0});
    EXPECT_NEAR(ratio, 1.0f, kEps);
}

// -- Combined motion ----------------------------------------------

TEST(AudioDoppler, BothApproachingRaisesPitchMoreThanEither)
{
    // Listener moving toward source AND source moving toward listener.
    // Expected ratio = (SS + 30) / (SS - 30) — both sides amplify.
    DopplerParams p = defaultParams();
    const float ratio = computeDopplerPitchRatio(p,
                                                   {0, 0, 0}, { 30.0f, 0, 0},
                                                   {10, 0, 0}, {-30.0f, 0, 0});
    EXPECT_NEAR(ratio, expectedRatio(-30.0f, 30.0f), kEps);
    EXPECT_GT(ratio, 1.0f);

    // Sanity: larger shift than either endpoint alone.
    const float listenerOnly = computeDopplerPitchRatio(p,
                                                          {0, 0, 0}, {0, 0, 0},
                                                          {10, 0, 0}, {-30.0f, 0, 0});
    const float sourceOnly   = computeDopplerPitchRatio(p,
                                                          {0, 0, 0}, {30.0f, 0, 0},
                                                          {10, 0, 0}, {0, 0, 0});
    EXPECT_GT(ratio, listenerOnly);
    EXPECT_GT(ratio, sourceOnly);
}

// -- dopplerFactor scaling -----------------------------------------

TEST(AudioDoppler, DopplerFactorScalesEffect)
{
    DopplerParams p = defaultParams();
    const glm::vec3 srcPos(0, 0, 0);
    const glm::vec3 lisPos(10, 0, 0);
    const glm::vec3 srcVel(30.0f, 0, 0);
    const glm::vec3 lisVel(0, 0, 0);

    const float ratio1 = computeDopplerPitchRatio(p, srcPos, srcVel, lisPos, lisVel);

    p.dopplerFactor = 2.0f;
    const float ratio2 = computeDopplerPitchRatio(p, srcPos, srcVel, lisPos, lisVel);

    // Doubling the factor must move the ratio further from 1.
    EXPECT_GT(ratio2, ratio1);
    EXPECT_NEAR(ratio2, expectedRatio(0.0f, 30.0f, 2.0f), kEps);
}

// -- Speed-of-sound clamp -----------------------------------------

TEST(AudioDoppler, VelocityBeyondSpeedOfSoundIsClamped)
{
    // Source moving toward listener at 2× speed of sound. Clamp pins
    // vSs to +SS, giving denominator SS - SS = 0 → implementation
    // re-guards with epsilon. The expected behaviour is that the
    // ratio saturates rather than diverging to infinity.
    DopplerParams p = defaultParams();
    const float ratio = computeDopplerPitchRatio(p,
                                                   {0, 0, 0},
                                                   {2.0f * kSpeedOfSound, 0, 0},
                                                   {10, 0, 0}, {0, 0, 0});
    // Finite, positive, and strictly greater than any non-clamped case.
    EXPECT_GT(ratio, 1.0f);
    EXPECT_TRUE(std::isfinite(ratio));
}

// 3D_E-1258 — OpenAL 1.1 §3.5.2 clamps vLs and vSs only from above (to SS/DF);
// a velocity below -SS/DF goes into the formula as it is.
TEST(AudioDoppler, SourceRecedingFasterThanSoundIsNotClamped)
{
    // vSs = -2·SS → f'/f = SS / (SS + 2·SS) = 1/3.
    DopplerParams p = defaultParams();
    const float ratio = computeDopplerPitchRatio(p,
                                                   {0, 0, 0},
                                                   {-2.0f * kSpeedOfSound, 0, 0},
                                                   {10, 0, 0}, {0, 0, 0});
    EXPECT_NEAR(ratio, expectedRatio(0.0f, -2.0f * kSpeedOfSound), kEps);
}

TEST(AudioDoppler, ListenerApproachingFasterThanSoundIsNotClamped)
{
    // vLs = -2·SS → f'/f = (SS + 2·SS) / SS = 3.
    DopplerParams p = defaultParams();
    const float ratio = computeDopplerPitchRatio(p,
                                                   {0, 0, 0}, {0, 0, 0},
                                                   {10, 0, 0},
                                                   {-2.0f * kSpeedOfSound, 0, 0});
    EXPECT_NEAR(ratio, expectedRatio(-2.0f * kSpeedOfSound, 0.0f), kEps);
}

// A non-finite input has no meaningful shift: unity, not an extreme pitch.
TEST(AudioDoppler, NonFiniteVelocityReturnsUnity)
{
    DopplerParams p = defaultParams();
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    EXPECT_FLOAT_EQ(computeDopplerPitchRatio(p, {0, 0, 0}, {0, 0, 0}, {10, 0, 0}, {nan, 0, 0}), 1.0f);
    EXPECT_FLOAT_EQ(computeDopplerPitchRatio(p, {0, 0, 0}, {nan, 0, 0}, {10, 0, 0}, {0, 0, 0}), 1.0f);
    EXPECT_FLOAT_EQ(computeDopplerPitchRatio(p, {0, 0, 0}, {-inf, 0, 0}, {10, 0, 0}, {0, 0, 0}), 1.0f);
    EXPECT_FLOAT_EQ(computeDopplerPitchRatio(p, {0, 0, 0}, {0, 0, 0}, {nan, 0, 0}, {0, 0, 0}), 1.0f);
}

// A huge finite approach speed gives a huge ratio; it must not overflow (here
// DF · v passes the float range) and fall back to unity.
TEST(AudioDoppler, HugeFiniteVelocitySaturatesInsteadOfFallingBackToUnity)
{
    DopplerParams p = defaultParams();
    p.dopplerFactor = 4.0f;
    const float big    = computeDopplerPitchRatio(p, {0, 0, 0}, {0, 0, 0}, {10, 0, 0},
                                                  {-1e37f, 0, 0});
    const float bigger = computeDopplerPitchRatio(p, {0, 0, 0}, {0, 0, 0}, {10, 0, 0},
                                                  {-3e38f, 0, 0});
    EXPECT_TRUE(std::isfinite(bigger));
    EXPECT_GT(big, 1e30f);
    EXPECT_GE(bigger, big);
    // The receding mirror image approaches zero from above.
    const float tiny = computeDopplerPitchRatio(p, {0, 0, 0}, {-3e38f, 0, 0}, {10, 0, 0},
                                                {0, 0, 0});
    EXPECT_GT(tiny, 0.0f);
    EXPECT_LT(tiny, 1e-30f);
}

// A ratio past the float range is held at its edge, not cast out of range.
TEST(AudioDoppler, RatioBeyondTheFloatRangeIsHeldAtItsEdge)
{
    DopplerParams p = defaultParams();
    p.dopplerFactor = 1e6f;
    const float huge = computeDopplerPitchRatio(p, {0, 0, 0}, {0, 0, 0}, {10, 0, 0},
                                                {-3e38f, 0, 0});
    EXPECT_EQ(huge, std::numeric_limits<float>::max());
    const float tiny = computeDopplerPitchRatio(p, {0, 0, 0}, {-3e38f, 0, 0}, {10, 0, 0},
                                                {0, 0, 0});
    EXPECT_EQ(tiny, std::numeric_limits<float>::min());
}

// -- Defaults match OpenAL 1.1 spec defaults -----------------------

TEST(AudioDoppler, DefaultParamsMatchSpecDefaults)
{
    DopplerParams p;  // default-constructed
    EXPECT_NEAR(p.speedOfSound, 343.3f, kEps);
    EXPECT_NEAR(p.dopplerFactor, 1.0f, kEps);
}
