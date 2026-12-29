// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_benchmark.cpp
/// @brief Unit tests for the FormulaWorkbench self-benchmark module.
///
/// §3.3 of the self-learning design. Covers:
///   - computeAicBic formulas (including degeneracy guards)
///   - loadCsvDataset happy path + error cases
///   - runBenchmark ranking (fittable first, AIC ascending, ΔAIC)
///   - renderBenchmarkMarkdown structural shape
#include <gtest/gtest.h>

#include "benchmark.h"
#include "formula/codegen_glsl.h"
#include "formula/formula_library.h"

#include "test_helpers.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

using namespace Vestige;

// ---------------------------------------------------------------------------
// computeAicBic
// ---------------------------------------------------------------------------

TEST(BenchmarkAicBic, MatchesClosedForm)
{
    // Hand-computed reference:
    //   n=10, k=2, rmse=0.1  → SSE = 0.01 * 10 = 0.1
    //   AIC = 10·ln(0.1/10) + 2·2 = 10·ln(0.01) + 4
    //       = 10·(-4.6052) + 4 = -42.052
    //   BIC = 10·ln(0.01) + 2·ln(10)
    //       = -46.052 + 4.605 = -41.446
    const auto ic = computeAicBic(0.1f, 10, 2);
    EXPECT_FALSE(ic.degenerate);
    EXPECT_NEAR(ic.aic, -42.052f, 0.01f);
    EXPECT_NEAR(ic.bic, -41.446f, 0.01f);
}

TEST(BenchmarkAicBic, FewerPointsThanParamsDegenerate)
{
    // n=3, k=3 → n > k+1 is false → degenerate.
    const auto ic = computeAicBic(0.1f, 3, 3);
    EXPECT_TRUE(ic.degenerate);
    EXPECT_EQ(ic.aic, 0.0f);
    EXPECT_EQ(ic.bic, 0.0f);
}

TEST(BenchmarkAicBic, ZeroRmseDegenerate)
{
    // Perfect fit → SSE = 0 → ln(0) undefined → degenerate.
    const auto ic = computeAicBic(0.0f, 100, 2);
    EXPECT_TRUE(ic.degenerate);
}

TEST(BenchmarkAicBic, MorePointsMakesBicPenalizeMore)
{
    // As n grows, BIC penalty for the same k widens relative to AIC.
    const auto small = computeAicBic(0.1f, 10,  2);
    const auto large = computeAicBic(0.1f, 100, 2);
    // Both shift, but the difference (BIC-AIC) grows monotonically
    // with n because BIC pays k·ln(n) and AIC pays 2k.
    EXPECT_GT(large.bic - large.aic, small.bic - small.aic);
}

// ---------------------------------------------------------------------------
// loadCsvDataset
// ---------------------------------------------------------------------------

namespace
{

std::string writeTempCsv(const std::string& name, const std::string& contents)
{
    // Ts20-CV3: stamp the temp filename with vestigeTestStamp() so two
    // BenchmarkCsv tests (or a parallel `ctest -j` run) never collide on a
    // fixed path like "bench_ok.csv".
    const auto path = std::filesystem::temp_directory_path()
                    / (Testing::vestigeTestStamp() + "_" + name);
    std::ofstream out(path);
    out << contents;
    return path.string();
}

} // namespace

TEST(BenchmarkCsv, FileOverTheSizeCapIsRefused)
{
    const auto path = writeTempCsv("bench_huge.csv", "x,y\n1.0,2.5\n");
    std::filesystem::resize_file(path, 40u * 1024u * 1024u);  // sparse
    std::string err;
    const auto data = loadCsvDataset(path, err);
    EXPECT_FALSE(data.has_value());
    EXPECT_FALSE(err.empty());
    std::filesystem::remove(path);
}

TEST(BenchmarkCsv, TooManyRowsIsRefused)
{
    std::string body = "x,y\n";
    for (int i = 0; i < 100001; ++i)
    {
        body += "1,2\n";
    }
    const auto path = writeTempCsv("bench_rows.csv", body);
    std::string err;
    const auto data = loadCsvDataset(path, err);
    EXPECT_FALSE(data.has_value());
    EXPECT_FALSE(err.empty());
    std::filesystem::remove(path);
}

TEST(BenchmarkCsv, VeryLongLineIsSkippedLikeABadRow)
{
    std::string longLine = "1,2";
    while (longLine.size() < 100 * 1024)
    {
        longLine += ",1";
    }
    const auto path = writeTempCsv("bench_longline.csv",
                                   "x,y\n1.0,2.5\n" + longLine + "\n3.0,7.4\n");
    std::string err;
    size_t skipped = 0;
    const auto data = loadCsvDataset(path, err, &skipped);
    ASSERT_TRUE(data.has_value());
    EXPECT_EQ(data->size(), 2u);
    EXPECT_EQ(skipped, 1u);
    std::filesystem::remove(path);
}

TEST(BenchmarkCsv, MissingFileErrors)
{
    std::string err;
    const auto data = loadCsvDataset(
        "/tmp/does_not_exist_" __FILE__ ".csv", err);
    EXPECT_FALSE(data.has_value());
    EXPECT_FALSE(err.empty());
}

TEST(BenchmarkCsv, EmptyFileErrors)
{
    const auto path = writeTempCsv("bench_empty.csv", "");
    std::string err;
    const auto data = loadCsvDataset(path, err);
    EXPECT_FALSE(data.has_value());
    std::filesystem::remove(path);
}

TEST(BenchmarkCsv, SingleColumnErrors)
{
    const auto path = writeTempCsv("bench_single.csv",
                                   "y\n1.0\n2.0\n3.0\n");
    std::string err;
    const auto data = loadCsvDataset(path, err);
    EXPECT_FALSE(data.has_value());
    std::filesystem::remove(path);
}

TEST(BenchmarkCsv, ParsesHeaderAndRows)
{
    const auto path = writeTempCsv("bench_ok.csv",
                                   "x,y\n1.0,2.5\n2.0,5.1\n3.0,7.4\n");
    std::string err;
    const auto data = loadCsvDataset(path, err);
    ASSERT_TRUE(data.has_value()) << err;
    ASSERT_EQ(data->size(), 3u);
    EXPECT_FLOAT_EQ((*data)[0].variables.at("x"), 1.0f);
    EXPECT_FLOAT_EQ((*data)[0].observed, 2.5f);
    EXPECT_FLOAT_EQ((*data)[2].observed, 7.4f);
    std::filesystem::remove(path);
}

// 3D_E-0863: the header decides the columns. A row with extra cells
// takes its observed value from the header's last column, not the row's.
TEST(BenchmarkCsv, AByteOrderMarkIsNoPartOfTheFirstName_1709)
{
    const Testing::ScopedTempDir dir("csv_mark");
    const auto csv = dir.path() / "excel.csv";
    std::ofstream(csv, std::ios::binary) << "\xEF\xBB\xBF" "depth,seen\r\n1,0.5\r\n";
    std::string error;
    const auto data = loadCsvDataset(csv.string(), error);
    ASSERT_TRUE(data) << error;
    ASSERT_EQ(data->size(), 1u);
    EXPECT_EQ(data->front().variables.count("depth"), 1u);
}

TEST(BenchmarkCsv, ExtraCellsUseHeaderColumns)
{
    const auto path = writeTempCsv("bench_extra.csv",
                                   "x,y\n1.0,2.5,99.0\n");
    std::string err;
    size_t skipped = 7;
    const auto data = loadCsvDataset(path, err, &skipped);
    ASSERT_TRUE(data.has_value()) << err;
    ASSERT_EQ(data->size(), 1u);
    EXPECT_FLOAT_EQ((*data)[0].variables.at("x"), 1.0f);
    EXPECT_FLOAT_EQ((*data)[0].observed, 2.5f);
    EXPECT_EQ(skipped, 0u);
    std::filesystem::remove(path);
}

// 3D_E-0863: bad and short rows are skipped and counted, never read as 0.
TEST(BenchmarkCsv, CountsSkippedRows)
{
    const auto path = writeTempCsv("bench_skipped.csv",
                                   "x,y\n1.0,2.5\n2.0,bad\n3.0\n4.0,9.0\n");
    std::string err;
    size_t skipped = 0;
    const auto data = loadCsvDataset(path, err, &skipped);
    ASSERT_TRUE(data.has_value()) << err;
    EXPECT_EQ(data->size(), 2u);
    EXPECT_EQ(skipped, 2u);
    std::filesystem::remove(path);
}

TEST(BenchmarkCsv, SkipsNonNumericRowsButKeepsOthers)
{
    const auto path = writeTempCsv("bench_mixed.csv",
                                   "x,y\n1.0,2.5\nNaN,bad\n3.0,7.4\n");
    std::string err;
    const auto data = loadCsvDataset(path, err);
    ASSERT_TRUE(data.has_value()) << err;
    // The NaN row is tolerated (std::stof handles "NaN") but "bad"
    // is rejected, which trips our row_ok flag → row skipped.
    // Remaining rows: 2.
    EXPECT_EQ(data->size(), 2u);
    std::filesystem::remove(path);
}

// ---------------------------------------------------------------------------
// runBenchmark
// ---------------------------------------------------------------------------

TEST(BenchmarkCsv, RowsWithNanInfOrTrailingTextAreSkipped_1132)
{
    const auto path = writeTempCsv("bench_bad_cells.csv",
        "x,y\n1,2\nnan,3\n4,inf\n5,-nan\n1.5abc,6\n1e50,7\n8,\n9,10\n");
    std::string err;
    size_t skipped = 0;
    const auto data = loadCsvDataset(path, err, &skipped);
    std::filesystem::remove(path);
    ASSERT_TRUE(data.has_value()) << err;
    ASSERT_EQ(data->size(), 2u);
    EXPECT_EQ(skipped, 6u);
    EXPECT_FLOAT_EQ(data->back().observed, 10.0f);
}

TEST(BenchmarkCsv, VerySmallAndSignedNumbersAreKept_1132)
{
    const auto path = writeTempCsv("bench_small.csv", "x,y\n1e-46,+2.5\n1e-400,-3\n");
    std::string err;
    const auto data = loadCsvDataset(path, err);
    std::filesystem::remove(path);
    ASSERT_TRUE(data.has_value()) << err;
    ASSERT_EQ(data->size(), 2u);
    EXPECT_NEAR((*data)[0].variables.at("x"), 0.0f, 1e-40f);
    EXPECT_FLOAT_EQ((*data)[0].observed, 2.5f);
    EXPECT_FLOAT_EQ((*data)[1].observed, -3.0f);
}

TEST(BenchmarkAicBic, AnErrorThatIsNotANumberIsDegenerate_1132)
{
    EXPECT_TRUE(computeAicBic(std::nanf(""), 10, 2).degenerate);
    EXPECT_TRUE(computeAicBic(INFINITY, 10, 2).degenerate);
}

TEST(BenchmarkRun, AFinishedFitWithAHugeErrorIsStillRanked_1132)
{
    // Residuals near 1e20: their squares overflow a float, their RMSE does not.
    FormulaDefinition line;
    line.name = "line";
    line.inputs = {{"x", FormulaValueType::FLOAT, "", 1.0f}};
    line.output = {FormulaValueType::FLOAT, ""};
    line.coefficients = {{"a", 1.0f}};
    line.expressions[QualityTier::FULL] =
        ExprNode::binaryOp("*", ExprNode::variable("a"), ExprNode::variable("x"));
    FormulaLibrary library;
    library.registerFormula(std::move(line));

    std::vector<DataPoint> data;
    for (int i = 1; i <= 6; ++i)
        data.push_back({{{"x", static_cast<float>(i)}}, i % 2 == 0 ? 1e20f : -1e20f});
    const auto entries = runBenchmark(library, data);
    ASSERT_EQ(entries.size(), 1u);
    EXPECT_TRUE(entries[0].aic_defined) << entries[0].status;
    EXPECT_GT(entries[0].rmse, 1e19f);
}

TEST(BenchmarkRun, AFormulaWithNoFiniteValueIsSkippedWithTheReason_1132)
{
    // a * 1e38 * x overflows a float at x = 1e6, so no fit can start.
    FormulaDefinition overflowing;
    overflowing.name = "overflowing";
    overflowing.inputs = {{"x", FormulaValueType::FLOAT, "", 1.0f}};
    overflowing.output = {FormulaValueType::FLOAT, ""};
    overflowing.coefficients = {{"a", 1.0f}};
    overflowing.expressions[QualityTier::FULL] = ExprNode::binaryOp("*",
        ExprNode::binaryOp("*", ExprNode::variable("a"), ExprNode::literal(1e38f)),
        ExprNode::variable("x"));
    FormulaLibrary library;
    library.registerFormula(std::move(overflowing));

    std::vector<DataPoint> data;
    for (int i = 1; i <= 6; ++i)
        data.push_back({{{"x", 1e6f * static_cast<float>(i)}}, static_cast<float>(i)});
    const auto entries = runBenchmark(library, data);
    ASSERT_EQ(entries.size(), 1u);
    EXPECT_FALSE(entries[0].perfect_fit);
    EXPECT_NE(entries[0].status.find("non-finite"), std::string::npos) << entries[0].status;
}

TEST(BenchmarkRun, EmptyLibraryProducesEmptyResult)
{
    FormulaLibrary empty_library;
    const auto data = std::vector<DataPoint>{};
    const auto out = runBenchmark(empty_library, data);
    EXPECT_TRUE(out.empty());
}

TEST(BenchmarkRun, FittableEntriesRankedBeforeSkipped)
{
    // Use the real library — we just need ordering behaviour to hold.
    FormulaLibrary lib;
    lib.registerBuiltinTemplates();

    // Construct a dataset on variable 'x' mimicking y = sin(x).
    std::vector<DataPoint> data;
    for (int i = 1; i <= 10; ++i)
    {
        DataPoint dp;
        const float x = 0.1f * static_cast<float>(i);
        dp.variables["x"] = x;
        dp.observed = std::sin(x);
        data.push_back(std::move(dp));
    }

    const auto out = runBenchmark(lib, data);
    ASSERT_FALSE(out.empty());

    // Walk the sorted list: once we see a skipped entry, no
    // fittable entry should appear after it.
    // Slice 18 Ts1: pin `fit` strictly on the bench's own
    // "converged" status — the prior `rmse > 0 || r_squared > 0`
    // disjunction classified a perfect-fit formula (rmse=0,
    // r²=1.0) as not-fit if its status was non-"converged",
    // hiding an ordering bug.
    bool seen_skipped = false;
    for (const auto& e : out)
    {
        const bool fit = e.status == "converged";
        if (!fit) seen_skipped = true;
        else if (seen_skipped)
            FAIL() << "Fittable entry '" << e.formula_name
                   << "' appeared after a skipped entry — "
                      "sort order is broken.";
    }
}

// 3D_E-1705 — a fit that could not start has no error to score; it was
// reported as a perfect fit.
TEST(BenchmarkRun, TooFewPointsToFitIsSkippedWithTheReason)
{
    FormulaLibrary lib;
    lib.registerBuiltinTemplates();
    const FormulaDefinition* formula = lib.findByName("gerstner_wave");
    ASSERT_NE(formula, nullptr);
    ASSERT_GT(formula->coefficients.size(), 2u);
    DataPoint dp;
    for (const auto& input : formula->inputs)
        dp.variables[input.name] = input.defaultValue;

    const auto out = runBenchmark(lib, {dp, dp});
    const auto entry = std::find_if(out.begin(), out.end(), [](const BenchmarkEntry& e)
                                    { return e.formula_name == "gerstner_wave"; });
    ASSERT_NE(entry, out.end());
    EXPECT_FALSE(entry->perfect_fit);
    EXPECT_NE(entry->status.find("Insufficient data"), std::string::npos) << entry->status;
}

TEST(BenchmarkRun, DeltaAicZeroForWinner)
{
    // Same sin(x) dataset as above — the top-ranked (fittable)
    // entry should report delta_aic = 0 by definition.
    FormulaLibrary lib;
    lib.registerBuiltinTemplates();
    std::vector<DataPoint> data;
    for (int i = 1; i <= 20; ++i)
    {
        DataPoint dp;
        const float x = 0.2f * static_cast<float>(i);
        dp.variables["x"] = x;
        dp.observed = std::sin(x);
        data.push_back(std::move(dp));
    }

    const auto out = runBenchmark(lib, data);
    // Find the first fittable entry; its delta_aic should be 0.
    // Distinct from the sibling test `FittableEntriesRankedBeforeSkipped`
    // — there we walk the sorted list to verify ordering, where
    // strict "converged" semantics matter for the inversion check.
    // Here we only need ONE entry with usable metrics so we can pin
    // delta_aic = 0 for the winner; that is a wider notion of
    // "fittable" than convergence (an entry can rank with rmse > 0
    // even if its solver status is non_converged). The wider
    // disjunction here is intentional.
    for (const auto& e : out)
    {
        const bool fit = e.rmse > 0.0f || e.r_squared > 0.0f
                      || e.status == "converged";
        if (fit)
        {
            EXPECT_NEAR(e.delta_aic, 0.0f, 1e-3f);
            return;
        }
    }
    // If every formula got skipped, the test data was wrong.
    FAIL() << "No fittable entries — test dataset insufficient.";
}

// ---------------------------------------------------------------------------
// renderBenchmarkMarkdown
// ---------------------------------------------------------------------------

// 3D_E-0874 lane-12 benchmark.cpp:293. A perfect fit (SSE 0) has no
// finite AIC, but no fit can beat it, so it ranks first. A fit with too
// few points has no AIC either, and ranks after every scored fit, its
// AIC columns shown as "—" instead of a made-up 0.
TEST(BenchmarkRank, PerfectFitFirstTooFewPointsAfterScoredFits)
{
    auto fit = [](const char* name, float aic, float r2)
    {
        BenchmarkEntry e;
        e.formula_name = name;
        e.aic = aic;
        e.bic = aic;
        e.r_squared = r2;
        e.rmse = 0.1f;
        e.converged = true;
        e.status = "converged";
        return e;
    };
    std::vector<BenchmarkEntry> v;
    v.push_back(fit("worse", 10.0f, 0.8f));
    BenchmarkEntry perfect = fit("perfect", 0.0f, 1.0f);
    perfect.rmse = 0.0f;
    perfect.aic_defined = false;
    perfect.perfect_fit = true;
    v.push_back(perfect);
    BenchmarkEntry tooFew = fit("too_few", 0.0f, 0.9f);
    tooFew.aic_defined = false;
    v.push_back(tooFew);
    v.push_back(fit("better", -50.0f, 0.95f));
    BenchmarkEntry skipped;
    skipped.formula_name = "skipped";
    skipped.status = "no FULL-tier expression";
    v.push_back(skipped);

    rankBenchmarkEntries(v);

    ASSERT_EQ(v.size(), 5u);
    EXPECT_EQ(v[0].formula_name, "perfect");
    EXPECT_EQ(v[1].formula_name, "better");
    EXPECT_EQ(v[2].formula_name, "worse");
    EXPECT_EQ(v[3].formula_name, "too_few");
    EXPECT_EQ(v[4].formula_name, "skipped");
    EXPECT_NEAR(v[1].delta_aic, 0.0f, 1e-4f);
    EXPECT_NEAR(v[2].delta_aic, 60.0f, 1e-3f);

    const std::string md = renderBenchmarkMarkdown(v);
    EXPECT_NE(md.find("`too_few` | 0.9000 | 0.1000 | — | — | — |"), std::string::npos) << md;
}

TEST(BenchmarkRender, IncludesHeaderAndSummary)
{
    const auto out = renderBenchmarkMarkdown({});
    EXPECT_NE(out.find("# Formula Workbench self-benchmark"),
              std::string::npos);
    EXPECT_NE(out.find("**Fitted:** 0"), std::string::npos);
    EXPECT_NE(out.find("**Skipped:** 0"), std::string::npos);
}

TEST(BenchmarkRender, GroupsFittedSeparatelyFromSkipped)
{
    BenchmarkEntry fit;
    fit.formula_name = "good_fit";
    fit.r_squared = 0.99f;
    fit.rmse = 0.01f;
    fit.aic = -100.0f;
    fit.bic = -95.0f;
    fit.iterations = 12;
    fit.converged = true;
    fit.status = "converged";
    fit.delta_aic = 0.0f;
    fit.param_count = 2;

    BenchmarkEntry skip;
    skip.formula_name = "needs_var_t";
    skip.status = "dataset lacks required input variables";

    const auto md = renderBenchmarkMarkdown({fit, skip});
    EXPECT_NE(md.find("## Leaderboard"), std::string::npos);
    EXPECT_NE(md.find("## Skipped formulas"), std::string::npos);
    EXPECT_NE(md.find("`good_fit`"), std::string::npos);
    EXPECT_NE(md.find("`needs_var_t`"), std::string::npos);
    EXPECT_NE(md.find("dataset lacks required input variables"),
              std::string::npos);
}

// ---------------------------------------------------------------------------
// 3D_E-0009 — runExportGlslCli (headless GLSL export)
// ---------------------------------------------------------------------------

namespace
{

// Build an argv from a vector of strings (CLI verbs take int/char**).
std::optional<int> runExport(std::vector<std::string> args)
{
    std::vector<char*> argv;
    for (auto& s : args) argv.push_back(s.data());
    return runExportGlslCli(static_cast<int>(argv.size()), argv.data());
}

std::string slurp(const std::filesystem::path& p)
{
    std::ifstream in(p);
    std::ostringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

/// How many functions called @p name the GLSL text defines: lines of the shape
/// "<type> <name>(", which no call or comment has.
int countGlslDefinitions(const std::string& glsl, const std::string& name)
{
    int count = 0;
    std::istringstream lines(glsl);
    for (std::string line; std::getline(lines, line);)
    {
        const std::size_t space = line.find(' ');
        if (space != std::string::npos && space > 0 && line.compare(0, 2, "//") != 0
            && line.compare(space + 1, name.size() + 1, name + "(") == 0)
        {
            ++count;
        }
    }
    return count;
}

} // namespace

TEST(ExportGlsl, RequiresOutDir)
{
    // --export-glsl without --out is a usage error, not a GUI fallthrough.
    std::vector<std::string> args = {"formula_workbench", "--export-glsl"};
    const auto rc = runExport(args);
    ASSERT_TRUE(rc.has_value());
    EXPECT_NE(*rc, 0);
}

TEST(ExportGlsl, WritesPerFormulaAndCombinedDeterministically)
{
    namespace fs = std::filesystem;
    const auto outDir = fs::temp_directory_path()
                      / ("vestige_export_" + Testing::vestigeTestStamp());

    const auto rc = runExport(
        {"formula_workbench", "--export-glsl", "--out", outDir.string()});
    ASSERT_TRUE(rc.has_value());
    EXPECT_EQ(*rc, 0);

    // Built-in library count = number of .glsl files (excluding the combined).
    FormulaLibrary library;
    library.registerBuiltinTemplates();
    const size_t n = library.count();

    size_t glslFiles = 0;
    for (const auto& e : fs::directory_iterator(outDir))
        if (e.path().extension() == ".glsl") ++glslFiles;
    EXPECT_EQ(glslFiles, n + 1);   // per-formula + combined formulas.glsl

    const std::string combined = slurp(outDir / "formulas.glsl");
    // Every function appears exactly once in the combined include.
    for (const FormulaDefinition* formula : library.getAll())
    {
        const std::string name = CodegenGlsl::toGlslFunctionName(formula->name);
        EXPECT_EQ(countGlslDefinitions(combined, name), 1) << name;
    }
    EXPECT_EQ(countGlslDefinitions(combined, "cosineHemispherePdf"), 1);
    // Provenance banner present (tool version + library hash).
    EXPECT_NE(combined.find("Vestige Formula Workbench v"), std::string::npos);
    EXPECT_NE(combined.find("library hash:"), std::string::npos);
    // Safe-math prelude emitted once.
    EXPECT_EQ(countGlslDefinitions(combined, "safeDiv"), 1);

    // Determinism: a second run is byte-identical.
    const std::string firstRun = combined;
    const auto rc2 = runExport(
        {"formula_workbench", "--export-glsl", "--out", outDir.string()});
    ASSERT_TRUE(rc2.has_value());
    EXPECT_EQ(*rc2, 0);
    EXPECT_EQ(slurp(outDir / "formulas.glsl"), firstRun);

    fs::remove_all(outDir);
}

TEST(ExportGlsl, AFormulaThatCannotBeGlslIsAnErrorAndWritesNothing_1280)
{
    const Testing::ScopedTempDir dir("export_refused");
    const auto library = dir.path() / "library.json";
    const auto out = dir.path() / "out";
    const std::string good = R"({ "name": "foo_bar", "category": "color",
        "inputs": [ { "name": "c", "type": "float" } ],
        "output": { "type": "float" }, "expression": { "var": "c" } })";
    // "fooBar" makes the same function name; "ghost" is neither input nor coefficient.
    for (const char* bad : {
             R"({ "name": "fooBar", "category": "color",
                  "inputs": [ { "name": "c", "type": "float" } ],
                  "output": { "type": "float" }, "expression": { "var": "c" } })",
             R"({ "name": "undeclared", "category": "color",
                  "inputs": [ { "name": "c", "type": "float" } ],
                  "output": { "type": "float" }, "expression": { "var": "ghost" } })"})
    {
        std::ofstream(library) << "[" << good << "," << bad << "]";
        std::optional<int> rc;
        EXPECT_NO_THROW(rc = runExport({"formula_workbench", "--export-glsl", library.string(),
                                        "--out", out.string()})) << bad;
        EXPECT_EQ(rc, 1) << bad;
        EXPECT_FALSE(std::filesystem::exists(out)) << bad;
    }
}

TEST(ExportGlsl, SaysHowManyFormulasTheLibraryRefused_1280)
{
    const Testing::ScopedTempDir dir("export_skipped");
    const auto library = dir.path() / "library.json";
    const std::string good = R"({ "name": "good", "category": "color",
        "inputs": [ { "name": "c", "type": "float" } ],
        "output": { "type": "float" }, "expression": { "var": "c" } })";
    // A coefficient named like an input is refused.
    const std::string refused = R"({ "name": "refused", "category": "color",
        "inputs": [ { "name": "c", "type": "float" } ], "coefficients": { "c": 1.0 },
        "output": { "type": "float" }, "expression": { "var": "c" } })";
    const auto exportOf = [&](const std::string& text)
    {
        std::ofstream(library) << text;
        ::testing::internal::CaptureStderr();
        const auto rc = runExport({"formula_workbench", "--export-glsl", library.string(),
                                   "--out", (dir.path() / "out").string()});
        return std::make_pair(rc, ::testing::internal::GetCapturedStderr());
    };

    const auto some = exportOf("[" + good + "," + refused + "]");
    EXPECT_EQ(some.first, 0);
    EXPECT_NE(some.second.find("warning: 1 of 2 formulas"), std::string::npos) << some.second;

    const auto none = exportOf("[" + refused + "]");
    EXPECT_EQ(none.first, 1);
    EXPECT_NE(none.second.find("error: 1 of 1 formulas"), std::string::npos) << none.second;

    const auto malformed = exportOf("[" + good);
    EXPECT_EQ(malformed.first, 1);
}

TEST(ExportGlsl, RejectsHostileFormulaNameAndWritesNothingOutside)
{
    namespace fs = std::filesystem;
    const auto stamp = Testing::vestigeTestStamp();
    const auto libPath = fs::temp_directory_path()
                       / ("hostile_lib_" + stamp + ".json");
    const auto outDir = fs::temp_directory_path()
                      / ("vestige_export_hostile_" + stamp);

    // A path-traversal / injection name must be rejected at load. Use a name
    // that would escape --out (../) — validation strips it before any file
    // write, so loadFromFile reports zero formulas and the verb exits non-zero.
    std::ofstream(libPath) << R"([
        { "name": "../escape", "category": "color",
          "inputs": [ { "name": "c", "type": "float" } ],
          "output": { "type": "float" },
          "expression": { "var": "c" } }
    ])";

    const auto rc = runExport({"formula_workbench", "--export-glsl",
                               libPath.string(), "--out", outDir.string()});
    ASSERT_TRUE(rc.has_value());
    EXPECT_NE(*rc, 0);   // nothing loaded → error exit

    // The traversal target must not have been created.
    EXPECT_FALSE(fs::exists(fs::temp_directory_path() / "escape.glsl"));

    fs::remove(libPath);
    std::error_code ec;
    fs::remove_all(outDir, ec);
}

// ---------------------------------------------------------------------------
// 3D_E-0011 — --self-benchmark over a directory
// ---------------------------------------------------------------------------

TEST(SelfBenchmarkBatch, DirectoryYieldsOneSectionPerDataset)
{
    namespace fs = std::filesystem;
    const auto dir = fs::temp_directory_path()
                   / ("vestige_bench_batch_" + Testing::vestigeTestStamp());
    fs::create_directories(dir);
    std::ofstream(dir / "alpha.csv") << "x,y\n0,0\n1,1\n2,2\n3,3\n";
    std::ofstream(dir / "beta.csv")  << "x,y\n0,0\n1,2\n2,4\n3,6\n";

    const auto outMd = dir / "report.md";
    std::vector<std::string> args = {
        "formula_workbench", "--self-benchmark", dir.string(),
        "--output", outMd.string()};
    std::vector<char*> argv;
    for (auto& s : args) argv.push_back(s.data());
    const auto rc = runBenchmarkCli(static_cast<int>(argv.size()), argv.data());
    ASSERT_TRUE(rc.has_value());
    EXPECT_EQ(*rc, 0);

    std::ifstream in(outMd);
    std::ostringstream ss; ss << in.rdbuf();
    const std::string md = ss.str();
    EXPECT_NE(md.find("# Formula Workbench self-benchmark — batch"),
              std::string::npos);
    EXPECT_NE(md.find("## alpha.csv"), std::string::npos);
    EXPECT_NE(md.find("## beta.csv"), std::string::npos);
    // alpha sorts before beta in the combined doc.
    EXPECT_LT(md.find("## alpha.csv"), md.find("## beta.csv"));

    fs::remove_all(dir);
}

// ---------------------------------------------------------------------------
// 3D_E-0874: a flag given last, with no value, is an error and not the GUI
// ---------------------------------------------------------------------------

namespace
{

std::optional<int> runCli(std::optional<int> (*cli)(int, char**),
                          std::vector<std::string> args)
{
    std::vector<char*> argv;
    for (auto& s : args) argv.push_back(s.data());
    return cli(static_cast<int>(argv.size()), argv.data());
}

}  // namespace

TEST(WorkbenchCliArgs, FlagWithoutItsValueIsAUsageError)
{
    // std::nullopt means "no CLI verb asked for, open the GUI".
    const auto bench = runCli(runBenchmarkCli,
                              {"formula_workbench", "--self-benchmark"});
    ASSERT_TRUE(bench.has_value());
    EXPECT_EQ(*bench, 2);

    const auto output = runCli(runBenchmarkCli,
                               {"formula_workbench", "--output"});
    ASSERT_TRUE(output.has_value());
    EXPECT_EQ(*output, 2);

    const auto sr = runCli(runSymbolicRegressionCli,
                           {"formula_workbench", "--symbolic-regression"});
    ASSERT_TRUE(sr.has_value());
    EXPECT_EQ(*sr, 2);

    const auto suggest = runCli(runSuggestFormulasCli,
                                {"formula_workbench", "--suggest-formulas"});
    ASSERT_TRUE(suggest.has_value());
    EXPECT_EQ(*suggest, 2);
}

TEST(ReferenceCasesCli, ExitsNonZeroWhenACaseFails_1299)
{
    EXPECT_FALSE(runCli(runReferenceCasesCli, {"formula_workbench"}).has_value());
    EXPECT_EQ(runCli(runReferenceCasesCli, {"formula_workbench", "--run-reference-cases"}), 2);
    EXPECT_EQ(runCli(runReferenceCasesCli,
                     {"formula_workbench", "--run-reference-cases", "x", "--libary", "y"}), 2);

    const Testing::ScopedTempDir dir("reference_cases_cli");
    const std::string cases = dir.path().string();
    EXPECT_EQ(runCli(runReferenceCasesCli,
                     {"formula_workbench", "--run-reference-cases", cases}), 1) << "an empty folder checks nothing";

    const auto writeCase = [&](const char* name, const char* expected)
    {
        std::ofstream(dir.path() / name)
            << R"({"formula_name": "ease_in_sine", "evaluation_points": [{"inputs": {"t": 0.0}, "expected_output": )"
            << expected << "}]}";
    };
    writeCase("a_good.json", "0.0");
    EXPECT_EQ(runCli(runReferenceCasesCli,
                     {"formula_workbench", "--run-reference-cases", cases}), 0);
    writeCase("b_drifted.json", "0.5");
    EXPECT_EQ(runCli(runReferenceCasesCli,
                     {"formula_workbench", "--run-reference-cases", cases}), 1);
}

TEST(WorkbenchCliArgs, SelfBenchmarkRefusesAnArgumentItDoesNotKnow_1300)
{
    EXPECT_EQ(runCli(runBenchmarkCli, {"formula_workbench", "--self-benchmark", "no_such.csv",
                                       "--ouput", "r.md"}), 2);
    // The other commands read their own arguments.
    EXPECT_FALSE(runCli(runBenchmarkCli, {"formula_workbench", "--dump-library"}).has_value());
}

TEST(WorkbenchCliArgs, HelpNamesEveryCommand_1300)
{
    const std::string help = workbenchUsage();
    for (const char* flag : {"--self-benchmark", "--output", "--no-history", "--run-reference-cases",
                             "--library", "--export-glsl", "--out", "--tier", "--prefix",
                             "--dump-library", "--symbolic-regression", "--suggest-formulas", "--help"})
        EXPECT_NE(help.find(flag), std::string::npos) << flag;
}

TEST(SelfBenchmark, AReportThatCannotBeWrittenIsAnError_1300)
{
    if (!std::filesystem::exists("/dev/full"))
        GTEST_SKIP() << "no /dev/full, the file that is always full";
    const auto path = writeTempCsv("bench_full_disk.csv", "zz_no_formula_reads_this,y\n1,2\n2,4\n3,6\n");
    const auto rc = runCli(runBenchmarkCli, {"formula_workbench", "--self-benchmark", path,
                                             "--output", "/dev/full"});
    std::filesystem::remove(path);
    EXPECT_EQ(rc, 1);
}

TEST(DatasetCsv, ReadsBackUnchanged_1300)
{
    const std::vector<DataPoint> data = {
        {{{"flow, mean", 0.1234567891f}, {"a \"b\"", 1.0f / 3.0f}}, 16777215.0f},
        {{{"flow, mean", 1.17549435e-38f}, {"a \"b\"", 3.4028234e38f}}, -7.654321e-5f}};
    const auto path = writeTempCsv("dataset_round_trip.csv", datasetToCsv(data));
    std::string err;
    const auto back = loadCsvDataset(path, err);
    std::filesystem::remove(path);
    ASSERT_TRUE(back.has_value()) << err;
    ASSERT_EQ(back->size(), data.size());
    for (size_t i = 0; i < data.size(); ++i)
    {
        EXPECT_EQ((*back)[i].variables, data[i].variables);
        EXPECT_EQ((*back)[i].observed, data[i].observed);
    }
}

TEST(DumpLibrary, HoldsTheFormulasOfTheFilesGiven_1706)
{
    const Testing::ScopedTempDir dir("dump_library");
    FormulaLibrary fitted;
    fitted.registerBuiltinTemplates();
    FormulaDefinition decay = fitted.findByName("beer_lambert")->clone();
    decay.coefficients["alpha"] = 0.625f;
    fitted.clear();
    fitted.registerFormula(std::move(decay));
    const std::string exported = (dir.path() / "fit.json").string();
    ASSERT_TRUE(fitted.saveToFile(exported));

    ::testing::internal::CaptureStdout();
    const auto rc = runCli(runDumpLibraryCli, {"formula_workbench", "--dump-library", exported});
    const std::string text = ::testing::internal::GetCapturedStdout();
    EXPECT_EQ(rc, 0);
    FormulaLibrary builtins;
    builtins.registerBuiltinTemplates();
    FormulaLibrary dumped;
    dumped.loadFromJson(nlohmann::json::parse(text));
    EXPECT_EQ(dumped.count(), builtins.count());
    ASSERT_NE(dumped.findByName("beer_lambert"), nullptr);
    EXPECT_EQ(dumped.findByName("beer_lambert")->coefficients.at("alpha"), 0.625f);

    // No JSON is printed when a file cannot be used in full: a project would pin it.
    const std::string refused = (dir.path() / "refused.json").string();
    nlohmann::json partlyBad = nlohmann::json::parse(dumpLibraryJsonString(fitted));
    partlyBad["formulas"].push_back(nlohmann::json::object());
    std::ofstream(refused) << partlyBad;
    ::testing::internal::CaptureStdout();
    EXPECT_EQ(runCli(runDumpLibraryCli, {"formula_workbench", "--dump-library", refused}), 1);
    EXPECT_EQ(runCli(runDumpLibraryCli, {"formula_workbench", "--dump-library", "no_such.json"}), 1);
    EXPECT_EQ(runCli(runDumpLibraryCli, {"formula_workbench", "--dump-library", "--fit"}), 2);
    // The library's own warnings go to stdout.
    EXPECT_EQ(::testing::internal::GetCapturedStdout().find("beer_lambert"), std::string::npos);
}

TEST(SelfBenchmark, FitsTheFormulasOfTheLibraryGiven_1706)
{
    const Testing::ScopedTempDir dir("benchmark_library");
    FormulaLibrary own;
    own.registerBuiltinTemplates();
    FormulaDefinition decay = own.findByName("beer_lambert")->clone();
    decay.name = "my_decay";
    own.clear();
    own.registerFormula(std::move(decay));
    const std::string library = (dir.path() / "own.json").string();
    ASSERT_TRUE(own.saveToFile(library));
    const auto csv = dir.path() / "decay.csv";
    std::ofstream(csv) << "I0,depth,seen\n1,0,1\n1,1,0.5\n1,2,0.25\n1,3,0.125\n";
    const auto report = dir.path() / "report.md";
    EXPECT_EQ(runCli(runBenchmarkCli, {"formula_workbench", "--self-benchmark", csv.string(), "--no-history",
                                       "--output", report.string(), "--library", library}), 0);
    std::ifstream in(report);
    std::ostringstream text;
    text << in.rdbuf();
    EXPECT_NE(text.str().find("my_decay"), std::string::npos) << text.str();
    EXPECT_EQ(text.str().find("gerstner_wave"), std::string::npos) << "the built-in library was fitted";
}

TEST(WorkbenchCliArgs, TheWindowTakesALibraryAndNothingElse_1706)
{
    const auto read = [](std::vector<std::string> args)
    {
        std::vector<char*> argv;
        for (auto& s : args)
            argv.push_back(s.data());
        std::string library;
        const auto rc = readWindowArguments(static_cast<int>(argv.size()), argv.data(), library);
        return std::make_pair(rc, library);
    };
    EXPECT_EQ(read({"formula_workbench"}), std::make_pair(std::optional<int>(), std::string()));
    EXPECT_EQ(read({"formula_workbench", "--library", "own.json"}),
              std::make_pair(std::optional<int>(), std::string("own.json")));
    EXPECT_EQ(read({"formula_workbench", "--library"}).first, 2);
    EXPECT_EQ(read({"formula_workbench", "--libary", "own.json"}).first, 2);
}

TEST(WorkbenchCliArgs, NoVerbStillOpensTheGui)
{
    EXPECT_FALSE(runCli(runBenchmarkCli, {"formula_workbench"}).has_value());
    EXPECT_FALSE(runCli(runSymbolicRegressionCli, {"formula_workbench"}).has_value());
    EXPECT_FALSE(runCli(runSuggestFormulasCli, {"formula_workbench"}).has_value());
}

// ---------------------------------------------------------------------------
// 3D_E-0874 — pysr_driver.py returns 2 when `pysr` cannot be imported, and
// argparse exits 2 when it refuses the arguments. The panel said only "PySR
// not installed", which sends a user with PySR installed to reinstall it.
// ---------------------------------------------------------------------------

TEST(PysrFailureMessage, ExitTwoNamesBothCauses_0874)
{
    CapturedDriverOutput result;
    result.exit_code = 2;
    const std::string message = pysrFailureMessage(result);
    EXPECT_NE(message.find("pip install pysr"), std::string::npos) << message;
    EXPECT_NE(message.find("arguments"), std::string::npos) << message;
    EXPECT_NE(message.find("code 2"), std::string::npos) << message;
}

TEST(PysrFailureMessage, OtherOutcomes_0874)
{
    CapturedDriverOutput result;
    result.exit_code = 0;
    EXPECT_TRUE(pysrFailureMessage(result).empty());
    result.exit_code = 1;
    EXPECT_NE(pysrFailureMessage(result).find("code 1"), std::string::npos);
    EXPECT_EQ(pysrFailureMessage(result).find("pysr"), std::string::npos);
    result.error = "cancelled by user";
    EXPECT_EQ(pysrFailureMessage(result), "Driver: cancelled by user");
}

// ---------------------------------------------------------------------------
// The Suggestions panel's text for a failed llm_rank.py run. The driver exits
// 2 for a missing key or SDK and 1 for a dataset it refuses (fewer than three
// rows) or a failed request; the panel must not blame the key for the latter.
// ---------------------------------------------------------------------------

TEST(LlmRankFailureMessage, ExitOneDoesNotBlameTheApiKey)
{
    CapturedDriverOutput result;
    result.exit_code = 1;
    const std::string message = llmRankFailureMessage(result);
    EXPECT_EQ(message.find("ANTHROPIC_API_KEY"), std::string::npos) << message;
    EXPECT_NE(message.find("3 data points"), std::string::npos) << message;
    EXPECT_NE(message.find("code 1"), std::string::npos) << message;
}

TEST(LlmRankFailureMessage, ExitTwoNamesTheKeyAndTheSdk)
{
    CapturedDriverOutput result;
    result.exit_code = 2;
    const std::string message = llmRankFailureMessage(result);
    EXPECT_NE(message.find("ANTHROPIC_API_KEY"), std::string::npos) << message;
    EXPECT_NE(message.find("anthropic"), std::string::npos) << message;
}

TEST(LlmRankFailureMessage, OtherExitCodesGiveTheCodeOnly)
{
    CapturedDriverOutput result;
    result.exit_code = 7;
    const std::string message = llmRankFailureMessage(result);
    EXPECT_NE(message.find("code 7"), std::string::npos) << message;
    EXPECT_EQ(message.find("ANTHROPIC_API_KEY"), std::string::npos) << message;
}

TEST(LlmRankFailureMessage, ASignalOrCancelIsNotCalledASpawnFailure)
{
    CapturedDriverOutput result;
    result.exit_code = -1;
    result.error = "cancelled by user";
    const std::string message = llmRankFailureMessage(result);
    EXPECT_EQ(message.find("spawn failed"), std::string::npos) << message;
    EXPECT_NE(message.find("cancelled by user"), std::string::npos) << message;
}

TEST(LlmRankFailureMessage, SuccessIsEmpty)
{
    CapturedDriverOutput result;
    result.exit_code = 0;
    EXPECT_TRUE(llmRankFailureMessage(result).empty());
}

// ---------------------------------------------------------------------------
// C-336: temp files the workbench hands to its Python drivers
// ---------------------------------------------------------------------------

TEST(WorkbenchTempFile, IsPrivateExclusiveAndHoldsTheContents)
{
    const std::string a = writePrivateTempFile("workbench_test", ".csv", "x,observed\n1,2\n");
    const std::string b = writePrivateTempFile("workbench_test", ".csv", "other");
    ASSERT_FALSE(a.empty());
    ASSERT_FALSE(b.empty());
    EXPECT_NE(a, b);
    std::ifstream in(a);
    std::string text((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    EXPECT_EQ(text, "x,observed\n1,2\n");
    const auto perms = std::filesystem::status(a).permissions();
    namespace fs = std::filesystem;
    EXPECT_EQ(perms & (fs::perms::group_all | fs::perms::others_all), fs::perms::none);
    EXPECT_EQ(a.substr(a.size() - 4), ".csv");
    std::error_code ec;
    std::filesystem::remove(a, ec);
    std::filesystem::remove(b, ec);
}

// C-359: drivers are found beside the executable or in the source tree,
// never in whatever folder the program was started from.
TEST(WorkbenchDriverLookup, IgnoresScriptsInTheCurrentFolder)
{
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path()
                       / ("vestige_driver_lookup_" + Vestige::Testing::vestigeTestStamp());
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir / "scripts");
    std::ofstream(dir / "scripts" / "planted_driver.py") << "print('planted')\n";
    fs::create_directories(dir / "tools" / "formula_workbench" / "scripts");
    std::ofstream(dir / "tools" / "formula_workbench" / "scripts" / "planted_driver.py") << "x";
    const fs::path before = fs::current_path();
    fs::current_path(dir);
    const std::string planted = findDriverScriptPath("planted_driver.py");
    const std::string real = findDriverScriptPath("llm_rank.py");
    fs::current_path(before);
    fs::remove_all(dir, ec);

    EXPECT_TRUE(planted.empty()) << "found a script in the current folder: " << planted;
    EXPECT_FALSE(real.empty()) << "the shipped driver was not found from another folder";
}
