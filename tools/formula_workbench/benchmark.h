// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file benchmark.h
/// @brief Headless batch-fit benchmark — §3.3 of the self-learning design.
///
/// Given a dataset and a formula library, fit every compatible formula
/// to the *same* dataset and rank the results by AIC ascending. Lets
/// the user surface "which library formula is the best model for my
/// data" without clicking through N fits in the GUI.
///
/// Pure non-GUI module — no ImGui, no GLFW. `main.cpp` branches into
/// `runBenchmarkCli` before the GLFW window is created when the
/// ``--self-benchmark`` flag is present, so the executable can serve
/// as both a GUI tool and a headless CLI.
///
/// Statistical model:
///   - Fit quality: R² and RMSE from ``CurveFitter::fit``.
///   - Model selection: AIC and BIC computed from SSE (= rmse² × n)
///     and parameter count (k = # coefficients). Lower is better.
///     Standard formulas:
///        AIC = n · ln(SSE/n) + 2k
///        BIC = n · ln(SSE/n) + k · ln(n)
///   - Ranking: entries sorted by AIC ascending, with the two cases
///     AIC cannot score placed as rankBenchmarkEntries says. ``delta_aic``
///     records each entry's gap from the best — gaps < 2 are
///     indistinguishable, > 10 are decisive (standard AIC reading,
///     per Burnham & Anderson 2004).
#pragma once

#include "formula/curve_fitter.h"
#include "formula/formula_library.h"

#include <optional>
#include <string>
#include <vector>

namespace Vestige
{

/// @brief One formula's fit quality summary, ranked among others.
struct BenchmarkEntry
{
    std::string formula_name;
    float r_squared = 0.0f;
    float rmse = 0.0f;
    float aic = 0.0f;
    float bic = 0.0f;
    int iterations = 0;
    int param_count = 0;
    bool converged = false;
    std::string status;   ///< Short explanation, e.g. "no float variable", "fit failed".
    float delta_aic = 0.0f;
    /// False when AIC/BIC could not be computed (n ≤ k+1, or SSE 0);
    /// aic, bic and delta_aic are then 0 and mean nothing.
    bool aic_defined = true;
    /// SSE 0 with n > k+1: AIC is undefined because no fit can beat
    /// this one, so it ranks first.
    bool perfect_fit = false;
};

/// @brief Compute AIC and BIC from a fit result.
///
/// Returns ``{0, 0}`` when the model is degenerate (n ≤ k+1, or an SSE that
/// is 0 or not finite)
/// rather than producing NaN/Inf. Pure function; exposed separately so
/// tests can assert the formula independently of the full benchmark path.
struct InformationCriteria
{
    float aic = 0.0f;
    float bic = 0.0f;
    bool degenerate = false;
};
InformationCriteria computeAicBic(float rmse, int nPoints, int paramCount);

/// @brief Parse an RFC-4180 CSV into a vector of DataPoint.
///
/// First row is a header. The header's last column is the observed
/// value; the columns before it are input variables. A row with a cell
/// that is not a finite number (parseFiniteFloat), or with fewer cells
/// than the header, is skipped and counted in *skippedRows* when given. Cells past the
/// header's columns are ignored. Returns ``std::nullopt`` on read
/// errors or when no row is usable, with a message in *errorOut*.
/// The Workbench's ``importCsv`` reads files through this too.
std::optional<std::vector<DataPoint>>
loadCsvDataset(const std::string& path, std::string& errorOut,
               size_t* skippedRows = nullptr);

/// @brief Fit every library formula against the given data. Entries
/// are in leaderboard order (rankBenchmarkEntries). Formulas that can't be fit (no float
/// variable, empty expression, LM failed) still appear with ``status``
/// explaining why, so the leaderboard is a complete picture of the
/// attempt, not just the successes.
///
/// With ``seedFromHistory`` each fit starts from the formula's last exported
/// coefficients in ``.fit_history.json`` of the current folder, so the result
/// can depend on that folder; without it, from the library defaults.
std::vector<BenchmarkEntry>
runBenchmark(const FormulaLibrary& library,
             const std::vector<DataPoint>& data,
             bool seedFromHistory = true);

/// @brief Sort ``entries`` into leaderboard order and fill each
/// ``delta_aic``: perfect fits first (fewest parameters first), then
/// scored fits by AIC ascending, then fits too small to score, then
/// skipped entries. Called by runBenchmark; exposed so tests can rank
/// hand-built entries.
void rankBenchmarkEntries(std::vector<BenchmarkEntry>& entries);

/// @brief Render a markdown leaderboard for ``entries``.
///
/// Shape matches the design doc §3.3 example — Formula, R², RMSE,
/// AIC, BIC, ΔAIC columns, sorted-winners-first. Not-fit entries
/// are grouped in a trailing "Skipped" section with the reason.
std::string renderBenchmarkMarkdown(const std::vector<BenchmarkEntry>& entries);

/// @brief The --help text: every command the program takes.
const char* workbenchUsage();

/// @brief Reports an argument no command takes and returns the exit code, 2.
int refuseArgument(const std::string& argument);

/// @brief Adds the formulas of a library, dump or export file to @a library,
/// strictly: size-capped, malformed text refused. A formula of the same name is
/// replaced.
/// @param[out] problem What was wrong, or empty: set as well when only some of
///        the formulas were refused.
/// @return False when no formula was loaded.
bool loadLibraryFile(const std::string& path, FormulaLibrary& library, std::string& problem);

/// @brief Reads the arguments of a run that opens the window: ``--library``
/// and its file, or none.
/// @return The exit code when an argument is wrong, else ``std::nullopt``.
std::optional<int> readWindowArguments(int argc, char** argv, std::string& libraryPath);

/// @brief Parse argv for the ``--self-benchmark`` flag and run the
/// CLI path if present. Returns the process exit code if the flag was
/// handled (caller should exit with that code), or ``std::nullopt`` if
/// the GUI should start normally.
///
/// Usage:
///   formula_workbench --self-benchmark data.csv
///   formula_workbench --self-benchmark data.csv --output report.md
///   formula_workbench --self-benchmark data.csv --no-history
///   formula_workbench --self-benchmark data.csv --library mine.json
///
/// An argument it does not know beside ``--self-benchmark`` is refused with
/// exit code 2. A flag given last, with no value, prints an error and returns 2. The
/// symbolic-regression and suggest-formulas CLIs below do the same.
std::optional<int> runBenchmarkCli(int argc, char** argv);

/// @brief §3.5 — shell out to ``scripts/pysr_driver.py`` for symbolic
/// regression. Returns the driver's exit code when the flag is handled.
///
/// Usage:
///   formula_workbench --symbolic-regression data.csv
///
/// The driver is optional: when PySR isn't installed the driver
/// prints an install hint on stderr and exits 2, which the CLI
/// forwards verbatim. No PySR dependency on the Workbench build.
std::optional<int> runSymbolicRegressionCli(int argc, char** argv);

/// @brief §3.6 — shell out to ``scripts/llm_rank.py`` for
/// LLM-guided formula ranking. Returns the driver's exit code.
///
/// Usage:
///   formula_workbench --suggest-formulas data.csv [--library mine.json]
///
/// The C++ side dumps the built-in FormulaLibrary, or the one given, as JSON and pipes
/// it into the driver's stdin; the driver constructs a prompt and
/// calls the Anthropic API. Exits 2 on missing ANTHROPIC_API_KEY or
/// anthropic SDK.
std::optional<int> runSuggestFormulasCli(int argc, char** argv);

/// @brief Emit dumpLibraryJsonString(library) to stdout (``--dump-library``).
void dumpLibraryJson(const FormulaLibrary& library);

/// @brief The text ``--dump-library`` writes: each formula whole, so
/// ``--export-glsl`` loads it (3D_E-0995), plus the metadata fields earlier
/// dumps carried. The export banner's library hash is taken over it.
std::string dumpLibraryJsonString(const FormulaLibrary& library);

/// @brief ``--dump-library [<library.json>...]``: prints the built-in library
/// with the formulas of each file added, or in place of their namesakes.
/// Returns 1, with no JSON printed, when a file cannot be used in full; 2 for
/// an unknown flag.
std::optional<int> runDumpLibraryCli(int argc, char** argv);

/// @brief 3D_E-0009 — headless GLSL export for an external Vulkan project.
/// Returns the process exit code when ``--export-glsl`` is handled, or
/// ``std::nullopt`` if the GUI should start normally.
///
/// Usage:
///   formula_workbench --export-glsl [<library.json>] --out <dir> [--tier full|approx]
///                     [--prefix <P>]
///
/// ``--prefix P`` goes before every emitted function name, safe-math function
/// and include guard (3D_E-0979). Any other argument is refused.
///
/// With no ``<library.json>`` the built-in library is exported; with a path it
/// is loaded strictly (size-capped, parse errors surfaced, hostile names
/// rejected — AUDIT §H11). Writes ``<dir>/<formula_name>.glsl`` per formula
/// (safe-math prelude + provenance banner) plus a combined ``formulas.glsl``,
/// name-sorted for deterministic git diffs.
std::optional<int> runExportGlslCli(int argc, char** argv);

/// @brief Runs a folder of reference cases (reference_harness.h) without a
/// window, so another project's build can refuse a formula that drifted.
///
/// Usage:
///   formula_workbench --run-reference-cases <dir> [--library <library.json>]
///
/// Every ``*.json`` in ``<dir>`` runs, in name order, against the built-in
/// library or the one given, which is loaded strictly. Prints a line per case
/// and why each failure failed. Returns 0 when all pass, 1 when one fails or
/// none could be read, 2 for wrong arguments, and ``std::nullopt`` when the
/// flag is absent.
std::optional<int> runReferenceCasesCli(int argc, char** argv);

/// @brief Serialise a FormulaLibrary's metadata (no expressions) to a JSON
/// string. Exposed so the GUI's Suggestions
/// panel (§3.6 GUI) can pipe it through to ``llm_rank.py`` without
/// writing to stdout.
std::string libraryToJsonString(const FormulaLibrary& library);

/// @brief Captured output of a Python driver invocation.
///
/// ``exit_code`` is the driver's exit status, or ``-1`` on spawn /
/// pipe failure — in which case ``error`` carries a short
/// explanation. ``stdout_text`` holds whatever the driver printed
/// to stdout (trimmed of trailing null bytes but NOT whitespace).
struct CapturedDriverOutput
{
    int exit_code = -1;
    std::string stdout_text;
    std::string error;
};

/// @brief The Suggestions panel's error text for a finished
/// ``llm_rank.py`` run, or an empty string when the run succeeded.
///
/// The driver's own message goes to the terminal, not to us, so the text
/// is chosen from the exit code: 2 is a missing ANTHROPIC_API_KEY or
/// `anthropic` SDK; 1 is a dataset the driver refused or a failed request.
std::string llmRankFailureMessage(const CapturedDriverOutput& result);

/// @brief The "Discover via PySR" panel's error text for a finished
/// ``pysr_driver.py`` run, or an empty string when the run succeeded.
///
/// Exit code 2 has two causes the panel cannot tell apart: the driver
/// returns it when `pysr` cannot be imported, and Python's argparse exits
/// with it when it refuses the arguments.
std::string pysrFailureMessage(const CapturedDriverOutput& result);

/// @brief Handle to a running Python driver child process.
///
/// Returned by ``spawnDriverProcess`` so streaming consumers
/// (W2 ``AsyncDriverJob``) can pump stdin, read stdout
/// incrementally, send signals, and reap. On failure, ``pid`` is
/// negative and ``error`` holds the reason; callers must NOT read
/// from or close the file descriptors in that case (they're -1).
///
/// Caller owns the lifecycle: write ``stdin_fd`` then close it,
/// read ``stdout_fd`` until EOF then close it, and waitpid on
/// ``pid`` to reap. The child leads a process group of its own: signal the
/// group (``kill(-pid)``) to reach what it started as well. It gets SIGTERM
/// when the thread that spawned it ends. ``AsyncDriverJob::m_worker`` does exactly
/// this on a background thread; ``runDriverCaptured`` does it
/// synchronously on the caller's thread.
struct DriverProcess
{
    int pid       = -1;   ///< Real type is pid_t; int avoids pulling <sys/types.h> into callers.
    int stdout_fd = -1;   ///< Read end of the child's stdout pipe.
    int stdin_fd  = -1;   ///< Write end of the child's stdin pipe, or -1 when no stdin requested.
    std::string error;    ///< Populated when pid == -1.
};

/// @brief Fork+exec a Python driver, returning a handle the caller
///        drives. See ``DriverProcess`` for ownership semantics.
///
/// This is the low-level primitive that both ``runDriverCaptured``
/// (synchronous) and ``AsyncDriverJob`` (streaming + cancellable)
/// build on. Extracted in 1.11.0 so the async path can expose the
/// child PID without duplicating the fork+exec boilerplate.
DriverProcess spawnDriverProcess(
    const std::string& script,
    const std::vector<std::string>& argv,
    bool wantStdin);

/// @brief As spawnDriverProcess, for any program: @a command is its name
///        (looked up on PATH) and its arguments. A program that cannot be
///        started shows as exit code 127.
DriverProcess spawnCommandProcess(const std::vector<std::string>& command,
                                  bool wantStdin);

/// @brief Writes all of @a contents to @a fd, a driver's stdin.
/// @return False when it could not: the driver may have ended without reading
///         it, which its exit code then explains. Does not raise SIGPIPE.
bool writeToPipe(int fd, const std::string& contents);

/// @brief Locate a Python driver script (install / source).
/// Returns an empty string when not found. Exposed so GUI paths
/// can emit a precise "install the driver" error before spawning.
std::string findDriverScriptPath(const char* name);

/// @brief The data as CSV text that loadCsvDataset reads back unchanged: every
///        variable in name order, then ``observed``. A variable a point does
///        not have is written as 0.
std::string datasetToCsv(const std::vector<DataPoint>& data);

/// @brief Writes @a contents to a new file only the current user can read
///        (mode 0600, created exclusively) and returns its path, or an empty
///        string on failure. Lives under $XDG_RUNTIME_DIR when that names a
///        folder, else the system temp folder. The caller deletes it.
///        @a stem and @a extension (with its dot) shape the file name.
std::string writePrivateTempFile(const std::string& stem,
                                 const std::string& extension,
                                 const std::string& contents);

} // namespace Vestige
