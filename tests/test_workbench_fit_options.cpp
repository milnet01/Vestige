// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_workbench_fit_options.cpp
/// @brief 3D_E-1065: the Workbench 1.17.0 fitting options and the cross-formula
///        fit (3D_E-S0004) work from the functions the GUI calls, not only from
///        the reference harness.
#include "workbench_fit_options.h"

#include "formula/expression.h"
#include "formula/formula.h"

#include <gtest/gtest.h>

using namespace Vestige;

namespace
{

FormulaDefinition makeLinear()
{
    FormulaDefinition def;
    def.name = "linear_emphasis";
    def.category = "test";
    def.inputs = {{"x", FormulaValueType::FLOAT, "m", 1.0f}};
    def.coefficients = {{"a", 1.0f}};
    def.expressions[QualityTier::FULL] =
        ExprNode::binaryOp("*", ExprNode::variable("a"), ExprNode::variable("x"));
    return def;
}

// x = 1..10; slope 3 up to x = 5, slope 10 above it.
std::vector<DataPoint> kinkedData()
{
    std::vector<DataPoint> data;
    for (int i = 1; i <= 10; ++i)
    {
        const float x = static_cast<float>(i);
        data.push_back({{{"x", x}}, (i <= 5 ? 3.0f : 10.0f) * x});
    }
    return data;
}

}  // namespace

TEST(WorkbenchFitOptions, EmphasisWeightsMarkOnlyTheChosenRegion)
{
    FitEmphasis emphasis;
    emphasis.enabled = true;
    emphasis.variable = "x";
    emphasis.from = 6.0f;
    emphasis.to = 10.0f;
    emphasis.weight = 50.0f;
    const std::vector<float> weights = buildEmphasisWeights(kinkedData(), emphasis);
    ASSERT_EQ(weights.size(), 10u);
    EXPECT_FLOAT_EQ(weights[0], 1.0f);   // x = 1
    EXPECT_FLOAT_EQ(weights[4], 1.0f);   // x = 5
    EXPECT_FLOAT_EQ(weights[5], 50.0f);  // x = 6
    EXPECT_FLOAT_EQ(weights[9], 50.0f);  // x = 10
}

TEST(WorkbenchFitOptions, NoEmphasisBuildsNoWeights)
{
    FitEmphasis off;
    EXPECT_TRUE(buildEmphasisWeights(kinkedData(), off).empty());
}

TEST(WorkbenchFitOptions, EmphasisPullsTheFitTowardTheChosenRegion)
{
    const FormulaDefinition def = makeLinear();
    const auto data = kinkedData();
    const FitEmphasis off;
    FitEmphasis high;
    high.enabled = true;
    high.variable = "x";
    high.from = 6.0f;
    high.to = 10.0f;
    high.weight = 100.0f;

    const FitResult plain = fitWithEmphasis(def, data, {{"a", 1.0f}}, QualityTier::FULL, {}, off);
    const FitResult weighted = fitWithEmphasis(def, data, {{"a", 1.0f}}, QualityTier::FULL, {}, high);
    EXPECT_GT(weighted.coefficients.at("a"), plain.coefficients.at("a") + 0.5f);
    EXPECT_NEAR(weighted.coefficients.at("a"), 10.0f, 0.5f);
}

TEST(WorkbenchFitOptions, MaxErrorLimitComparesTheWorstResidual)
{
    FitResult result;
    result.coefficients = {{"a", 1.0f}};
    result.maxError = 0.05f;
    result.rmse = 0.02f;
    EXPECT_TRUE(maxErrorWithinLimit(result, 0.05f));
    EXPECT_TRUE(maxErrorWithinLimit(result, 0.10f));
    EXPECT_FALSE(maxErrorWithinLimit(result, 0.01f));
}

TEST(WorkbenchFitOptions, AFitThatWasNotScoredIsNotWithinAnyLimit_1708)
{
    // The formula overflows on its first value, so there is no error to compare.
    FormulaDefinition def = makeLinear();
    def.expressions[QualityTier::FULL] = ExprNode::binaryOp(
        "*", ExprNode::binaryOp("*", ExprNode::variable("a"), ExprNode::literal(1e38f)),
        ExprNode::binaryOp("*", ExprNode::variable("x"), ExprNode::literal(1e38f)));
    const FitResult result = CurveFitter::fit(def, kinkedData(), {{"a", 1.0f}});
    ASSERT_FALSE(result.converged);
    ASSERT_FALSE(result.coefficients.empty());
    EXPECT_FALSE(maxErrorWithinLimit(result, 1.0f));
    EXPECT_FALSE(maxErrorWithinLimit(FitResult(), 1.0f));
}

TEST(WorkbenchFitOptions, ACurveIsDrawnAtTheValuesOfTheData_1708)
{
    FormulaDefinition def = makeLinear();
    def.inputs = {{"x", FormulaValueType::FLOAT, "m", 1.0f}, {"t", FormulaValueType::FLOAT, "s", 0.0f},
                  {"depth", FormulaValueType::FLOAT, "m", 1.0f}, {"absent", FormulaValueType::FLOAT, "", 7.0f}};
    const std::vector<DataPoint> data = {
        {{{"x", 1.0f}, {"t", 2.0f}, {"depth", 9.0f}}, 0.0f},
        {{{"x", 2.0f}, {"t", 2.0f}, {"depth", 3.0f}}, 0.0f},
        {{{"x", 3.0f}, {"t", 2.0f}, {"depth", 4.0f}}, 0.0f}};
    EXPECT_EQ(describeHeldInputs(heldInputsForCurve(def, data, "x")),
              "t = 2, depth = 4 (middle of its values), absent = 7");
    EXPECT_EQ(describeHeldInputs(heldInputsForCurve(makeLinear(), data, "x")), "");
}

TEST(WorkbenchFitOptions, ReferenceFormulaIsSampledOnAStepSweep)
{
    FormulaLibrary library;
    library.registerBuiltinTemplates();
    InputSweep sweep;
    sweep.min = 0.0f;
    sweep.max = 8.0f;
    sweep.step = 2.0f;
    const std::vector<DataPoint> samples =
        sampleReferenceFormula(library, "aces_tonemap", {{"x", sweep}});
    ASSERT_EQ(samples.size(), 5u);  // 0, 2, 4, 6, 8
    EXPECT_FLOAT_EQ(samples[1].variables.at("x"), 2.0f);
    // Narkowicz ACES at x = 2 with the library's own coefficients.
    EXPECT_NEAR(samples[1].observed, 0.9148f, 0.002f);
}

TEST(WorkbenchFitOptions, UnknownReferenceFormulaSamplesNothing)
{
    FormulaLibrary library;
    library.registerBuiltinTemplates();
    InputSweep sweep;
    sweep.min = 0.0f;
    sweep.max = 1.0f;
    sweep.count = 3;
    EXPECT_TRUE(sampleReferenceFormula(library, "no_such_formula", {{"x", sweep}}).empty());
}
