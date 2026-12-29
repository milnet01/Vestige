// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_reference_harness.cpp
/// @brief Regression harness for the FormulaWorkbench reference cases.
///
/// §3.4 of the self-learning design. Iterates every
/// ``tools/formula_workbench/reference_cases/*.json`` spec, runs
/// ``executeReferenceCase`` against the current library + fitter,
/// and fails the build if any case's R²/RMSE/coefficients breach
/// their declared bounds.
///
/// The suite uses parameterized tests so a new reference case lands
/// as a green ✓ automatically the moment someone drops a spec file
/// into ``reference_cases/``.
#include <gtest/gtest.h>

#include "reference_harness.h"

#include "formula/expression.h"
#include "formula/formula.h"
#include "formula/formula_library.h"

#include "test_helpers.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

using namespace Vestige;

namespace
{

/// The reference_cases directory lives in the source tree, not the
/// build tree. CMake passes the source dir via the
/// ``VESTIGE_REFERENCE_CASES_DIR`` compile definition so the test
/// can find it regardless of where it's run from.
constexpr const char* kReferenceCasesDir =
#ifdef VESTIGE_REFERENCE_CASES_DIR
    VESTIGE_REFERENCE_CASES_DIR;
#else
    "tools/formula_workbench/reference_cases";
#endif

std::vector<std::string> discoverReferenceCases()
{
    std::vector<std::string> out;
    std::error_code ec;
    if (!std::filesystem::exists(kReferenceCasesDir, ec)) return out;
    for (const auto& entry : std::filesystem::directory_iterator(
             kReferenceCasesDir, ec))
    {
        if (entry.path().extension() == ".json")
            out.push_back(entry.path().string());
    }
    std::sort(out.begin(), out.end());
    return out;
}

} // namespace

// ---------------------------------------------------------------------------
// Parameterized test — one instance per discovered reference case
// ---------------------------------------------------------------------------

class ReferenceCaseRun : public ::testing::TestWithParam<std::string>
{
};

TEST_P(ReferenceCaseRun, FitRecoversCoefficientsWithinBounds)
{
    const std::string& path = GetParam();

    std::string err;
    const auto loaded = loadReferenceCase(path, err);
    ASSERT_TRUE(loaded.has_value())
        << "Failed to parse reference case " << path << ": " << err;

    FormulaLibrary library;
    library.registerBuiltinTemplates();

    const auto result = executeReferenceCase(*loaded, library);
    if (!result.passed)
    {
        std::string combined;
        for (const auto& f : result.failures)
            combined += "\n  - " + f;
        ADD_FAILURE() << "Reference case FAILED: " << path
                      << " (formula: " << result.formula_name
                      << ", n_points=" << result.n_points << ")"
                      << combined;
    }
}

INSTANTIATE_TEST_SUITE_P(
    AllReferenceCases,
    ReferenceCaseRun,
    ::testing::ValuesIn(discoverReferenceCases()),
    [](const ::testing::TestParamInfo<std::string>& info)
    {
        // Parameterized test name is the spec file stem — e.g.
        // "beer_lambert" — so a failure line like
        // ``AllReferenceCases/ReferenceCaseRun.FitRecoversCoefficientsWithinBounds/beer_lambert``
        // tells you exactly which case tripped.
        std::filesystem::path p(info.param);
        std::string stem = p.stem().string();
        // GoogleTest requires only alphanumerics + underscore in
        // parameter names — filter anything else (paranoia; our
        // filenames are already well-behaved).
        for (char& c : stem) if (!std::isalnum(static_cast<unsigned char>(c)) && c != '_') c = '_';
        return stem;
    }
);

// ---------------------------------------------------------------------------
// Meta-test: directory discovery itself
// ---------------------------------------------------------------------------

TEST(ReferenceCaseDirectory, FindsAtLeastOneCase)
{
    // A missing directory is an environment condition (test binary run
    // without the source tree) — skip rather than report a false
    // regression. A directory that exists but holds no cases is a real
    // regression: someone deleted the harness data.
    std::error_code ec;
    if (!std::filesystem::exists(kReferenceCasesDir, ec))
    {
        GTEST_SKIP() << "Reference-cases directory not present at "
                     << kReferenceCasesDir
                     << " — source tree unavailable at runtime.";
    }

    const auto paths = discoverReferenceCases();
    EXPECT_FALSE(paths.empty())
        << "No reference cases discovered under " << kReferenceCasesDir
        << " — regression harness has nothing to check.";
}

// ---------------------------------------------------------------------------
// Unit tests for the harness itself (not a reference case round-trip)
// ---------------------------------------------------------------------------

TEST(ReferenceCaseLoad, RejectsMissingFormulaName)
{
    const auto path = std::filesystem::temp_directory_path()
                    / ("bad_case_" + Testing::vestigeTestStamp() + ".json");
    std::ofstream(path) << R"({"expected": {}})";
    std::string err;
    const auto c = loadReferenceCase(path.string(), err);
    EXPECT_FALSE(c.has_value());
    EXPECT_FALSE(err.empty());
    std::filesystem::remove(path);
}

TEST(ReferenceCaseLoad, RejectsMalformedJson)
{
    const auto path = std::filesystem::temp_directory_path()
                    / ("malformed_" + Testing::vestigeTestStamp() + ".json");
    std::ofstream(path) << "{not valid json";
    std::string err;
    const auto c = loadReferenceCase(path.string(), err);
    EXPECT_FALSE(c.has_value());
    std::filesystem::remove(path);
}

TEST(ReferenceCaseLoad, FieldsOfTheWrongTypeAreAnErrorNotAThrow_1299)
{
    const Testing::ScopedTempDir dir("reference_wrong_type");
    const auto path = dir.path() / "case.json";
    for (const char* text : {
             R"([1, 2])",
             R"({"formula_name": 5})",
             R"({"formula_name": "beer_lambert", "canonical_coefficients": {"alpha": "one"}})",
             R"({"formula_name": "beer_lambert", "input_sweep": {"depth": {"count": "ten"}}})",
             R"({"formula_name": "beer_lambert", "weights": ["heavy"]})",
             R"({"formula_name": "beer_lambert", "expected": 3})",
             R"({"formula_name": "beer_lambert", "evaluation_points": {"inputs": {}}})"})
    {
        std::ofstream(path) << text;
        std::string err;
        std::optional<ReferenceCase> loaded;
        EXPECT_NO_THROW(loaded = loadReferenceCase(path.string(), err)) << text;
        EXPECT_FALSE(loaded.has_value()) << text;
        EXPECT_FALSE(err.empty()) << text;
    }
}

TEST(ReferenceCaseEval, AMissingInputIsAFailureNotAThrow_1299)
{
    FormulaLibrary library;
    library.registerBuiltinTemplates();
    ReferenceCase c;
    c.formula_name = "beer_lambert";
    c.evaluation_points.push_back({{{"I0", 1.0f}}, 1.0f, 1e-4f});  // no depth
    ReferenceResult result;
    EXPECT_NO_THROW(result = executeReferenceCase(c, library));
    EXPECT_FALSE(result.passed);
    ASSERT_EQ(result.failures.size(), 1u);
    EXPECT_NE(result.failures[0].find("cannot be evaluated"), std::string::npos);
}

TEST(ReferenceCaseLoad, AnUnknownKeyIsNamed_1300)
{
    const Testing::ScopedTempDir dir("reference_unknown_key");
    const auto path = dir.path() / "case.json";
    const auto errorOf = [&path](const std::string& text)
    {
        std::ofstream(path) << text;
        std::string err;
        return loadReferenceCase(path.string(), err).has_value() ? std::string("loaded") : err;
    };
    const std::string start = R"({"$comment": "x", "formula_name": "beer_lambert", )";
    EXPECT_EQ(errorOf(start + R"("expected": {"$comment": "x", "rmse_max": 0.1}})"), "loaded");
    for (const auto& [rest, key] : std::vector<std::pair<std::string, std::string>>{
             {R"("expcted": {"rmse_max": 0.1}})", "expcted"},
             {R"("expected": {"rmse_maximum": 0.1}})", "rmse_maximum"},
             {R"("expected": {"coefficients": {"alpha": {"expected": 1, "tolerence": 1}}}})", "tolerence"},
             {R"("input_sweep": {"depth": {"minimum": 1}}})", "minimum"},
             {R"("evaluation_points": [{"inputs": {}, "expected_output": 1, "tol": 1}]})", "tol"}})
    {
        const std::string error = errorOf(start + rest);
        EXPECT_NE(error.find("unknown key '" + key + "'"), std::string::npos) << error;
    }
}

namespace
{

/// A fit of the fog density to its own curve, with no limits.
ReferenceCase fogCaseWithoutLimits()
{
    ReferenceCase c;
    c.formula_name = "exponential_fog";
    c.canonical_coefficients["density"] = 0.02f;
    InputSweep sweep;
    sweep.min = 1.0f;
    sweep.max = 100.0f;
    sweep.count = 10;
    c.input_sweep["distance"] = sweep;
    return c;
}

} // namespace

TEST(ReferenceCaseExec, AFitCaseThatSetsNoLimitFails_1300)
{
    FormulaLibrary library;
    library.registerBuiltinTemplates();
    ReferenceCase c = fogCaseWithoutLimits();
    c.must_converge = true;                    // says nothing about how good the fit is
    c.coefficient_bounds["density"].expected = 0.5f;  // no tolerance, so nothing is compared
    const ReferenceResult unlimited = executeReferenceCase(c, library);
    EXPECT_FALSE(unlimited.passed);
    ASSERT_FALSE(unlimited.failures.empty());
    EXPECT_NE(unlimited.failures[0].find("no limit"), std::string::npos) << unlimited.failures[0];

    c.coefficient_bounds.clear();
    c.rmse_max = 1e-3f;
    const ReferenceResult limited = executeReferenceCase(c, library);
    EXPECT_TRUE(limited.passed) << (limited.failures.empty() ? "" : limited.failures[0]);
}

TEST(ReferenceCaseExec, AFitThatNeverRanFails_1300)
{
    FormulaLibrary library;
    library.registerBuiltinTemplates();
    ReferenceCase c = fogCaseWithoutLimits();
    c.rmse_max = 1e-3f;
    // Every curve value is infinite, so the fitter has nowhere to start.
    c.canonical_coefficients["density"] = -100.0f;
    const ReferenceResult r = executeReferenceCase(c, library);
    EXPECT_FALSE(r.passed);
    ASSERT_FALSE(r.failures.empty());
    EXPECT_NE(r.failures[0].find("did not run"), std::string::npos) << r.failures[0];
}

TEST(ReferenceCaseLoad, ACaseWithoutAnExpectedBlockSetsNoErrorLimit_1300)
{
    const Testing::ScopedTempDir dir("reference_no_expected");
    const auto path = dir.path() / "case.json";
    std::ofstream(path) << R"({"formula_name": "exponential_fog",
        "canonical_coefficients": {"density": 0.02},
        "input_sweep": {"distance": {"min": 1.0, "max": 100.0, "count": 10}}})";
    std::string err;
    const auto c = loadReferenceCase(path.string(), err);
    ASSERT_TRUE(c.has_value()) << err;
    EXPECT_TRUE(std::isinf(c->rmse_max));
    EXPECT_TRUE(std::isinf(c->max_abs_error_max));
}

TEST(ReferenceCaseEval, CoefficientsTakeTheirDefaultsUnlessThePointGivesThem_1347)
{
    FormulaLibrary library;
    library.registerBuiltinTemplates();
    const float density = library.findByName("exponential_fog")->coefficients.at("density");
    const auto fog = [](float d) { return std::exp(-d * 10.0f); };
    ReferenceCase c;
    c.formula_name = "exponential_fog";
    c.evaluation_points.push_back({{{"distance", 10.0f}}, fog(density), 1e-4f});
    c.evaluation_points.push_back({{{"distance", 10.0f}, {"density", 0.1f}}, fog(0.1f), 1e-4f});
    const ReferenceResult result = executeReferenceCase(c, library);
    EXPECT_TRUE(result.passed) << (result.failures.empty() ? "" : result.failures.front());
}

TEST(ReferenceCaseExec, UnknownFormulaFailsCleanly)
{
    ReferenceCase c;
    c.formula_name = "nonexistent_formula";
    FormulaLibrary library;
    library.registerBuiltinTemplates();
    const auto r = executeReferenceCase(c, library);
    EXPECT_FALSE(r.passed);
    ASSERT_FALSE(r.failures.empty());
    EXPECT_NE(r.failures[0].find("not found"), std::string::npos);
}

// ---------------------------------------------------------------------------
// Workbench 1.17.0 — step-based sweeps
// ---------------------------------------------------------------------------

TEST(ReferenceCaseSweep, StepBasedSweepIncludesBothEndpoints)
{
    // Formula: `exponential_fog` — f = 1 - exp(-density * distance).
    // Step-sized sweep from 0 to 100 step 10 → 11 points inclusive.
    FormulaLibrary library;
    library.registerBuiltinTemplates();

    ReferenceCase c;
    c.formula_name = "exponential_fog";
    c.canonical_coefficients["density"] = 0.01f;
    InputSweep s;
    s.min = 0.0f;
    s.max = 100.0f;
    s.step = 10.0f;
    c.input_sweep["distance"] = s;

    const auto data = synthesizeDataset(c, library);
    EXPECT_EQ(data.size(), 11u);

    // First sample at `distance = 0` (observed f = 0).
    EXPECT_FLOAT_EQ(data.front().variables.at("distance"), 0.0f);
    // Last sample at `distance = 100` exactly.
    EXPECT_FLOAT_EQ(data.back().variables.at("distance"), 100.0f);
}

TEST(ReferenceCaseSweep, StepBasedSweepAppendsEndpointIfStepDoesNotDivideRange)
{
    // Range 0.0 → 0.1 with step 0.03 → samples {0, 0.03, 0.06, 0.09}
    // then we append the endpoint 0.1 as the tail sample so the
    // upper bound is never clipped off.
    FormulaLibrary library;
    library.registerBuiltinTemplates();

    ReferenceCase c;
    c.formula_name = "exponential_fog";
    c.canonical_coefficients["density"] = 1.0f;
    InputSweep s;
    s.min = 0.0f;
    s.max = 0.1f;
    s.step = 0.03f;
    c.input_sweep["distance"] = s;

    const auto data = synthesizeDataset(c, library);
    // 4 step points + 1 endpoint = 5.
    EXPECT_EQ(data.size(), 5u);
    EXPECT_FLOAT_EQ(data.back().variables.at("distance"), 0.1f);
}

TEST(ReferenceCaseSweep, StepZeroFallsThroughToCountBased)
{
    // Sweep with step=0 and count=5 exercises the existing count path.
    FormulaLibrary library;
    library.registerBuiltinTemplates();

    ReferenceCase c;
    c.formula_name = "exponential_fog";
    c.canonical_coefficients["density"] = 0.01f;
    InputSweep s;
    s.min = 0.0f;
    s.max = 100.0f;
    s.step = 0.0f;
    s.count = 5;
    c.input_sweep["distance"] = s;

    const auto data = synthesizeDataset(c, library);
    EXPECT_EQ(data.size(), 5u);
}

// ---------------------------------------------------------------------------
// Workbench 1.17.0 — N-dimensional Cartesian product
// ---------------------------------------------------------------------------

TEST(ReferenceCaseSweep, TwoAxisCartesianProductHasExpectedPointCount)
{
    // Use `buoyancy` (two inputs: fluidDensity, submergedVolume) to
    // probe the N-dimensional sweep machinery. 5 × 7 = 35 combinations
    // regardless of the physics of the formula — we're testing the
    // Cartesian product generator, not the fit.
    FormulaLibrary library;
    library.registerBuiltinTemplates();

    ReferenceCase c;
    c.formula_name = "buoyancy";

    auto* f = library.findByName("buoyancy");
    ASSERT_NE(f, nullptr);
    for (const auto& [k, v] : f->coefficients)
        c.canonical_coefficients[k] = v;

    InputSweep rho;
    rho.min = 900.0f;
    rho.max = 1050.0f;
    rho.count = 5;
    c.input_sweep["fluidDensity"] = rho;

    InputSweep vol;
    vol.min = 0.1f;
    vol.max = 1.3f;
    vol.count = 7;
    c.input_sweep["submergedVolume"] = vol;

    const auto data = synthesizeDataset(c, library);
    EXPECT_EQ(data.size(), 35u);
}

// ---------------------------------------------------------------------------
// Workbench 1.17.0 — max_abs_error_max enforcement
// ---------------------------------------------------------------------------

TEST(ReferenceCaseExec, MaxAbsErrorBoundPassesWhenFitIsExact)
{
    // Synthesize from canonical coefficients with no noise → max-abs
    // error is machine-epsilon small; a tight bound (1e-3) should
    // still pass.
    FormulaLibrary library;
    library.registerBuiltinTemplates();

    ReferenceCase c;
    c.formula_name = "exponential_fog";
    c.canonical_coefficients["density"] = 0.01f;
    InputSweep s;
    s.min = 0.0f;
    s.max = 500.0f;
    s.count = 25;
    c.input_sweep["distance"] = s;
    c.r_squared_min     = 0.999f;
    c.rmse_max          = 1e-3f;
    c.max_abs_error_max = 1e-3f;
    c.must_converge     = true;
    auto r = executeReferenceCase(c, library);
    EXPECT_TRUE(r.passed) << (r.failures.empty() ? "" : r.failures.front());
    EXPECT_LT(r.fit.maxError, 1e-3f);
}

TEST(ReferenceCaseLoad, MaxAbsErrorMaxFieldParsesFromJson)
{
    // JSON round-trip: the loader must populate max_abs_error_max
    // when `expected.max_abs_error_max` is present and leave it at
    // +infinity otherwise. Without a JSON-level test a future
    // refactor could silently drop the parse and every reference
    // case would stop enforcing the new bound.
    const auto path = std::filesystem::temp_directory_path()
                    / ("max_abs_error_case_" + Testing::vestigeTestStamp() + ".json");
    std::ofstream(path) << R"({
        "formula_name": "exponential_fog",
        "canonical_coefficients": { "density": 0.01 },
        "input_sweep": {
            "distance": { "min": 0.0, "max": 100.0, "count": 10 }
        },
        "expected": {
            "r_squared_min":     0.999,
            "rmse_max":          0.005,
            "max_abs_error_max": 0.02,
            "must_converge":     true
        }
    })";

    std::string err;
    const auto c = loadReferenceCase(path.string(), err);
    ASSERT_TRUE(c.has_value()) << err;
    EXPECT_FLOAT_EQ(c->max_abs_error_max, 0.02f);
    EXPECT_FLOAT_EQ(c->r_squared_min,     0.999f);
    EXPECT_FLOAT_EQ(c->rmse_max,          0.005f);
    EXPECT_TRUE(c->must_converge);
    std::filesystem::remove(path);
}

TEST(ReferenceCaseLoad, MaxAbsErrorMaxDefaultsToInfinity)
{
    // When the field is absent, executeReferenceCase must never
    // reject on max-abs grounds (backwards compat with every
    // existing reference case).
    const auto path = std::filesystem::temp_directory_path()
                    / ("no_max_abs_" + Testing::vestigeTestStamp() + ".json");
    std::ofstream(path) << R"({
        "formula_name": "exponential_fog",
        "canonical_coefficients": { "density": 0.01 },
        "input_sweep": {
            "distance": { "min": 0.0, "max": 100.0, "count": 10 }
        },
        "expected": { "r_squared_min": 0.999 }
    })";

    std::string err;
    const auto c = loadReferenceCase(path.string(), err);
    ASSERT_TRUE(c.has_value()) << err;
    EXPECT_TRUE(std::isinf(c->max_abs_error_max));
    std::filesystem::remove(path);
}

// ---------------------------------------------------------------------------
// Workbench 1.17.0 — weighted fit via reference case
// ---------------------------------------------------------------------------

TEST(ReferenceCaseExec, WeightsSizeMismatchSurfacesAsFailure)
{
    // Silent truncation / padding of a mismatched weight vector
    // would mask real bugs — document the contract by failing.
    FormulaLibrary library;
    library.registerBuiltinTemplates();

    ReferenceCase c;
    c.formula_name = "exponential_fog";
    c.canonical_coefficients["density"] = 0.01f;
    InputSweep s;
    s.min = 0.0f;
    s.max = 100.0f;
    s.count = 10;
    c.input_sweep["distance"] = s;
    c.weights = {1.0f, 1.0f, 1.0f};  // length 3 vs dataset length 10

    auto r = executeReferenceCase(c, library);
    EXPECT_FALSE(r.passed);
    bool found = false;
    for (const auto& f : r.failures)
        if (f.find("weights vector length") != std::string::npos) { found = true; break; }
    EXPECT_TRUE(found);
}

TEST(ReferenceCaseExec, WeightsMatchingSizePassesThroughToWeightedFitter)
{
    FormulaLibrary library;
    library.registerBuiltinTemplates();

    ReferenceCase c;
    c.formula_name = "exponential_fog";
    c.canonical_coefficients["density"] = 0.01f;
    InputSweep s;
    s.min = 0.0f;
    s.max = 100.0f;
    s.count = 10;
    c.input_sweep["distance"] = s;
    c.weights = std::vector<float>(10, 1.0f);  // uniform, so result ≡ unweighted
    c.r_squared_min = 0.999f;
    c.must_converge = true;

    auto r = executeReferenceCase(c, library);
    EXPECT_TRUE(r.passed) << (r.failures.empty() ? "" : r.failures.front());
}

// ---------------------------------------------------------------------------
// FW W5 follow-up — evaluation-regression mode (zero-coefficient formulas)
// ---------------------------------------------------------------------------

TEST(ReferenceCaseEval, EvaluationPointsPassWhenFormulaMatches)
{
    // `ease_in_sine` has zero coefficients — the fit path can't cover it.
    // Evaluation-regression asserts f(0.5) = 1 - cos(0.5 * pi/2) = 0.29289.
    FormulaLibrary library;
    library.registerBuiltinTemplates();

    ReferenceCase c;
    c.formula_name = "ease_in_sine";
    c.evaluation_points.push_back({{{"t", 0.0f}}, 0.0f, 1e-4f});
    c.evaluation_points.push_back({{{"t", 0.5f}}, 0.29289322f, 1e-4f});
    c.evaluation_points.push_back({{{"t", 1.0f}}, 1.0f, 1e-4f});

    const auto r = executeReferenceCase(c, library);
    EXPECT_TRUE(r.passed) << (r.failures.empty() ? "" : r.failures.front());
    EXPECT_EQ(r.n_points, 3);
}

TEST(ReferenceCaseEval, EvaluationPointFailsOnToleranceBreach)
{
    // A deliberately-wrong golden value must surface a clear failure
    // naming the point, the evaluated value, and the bound.
    FormulaLibrary library;
    library.registerBuiltinTemplates();

    ReferenceCase c;
    c.formula_name = "fast_neg_exp";
    c.evaluation_points.push_back({{{"x", 1.0f}}, 0.9f, 1e-4f});  // truth ≈ 0.3679

    const auto r = executeReferenceCase(c, library);
    EXPECT_FALSE(r.passed);
    ASSERT_FALSE(r.failures.empty());
    EXPECT_NE(r.failures[0].find("evaluated to"), std::string::npos);
}

TEST(ReferenceCaseEval, EvaluationModeSkipsFitPathSoNoSweepIsNeeded)
{
    // Mode-2 cases carry no input_sweep / canonical_coefficients. The
    // executor must branch on evaluation_points BEFORE the synthesize/fit
    // path (which would otherwise fail "synthesized dataset is empty").
    FormulaLibrary library;
    library.registerBuiltinTemplates();

    ReferenceCase c;
    c.formula_name = "wind_deformation";
    c.evaluation_points.push_back(
        {{{"windSpeed", 2.0f}, {"flexibility", 0.5f}, {"height", 3.0f}}, 9.0f, 1e-4f});

    const auto r = executeReferenceCase(c, library);
    EXPECT_TRUE(r.passed) << (r.failures.empty() ? "" : r.failures.front());
}

TEST(ReferenceCaseLoad, EvaluationPointsParseFromJson)
{
    // JSON round-trip: inputs map, expected_output, explicit tolerance,
    // and the 1e-4 default when tolerance is omitted.
    const auto path = std::filesystem::temp_directory_path()
                    / ("eval_points_" + Testing::vestigeTestStamp() + ".json");
    std::ofstream(path) << R"({
        "formula_name": "fast_neg_exp",
        "evaluation_points": [
            { "inputs": { "x": 1.0 }, "expected_output": 0.36787944, "tolerance": 0.001 },
            { "inputs": { "x": 0.0 }, "expected_output": 1.0 }
        ]
    })";

    std::string err;
    const auto c = loadReferenceCase(path.string(), err);
    ASSERT_TRUE(c.has_value()) << err;
    ASSERT_EQ(c->evaluation_points.size(), 2u);
    EXPECT_FLOAT_EQ(c->evaluation_points[0].inputs.at("x"), 1.0f);
    EXPECT_FLOAT_EQ(c->evaluation_points[0].expected_output, 0.36787944f);
    EXPECT_FLOAT_EQ(c->evaluation_points[0].tolerance, 0.001f);
    // Second point omits tolerance → struct default of 1e-4.
    EXPECT_FLOAT_EQ(c->evaluation_points[1].tolerance, 1e-4f);
    std::filesystem::remove(path);
}

// ---------------------------------------------------------------------------
// FW W9 — cross-formula fit target (reference_formula)
// ---------------------------------------------------------------------------

namespace
{

/// A reference formula distinct from `exponential_fog`, with its own
/// coefficient name: exp(-k * distance), library default k = 0.5.
/// Its coefficient is named `k` rather than `density` so a pass proves
/// the dataset came from THIS formula, not from the fitted one.
FormulaDefinition makeDecayReference()
{
    FormulaDefinition def;
    def.name = "w9_decay_reference";
    def.category = "lighting";
    def.inputs = {{"distance", FormulaValueType::FLOAT, "m", 0.0f}};
    def.coefficients = {{"k", 0.5f}};
    def.expressions[QualityTier::FULL] =
        ExprNode::unaryOp("exp",
            ExprNode::unaryOp("negate",
                ExprNode::binaryOp("*", ExprNode::variable("k"),
                                        ExprNode::variable("distance"))));
    return def;
}

} // namespace

TEST(ReferenceCaseCross, FitsFormulaToADifferentReferenceCurve)
{
    // exponential_fog fitted to exp(-0.02 * distance) must recover
    // density = 0.02. Self-recovery would synthesize from
    // exponential_fog itself, which has no canonical `density` here, so
    // it cannot land on 0.02.
    FormulaLibrary library;
    library.registerBuiltinTemplates();
    library.registerFormula(makeDecayReference());

    ReferenceCase c;
    c.formula_name = "exponential_fog";
    c.reference_formula = "w9_decay_reference";
    c.canonical_coefficients["k"] = 0.02f;
    InputSweep s;
    s.min = 0.0f;
    s.max = 200.0f;
    s.count = 41;
    c.input_sweep["distance"] = s;
    c.r_squared_min = 0.999f;
    c.must_converge = true;
    c.coefficient_bounds["density"] = {0.02f, std::nullopt, 0.01f};

    const auto r = executeReferenceCase(c, library);
    EXPECT_TRUE(r.passed) << (r.failures.empty() ? "" : r.failures.front());
    EXPECT_EQ(r.n_points, 41);
}

TEST(ReferenceCaseCross, ReferenceUsesItsLibraryDefaultsWhenNoCanonicalGiven)
{
    // With no canonical override the reference's own default (k = 0.5)
    // sets the curve, so the dataset at distance = 2 is exp(-1).
    FormulaLibrary library;
    library.registerBuiltinTemplates();
    library.registerFormula(makeDecayReference());

    ReferenceCase c;
    c.formula_name = "exponential_fog";
    c.reference_formula = "w9_decay_reference";
    InputSweep s;
    s.values = {2.0f};
    c.input_sweep["distance"] = s;

    const auto data = synthesizeDataset(c, library);
    ASSERT_EQ(data.size(), 1u);
    EXPECT_NEAR(data[0].observed, std::exp(-1.0f), 1e-6f);
}

TEST(ReferenceCaseCross, UnknownReferenceFormulaFailsNamingIt)
{
    FormulaLibrary library;
    library.registerBuiltinTemplates();

    ReferenceCase c;
    c.formula_name = "exponential_fog";
    c.reference_formula = "no_such_reference";
    InputSweep s;
    s.min = 0.0f;
    s.max = 10.0f;
    s.count = 5;
    c.input_sweep["distance"] = s;

    const auto r = executeReferenceCase(c, library);
    EXPECT_FALSE(r.passed);
    ASSERT_FALSE(r.failures.empty());
    EXPECT_NE(r.failures[0].find("no_such_reference"), std::string::npos);
}

TEST(ReferenceCaseCross, UndefinedVariableIsAFailureNotAThrow)
{
    // The sweep names `x`, but the reference reads `distance`. The
    // evaluator throws on that; executeReferenceCase must report it.
    FormulaLibrary library;
    library.registerBuiltinTemplates();
    library.registerFormula(makeDecayReference());

    ReferenceCase c;
    c.formula_name = "exponential_fog";
    c.reference_formula = "w9_decay_reference";
    InputSweep s;
    s.values = {1.0f, 2.0f};
    c.input_sweep["x"] = s;

    ReferenceResult r;
    ASSERT_NO_THROW(r = executeReferenceCase(c, library));
    EXPECT_FALSE(r.passed);
    ASSERT_FALSE(r.failures.empty());
    EXPECT_NE(r.failures[0].find("distance"), std::string::npos);
}

TEST(ReferenceCaseLoad, ReferenceFormulaParsesFromJson)
{
    const auto path = std::filesystem::temp_directory_path()
                    / ("cross_ref_" + Testing::vestigeTestStamp() + ".json");
    std::ofstream(path) << R"({
        "formula_name": "exponential_fog",
        "reference_formula": "w9_decay_reference"
    })";

    std::string err;
    const auto c = loadReferenceCase(path.string(), err);
    ASSERT_TRUE(c.has_value()) << err;
    EXPECT_EQ(c->reference_formula, "w9_decay_reference");
    std::filesystem::remove(path);
}

// A sweep with a tiny step or a huge count is bounded, not expanded without limit (C-335).
TEST(ReferenceCaseSweep, OversizedSweepsAreBounded)
{
    FormulaLibrary library;
    library.registerBuiltinTemplates();

    ReferenceCase c;
    c.formula_name = "exponential_fog";
    c.canonical_coefficients["density"] = 0.01f;

    InputSweep fine;
    fine.min = 0.0f;
    fine.max = 100.0f;
    fine.step = 0.001f;  // 100001 samples on one input
    c.input_sweep["distance"] = fine;
    std::string cutShort;
    EXPECT_LE(synthesizeDataset(c, library, &cutShort).size(), 10000u);
    EXPECT_NE(cutShort.find("'distance'"), std::string::npos) << cutShort;

    ReferenceCase product;
    product.formula_name = "exponential_fog";
    product.canonical_coefficients["density"] = 0.01f;
    InputSweep a;
    a.min = 0.0f; a.max = 1.0f; a.count = 400;
    product.input_sweep["distance"] = a;
    product.input_sweep["unused_input"] = a;  // 160000 combinations
    EXPECT_LE(synthesizeDataset(product, library, &cutShort).size(), 100000u);
    EXPECT_NE(cutShort.find("together"), std::string::npos) << cutShort;

    // At the limit nothing is left out: 400 * 250 = 100000.
    product.input_sweep["unused_input"].count = 250;
    EXPECT_EQ(synthesizeDataset(product, library, &cutShort).size(), 100000u);
    EXPECT_EQ(cutShort, "");
}

TEST(ReferenceCaseExec, ACaseWhoseSweepIsCutShortFails_1709)
{
    FormulaLibrary library;
    library.registerBuiltinTemplates();
    ReferenceCase c;
    c.formula_name = "exponential_fog";
    c.canonical_coefficients["density"] = 0.01f;
    c.input_sweep["distance"].min = 0.0f;
    c.input_sweep["distance"].max = 100.0f;
    c.input_sweep["distance"].step = 0.001f;
    c.expected.rmse_max = 0.01f;
    const auto result = executeReferenceCase(c, library);
    EXPECT_FALSE(result.passed);
    ASSERT_EQ(result.failures.size(), 1u);
    EXPECT_NE(result.failures[0].find("cut short"), std::string::npos) << result.failures[0];
}
