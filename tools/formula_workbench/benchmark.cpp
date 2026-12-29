// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

#include "benchmark.h"

#include "fit_diagnostics.h"
#include "fit_history.h"
#include "parse_number.h"
#include "reference_harness.h"
#include "workbench.h"
#include "formula/codegen_glsl.h"
#include "formula/formula.h"
#include "utils/json_size_cap.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <limits>
#include <locale>
#include <set>
#include <sstream>
#include <fcntl.h>
#include <sys/prctl.h>
#include <sys/wait.h>
#include <unistd.h>

namespace Vestige
{

// ---------------------------------------------------------------------------
// Information criteria
// ---------------------------------------------------------------------------

InformationCriteria computeAicBic(float rmse, int nPoints, int paramCount)
{
    InformationCriteria ic;
    // n must exceed k+1 (otherwise adjusted R² is also undefined),
    // and SSE must be strictly positive so ln(SSE/n) is finite.
    if (nPoints <= paramCount + 1)
    {
        ic.degenerate = true;
        return ic;
    }
    const double sse = static_cast<double>(rmse) * rmse * nPoints;
    if (!(sse > 0.0 && std::isfinite(sse)))
    {
        ic.degenerate = true;
        return ic;
    }
    ic.aic = static_cast<float>(
        nPoints * std::log(sse / nPoints) + 2.0 * paramCount);
    ic.bic = static_cast<float>(
        nPoints * std::log(sse / nPoints)
        + paramCount * std::log(static_cast<double>(nPoints)));
    return ic;
}

// ---------------------------------------------------------------------------
// CSV loader, shared by benchmark mode and Workbench::importCsv
// ---------------------------------------------------------------------------

namespace
{

std::vector<std::string> splitCsvLine(const std::string& line)
{
    std::vector<std::string> out;
    std::string cell;
    bool inQuotes = false;
    for (size_t i = 0; i < line.size(); ++i)
    {
        char c = line[i];
        if (inQuotes)
        {
            if (c == '"')
            {
                if (i + 1 < line.size() && line[i + 1] == '"')
                {
                    cell.push_back('"');
                    ++i;
                }
                else
                {
                    inQuotes = false;
                }
            }
            else
            {
                cell.push_back(c);
            }
        }
        else
        {
            if (c == '"' && cell.empty())
                inQuotes = true;
            else if (c == ',')
            {
                out.push_back(std::move(cell));
                cell.clear();
            }
            else
                cell.push_back(c);
        }
    }
    out.push_back(std::move(cell));
    return out;
}

void trim(std::string& s)
{
    auto firstNonWs = s.find_first_not_of(" \t\r\n");
    if (firstNonWs == std::string::npos) { s.clear(); return; }
    s.erase(0, firstNonWs);
    auto lastNonWs = s.find_last_not_of(" \t\r\n");
    if (lastNonWs != std::string::npos)
        s.erase(lastNonWs + 1);
}

} // namespace

std::optional<std::vector<DataPoint>>
loadCsvDataset(const std::string& path, std::string& errorOut, size_t* skippedRows)
{
    if (skippedRows)
    {
        *skippedRows = 0;
    }
    // Each row becomes a hash map, so memory is many times the file size:
    // bound the file, the row count and the line length.
    constexpr std::uintmax_t MAX_CSV_BYTES = 32ULL * 1024ULL * 1024ULL;
    constexpr size_t MAX_CSV_ROWS = 100000;
    constexpr size_t MAX_CSV_LINE_BYTES = 64 * 1024;

    std::error_code sizeError;
    const std::uintmax_t fileBytes = std::filesystem::file_size(path, sizeError);
    if (!sizeError && fileBytes > MAX_CSV_BYTES)
    {
        errorOut = "CSV file is larger than " + std::to_string(MAX_CSV_BYTES / (1024 * 1024))
                   + " MB.";
        return std::nullopt;
    }

    std::ifstream file(path);
    if (!file.is_open())
    {
        errorOut = "Cannot open CSV file: " + path;
        return std::nullopt;
    }

    std::string headerLine;
    if (!std::getline(file, headerLine))
    {
        errorOut = "CSV file is empty.";
        return std::nullopt;
    }
    // A spreadsheet may write a UTF-8 byte-order mark first; it is no part of
    // the first column's name.
    static constexpr char UTF8_MARK[] = "\xEF\xBB\xBF";
    if (headerLine.rfind(UTF8_MARK, 0) == 0)
        headerLine.erase(0, sizeof(UTF8_MARK) - 1);

    std::vector<std::string> headers = splitCsvLine(headerLine);
    for (auto& h : headers) trim(h);

    if (headers.size() < 2)
    {
        errorOut = "CSV must have at least 2 columns "
                   "(at least one variable + observed).";
        return std::nullopt;
    }

    std::vector<DataPoint> out;
    std::string line;
    while (std::getline(file, line))
    {
        if (line.empty()) continue;

        if (line.size() > MAX_CSV_LINE_BYTES)
        {
            if (skippedRows)
            {
                ++*skippedRows;
            }
            continue;
        }
        if (out.size() >= MAX_CSV_ROWS)
        {
            errorOut = "CSV has more than " + std::to_string(MAX_CSV_ROWS) + " rows.";
            return std::nullopt;
        }

        std::vector<std::string> cells = splitCsvLine(line);
        std::vector<float> values;
        values.reserve(cells.size());
        bool row_ok = true;
        for (auto& cell : cells)
        {
            trim(cell);
            float value = 0.0f;
            if (!parseFiniteFloat(cell, value))
            {
                row_ok = false;
                break;
            }
            values.push_back(value);
        }
        if (!row_ok || values.size() < headers.size())
        {
            if (skippedRows)
            {
                ++*skippedRows;
            }
            continue;
        }

        // Columns come from the header; cells past it are ignored.
        DataPoint dp;
        for (size_t i = 0; i + 1 < headers.size(); ++i)
            dp.variables[headers[i]] = values[i];
        dp.observed = values[headers.size() - 1];
        out.push_back(std::move(dp));
    }

    if (out.empty())
    {
        errorOut = "CSV produced no usable rows (all rows skipped).";
        return std::nullopt;
    }
    return out;
}

// ---------------------------------------------------------------------------
// Benchmark runner
// ---------------------------------------------------------------------------

namespace
{

// Does `formula` have a float input that `data` also supplies? A
// library formula requiring variable `t` can't be fit against a
// dataset whose only input is `x`. Returning false is a clean skip
// rather than a fit failure.
bool dataCoversFormulaInputs(const FormulaDefinition& formula,
                             const std::vector<DataPoint>& data)
{
    if (data.empty()) return false;
    const auto& sample = data.front().variables;
    bool any_float_input = false;
    for (const auto& inp : formula.inputs)
    {
        if (inp.type != FormulaValueType::FLOAT) continue;
        any_float_input = true;
        if (sample.find(inp.name) == sample.end())
            return false;
    }
    // Formulas with zero float inputs can't be fit against a dataset
    // in any meaningful way — they're constants or structural.
    return any_float_input;
}

BenchmarkEntry skipEntry(const std::string& name, const std::string& reason)
{
    BenchmarkEntry e;
    e.formula_name = name;
    e.status = reason;
    return e;
}

} // namespace

std::vector<BenchmarkEntry>
runBenchmark(const FormulaLibrary& library,
             const std::vector<DataPoint>& data,
             bool seedFromHistory)
{
    std::vector<BenchmarkEntry> out;

    // W8 — give each formula the benefit of its last exported fit
    // as an initial guess. Matches what the GUI does via §3.2
    // (lastExportedCoeffsFor on selectFormula) so the CLI
    // leaderboard isn't systematically penalising formulas the
    // user has previously fit well. History lookup is best-effort;
    // missing / corrupt / absent file silently falls back to
    // library defaults.
    FitHistory history(".fit_history.json");
    const bool have_history = seedFromHistory && history.load();

    const auto all = library.getAll();
    for (const auto* formula : all)
    {
        if (!formula) continue;
        if (formula->coefficients.empty())
        {
            out.push_back(skipEntry(formula->name,
                                    "no coefficients to fit"));
            continue;
        }
        if (!formula->getExpression(QualityTier::FULL))
        {
            out.push_back(skipEntry(formula->name,
                                    "no FULL-tier expression"));
            continue;
        }
        if (!dataCoversFormulaInputs(*formula, data))
        {
            out.push_back(skipEntry(formula->name,
                                    "dataset lacks required input variables"));
            continue;
        }

        // Seed coefficients: start from library defaults, overwrite
        // with any matching entries from the most recent exported
        // fit. Names that don't match (library evolved) keep the
        // default. See §3.2 for the equivalent GUI path.
        std::map<std::string, float> initial = formula->coefficients;
        if (have_history)
        {
            const auto prior = history.lastExportedCoeffsFor(formula->name);
            for (auto& [k, v] : initial)
            {
                auto it = prior.find(k);
                if (it != prior.end()) v = it->second;
            }
        }

        FitResult fr = CurveFitter::fit(
            *formula, data, initial, QualityTier::FULL, {});
        if (!hasFitNumbers(fr))
        {
            // Too few points, for example, or a formula that gives no finite
            // value at the starting guess.
            out.push_back(skipEntry(formula->name, fr.statusMessage));
            continue;
        }

        BenchmarkEntry e;
        e.formula_name = formula->name;
        e.r_squared    = fr.rSquared;
        e.rmse         = fr.rmse;
        e.iterations   = fr.iterations;
        e.converged    = fr.converged;
        e.param_count  = static_cast<int>(fr.coefficients.size());
        const auto ic = computeAicBic(fr.rmse,
                                      static_cast<int>(data.size()),
                                      e.param_count);
        if (ic.degenerate)
        {
            // computeAicBic's two cases: n ≤ k+1 (too few points to
            // score), or SSE 0 (a perfect fit, which no fit can beat).
            e.aic_defined = false;
            e.perfect_fit = static_cast<int>(data.size()) > e.param_count + 1;
            e.status = e.perfect_fit
                ? "perfect fit (SSE 0): AIC/BIC undefined, ranked first"
                : "too few points for AIC/BIC (n ≤ k+1): ranked after scored fits";
            e.aic = 0.0f;
            e.bic = 0.0f;
        }
        else
        {
            e.aic = ic.aic;
            e.bic = ic.bic;
            e.status = fr.converged ? "converged" : fr.statusMessage;
        }
        out.push_back(std::move(e));
    }

    rankBenchmarkEntries(out);
    return out;
}

void rankBenchmarkEntries(std::vector<BenchmarkEntry>& entries)
{
    // Sort entries that could be fit by AIC ascending. Skipped
    // entries (status != converged / not-converged) sort to the
    // bottom; their aic is 0 so a raw sort would mis-rank them.
    auto was_fit = [](const BenchmarkEntry& e)
    {
        // "Fittable" here = the LM fitter actually produced numbers,
        // whether or not it reached the convergence tolerance. Skip
        // entries have empty rmse/r_squared and a status explaining
        // the skip reason — they sort to the bottom.
        return e.status == "converged"
            || e.rmse > 0.0f
            || e.r_squared > 0.0f;
    };
    // Leaderboard order: perfect fits (no AIC, none can beat them),
    // then fits scored by AIC, then fits with too few points to score,
    // then skipped entries.
    auto rankClass = [&was_fit](const BenchmarkEntry& e)
    {
        if (!was_fit(e)) return 3;
        if (e.perfect_fit) return 0;
        return e.aic_defined ? 1 : 2;
    };
    std::sort(entries.begin(), entries.end(),
              [&rankClass](const BenchmarkEntry& a, const BenchmarkEntry& b)
    {
        const int ca = rankClass(a);
        const int cb = rankClass(b);
        if (ca != cb) return ca < cb;
        if (ca == 0 && a.param_count != b.param_count)
        {
            return a.param_count < b.param_count;   // simpler perfect fit first
        }
        if (ca == 1 && a.aic != b.aic) return a.aic < b.aic;  // lower AIC better
        return a.formula_name < b.formula_name;
    });

    // delta_aic is each scored fit's gap from the best scored fit.
    const BenchmarkEntry* best = nullptr;
    for (const auto& e : entries)
    {
        if (rankClass(e) == 1)
        {
            best = &e;
            break;
        }
    }
    for (auto& e : entries)
    {
        e.delta_aic = (best && rankClass(e) == 1) ? e.aic - best->aic : 0.0f;
    }
}

// ---------------------------------------------------------------------------
// Markdown renderer
// ---------------------------------------------------------------------------

namespace
{

// Helper: is this entry one that got actually fit (vs. skipped)?
bool wasFit(const BenchmarkEntry& e)
{
    return e.rmse > 0.0f || e.r_squared > 0.0f || e.status == "converged";
}

} // namespace

std::string renderBenchmarkMarkdown(const std::vector<BenchmarkEntry>& entries)
{
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out << "# Formula Workbench self-benchmark\n\n";

    std::vector<const BenchmarkEntry*> fitted, skipped;
    for (const auto& e : entries)
    {
        (wasFit(e) ? fitted : skipped).push_back(&e);
    }

    out << "**Fitted:** " << fitted.size()
        << "  /  **Skipped:** " << skipped.size() << "\n\n";

    if (!fitted.empty())
    {
        out << "## Leaderboard (sorted by AIC ascending)\n\n";
        out << "A perfect fit (SSE 0) has no AIC and ranks first; a fit "
               "with too few points to score ranks after the scored fits. "
               "Both show — for AIC, BIC and ΔAIC.\n\n";
        out << "| Rank | Formula | R² | RMSE | AIC | BIC | ΔAIC | Iter | Converged |\n";
        out << "|-----:|---------|----:|------:|------:|------:|------:|-----:|:---------:|\n";
        int rank = 1;
        out << std::fixed;
        for (const auto* e : fitted)
        {
            out << "| " << rank++
                << " | `" << e->formula_name << "`"
                << " | " << std::setprecision(4) << e->r_squared
                << " | " << std::setprecision(4) << e->rmse
                << std::setprecision(1);
            if (e->aic_defined)
            {
                out << " | " << e->aic << " | " << e->bic << " | " << e->delta_aic;
            }
            else
            {
                out << " | — | — | —";   // no AIC: see the entry's status
            }
            out
                << " | " << e->iterations
                << " | " << (e->converged ? "yes" : "no")
                << " |\n";
        }
        out << "\n";
        out << "Rule of thumb: **ΔAIC < 2** = indistinguishable from "
               "best; **ΔAIC > 10** = decisively worse. Convergence=no "
               "means the fitter hit max iterations before reaching "
               "the tolerance — the R²/RMSE numbers are still the best "
               "model found, but consider increasing maxIterations or "
               "revisiting initial guesses.\n\n";
    }

    if (!skipped.empty())
    {
        out << "## Skipped formulas\n\n";
        for (const auto* e : skipped)
            out << "- `" << e->formula_name << "` — " << e->status << "\n";
        out << "\n";
    }

    if (fitted.empty() && skipped.empty())
        out << "*No formulas in the library — nothing to benchmark.*\n";

    return out.str();
}

// ---------------------------------------------------------------------------
// CLI entry — parsed by main.cpp before GLFW init
// ---------------------------------------------------------------------------

namespace
{

/// A flag given last has no value to read. Ignoring it would open the GUI,
/// which a script calling the CLI cannot see: report it and exit 2 instead.
int missingValue(const std::string& flag)
{
    std::fprintf(stderr, "error: %s needs a value\n", flag.c_str());
    return 2;
}

// Loads a library file named on the command line. Says on stderr what went
// wrong. False when no formula was loaded.
bool loadLibraryArgument(const std::string& path, FormulaLibrary& library)
{
    std::string problem;
    const bool loaded = loadLibraryFile(path, library, problem);
    if (!problem.empty())
        std::fprintf(stderr, "%s: %s\n", loaded ? "warning" : "error", problem.c_str());
    return loaded;
}

// Fills an empty library from the file, or with the built-in formulas when no
// file is named.
bool loadLibraryOrBuiltins(const std::string& path, FormulaLibrary& library)
{
    if (!path.empty())
        return loadLibraryArgument(path, library);
    library.registerBuiltinTemplates();
    return true;
}

}  // namespace

bool loadLibraryFile(const std::string& path, FormulaLibrary& library, std::string& problem)
{
    problem.clear();
    const auto json = JsonSizeCap::loadJsonWithSizeCap(
        path, "FormulaLibrary", JsonSizeCap::DEFAULT_MAX_BYTES, /*strict=*/true);
    if (!json)
    {
        problem = "cannot read a formula library from " + path
                + " (missing, too large or malformed)";
        return false;
    }

    const nlohmann::json& entries =
        json->is_object() && json->contains("formulas") ? (*json)["formulas"] : *json;
    const size_t total = entries.is_array() ? entries.size() : 1;
    const size_t loaded = library.loadFromJson(*json);
    if (loaded < total)
    {
        problem = std::to_string(total - loaded) + " of " + std::to_string(total) + " formulas in "
                + path + " were skipped; the log says why";
    }
    else if (total == 0)
    {
        problem = path + " holds no formulas";
    }
    return loaded > 0;
}

const char* workbenchUsage()
{
    return
        "Usage: formula_workbench [one of the commands below]\n"
        "With no arguments the window opens.\n"
        "\n"
        "  --library <library.json>\n"
        "      Open the window with the formulas of a library or export file added to\n"
        "      the built-in ones; one of the same name replaces the built-in one.\n"
        "  --self-benchmark <csv|dir> [--output <md>] [--no-history] [--library <library.json>]\n"
        "      Fit every library formula to a CSV, or to each *.csv of a folder,\n"
        "      and print a markdown leaderboard, or write it to <md>. Fits start\n"
        "      from your last exported values, read from .fit_history.json in the\n"
        "      current folder; --no-history starts from the library's own, so a\n"
        "      CSV gives the same leaderboard everywhere. --library fits the formulas\n"
        "      of that file instead of the built-in ones, here and below.\n"
        "  --run-reference-cases <dir> [--library <library.json>]\n"
        "      Run each *.json reference case of a folder; exit 1 if one fails.\n"
        "  --export-glsl [<library.json>] --out <dir> [--tier full|approx] [--prefix <P>]\n"
        "      Write the formulas as GLSL functions.\n"
        "  --dump-library [<library.json>...]\n"
        "      Print the built-in library as JSON, with the formulas of each file (one\n"
        "      the Workbench exported, say) added or put in place of their namesakes.\n"
        "  --symbolic-regression <csv>\n"
        "      Search for a formula that fits the CSV. Needs PySR.\n"
        "  --suggest-formulas <csv> [--library <library.json>]\n"
        "      Ask Claude which library formulas suit the CSV. Sends part of it to\n"
        "      api.anthropic.com. Needs ANTHROPIC_API_KEY and the anthropic SDK.\n"
        "  --help, -h\n"
        "      Print this text.\n";
}

int refuseArgument(const std::string& argument)
{
    std::fprintf(stderr, "error: unknown argument '%s'. --help lists the commands.\n",
                 argument.c_str());
    return 2;
}

std::optional<int> readWindowArguments(int argc, char** argv, std::string& libraryPath)
{
    for (int i = 1; i < argc; ++i)
    {
        const std::string argument = argv[i];
        if (argument != "--library")
            return refuseArgument(argument);
        if (i + 1 >= argc)
            return missingValue(argument);
        libraryPath = argv[++i];
    }
    return std::nullopt;
}

std::optional<int> runBenchmarkCli(int argc, char** argv)
{
    std::string libraryPath;
    std::string csvPath;
    std::string outputPath;
    std::string unknown;
    bool requested = false;
    bool seedFromHistory = true;

    for (int i = 1; i < argc; ++i)
    {
        std::string a = argv[i];
        if ((a == "--self-benchmark" || a == "--output" || a == "--library") && i + 1 >= argc)
        {
            return missingValue(a);
        }
        if (a == "--self-benchmark")
        {
            csvPath = argv[++i];
            requested = true;
        }
        else if (a == "--output")
        {
            outputPath = argv[++i];
        }
        else if (a == "--library")
        {
            libraryPath = argv[++i];
        }
        else if (a == "--no-history")
        {
            seedFromHistory = false;
        }
        else if (a == "--help" || a == "-h")
        {
            std::fputs(workbenchUsage(), stderr);
            return 0;
        }
        else if (unknown.empty())
        {
            unknown = a;
        }
    }

    if (!requested)
        return std::nullopt;
    if (!unknown.empty())
        return refuseArgument(unknown);

    FormulaLibrary library;
    if (!loadLibraryOrBuiltins(libraryPath, library))
        return 1;

    namespace fs = std::filesystem;
    std::error_code ec;
    const bool isDir = fs::is_directory(csvPath, ec);

    std::string md;
    int exitCode = 0;

    if (isDir)
    {
        // 3D_E-0011 — batch over a directory of datasets. One combined
        // markdown, a section per *.csv (sorted for deterministic output).
        // Per-file load errors are reported inline and don't abort the
        // batch; the verb exits non-zero if any dataset failed.
        std::vector<std::string> csvs;
        for (const auto& entry : fs::directory_iterator(csvPath, ec))
        {
            const auto p = entry.path();
            if (p.extension() == ".csv")
                csvs.push_back(p.string());
        }
        std::sort(csvs.begin(), csvs.end());

        if (csvs.empty())
        {
            std::fprintf(stderr, "error: no .csv files in directory %s\n",
                         csvPath.c_str());
            return 1;
        }

        std::ostringstream out;
        out << "# Formula Workbench self-benchmark — batch ("
            << csvs.size() << " dataset" << (csvs.size() == 1 ? "" : "s")
            << " from " << csvPath << ")\n\n";

        for (const auto& path : csvs)
        {
            const std::string name = fs::path(path).filename().string();
            std::string err;
            auto data = loadCsvDataset(path, err);
            if (!data)
            {
                out << "## " << name << "\n\n*error: " << err << "*\n\n";
                exitCode = 1;
                continue;
            }
            const auto entries = runBenchmark(library, *data, seedFromHistory);
            // Reuse the single-dataset renderer, demoting its H1 title to an
            // H2 dataset heading so the combined doc has one top-level title.
            std::string body = renderBenchmarkMarkdown(entries);
            const std::string title = "# Formula Workbench self-benchmark";
            if (body.rfind(title, 0) == 0)
                body = "## " + name + body.substr(title.size());
            out << body << "\n";
        }
        md = out.str();
    }
    else
    {
        // Single file — byte-identical to the pre-1.18 behaviour.
        std::string err;
        auto data = loadCsvDataset(csvPath, err);
        if (!data)
        {
            std::fprintf(stderr, "error: %s\n", err.c_str());
            return 1;
        }
        const auto entries = runBenchmark(library, *data, seedFromHistory);
        md = renderBenchmarkMarkdown(entries);
    }

    if (outputPath.empty())
    {
        std::fwrite(md.data(), 1, md.size(), stdout);
    }
    else
    {
        std::ofstream f(outputPath);
        if (!f)
        {
            std::fprintf(stderr, "error: cannot write to %s\n",
                         outputPath.c_str());
            return 1;
        }
        f << md;
        f.close();
        if (!f)
        {
            std::fprintf(stderr, "error: could not write all of %s\n", outputPath.c_str());
            return 1;
        }
    }
    return exitCode;
}

// ---------------------------------------------------------------------------
// §3.5 / §3.6 — Python driver shell-outs and library JSON dump.
//
// Both CLI tiers live in Python (PySR and the Anthropic SDK are both
// Python-first), so the C++ side's job is just to locate the driver,
// invoke it with the right argv + stdin, and forward the exit code.
// This keeps PySR/Anthropic as optional dependencies that don't
// touch the default Workbench build.
// ---------------------------------------------------------------------------

namespace
{

// Locate the scripts directory relative to the executable. Tries
// these candidate layouts in order:
//   1. Alongside the running binary (install layout).
//   2. Source tree (development layout: tools/formula_workbench/scripts/),
//      found from the executable and from a compile-time source path.
// The current folder is never searched. First hit wins.
std::string findDriverScript(const char* name)
{
    namespace fs = std::filesystem;
    const char* self_exe_candidates[] = {
        "/proc/self/exe",
    };
    fs::path exe;
    for (const char* p : self_exe_candidates)
    {
        std::error_code ec;
        exe = fs::read_symlink(p, ec);
        if (!ec && !exe.empty()) break;
    }

    std::vector<fs::path> search;
    if (!exe.empty())
    {
        // bin/ → parent dir → tools/formula_workbench/scripts/
        search.push_back(exe.parent_path() / "scripts" / name);
        search.push_back(exe.parent_path().parent_path()
                         / "tools" / "formula_workbench" / "scripts" / name);
    }
#ifdef VESTIGE_WORKBENCH_SCRIPTS_DIR
    // The source folder this build came from (set by CMake). Never the
    // current folder: a script planted there would otherwise be run.
    search.push_back(fs::path(VESTIGE_WORKBENCH_SCRIPTS_DIR) / name);
#endif

    for (const auto& p : search)
    {
        std::error_code ec;
        if (fs::exists(p, ec)) return p.string();
    }
    return {};
}

// The command line that runs a driver script.
std::vector<std::string> pythonCommand(const std::string& script,
                                       const std::vector<std::string>& argv)
{
    std::vector<std::string> command{"python3", script};
    command.insert(command.end(), argv.begin(), argv.end());
    return command;
}

// The argument array exec takes. Points into @a command, and is made before
// the fork: a child of a process with several threads must not allocate.
std::vector<char*> execArguments(const std::vector<std::string>& command)
{
    std::vector<char*> arguments;
    for (const std::string& a : command) arguments.push_back(const_cast<char*>(a.c_str()));
    arguments.push_back(nullptr);
    return arguments;
}

// Fork + exec a driver script with optional stdin pipe. Returns the
// child's exit code, or -1 on spawn failure. The parent's stdout/
// stderr are inherited, so the driver's output lands on our TTY
// directly — no buffering.
int runDriver(const std::string& script,
              const std::vector<std::string>& argv,
              const std::string& stdinContents = {})
{
    int pipefd[2] = {-1, -1};
    if (!stdinContents.empty())
    {
        if (pipe2(pipefd, O_CLOEXEC) != 0)
        {
            std::fprintf(stderr, "error: pipe() failed\n");
            return -1;
        }
    }

    const std::vector<std::string> command = pythonCommand(script, argv);
    const std::vector<char*> c_argv = execArguments(command);

    pid_t pid = fork();
    if (pid < 0)
    {
        std::fprintf(stderr, "error: fork() failed\n");
        if (pipefd[0] >= 0) { close(pipefd[0]); close(pipefd[1]); }
        return -1;
    }

    if (pid == 0)
    {
        // Child
        if (pipefd[0] >= 0)
        {
            dup2(pipefd[0], STDIN_FILENO);
        }
        execvp(c_argv[0], c_argv.data());
        std::fprintf(stderr, "error: exec python3 failed\n");
        _exit(127);
    }

    // Parent
    if (pipefd[0] >= 0)
    {
        close(pipefd[0]);
        writeToPipe(pipefd[1], stdinContents);
        close(pipefd[1]);
    }

    int status = 0;
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR)
    {
    }
    if (WIFEXITED(status))
        return WEXITSTATUS(status);
    return -1;
}

nlohmann::json formulaMetaToJson(const FormulaDefinition& f)
{
    nlohmann::json j;
    j["name"]        = f.name;
    j["category"]    = f.category;
    j["description"] = f.description;
    nlohmann::json ins = nlohmann::json::array();
    for (const auto& inp : f.inputs)
    {
        nlohmann::json i;
        i["name"]  = inp.name;
        i["unit"]  = inp.unit;
        ins.push_back(i);
    }
    j["inputs"] = ins;
    nlohmann::json coeffs = nlohmann::json::object();
    for (const auto& [k, v] : f.coefficients) coeffs[k] = v;
    j["default_coefficients"] = coeffs;
    j["source"] = f.source;
    return j;
}

// The --dump-library form: the whole definition, which
// FormulaLibrary::loadFromFile reads back, plus the metadata fields earlier
// dumps carried (default_coefficients, and unit and source even when empty).
nlohmann::json formulaDumpToJson(const FormulaDefinition& f)
{
    nlohmann::json j = f.toJson();
    const nlohmann::json meta = formulaMetaToJson(f);
    j["default_coefficients"] = meta["default_coefficients"];
    j["source"] = f.source;
    for (auto& input : j["inputs"])
    {
        if (!input.contains("unit"))
            input["unit"] = "";
    }
    return j;
}

// A GLSL name prefix: an identifier start, no reserved gl_ start and no '__'.
bool isValidGlslPrefix(const std::string& prefix)
{
    if (prefix.empty() || prefix.rfind("gl_", 0) == 0
        || prefix.find("__") != std::string::npos)
        return false;
    if (!(std::isalpha(static_cast<unsigned char>(prefix[0])) || prefix[0] == '_'))
        return false;
    for (char c : prefix)
    {
        if (!(std::isalnum(static_cast<unsigned char>(c)) || c == '_'))
            return false;
    }
    return true;
}

} // namespace

std::string dumpLibraryJsonString(const FormulaLibrary& library)
{
    nlohmann::json arr = nlohmann::json::array();
    for (const auto* f : library.getAll())
    {
        if (f) arr.push_back(formulaDumpToJson(*f));
    }
    nlohmann::json root;
    root["formulas"] = arr;
    return root.dump(2);
}

void dumpLibraryJson(const FormulaLibrary& library)
{
    std::fputs(dumpLibraryJsonString(library).c_str(), stdout);
    std::fputc('\n', stdout);
}

std::optional<int> runDumpLibraryCli(int argc, char** argv)
{
    bool requested = false;
    for (int i = 1; i < argc && !requested; ++i)
        requested = std::string(argv[i]) == "--dump-library";
    if (!requested)
        return std::nullopt;

    // Each file goes over the built-in library, so its formulas win.
    FormulaLibrary library;
    library.registerBuiltinTemplates();
    for (int i = 1; i < argc; ++i)
    {
        const std::string argument = argv[i];
        if (argument == "--dump-library")
            continue;
        if (argument.rfind("-", 0) == 0)
            return refuseArgument(argument);
        // Refused as a whole when one formula is: a project would pin a library
        // that lacks it, and the logged reason goes to stdout, before the JSON.
        std::string problem;
        if (!loadLibraryFile(argument, library, problem) || !problem.empty())
        {
            std::fprintf(stderr, "error: %s\n", problem.c_str());
            return 1;
        }
    }
    dumpLibraryJson(library);
    return 0;
}

std::optional<int> runExportGlslCli(int argc, char** argv)
{
    std::string libraryPath;   // optional positional after the flag
    std::string outDir;
    std::string prefix;
    bool prefixGiven = false;
    QualityTier tier = QualityTier::FULL;

    bool requested = false;
    for (int i = 1; i < argc && !requested; ++i)
        requested = std::string(argv[i]) == "--export-glsl";
    if (!requested)
        return std::nullopt;

    const char* const usage =
        "Usage: formula_workbench --export-glsl [<library.json>] "
        "--out <dir> [--tier full|approx] [--prefix <P>]\n";

    for (int i = 1; i < argc; ++i)
    {
        std::string a = argv[i];
        const bool takesValue = a == "--out" || a == "--tier" || a == "--prefix";
        if (takesValue && i + 1 >= argc)
        {
            std::fprintf(stderr, "error: %s needs a value\n%s", a.c_str(), usage);
            return 1;
        }
        if (a == "--export-glsl")
        {
            // Optional library path: the next token, unless it's another flag.
            if (i + 1 < argc && argv[i + 1][0] != '-')
                libraryPath = argv[++i];
        }
        else if (a == "--out")
        {
            outDir = argv[++i];
        }
        else if (a == "--prefix")
        {
            prefix = argv[++i];
            prefixGiven = true;
        }
        else if (a == "--tier")
        {
            const std::string t = argv[++i];
            if (t == "approx" || t == "approximate")
                tier = QualityTier::APPROXIMATE;
            else if (t == "full")
                tier = QualityTier::FULL;
            else
            {
                std::fprintf(stderr,
                    "error: --tier must be 'full' or 'approx'\n");
                return 1;
            }
        }
        else
        {
            // A mistyped flag would otherwise export without it, silently.
            std::fprintf(stderr, "error: unknown argument '%s'\n%s", a.c_str(), usage);
            return 1;
        }
    }

    if (outDir.empty())
    {
        std::fprintf(stderr, "error: --export-glsl requires --out <dir>\n%s", usage);
        return 1;
    }
    if (prefixGiven && !isValidGlslPrefix(prefix))
    {
        std::fprintf(stderr,
            "error: --prefix '%s' must start with a letter or '_', hold only "
            "letters, digits and '_', not start with gl_ and not contain '__'\n",
            prefix.c_str());
        return 1;
    }

    FormulaLibrary library;
    if (libraryPath.empty())
    {
        library.registerBuiltinTemplates();
    }
    else
    {
        // Untrusted input: strict parse (surfaces trailing garbage / parse
        // errors) and inherit the JSON size cap. Hostile formula/input names
        // are rejected at load (FormulaDefinition::fromJson, AUDIT §H11), so a
        // name can never inject GLSL tokens or escape the --out directory.
        if (!loadLibraryArgument(libraryPath, library))
            return 1;
    }

    // Deterministic, name-sorted ordering so regenerated artifacts diff
    // cleanly in the consumer's git regardless of map iteration order.
    std::vector<const FormulaDefinition*> formulas = library.getAll();
    std::sort(formulas.begin(), formulas.end(),
              [](const FormulaDefinition* a, const FormulaDefinition* b)
              { return a->name < b->name; });

    // A prefix ending in '_' before a name starting with '_' makes a '__',
    // which GLSL reserves.
    for (const auto* f : formulas)
    {
        const std::string name = prefix + CodegenGlsl::toGlslFunctionName(f->name);
        if (name.find("__") != std::string::npos)
        {
            std::fprintf(stderr,
                "error: --prefix '%s' and formula '%s' make the reserved name %s\n",
                prefix.c_str(), f->name.c_str(), name.c_str());
            return 1;
        }
    }

    // Provenance banner (3D_E-0012): tool version + source-library hash.
    // Composed here in the tools layer and passed into the engine codegen,
    // which cannot know either fact. The hash is FNV-1a over the
    // --dump-library text, so any change to a formula, its maths included,
    // changes it; it is provenance/diff only, never a trust decision.
    const std::string libJson = dumpLibraryJsonString(library);
    const std::string banner =
        std::string("// Generated by Vestige Formula Workbench v")
        + WORKBENCH_VERSION + "\n"
        + "// library hash: " + toHex64(fnv1a64(libJson)) + "\n";

    // One self-contained file per formula (banner + prelude + one function),
    // plus a combined include (banner + one prelude + every function). All of
    // them are made before the first is written, so a formula that cannot be
    // written as GLSL leaves no half set behind.
    std::vector<std::pair<std::string, std::string>> files;  // name, text
    try
    {
        for (const auto* f : formulas)
            files.emplace_back(f->name + ".glsl", CodegenGlsl::generateFile({f}, tier, banner, prefix));
        files.emplace_back("formulas.glsl", CodegenGlsl::generateFile(formulas, tier, banner, prefix));
    }
    catch (const std::exception& e)
    {
        std::fprintf(stderr, "error: %s. No file was written.\n", e.what());
        return 1;
    }

    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories(outDir, ec);
    if (ec)
    {
        std::fprintf(stderr, "error: cannot create output dir %s: %s\n",
                     outDir.c_str(), ec.message().c_str());
        return 1;
    }

    auto writeFile = [](const fs::path& path, const std::string& content) -> bool
    {
        std::ofstream f(path);
        if (!f)
        {
            std::fprintf(stderr, "error: cannot write %s\n",
                         path.string().c_str());
            return false;
        }
        f << content;
        f.close();
        if (!f)
        {
            std::fprintf(stderr, "error: could not write all of %s\n",
                         path.string().c_str());
        }
        return static_cast<bool>(f);
    };

    for (const auto& [name, code] : files)
    {
        if (!writeFile(fs::path(outDir) / name, code))
            return 1;
    }

    std::fprintf(stderr, "Exported %zu formula file(s) + formulas.glsl to %s\n",
                 formulas.size(), outDir.c_str());
    return 0;
}

std::optional<int> runReferenceCasesCli(int argc, char** argv)
{
    std::string casesDir;
    std::string libraryPath;
    bool requested = false;
    for (int i = 1; i < argc && !requested; ++i)
        requested = std::string(argv[i]) == "--run-reference-cases";
    if (!requested)
        return std::nullopt;

    for (int i = 1; i < argc; ++i)
    {
        const std::string a = argv[i];
        if (a != "--run-reference-cases" && a != "--library")
            return refuseArgument(a);
        if (i + 1 >= argc)
            return missingValue(a);
        (a == "--library" ? libraryPath : casesDir) = argv[++i];
    }

    FormulaLibrary library;
    if (!loadLibraryOrBuiltins(libraryPath, library))
        return 1;

    namespace fs = std::filesystem;
    std::vector<std::string> cases;
    std::error_code ec;
    for (fs::directory_iterator it(casesDir, ec), end; !ec && it != end; it.increment(ec))
    {
        if (it->path().extension() == ".json")
            cases.push_back(it->path().string());
    }
    if (ec || cases.empty())
    {
        std::fprintf(stderr, "error: no .json reference cases read from %s\n", casesDir.c_str());
        return 1;
    }
    std::sort(cases.begin(), cases.end());

    size_t failed = 0;
    for (const std::string& path : cases)
    {
        std::string error;
        std::vector<std::string> failures;
        if (const auto referenceCase = loadReferenceCase(path, error))
            failures = executeReferenceCase(*referenceCase, library).failures;
        else
            failures.push_back(error);

        const std::string name = fs::path(path).filename().string();
        std::printf("%s %s\n", failures.empty() ? "pass" : "FAIL", name.c_str());
        for (const std::string& failure : failures)
            std::printf("     %s\n", failure.c_str());
        failed += failures.empty() ? 0 : 1;
    }
    std::printf("%zu of %zu reference cases passed\n", cases.size() - failed, cases.size());
    return failed == 0 ? 0 : 1;
}

std::optional<int> runSymbolicRegressionCli(int argc, char** argv)
{
    std::string csv;
    for (int i = 1; i < argc; ++i)
    {
        if (std::string(argv[i]) == "--symbolic-regression")
        {
            if (i + 1 >= argc)
            {
                return missingValue("--symbolic-regression");
            }
            csv = argv[++i];
        }
    }
    if (csv.empty()) return std::nullopt;

    const std::string script = findDriverScript("pysr_driver.py");
    if (script.empty())
    {
        std::fprintf(stderr,
            "error: pysr_driver.py not found. Expected at "
            "tools/formula_workbench/scripts/pysr_driver.py relative "
            "to the executable or source tree.\n");
        return 1;
    }
    return runDriver(script, {csv});
}

std::optional<int> runSuggestFormulasCli(int argc, char** argv)
{
    std::string csv;
    std::string libraryPath;
    for (int i = 1; i < argc; ++i)
    {
        const std::string argument = argv[i];
        if (argument != "--suggest-formulas" && argument != "--library")
            continue;
        if (i + 1 >= argc)
            return missingValue(argument);
        (argument == "--library" ? libraryPath : csv) = argv[++i];
    }
    if (csv.empty()) return std::nullopt;

    FormulaLibrary library;
    if (!loadLibraryOrBuiltins(libraryPath, library))
        return 1;

    const std::string script = findDriverScript("llm_rank.py");
    if (script.empty())
    {
        std::fprintf(stderr,
            "error: llm_rank.py not found. Expected at "
            "tools/formula_workbench/scripts/llm_rank.py relative to "
            "the executable or source tree.\n");
        return 1;
    }

    // Dump library to JSON and pipe it in via stdin so the driver
    // can shape the LLM prompt around the current set of formulas.
    nlohmann::json arr = nlohmann::json::array();
    for (const auto* f : library.getAll())
    {
        if (f) arr.push_back(formulaMetaToJson(*f));
    }
    nlohmann::json root;
    root["formulas"] = arr;
    const std::string libJson = root.dump(2);
    return runDriver(script, {csv}, libJson);
}

// ---------------------------------------------------------------------------
// GUI-side helpers (§3.6 GUI). Public wrappers around the anonymous-
// namespace implementations so workbench.cpp doesn't need to
// duplicate the fork+exec logic.
// ---------------------------------------------------------------------------

std::string findDriverScriptPath(const char* name)
{
    return findDriverScript(name);
}

std::string datasetToCsv(const std::vector<DataPoint>& data)
{
    // Points can have different variables, so the columns are all of them.
    std::set<std::string> names;
    for (const DataPoint& point : data)
        for (const auto& [name, value] : point.variables)
            names.insert(name);

    const auto quoted = [](const std::string& name)
    {
        if (name.find_first_of(",\"\r\n") == std::string::npos)
            return name;
        std::string cell = "\"";
        for (const char c : name)
            cell += c == '"' ? std::string("\"\"") : std::string(1, c);
        return cell + "\"";
    };

    std::ostringstream out;
    out.imbue(std::locale::classic());
    out.precision(std::numeric_limits<float>::max_digits10);
    for (const std::string& name : names)
        out << quoted(name) << ',';
    out << "observed\n";
    for (const DataPoint& point : data)
    {
        for (const std::string& name : names)
        {
            const auto value = point.variables.find(name);
            out << (value != point.variables.end() ? value->second : 0.0f) << ',';
        }
        out << point.observed << '\n';
    }
    return out.str();
}

std::string writePrivateTempFile(const std::string& stem,
                                 const std::string& extension,
                                 const std::string& contents)
{
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path dir;
    if (const char* runtime = std::getenv("XDG_RUNTIME_DIR"))
    {
        if (runtime[0] != '\0' && fs::is_directory(runtime, ec))
        {
            dir = runtime;
        }
    }
    if (dir.empty())
    {
        dir = fs::temp_directory_path(ec);
        if (ec)
        {
            return {};
        }
    }
    // mkstemps creates the file exclusively with mode 0600.
    std::string pattern = (dir / (stem + "_XXXXXX" + extension)).string();
    const int fd = mkstemps(pattern.data(), static_cast<int>(extension.size()));
    if (fd < 0)
    {
        return {};
    }
    const char* data = contents.data();
    std::size_t left = contents.size();
    bool ok = true;
    while (left > 0 && ok)
    {
        const ssize_t n = ::write(fd, data, left);
        if (n < 0 && errno == EINTR)
        {
            continue;
        }
        ok = n > 0;
        if (ok)
        {
            data += n;
            left -= static_cast<std::size_t>(n);
        }
    }
    ok = (::close(fd) == 0) && ok;
    if (!ok)
    {
        fs::remove(pattern, ec);
        return {};
    }
    return pattern;
}

std::string llmRankFailureMessage(const CapturedDriverOutput& result)
{
    // `error` covers a failed spawn, a cancel and a death by signal alike.
    if (!result.error.empty())
    {
        return "Driver: " + result.error;
    }
    if (result.exit_code == 0)
    {
        return {};
    }
    const std::string head =
        "Driver exited with code " + std::to_string(result.exit_code);
    const char* const tail = " Check the terminal for a detailed message.";
    if (result.exit_code == 2)
    {
        return head + ": ANTHROPIC_API_KEY is not set, or the `anthropic` "
                      "Python SDK is not installed." + tail;
    }
    if (result.exit_code == 1)
    {
        return head + ": it refused the dataset (it needs at least 3 data "
                      "points and one input variable), or the request "
                      "failed." + tail;
    }
    return head + "." + tail;
}

std::string pysrFailureMessage(const CapturedDriverOutput& result)
{
    if (!result.error.empty())
    {
        return "Driver: " + result.error;
    }
    if (result.exit_code == 0)
    {
        return {};
    }
    const std::string head =
        "Driver exited with code " + std::to_string(result.exit_code);
    const char* const tail = " Check the terminal for a detailed message.";
    if (result.exit_code == 2)
    {
        return head + ": PySR is not installed (install with `pip install "
                      "pysr`, which also pulls Julia, about 300 MB, the "
                      "first time), or the driver refused its arguments."
                    + tail;
    }
    return head + "." + tail;
}

std::string libraryToJsonString(const FormulaLibrary& library)
{
    nlohmann::json arr = nlohmann::json::array();
    for (const auto* f : library.getAll())
    {
        if (f) arr.push_back(formulaMetaToJson(*f));
    }
    nlohmann::json root;
    root["formulas"] = arr;
    return root.dump(2);
}

bool writeToPipe(int fd, const std::string& contents)
{
    // Writing to a pipe whose reader has gone raises SIGPIPE, which ends the
    // whole program. Hold it back in this thread, and take it off the queue
    // when a write raised it, so it is not delivered afterwards.
    sigset_t pipeSignal;
    sigset_t before;
    sigset_t pending;
    sigemptyset(&pipeSignal);
    sigaddset(&pipeSignal, SIGPIPE);
    sigpending(&pending);
    const bool wasPending = sigismember(&pending, SIGPIPE) == 1;
    pthread_sigmask(SIG_BLOCK, &pipeSignal, &before);

    const char* data = contents.data();
    size_t left = contents.size();
    bool readerGone = false;
    while (left > 0)
    {
        const ssize_t written = ::write(fd, data, left);
        if (written < 0 && errno == EINTR)
            continue;
        if (written <= 0)
        {
            readerGone = written < 0 && errno == EPIPE;
            break;
        }
        data += written;
        left -= static_cast<size_t>(written);
    }

    if (readerGone && !wasPending)
    {
        const timespec noWait{};
        while (sigtimedwait(&pipeSignal, nullptr, &noWait) < 0 && errno == EINTR)
        {
        }
    }
    pthread_sigmask(SIG_SETMASK, &before, nullptr);
    return left == 0;
}

DriverProcess spawnDriverProcess(
    const std::string& script,
    const std::vector<std::string>& argv,
    bool wantStdin)
{
    return spawnCommandProcess(pythonCommand(script, argv), wantStdin);
}

DriverProcess spawnCommandProcess(const std::vector<std::string>& command,
                                  bool wantStdin)
{
    // Two pipes: one to feed stdin to the child, one to capture its
    // stdout. Stderr is deliberately left inheriting the parent — we
    // want python import errors visible in the launching terminal
    // so users can diagnose missing packages without having to
    // squint at a string field in the GUI.
    //
    // Close-on-exec keeps our ends out of every child. A child started while
    // another still reads its stdin would otherwise hold that stdin open, and
    // the other would never see its end.
    DriverProcess proc;
    int in_pipe[2]  = {-1, -1};
    int out_pipe[2] = {-1, -1};
    if (wantStdin && pipe2(in_pipe, O_CLOEXEC) != 0)
    {
        proc.error = "pipe() for stdin failed";
        return proc;
    }
    if (pipe2(out_pipe, O_CLOEXEC) != 0)
    {
        if (wantStdin) { close(in_pipe[0]); close(in_pipe[1]); }
        proc.error = "pipe() for stdout failed";
        return proc;
    }

    const std::vector<char*> c_argv = execArguments(command);

    const pid_t parent = getpid();
    pid_t pid = fork();
    if (pid < 0)
    {
        if (wantStdin) { close(in_pipe[0]); close(in_pipe[1]); }
        close(out_pipe[0]); close(out_pipe[1]);
        proc.error = "fork() failed";
        return proc;
    }

    if (pid == 0)
    {
        // A process group of its own, so a signal to the group also reaches
        // what the program started. Ctrl+C in the terminal then no longer
        // reaches it, so it asks to be ended when the Workbench ends.
        setpgid(0, 0);
        prctl(PR_SET_PDEATHSIG, SIGTERM);
        if (getppid() != parent)
            _exit(127);
        // Nor may it read the terminal: that would stop it for good.
        const int input = wantStdin ? in_pipe[0] : open("/dev/null", O_RDONLY | O_CLOEXEC);
        dup2(input, STDIN_FILENO);
        dup2(out_pipe[1], STDOUT_FILENO);
        execvp(c_argv[0], c_argv.data());
        _exit(127);
    }

    // Set here too: a signal may be sent before the child has run at all.
    setpgid(pid, pid);

    // Parent: close the child's ends of each pipe, hand the caller
    // theirs. Caller drives stdin write-and-close + stdout read-to-EOF.
    if (wantStdin)
    {
        close(in_pipe[0]);
        proc.stdin_fd = in_pipe[1];
    }
    close(out_pipe[1]);
    proc.stdout_fd = out_pipe[0];
    proc.pid       = static_cast<int>(pid);
    return proc;
}

} // namespace Vestige
