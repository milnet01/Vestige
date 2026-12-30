// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_curve_fitter.cpp
/// @brief Unit tests for the Levenberg-Marquardt curve fitter.
#include <gtest/gtest.h>

#include "formula/curve_fitter.h"
#include "formula/expression.h"
#include "formula/formula.h"
#include "formula/formula_library.h"
#include "formula/formula_preset.h"
#include "formula/physics_templates.h"

#include <cmath>
#include <limits>

using namespace Vestige;

// ---------------------------------------------------------------------------
// Helper: build a formula definition from a raw expression
// ---------------------------------------------------------------------------

static FormulaDefinition makeFormula(
    const std::string& name,
    std::vector<FormulaInput> inputs,
    std::map<std::string, float> coeffs,
    std::unique_ptr<ExprNode> expr)
{
    FormulaDefinition def;
    def.name = name;
    def.category = "test";
    def.description = "Test formula";
    def.inputs = std::move(inputs);
    def.coefficients = std::move(coeffs);
    def.expressions[QualityTier::FULL] = std::move(expr);
    return def;
}

// Shorthand factories
static auto lit(float v) { return ExprNode::literal(v); }
static auto var(const std::string& n) { return ExprNode::variable(n); }
static auto binOp(const std::string& op, std::unique_ptr<ExprNode> l,
                  std::unique_ptr<ExprNode> r)
{ return ExprNode::binaryOp(op, std::move(l), std::move(r)); }
static auto fn(const std::string& name, std::unique_ptr<ExprNode> arg)
{ return ExprNode::unaryOp(name, std::move(arg)); }

// ---------------------------------------------------------------------------
// CurveFitter tests
// ---------------------------------------------------------------------------

/// Fit y = a * x  (single coefficient, linear relationship)
TEST(CurveFitter, FitLinearSingleCoeff)
{
    // Formula: y = a * x
    auto expr = binOp("*", var("a"), var("x"));
    auto formula = makeFormula("linear",
        {{"x", FormulaValueType::FLOAT, "m", 1.0f}},
        {{"a", 1.0f}},
        std::move(expr));

    // Generate data: y = 3.0 * x
    std::vector<DataPoint> data;
    for (int i = 1; i <= 10; ++i)
    {
        float x = static_cast<float>(i);
        data.push_back({{{"x", x}}, 3.0f * x});
    }

    FitResult result = CurveFitter::fit(formula, data, {{"a", 1.0f}});
    EXPECT_TRUE(result.converged);
    EXPECT_NEAR(result.coefficients["a"], 3.0f, 0.01f);
    EXPECT_GT(result.rSquared, 0.999f);
    EXPECT_LT(result.rmse, 0.01f);
}

/// Fit y = a * x + b  (two coefficients)
TEST(CurveFitter, FitLinearTwoCoeffs)
{
    // Formula: y = a * x + b
    auto expr = binOp("+",
        binOp("*", var("a"), var("x")),
        var("b"));
    auto formula = makeFormula("affine",
        {{"x", FormulaValueType::FLOAT, "", 0.0f}},
        {{"a", 1.0f}, {"b", 0.0f}},
        std::move(expr));

    // Generate data: y = 2.5 * x + 1.0
    std::vector<DataPoint> data;
    for (int i = 0; i < 15; ++i)
    {
        float x = static_cast<float>(i) * 0.5f;
        data.push_back({{{"x", x}}, 2.5f * x + 1.0f});
    }

    FitResult result = CurveFitter::fit(formula, data, {{"a", 1.0f}, {"b", 0.0f}});
    EXPECT_TRUE(result.converged);
    EXPECT_NEAR(result.coefficients["a"], 2.5f, 0.05f);
    EXPECT_NEAR(result.coefficients["b"], 1.0f, 0.05f);
    EXPECT_GT(result.rSquared, 0.999f);
}

/// Fit y = a * x^2  (quadratic)
TEST(CurveFitter, FitQuadratic)
{
    // y = a * x^2
    auto expr = binOp("*", var("a"),
        binOp("pow", var("x"), lit(2.0f)));
    auto formula = makeFormula("quadratic",
        {{"x", FormulaValueType::FLOAT, "", 1.0f}},
        {{"a", 1.0f}},
        std::move(expr));

    // Generate data: y = 0.5 * x^2
    std::vector<DataPoint> data;
    for (int i = 1; i <= 10; ++i)
    {
        float x = static_cast<float>(i);
        data.push_back({{{"x", x}}, 0.5f * x * x});
    }

    FitResult result = CurveFitter::fit(formula, data, {{"a", 1.0f}});
    EXPECT_TRUE(result.converged);
    EXPECT_NEAR(result.coefficients["a"], 0.5f, 0.01f);
    EXPECT_GT(result.rSquared, 0.999f);
}

/// Fit y = a * exp(-b * x)  (exponential decay)
TEST(CurveFitter, FitExponentialDecay)
{
    // y = a * exp(-b * x)
    auto expr = binOp("*", var("a"),
        fn("exp",
            fn("negate", binOp("*", var("b"), var("x")))));
    auto formula = makeFormula("exp_decay",
        {{"x", FormulaValueType::FLOAT, "", 0.0f}},
        {{"a", 1.0f}, {"b", 1.0f}},
        std::move(expr));

    // Generate data: y = 5.0 * exp(-0.3 * x)
    std::vector<DataPoint> data;
    for (int i = 0; i < 20; ++i)
    {
        float x = static_cast<float>(i) * 0.5f;
        data.push_back({{{"x", x}}, 5.0f * std::exp(-0.3f * x)});
    }

    FitResult result = CurveFitter::fit(formula, data, {{"a", 2.0f}, {"b", 0.5f}});
    EXPECT_TRUE(result.converged);
    EXPECT_NEAR(result.coefficients["a"], 5.0f, 0.1f);
    EXPECT_NEAR(result.coefficients["b"], 0.3f, 0.02f);
    EXPECT_GT(result.rSquared, 0.999f);
}

/// Verify statistics are computed correctly
TEST(CurveFitter, ReportsStatistics)
{
    // y = a * x, perfect fit
    auto expr = binOp("*", var("a"), var("x"));
    auto formula = makeFormula("linear",
        {{"x", FormulaValueType::FLOAT, "", 1.0f}},
        {{"a", 1.0f}},
        std::move(expr));

    std::vector<DataPoint> data;
    for (int i = 1; i <= 5; ++i)
    {
        float x = static_cast<float>(i);
        data.push_back({{{"x", x}}, 2.0f * x});
    }

    FitResult result = CurveFitter::fit(formula, data, {{"a", 1.0f}});
    EXPECT_TRUE(result.converged);
    EXPECT_GT(result.rSquared, 0.999f);
    EXPECT_LT(result.rmse, 0.001f);
    EXPECT_LT(result.maxError, 0.001f);
    EXPECT_GT(result.iterations, 0);
}

/// Edge case: empty data
TEST(CurveFitter, EmptyData)
{
    auto expr = binOp("*", var("a"), var("x"));
    auto formula = makeFormula("linear",
        {{"x", FormulaValueType::FLOAT, "", 1.0f}},
        {{"a", 1.0f}},
        std::move(expr));

    FitResult result = CurveFitter::fit(formula, {}, {{"a", 1.0f}});
    EXPECT_FALSE(result.converged);
    EXPECT_FALSE(result.statusMessage.empty());
}

/// Edge case: no coefficients
TEST(CurveFitter, NoCoefficients)
{
    auto expr = binOp("*", var("a"), var("x"));
    auto formula = makeFormula("linear",
        {{"x", FormulaValueType::FLOAT, "", 1.0f}},
        {{"a", 1.0f}},
        std::move(expr));

    std::vector<DataPoint> data = {{{{"x", 1.0f}}, 2.0f}};
    FitResult result = CurveFitter::fit(formula, data, {});
    EXPECT_FALSE(result.converged);
}

/// Edge case: insufficient data (fewer points than coefficients)
TEST(CurveFitter, InsufficientData)
{
    auto expr = binOp("+",
        binOp("*", var("a"), var("x")),
        var("b"));
    auto formula = makeFormula("affine",
        {{"x", FormulaValueType::FLOAT, "", 0.0f}},
        {{"a", 1.0f}, {"b", 0.0f}},
        std::move(expr));

    // Only 1 data point but 2 coefficients
    std::vector<DataPoint> data = {{{{"x", 1.0f}}, 3.0f}};
    FitResult result = CurveFitter::fit(formula, data, {{"a", 1.0f}, {"b", 0.0f}});
    EXPECT_FALSE(result.converged);
    EXPECT_TRUE(result.statusMessage.find("Insufficient") != std::string::npos);
}

/// Fit with noisy data — should still find approximate coefficients
TEST(CurveFitter, FitWithNoisyData)
{
    auto expr = binOp("*", var("a"), var("x"));
    auto formula = makeFormula("linear",
        {{"x", FormulaValueType::FLOAT, "", 1.0f}},
        {{"a", 1.0f}},
        std::move(expr));

    // y = 4.0 * x with ±5% noise
    std::vector<DataPoint> data;
    float noise[] = {1.02f, 0.97f, 1.05f, 0.98f, 1.01f,
                     0.96f, 1.03f, 0.99f, 1.04f, 0.95f};
    for (int i = 1; i <= 10; ++i)
    {
        float x = static_cast<float>(i);
        data.push_back({{{"x", x}}, 4.0f * x * noise[i - 1]});
    }

    // Start closer to true value for noisy data
    FitResult result = CurveFitter::fit(formula, data, {{"a", 3.0f}});
    EXPECT_NEAR(result.coefficients["a"], 4.0f, 0.2f);
    EXPECT_GT(result.rSquared, 0.99f);
}

/// Fit a built-in physics template (Hooke's spring)
TEST(CurveFitter, FitPhysicsTemplate)
{
    FormulaDefinition hooke = PhysicsTemplates::createHookeSpring();

    // Generate data for F = -k * (x - restLength) with k=100, restLength=2.0
    std::vector<DataPoint> data;
    for (int i = 0; i < 15; ++i)
    {
        float x = static_cast<float>(i) * 0.5f;
        float force = -100.0f * (x - 2.0f);
        DataPoint dp;
        dp.variables["x"] = x;
        dp.variables["restLength"] = 2.0f;
        dp.observed = force;
        data.push_back(dp);
    }

    FitResult result = CurveFitter::fit(hooke, data, {{"k", 50.0f}});
    EXPECT_TRUE(result.converged);
    EXPECT_NEAR(result.coefficients["k"], 100.0f, 1.0f);
    EXPECT_GT(result.rSquared, 0.999f);
}

// ---------------------------------------------------------------------------
// FormulaPreset tests
// ---------------------------------------------------------------------------

TEST(FormulaPreset, JsonRoundTrip)
{
    FormulaPreset preset;
    preset.name = "test_preset";
    preset.displayName = "Test Preset";
    preset.category = "test";
    preset.description = "A test preset";
    preset.author = "Unit Test";
    preset.overrides = {
        {"aerodynamic_drag", {{"Cd", 0.6f}}, "Test override"},
    };

    nlohmann::json j = preset.toJson();
    FormulaPreset restored = FormulaPreset::fromJson(j);

    EXPECT_EQ(restored.name, "test_preset");
    EXPECT_EQ(restored.displayName, "Test Preset");
    EXPECT_EQ(restored.category, "test");
    EXPECT_EQ(restored.author, "Unit Test");
    ASSERT_EQ(restored.overrides.size(), 1);
    EXPECT_EQ(restored.overrides[0].formulaName, "aerodynamic_drag");
    EXPECT_FLOAT_EQ(restored.overrides[0].coefficients["Cd"], 0.6f);
}

TEST(FormulaPresetLibrary, RegisterAndFind)
{
    FormulaPresetLibrary lib;
    lib.registerBuiltinPresets();

    ASSERT_GT(lib.count(), 0u);

    // Query the first built-in preset at runtime — test the registry's
    // round-trip contract (findByName returns a registered preset with the
    // expected name + non-empty displayName + non-empty overrides) without
    // pinning to a specific preset's literal name. Robust to preset rename.
    auto all = lib.getAll();
    ASSERT_FALSE(all.empty());
    const FormulaPreset& first = *all.front();

    const FormulaPreset* found = lib.findByName(first.name);
    ASSERT_NE(found, nullptr);
    EXPECT_EQ(found->name, first.name);
    EXPECT_FALSE(found->displayName.empty());
    EXPECT_FALSE(found->category.empty());
    EXPECT_FALSE(found->overrides.empty());
}

TEST(FormulaPresetLibrary, FindByCategory)
{
    FormulaPresetLibrary lib;
    lib.registerBuiltinPresets();

    auto envPresets = lib.findByCategory("environment");
    EXPECT_GE(envPresets.size(), 3);  // desert, tropical, arctic, underwater

    auto stylized = lib.findByCategory("stylized");
    EXPECT_GE(stylized.size(), 2);  // anime, painterly
}

TEST(FormulaPresetLibrary, GetCategories)
{
    FormulaPresetLibrary lib;
    lib.registerBuiltinPresets();

    auto cats = lib.getCategories();
    EXPECT_GE(cats.size(), 3);  // environment, stylized, scenario
}

TEST(FormulaPresetLibrary, ApplyPreset)
{
    FormulaLibrary library;
    library.registerBuiltinTemplates();

    FormulaPresetLibrary presetLib;
    presetLib.registerBuiltinPresets();

    // Pick the first preset whose override mentions aerodynamic_drag/Cd —
    // queried at runtime so the test doesn't depend on which presets exist or
    // what their literal Cd values are. We assert *change* (origDrag != expected
    // && post-apply == expected), not a hardcoded numeric coefficient.
    const FormulaDefinition* drag = library.findByName("aerodynamic_drag");
    ASSERT_NE(drag, nullptr);
    const float origDrag = drag->coefficients.at("Cd");

    const FormulaPreset* preset = nullptr;
    float expectedCd = 0.0f;
    for (const FormulaPreset* p : presetLib.getAll())
    {
        for (const auto& ov : p->overrides)
        {
            if (ov.formulaName == "aerodynamic_drag")
            {
                auto it = ov.coefficients.find("Cd");
                if (it != ov.coefficients.end() && it->second != origDrag)
                {
                    preset = p;
                    expectedCd = it->second;
                    break;
                }
            }
        }
        if (preset) break;
    }
    ASSERT_NE(preset, nullptr) << "no built-in preset overrides aerodynamic_drag/Cd to a non-default value";

    size_t applied = FormulaPresetLibrary::applyPreset(*preset, library);
    EXPECT_GT(applied, 0u);

    drag = library.findByName("aerodynamic_drag");
    ASSERT_NE(drag, nullptr);
    EXPECT_FLOAT_EQ(drag->coefficients.at("Cd"), expectedCd);
    EXPECT_NE(drag->coefficients.at("Cd"), origDrag);
}

TEST(FormulaPresetLibrary, RemovePreset)
{
    FormulaPresetLibrary lib;
    lib.registerBuiltinPresets();

    size_t before = lib.count();
    EXPECT_TRUE(lib.removePreset("realistic_desert"));
    EXPECT_EQ(lib.count(), before - 1);
    EXPECT_EQ(lib.findByName("realistic_desert"), nullptr);
}

TEST(FormulaPresetLibrary, JsonPersistence)
{
    FormulaPresetLibrary lib;
    lib.registerBuiltinPresets();

    nlohmann::json j = lib.toJson();
    EXPECT_TRUE(j.is_array());
    EXPECT_EQ(j.size(), lib.count());

    // Reload into fresh library
    FormulaPresetLibrary lib2;
    size_t loaded = lib2.loadFromJson(j);
    EXPECT_EQ(loaded, lib.count());
    EXPECT_EQ(lib2.count(), lib.count());
}

TEST(FormulaPresetLibrary, AllPresetsHaveValidFormulas)
{
    FormulaLibrary formulaLib;
    formulaLib.registerBuiltinTemplates();

    FormulaPresetLibrary presetLib;
    presetLib.registerBuiltinPresets();

    for (const auto* preset : presetLib.getAll())
    {
        for (const auto& ov : preset->overrides)
        {
            const FormulaDefinition* formula =
                formulaLib.findByName(ov.formulaName);
            EXPECT_NE(formula, nullptr)
                << "Preset '" << preset->name << "' references unknown formula '"
                << ov.formulaName << "'";

            // Verify coefficient names are valid
            if (formula)
            {
                for (const auto& [coeffName, val] : ov.coefficients)
                {
                    EXPECT_TRUE(formula->coefficients.count(coeffName) > 0)
                        << "Preset '" << preset->name << "' overrides unknown "
                        << "coefficient '" << coeffName << "' in formula '"
                        << ov.formulaName << "'";
                }
            }
        }
    }
}

// ---------------------------------------------------------------------------
// Non-finite-input regression (AUDIT.md §H13 / FIXPLAN E1)
//
// Before the fix, NaN/Inf residuals silently ran the fitter to
// maxIterations with converged=false and garbage coefficients. After the
// fix the status message names the failure mode so the user knows why.
// ---------------------------------------------------------------------------

TEST(CurveFitter, BailsOnNonFiniteInitialResiduals)
{
    // Build y = a * (1e38 / 1e-38) * x — the intermediate overflows to Inf
    // for any non-zero coefficient, triggering the non-finite guard in
    // the initial-residual check.
    auto expr = binOp("*",
                      binOp("*", var("a"), lit(1e38f)),
                      binOp("*", var("x"), binOp("/", lit(1.0f), lit(1e-38f))));
    auto def = makeFormula("overflow_formula",
                           {{"x", FormulaValueType::FLOAT, "m", 1.0f}},
                           {{"a", 1.0f}},
                           std::move(expr));

    std::vector<DataPoint> data;
    for (int i = 1; i <= 10; ++i)
    {
        data.push_back({{{"x", 1.0f}}, static_cast<float>(i)});
    }

    auto result = CurveFitter::fit(def, data, def.coefficients);

    EXPECT_FALSE(result.converged);
    EXPECT_EQ(result.iterations, 0);
    EXPECT_NE(result.statusMessage.find("non-finite residual on initial evaluation"),
              std::string::npos) << result.statusMessage;
}

// Regression: a normal well-conditioned fit still converges after the
// switch from single- to double-precision error accumulation. This guards
// against the accumulator-type-change accidentally regressing convergence
// on a case that previously worked.
TEST(CurveFitter, NormalFitStillConvergesWithDoubleAccumulator)
{
    auto expr = binOp("*", var("a"), var("x"));
    auto def = makeFormula("linear_check",
                           {{"x", FormulaValueType::FLOAT, "m", 1.0f}},
                           {{"a", 0.1f}},  // deliberately poor initial guess
                           std::move(expr));

    std::vector<DataPoint> data;
    for (int i = 1; i <= 20; ++i)
    {
        data.push_back({{{"x", static_cast<float>(i)}},
                        3.0f * static_cast<float>(i)});
    }

    auto result = CurveFitter::fit(def, data, {{"a", 0.1f}});
    EXPECT_TRUE(result.converged) << result.statusMessage;
    EXPECT_NEAR(result.coefficients["a"], 3.0f, 0.01f);
    EXPECT_TRUE(std::isfinite(result.finalError));
}

// ---------------------------------------------------------------------------
// Weighted-LM fit coverage (Workbench 1.17.0)
// ---------------------------------------------------------------------------

// Fixture — linear `y = a * x` with an inconsistent dataset: 10 points
// agree that `a = 3` and 10 points claim `a = 10`. Unweighted fit lands
// in the middle; weighted fit that heavily favours the first 10 points
// recovers `a ≈ 3`.
static FormulaDefinition makeLinear()
{
    auto expr = binOp("*", var("a"), var("x"));
    return makeFormula("linear_weighted",
                       {{"x", FormulaValueType::FLOAT, "m", 1.0f}},
                       {{"a", 1.0f}},
                       std::move(expr));
}

static std::vector<DataPoint> makeSkewedData()
{
    std::vector<DataPoint> data;
    for (int i = 1; i <= 10; ++i)
        data.push_back({{{"x", static_cast<float>(i)}},
                        3.0f * static_cast<float>(i)});
    for (int i = 1; i <= 10; ++i)
        data.push_back({{{"x", static_cast<float>(i)}},
                        10.0f * static_cast<float>(i)});
    return data;
}

TEST(CurveFitter, WeightedFitWithEmptyWeightsMatchesUnweighted)
{
    auto def  = makeLinear();
    auto data = makeSkewedData();

    auto uniform  = CurveFitter::fit(def, data, {{"a", 1.0f}});
    auto weighted = CurveFitter::fitWeighted(def, data, {},
                                             {{"a", 1.0f}});

    EXPECT_NEAR(uniform.coefficients["a"],
                weighted.coefficients["a"], 1e-4f);
    EXPECT_NEAR(uniform.rmse, weighted.rmse, 1e-4f);
}

TEST(CurveFitter, WeightedFitWithMismatchedSizeFallsBackToUniform)
{
    // Caller bug — 20 points of data but only 5 weights. The
    // documented contract is "fall back to uniform" rather than
    // silently drop samples.
    auto def  = makeLinear();
    auto data = makeSkewedData();

    std::vector<float> badWeights(5, 1.0f);
    auto weighted = CurveFitter::fitWeighted(def, data, badWeights,
                                             {{"a", 1.0f}});
    auto uniform  = CurveFitter::fit(def, data, {{"a", 1.0f}});
    EXPECT_NEAR(weighted.coefficients["a"],
                uniform.coefficients["a"], 1e-4f);
}

TEST(CurveFitter, WeightedFitConvergesToWeightedOptimumOnSkewedData)
{
    auto def  = makeLinear();
    auto data = makeSkewedData();

    // Unweighted: midpoint between a=3 and a=10 → about 6.5.
    auto uniform = CurveFitter::fit(def, data, {{"a", 1.0f}});
    EXPECT_TRUE(uniform.converged) << uniform.statusMessage;
    EXPECT_NEAR(uniform.coefficients["a"], 6.5f, 0.2f);

    // Weighted: first 10 points (a=3) get 100×, last 10 get 1×.
    // Weighted LS minimises sum(w_i * r_i²), so the first cluster
    // dominates and `a` should land near 3.
    std::vector<float> weights(20, 1.0f);
    for (int i = 0; i < 10; ++i) weights[i] = 100.0f;
    auto weighted = CurveFitter::fitWeighted(def, data, weights,
                                             {{"a", 1.0f}});
    EXPECT_TRUE(weighted.converged) << weighted.statusMessage;
    EXPECT_NEAR(weighted.coefficients["a"], 3.0f, 0.1f);

    // Reversed emphasis — cluster at a=10 wins.
    std::vector<float> reverseWeights(20, 1.0f);
    for (int i = 10; i < 20; ++i) reverseWeights[i] = 100.0f;
    auto reversed = CurveFitter::fitWeighted(def, data, reverseWeights,
                                             {{"a", 1.0f}});
    EXPECT_TRUE(reversed.converged) << reversed.statusMessage;
    EXPECT_NEAR(reversed.coefficients["a"], 10.0f, 0.1f);
}

TEST(CurveFitter, WeightedFitZeroWeightEffectivelyDropsRow)
{
    // 10 consistent points + 10 garbage points. Zero-weight the
    // garbage rows → fit recovers the true coefficient as cleanly
    // as if the garbage had never been provided.
    auto def = makeLinear();
    std::vector<DataPoint> data;
    for (int i = 1; i <= 10; ++i)
        data.push_back({{{"x", static_cast<float>(i)}},
                        3.0f * static_cast<float>(i)});
    for (int i = 1; i <= 10; ++i)
        data.push_back({{{"x", static_cast<float>(i)}},
                        999.0f});

    std::vector<float> weights(20, 1.0f);
    for (int i = 10; i < 20; ++i) weights[i] = 0.0f;

    auto result = CurveFitter::fitWeighted(def, data, weights,
                                           {{"a", 1.0f}});
    EXPECT_TRUE(result.converged) << result.statusMessage;
    EXPECT_NEAR(result.coefficients["a"], 3.0f, 1e-3f);
}

TEST(CurveFitter, WeightedFitNegativeWeightsClampToZero)
{
    // Defensive: negative weights shouldn't flip the sign of the
    // contribution (that would drive the fit *away* from those
    // points). Clamp-to-zero matches the documented contract.
    auto def = makeLinear();
    std::vector<DataPoint> data;
    for (int i = 1; i <= 10; ++i)
        data.push_back({{{"x", static_cast<float>(i)}},
                        3.0f * static_cast<float>(i)});
    for (int i = 1; i <= 10; ++i)
        data.push_back({{{"x", static_cast<float>(i)}},
                        999.0f});

    std::vector<float> weights(20, 1.0f);
    for (int i = 10; i < 20; ++i) weights[i] = -5.0f;  // clamp → 0
    auto negative = CurveFitter::fitWeighted(def, data, weights,
                                             {{"a", 1.0f}});

    std::vector<float> zeros(20, 1.0f);
    for (int i = 10; i < 20; ++i) zeros[i] = 0.0f;
    auto zero = CurveFitter::fitWeighted(def, data, zeros,
                                         {{"a", 1.0f}});

    EXPECT_NEAR(negative.coefficients["a"],
                zero.coefficients["a"], 1e-4f);
}

/// 3D_E-1119: the evaluator throws for these; a fit reports the reason instead.
TEST(CurveFitter, AFormulaTheDataCannotEvaluateIsReportedNotThrown_1119)
{
    const std::vector<DataPoint> data = {{{{"y", 1.0f}}, 2.0f}, {{{"y", 2.0f}}, 4.0f}};
    const auto linear = makeLinear();
    const auto vector = makeFormula("vector", {{"y", FormulaValueType::FLOAT, "", 1.0f}},
                                    {{"a", 1.0f}}, binOp("dot", var("a"), var("y")));
    const std::vector<std::pair<const FormulaDefinition*, std::string>> cases = {
        {&linear, "Undefined variable: x"}, {&vector, "vector op"}};
    for (const auto& [formula, reason] : cases)
    {
        SCOPED_TRACE(formula->name);
        FitResult plain;
        FitResult weighted;
        ASSERT_NO_THROW(plain = CurveFitter::fit(*formula, data, {{"a", 1.0f}}));
        ASSERT_NO_THROW(weighted = CurveFitter::fitWeighted(*formula, data, {1.0f, 2.0f},
                                                            {{"a", 1.0f}}));
        for (const FitResult& result : {plain, weighted})
        {
            EXPECT_FALSE(result.converged);
            EXPECT_TRUE(result.coefficients.empty());
            EXPECT_NE(result.statusMessage.find(reason), std::string::npos)
                << result.statusMessage;
        }
    }
}

namespace
{

/// The Stokes drag of dust in slow air: forces near 1e-10 N. @a noise is the
/// relative error of every other row, up and down in turn.
std::vector<DataPoint> dustDrag(float mu, float noise)
{
    const float radius = 1e-6f;
    std::vector<DataPoint> data;
    for (int i = 1; i <= 20; ++i)
    {
        const float velocity = 0.005f * static_cast<float>(i);
        const float force = 6.0f * 3.14159265f * mu * radius * velocity;
        const float error = i % 2 == 0 ? noise : -noise;
        data.push_back({{{"velocity", velocity}, {"radius", radius}}, force * (1.0f + error)});
    }
    return data;
}

} // namespace

// Fixed limits stopped this fit on its starting value and called it perfect.
TEST(CurveFitter, VerySmallValuesAreFitted_1701)
{
    const FormulaDefinition drag = PhysicsTemplates::createStokesDrag();
    const float mu = 2.0f * drag.coefficients.at("mu");

    const FitResult exact = CurveFitter::fit(drag, dustDrag(mu, 0.0f), drag.coefficients);
    EXPECT_TRUE(exact.converged) << exact.statusMessage;
    EXPECT_NEAR(exact.coefficients.at("mu"), mu, 1e-5f * mu);
    EXPECT_GT(exact.rSquared, 0.99999f);

    const FitResult noisy = CurveFitter::fit(drag, dustDrag(mu, 0.02f), drag.coefficients);
    EXPECT_TRUE(noisy.converged) << noisy.statusMessage;
    EXPECT_NEAR(noisy.coefficients.at("mu"), mu, 0.01f * mu);
    EXPECT_GT(noisy.rSquared, 0.99f);
    EXPECT_LT(noisy.rSquared, 0.9999f);
}

TEST(CurveFitter, RSquaredOfVerySmallValuesIsHonest_1701)
{
    const FormulaDefinition drag = PhysicsTemplates::createStokesDrag();
    const float mu = 2.0f * drag.coefficients.at("mu");
    FitResult half;
    half.coefficients = drag.coefficients;  // half the viscosity the data has
    ASSERT_TRUE(CurveFitter::rescore(drag, dustDrag(mu, 0.0f), half));
    EXPECT_LT(half.rSquared, 0.5f);

    // Rows that are all equal have no spread to explain, at any size.
    std::vector<DataPoint> equal = dustDrag(mu, 0.0f);
    for (DataPoint& point : equal)
        point = equal.back();
    ASSERT_TRUE(CurveFitter::rescore(drag, equal, half));
    EXPECT_EQ(half.rSquared, 0.0f);
    half.coefficients["mu"] = mu;
    ASSERT_TRUE(CurveFitter::rescore(drag, equal, half));
    EXPECT_EQ(half.rSquared, 1.0f);
}

// At the bottom of a noisy curve every step is worse by a rounding error.
TEST(CurveFitter, ANoisyFitAtItsBestValuesHasConverged_1701)
{
    const auto line = makeFormula("affine", {{"x", FormulaValueType::FLOAT, "", 0.0f}},
                                  {{"a", 1.0f}, {"b", 0.0f}},
                                  binOp("+", binOp("*", var("a"), var("x")), var("b")));
    for (const float size : {1e-6f, 1.0f, 1e5f})
    {
        SCOPED_TRACE(size);
        std::vector<DataPoint> data;
        for (int i = 0; i < 15; ++i)
        {
            const float x = 0.5f * static_cast<float>(i);
            const float error = i % 2 == 0 ? 0.3f : -0.3f;
            data.push_back({{{"x", x}}, size * (2.5f * x + 1.0f + error)});
        }
        const FitResult result = CurveFitter::fit(line, data, {{"a", size}, {"b", 0.0f}});
        EXPECT_TRUE(result.converged) << result.statusMessage;
        EXPECT_NEAR(result.coefficients.at("a"), 2.5f * size, 0.02f * size);
    }
}

// The square of these slopes is too large, or too small, for a float.
TEST(CurveFitter, VeryLargeAndVerySmallSlopesAreFitted_1701)
{
    const auto slope = makeFormula("slope", {{"x", FormulaValueType::FLOAT, "", 0.0f}},
                                   {{"c", 1.0f}}, binOp("*", var("c"), var("x")));
    for (const float size : {1e30f, 1e20f, 1e-23f, 1e-30f})
    {
        SCOPED_TRACE(size);
        std::vector<DataPoint> data;
        for (int i = 1; i <= 10; ++i)
        {
            const float x = size * static_cast<float>(i);
            data.push_back({{{"x", x}}, 2.0f * x});
        }
        const FitResult result = CurveFitter::fit(slope, data, {{"c", 1.0f}});
        EXPECT_TRUE(result.converged) << result.statusMessage;
        EXPECT_NEAR(result.coefficients.at("c"), 2.0f, 1e-5f);
    }
}

TEST(CurveFitter, ADerivativeThatIsNotFiniteFailsTheFit_1701)
{
    const auto slope = makeFormula("slope", {{"x", FormulaValueType::FLOAT, "", 0.0f}},
                                   {{"c", 1.0f}}, binOp("*", var("c"), var("x")));
    // The largest float: the least increase of c makes the product infinite.
    const std::vector<DataPoint> data = {{{{"x", std::numeric_limits<float>::max()}}, 1e38f}};
    const FitResult result = CurveFitter::fit(slope, data, {{"c", 1.0f}});
    EXPECT_FALSE(result.converged) << result.statusMessage;
    EXPECT_NE(result.statusMessage.find("not finite"), std::string::npos) << result.statusMessage;
}

// Below zero the Schlick curve has a pole in the data, and the search is stuck
// on the wrong side of it: only a step too small to matter leaves the error as
// it is.
TEST(CurveFitter, AFitThatIsStuckFarFromTheAnswerHasNotConverged_1701)
{
    const FormulaDefinition schlick = PhysicsTemplates::createSchlickGeometry();
    std::vector<DataPoint> data;
    for (int i = 0; i <= 20; ++i)
    {
        const float cosine = static_cast<float>(i) / 20.0f;
        data.push_back({{{"NdotV", cosine}}, cosine / (cosine * (1.0f - 0.125f) + 0.125f)});
    }
    const FitResult stuck = CurveFitter::fit(schlick, data, {{"k", -3.0f}});
    EXPECT_FALSE(stuck.converged) << stuck.statusMessage << ", k = " << stuck.coefficients.at("k");

    const FitResult found = CurveFitter::fit(schlick, data, {{"k", 1e4f}});
    EXPECT_TRUE(found.converged) << found.statusMessage;
    EXPECT_NEAR(found.coefficients.at("k"), 0.125f, 1e-4f);
}

// The offset is lost in the rounding of the total error, not in its own points.
TEST(CurveFitter, ASmallOffsetBesideLargeValuesIsFitted_1701)
{
    const auto formula = makeFormula("offset_square", {{"x", FormulaValueType::FLOAT, "", 0.0f}},
        {{"a", 1.0f}, {"b", 0.0f}},
        binOp("+", binOp("*", var("a"), binOp("*", var("x"), var("x"))), var("b")));
    std::vector<DataPoint> data;
    for (int i = 0; i < 20; ++i)
    {
        const float x = 50.0f * static_cast<float>(i);
        data.push_back({{{"x", x}}, x * x + 0.15f});
    }
    const FitResult result = CurveFitter::fit(formula, data, {{"a", 1.0f}, {"b", 0.0f}});
    EXPECT_TRUE(result.converged) << result.statusMessage;
    EXPECT_NEAR(result.coefficients.at("b"), 0.15f, 1e-3f);
}

// "Converged" means the best values, or next to them. The best line through
// points is known exactly, so the claim can be checked.
TEST(CurveFitter, AConvergedLineIsTheBestLine_1701)
{
    const auto line = makeFormula("affine", {{"x", FormulaValueType::FLOAT, "", 0.0f}},
                                  {{"a", 1.0f}, {"b", 0.0f}},
                                  binOp("+", binOp("*", var("a"), var("x")), var("b")));
    // From about 1e10 a float cannot show the first small change of an offset that
    // starts at 0, and such a fit may say it failed (3D_E-1849).
    constexpr float OFFSET_IS_VISIBLE_BELOW = 5e9f;
    int converged = 0;
    int fits = 0;
    for (float size = 1.0f; size < 2e12f; size *= 10.0f)
    {
        for (const float noise : {1.0f, 0.1f, 0.01f, 1e-3f, 1e-4f, 1e-5f})
        {
            for (const float slope : {-1.5f, 0.3f, 2.0f})
            {
                std::vector<DataPoint> data;
                double n = 0.0, sumX = 0.0, sumY = 0.0, sumXX = 0.0, sumXY = 0.0, sumYY = 0.0;
                for (int i = 0; i < 20; ++i)
                {
                    const float x = 0.3f * static_cast<float>(i) - 3.0f;
                    const float error = noise * std::sin(static_cast<float>(i * i));
                    const float y = size * (slope * x + 0.4f + error);
                    data.push_back({{{"x", x}}, y});
                    const double dx = static_cast<double>(x);
                    const double dy = static_cast<double>(y);
                    n += 1.0; sumX += dx; sumY += dy;
                    sumXX += dx * dx; sumXY += dx * dy; sumYY += dy * dy;
                }
                const double bestA = (n * sumXY - sumX * sumY) / (n * sumXX - sumX * sumX);
                const double bestB = (sumY - bestA * sumX) / n;
                const auto errorOf = [&data](double a, double b)
                {
                    double sum = 0.0;
                    for (const DataPoint& point : data)
                    {
                        const double r = a * static_cast<double>(point.variables.at("x")) + b
                                       - static_cast<double>(point.observed);
                        sum += r * r;
                    }
                    return sum;
                };
                const FitResult result = CurveFitter::fit(line, data, {{"a", size}, {"b", 0.0f}});
                const int counts = size < OFFSET_IS_VISIBLE_BELOW ? 1 : 0;
                fits += counts;
                if (!result.converged)
                    continue;
                converged += counts;
                const double found = errorOf(static_cast<double>(result.coefficients.at("a")),
                                             static_cast<double>(result.coefficients.at("b")));
                EXPECT_LE(found, 1.001 * errorOf(bestA, bestB) + 1e-12 * sumYY)
                    << "size " << size << ", noise " << noise << ", slope " << slope
                    << ": " << result.statusMessage;
            }
        }
    }
    // In an optimised build a third of these used to stop just short of the line.
    EXPECT_GE(converged, fits * 95 / 100) << "of " << fits;
}

/// Near ten million a float steps by 1, so a small change of b, which starts at
/// 0, leaves every prediction as it was: no gradient, and still 50 too low.
TEST(CurveFitter, ACoefficientWhoseChangeDoesNotShowIsNotConverged_1849)
{
    const auto offsetFormula = []
    {
        return makeFormula("offset", {{"x", FormulaValueType::FLOAT, "", 1.0f}}, {{"b", 0.0f}},
                           binOp("+", var("x"), var("b")));
    };
    std::vector<DataPoint> above;
    std::vector<DataPoint> exact;
    for (int i = 0; i < 20; ++i)
    {
        const float x = 1.0e7f + 100.0f * static_cast<float>(i);
        above.push_back({{{"x", x}}, x + 50.0f});
        exact.push_back({{{"x", x}}, x});
    }
    const FitResult stuck = CurveFitter::fit(offsetFormula(), above, {{"b", 0.0f}});
    EXPECT_FALSE(stuck.converged) << stuck.statusMessage;
    EXPECT_NE(stuck.statusMessage.find("'b'"), std::string::npos) << stuck.statusMessage;

    // With nothing left to improve, no gradient is the answer.
    const FitResult done = CurveFitter::fit(offsetFormula(), exact, {{"b", 0.0f}});
    EXPECT_TRUE(done.converged) << done.statusMessage;
}
