// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_audio_curves_parity.cpp
/// @brief AX4 S5 parity gate: the runtime closed-form curves in
///        `audio/procedural/audio_curves.h` must agree with the Formula
///        Workbench `audio` definitions they are transcribed from
///        (`engine/formula/audio_templates.cpp`). The Workbench is the source of
///        truth (project Rule 6); this test is what stops the fast runtime form
///        from silently drifting from the fitted coefficients (project Rule 7 —
///        a parity test pins dual implementations).
#include "audio/procedural/audio_curves.h"

#include "formula/audio_templates.h"
#include "formula/expression.h"
#include "formula/expression_eval.h"
#include "formula/formula.h"

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

using namespace Vestige;

namespace
{

/// @brief Evaluates a FW definition's FULL expression at one approach speed.
float evalFw(const FormulaDefinition& def, float approachSpeed)
{
    ExpressionEvaluator eval;
    ExpressionEvaluator::VariableMap vars{{"approachSpeed", approachSpeed}};
    std::unordered_map<std::string, float> coeffs(def.coefficients.begin(),
                                                  def.coefficients.end());
    return eval.evaluate(*def.getExpression(QualityTier::FULL), vars, coeffs);
}

const FormulaDefinition& byName(const std::vector<FormulaDefinition>& all,
                                const std::string& name)
{
    auto it = std::find_if(all.begin(), all.end(),
                           [&](const FormulaDefinition& d) { return d.name == name; });
    if (it == all.end())
    {
        // Thrown, not dereferenced: GTest fails this one test with the message.
        throw std::runtime_error("missing audio template: " + name);
    }
    return *it;
}

// A grid spanning a graze (0) through a hard strike well past the curves' knees.
const std::vector<float> kSpeeds = {0.0f, 0.5f, 1.0f, 1.2f, 2.0f, 3.0f,
                                    8.0f, 12.0f, 20.0f, 50.0f};

}  // namespace

TEST(AudioCurvesParity, LoudnessGainMatchesWorkbench)
{
    const auto all = AudioTemplates::createAll();
    const auto& def = byName(all, "impact_loudness_gain");
    for (float s : kSpeeds)
    {
        EXPECT_NEAR(Procedural::impactLoudnessGain(s), evalFw(def, s), 1e-5f)
            << "runtime audio_curves.h drifted from the FW fit at speed=" << s;
    }
}

// 3D_E-1790: a step and a hard landing were 3 dB apart, too little to tell.
TEST(AudioCurvesParity, AStepALandingAndACrashDifferClearly)
{
    const auto decibels = [](float from, float to)
    {
        return 20.0f * std::log10(Procedural::impactLoudnessGain(to)
                                / Procedural::impactLoudnessGain(from));
    };
    EXPECT_GE(decibels(3.0f, 8.0f), 6.0f) << "a step and a hard landing";
    EXPECT_GE(decibels(8.0f, 20.0f), 2.5f) << "a hard landing and a crash";
    EXPECT_LE(Procedural::impactLoudnessGain(100.0f), 1.0f);
}

// Someone who goes by sound must hear a slow walk too.
TEST(AudioCurvesParity, ASlowStepIsClearlyHeard)
{
    const auto belowFull = [](float speed)
    {
        return -20.0f * std::log10(Procedural::impactLoudnessGain(speed));
    };
    EXPECT_LE(belowFull(0.5f), 20.5f);
    EXPECT_LE(belowFull(1.0f), 16.0f);
    EXPECT_LE(belowFull(1.2f), 15.0f);
    EXPECT_LE(belowFull(3.0f), 9.0f);
    EXPECT_LE(belowFull(8.0f), 3.0f);
    EXPECT_NEAR(belowFull(20.0f), 0.0f, 0.01f);
    EXPECT_GE(belowFull(1.2f) - belowFull(8.0f), 9.0f) << "a landing stands out from a walk";
}

TEST(AudioCurvesParity, PitchScaleMatchesWorkbench)
{
    const auto all = AudioTemplates::createAll();
    const auto& def = byName(all, "impact_pitch_scale");
    for (float s : kSpeeds)
    {
        EXPECT_NEAR(Procedural::impactPitchScale(s), evalFw(def, s), 1e-5f)
            << "runtime audio_curves.h drifted from the FW fit at speed=" << s;
    }
}

TEST(AudioCurvesParity, AggregateEventRateMatchesWorkbench)
{
    const auto all = AudioTemplates::createAll();
    const auto& def = byName(all, "aggregate_event_rate");
    for (float s : kSpeeds)
    {
        EXPECT_NEAR(Procedural::aggregateEventRate(s), evalFw(def, s), 1e-3f)
            << "runtime audio_curves.h drifted from the FW fit at speed=" << s;
    }
}

TEST(AudioCurvesParity, AggregateRefSpeedIsTheCurveDeclaredDefault)
{
    // The bank anchors per-material grain rates at the FW curve's declared
    // default input. If that default moves in audio_templates.cpp, the anchor
    // must move with it.
    const auto all = AudioTemplates::createAll();
    const auto& def = byName(all, "aggregate_event_rate");
    ASSERT_FALSE(def.inputs.empty());
    EXPECT_NEAR(def.inputs.front().defaultValue, Procedural::kAggregateRefSpeedMps, 1e-6f);
}
