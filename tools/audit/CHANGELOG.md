# Changelog

All notable changes to the Audit Tool are documented in this file.

## [3.0.0] - 2026-12-28

A major version: a script that calls the web UI's `/api` routes must now send a token, and an audit that crashes or cannot start exits 3 where it exited 1 or 2.

### Security

- **The web UI answers only the browser tab that opened the address it printed.** The address holds a token, new at each start. The page sends it in a request header and never as a cookie, which a browser would also send to another program's port. A script sends it as `X-Audit-Token`. (3D_E-1681)
- **No output quotes a line that holds a password or key.** The report, JSON, SARIF, HTML, web page and console say where the secret is, and hide its text, a compiler's or cppcheck's message about that line included. A resolved finding from an older results file is listed without the code it quoted. A built-in list of rules decides what counts, together with the config's own `secrets` rules, whichever preset is chosen; a config without such rules hides keys too. (3D_E-1687)
- **`--patterns security` and a config made by `--init` look for passwords and keys in every language**, not in C++ only, and in single quotes too. (3D_E-1687)

### Fixed

- **Rules that look for quoted text can match**: such a rule sets `search_strings: true`. Before, the text in quotes was blanked first, so hardcoded passwords were never found. (3D_E-1678)
- **An analyser that dies, a crashed test and a missing test are all reported.** (3D_E-1688)
- **An excluded folder is matched under the project only**, also when the compiler prints paths from the build folder, as Meson's does. (3D_E-1688)
- **The report names failed tests and build errors, and lists every finding it counts.** (3D_E-1680)
- **Regenerating a config keeps every version it replaces**, each later one as a dated `.bak` file. (3D_E-1682)
- **A source folder that does not exist, or a project with no source files, is NOT CHECKED**, and an empty config section keeps its defaults. `source_dirs` may name a source file, and `--init` does so for one in the project root. (3D_E-1683)
- **Adding a suppression never joins it to the line before.** (3D_E-1684)

### Changed

- **A broken audit exits 3, never a findings code**, and `--ci` gives the same code with `--json` as without. That includes a missing Python package and an error in the tool itself. (3D_E-1660)

### 2026-12-28 Changed — the project's own linters read this folder cleanly

- **ruff, bandit and semgrep report nothing new here.** Each false positive is marked on its line or in `ruff.toml`, with its reason. No behaviour changes. (3D_E-1350, 3D_E-1351, 3D_E-1359)

### 2026-12-23 Fixed — A run that did not check something no longer reads as clean

- **A check that fails, crashes, times out or has no tool is listed as NOT CHECKED in the report, HTML, SARIF, JSON and CI annotations, and the run exits 3.** Deliberate caps and skips are listed without changing the exit code. (3D_E-1128, 3D_E-1260)
- **A CVE is judged affected, unaffected or unknown.** All-versions entries count as affected, versions such as 1.0.0-rc1 and 3.4 compare correctly, and unknown is labelled as needing a look. (3D_E-1091, 3D_E-1130)
- **A failed or rate-limited NVD query is an error, never cached as no vulnerabilities.** (3D_E-1092)
- **A corrupt statistics file is copied aside and reported before anything replaces it.** (3D_E-1129)
- **Failed web searches and a missing search library are reported; NVD runs without them.** (3D_E-1093)
- **Nightly full audit fails when it is incomplete, and the audit tool's tests run in CI and in the local gate.** (3D_E-1260, 3D_E-1305)
- **The web UI gives each open page every event, ends a stopped run as cancelled, shows what was not checked and the uniform, include and complexity results, and reads reports from the last run's config.** (3D_E-1260, 3D_E-1261)
- **The web UI refuses missing paths and wrongly typed input, and keeps the first backup of a config it overwrites.** (3D_E-1262)
- **`--init` keeps Tier 6 on and refuses to overwrite a config without `--force`.** (3D_E-1260, 3D_E-1324)
- **An `else if` body now nests like an `else` body, so some cognitive-complexity scores rise.** (3D_E-1324)
- **The `build.sanitizer` config key is gone; nothing read it.** (3D_E-1324)
- **Tests that passed with their behaviour broken now fail.** (3D_E-1304, 3D_E-1305)

### 2026-12-05 Security — Text from files and the web stays text

- **Names from the scanned project are escaped on the Stats tab**, and a report's file name reaches the History tab's View button as data, not inside script. (3D_E-1261)
- **The Research tab links only `http` and `https` addresses.** (3D_E-1262)
- **CI annotations escape file names and titles as GitHub requires**, so a name with a line break cannot add a second command. (3D_E-1260)
- **Search results go into the report on one line each, under a note that they are untrusted**, and the Agent Playbook says to read them as data. (3D_E-1261)
- **The web UI checks the suffix of the file a link points at**, so a `.yaml` or `.md` link cannot expose or overwrite another file. (3D_E-1262)
- **Each NVD query closes its connection.** (3D_E-1262)

### 2026-12-05 Security — The audit web page answers only its own page

- **The web UI refuses a request not addressed to `127.0.0.1:5800` or `localhost:5800`, and a state change (POST, PUT) whose Origin is not that page.** A web page that pointed its own host name at this machine could otherwise rewrite the config and start a run. (3D_E-1023)

### 2026-11-19 Fixed — stale proposals file, TypeScript detection, projects below a `build` folder

- **A run with nothing to propose deletes `.audit_propose_fixes.md`.** The file was only ever written, so `--propose-fixes-show` could print an older run's proposals as the latest. (3D_E-0874)
- **A project with both `tsconfig.json` and `package.json` is detected as TypeScript.** `package.json` was checked first, so every TypeScript project came out as JavaScript. (3D_E-0874)
- **The CMake dependency scan works for a project checked out below a folder named `build`, `out` or `external`.** Those names are now matched only inside the project, so such a project no longer has every `CMakeLists.txt` skipped. (3D_E-0874)

### 2026-11-04 Fixed — A capped build or test log keeps its last lines

- **Output past the 64 MB cap now keeps its start and its end, with a line saying how much of the middle was cut.** The old cap kept only the start, so the test summary at the end, which tier 1 reads, was lost. `run_shell_cmd` is now capped as `run_cmd` was. (3D_E-0864)

### 2026-11-01 Security — The audit web page escapes quotes in config values

- **A project config with a quote in its name or build command can no longer inject markup into the config builder page.** (3D_E-0846)

### Fixed — `_deep_merge` corrupted module-level `DEFAULTS` for the process (2026-08-31)

`_deep_merge(base, overlay)` did `result = dict(base)` — a **shallow** copy.
Any key the overlay did not mention still pointed at `base`'s own nested
dict, so `_detect_tools(raw)` mutated `lib.config.DEFAULTS` in place, and
every later `load_config()` in the same process started from the corrupted
defaults. `base` is now deep-copied.

This was surfacing as an order-dependent test failure:
`TestDetectTools::test_cppcheck_found` passed alone and failed inside
`test_config.py`, because an earlier test's `_detect_tools` call had already
flipped `DEFAULTS["static_analysis"]["cppcheck"]["enabled"]` to `False`. The
suite goes 869 passed / 1 failed → **870 passed**.

### Fixed — NVD key-validation leaked its HTTP response (2026-08-31)

`validate_api_key` bound `urllib.request.urlopen(...)` to a name it never
used and never closed, leaking the socket until GC. Now context-managed.

### Fixed — a log handler swallowed every failure silently (2026-08-31)

`QueueLogHandler.emit` ended in `except Exception: pass`, against the
project's own no-`except: pass` rule. It now calls `self.handleError(record)`
— the stdlib route, which honours `logging.raiseExceptions` so the failure is
visible in development and quiet in production.

### Removed — dead code found by `ruff` and `shellcheck` (2026-08-31)

Nothing here changes behaviour; each item computed a value nothing read.

- `tier4_cognitive.py` detected an `indent_unit` that no line in the file
  ever consumed — eight lines of an abandoned approach, since the analyser
  tracks nesting through `control_stack` instead. Its `next_name` /
  `next_line` unpack was also discarding both names.
- `tier4_deadcode.py` iterated `.items()` in three places using only the
  value; now `.values()`.
- `web/app.py` probed for `lizard` with a `try: import` whose result was
  unused, while every neighbouring probe is a one-line
  `shutil.which(...) is not None`. Now `importlib.util.find_spec`, matching
  the surrounding shape.
- 63 unused imports and empty f-strings across `lib/` and `tests/`.
- `scripts/final_launch_sweep.sh` computed a `prior_snapshot` that nothing
  read, inside a `for f in $(ls -1t ...)` loop; both the unused variable and
  the fragile `ls` iteration went with it.

### Fixed — `apply_no_color`'s `env` parameter was typed too narrowly (2026-08-31)

It was annotated `dict[str, str] | None` and then assigned `os.environ`,
which is an `os._Environ`, behind a `# type: ignore[assignment]`. `pyright`
consequently could not narrow the parameter and reported two spurious
`None`-access errors. Annotated `MutableMapping[str, str] | None`, which
genuinely covers both `os.environ` and the dicts the tests pass; the ignore
comment is gone.

### Fixed — Tier 1 CI gate false-positive on test build-guard `#error`s (2026-06-17)

The push-triggered CI Tier 1 gate had been red since 2026-06-10: cppcheck
preprocesses the test sources **without** the fixture-dir macros the CMake test
target injects (`VESTIGE_LOCALIZATION_DIR`, `VESTIGE_SHADER_DIR`, …), so the
`#ifndef … #error` build-guards in `test_localization_service.cpp` and
`shader_parity_helpers.cpp` fired as a HIGH-severity `preprocessorErrorDirective`
— and `get_exit_code` fails on any HIGH. Defined those six `VESTIGE_*_DIR`
macros in the cppcheck `args` (as the real build does), so cppcheck analyses the
code as it actually compiles. Same mechanism already used for the GTest macro
defines — a config correction, not a suppression.

## [2.19.0] - 2026-06-01

### Added — Phase 3 propose-fix layer (audit self-learning loop)

Phase 3 of the three-phase self-learning loop. Where Phase 2 *silences* a
pure-noise rule by demoting its severity, Phase 3 proposes a *surgical* fix
for rules that are noisy but still produce real hits: it mines the rule's
false-positive matched-text set for a common identifier or namespace signature,
and suggests an `exclude_pattern` addition that would drop the FP class while
keeping the real findings. Advisory only — output is written to
`.audit_propose_fixes.md`; the tool never edits config automatically.

- **`lib/stats.py` — `compute_proposals()`** — gates on history (`min_runs`
  runs, `min_hits` total, `noise_threshold` ≥ 0.5), collects the current run's
  suppressed tier-2 findings by rule, and mines common signatures via
  `_mine_signatures()`. A signature is a token or namespace prefix appearing in
  ≥60 % of the rule's current-run false positives and not already matched by
  the rule's `exclude_pattern`. Namespace-qualified tokens expand to general
  prefixes (`tinygltf::Image` → `tinygltf::`) so a suggestion drops the whole
  FP class, not one case. Redundant specific tokens are pruned when a more
  general prefix is already in the kept set.
- **`lib/stats.py` — `render_proposals_markdown()`** — renders the proposal
  list as a maintainer-facing markdown report with evidence samples and a
  suggested `exclude_pattern` value ready to paste into `audit_config.yaml`.
- **`lib/config.py` — `propose_fixes:` config block** — policy configurable
  with the same shape as `auto_demote:`: `enabled`, `min_runs`, `min_hits`,
  `noise_threshold`, `min_fp`, `min_support`, `min_support_count`,
  `max_signatures_per_rule`, `max_rules`, `min_token_len`, `output_file`.
- **`lib/runner.py` — pipeline wiring** — Phase 3 runs right after stats are
  persisted and before `filter_suppressed()`, so the FP matched-text is still
  in hand. Writes `.audit_propose_fixes.md` when proposals are found; tolerates
  exceptions (stats-layer sidecar pattern) so a bug never breaks the main run.
- **`audit.py` — `--propose-fixes-show`** — mirrors `--self-triage`: prints
  the latest `.audit_propose_fixes.md` and exits.
- **`tests/test_propose_fixes.py`** — 20 tests covering all policy gates,
  signature-mining heuristics (support fraction, min_support_count, stopwords,
  existing-exclude skip, min_token_len, namespace-prefix generalisation,
  redundant-token pruning), output ordering, and markdown rendering. All 870
  audit tests green.

## [2.18.0] - 2026-04-27

### Fixed — gtest-macro syntax errors gating CI on test files

The Tier 1 audit step failed with exit code 1 on every push since the
fixture-style test files landed (`test_audio_engine_sandbox.cpp`,
`test_path_sandbox.cpp`, `test_resource_manager_sandbox.cpp`,
`test_cube_loader_hardening.cpp`, `test_entity_serializer_depth_cap.cpp`,
`test_gltf_bounds_checks.cpp`, `test_gltf_fs_sandbox.cpp`,
`test_lip_sync_sandbox.cpp`, `test_obj_mtl_warning.cpp`, plus a
deliberate-UB test in `test_system_registry.cpp`). 9 of the 10 gating
findings were spurious cppcheck `[syntaxError]` reports caused by
cppcheck's parser being unable to understand `TEST_F(...)` /
`TEST(...)` / `TEST_P(...)` / `TYPED_TEST(...)` macros without seeing
their definitions. Adding the gtest headers made the situation worse
(cppcheck struggles with gtest internals too).

**Root-cause fix:** four `-D` flags in `audit_config.yaml`'s cppcheck
arg list teach cppcheck what the macros expand to:

```yaml
-DTEST_F(a,b)=void\ a##b()
-DTEST(a,b)=void\ a##b()
-DTEST_P(a,b)=void\ a##b()
-DTYPED_TEST(a,b)=void\ a##b()
```

cppcheck now successfully parses test bodies (and *would* find a real
issue if one existed there), instead of bailing on the macro line.
The remaining `[nullPointer]` finding at
`test_system_registry.cpp:843` is a deliberate UB pattern in a
fixture (`Engine* fakeEngine = nullptr; registry.initializeAll(*fakeEngine);`)
that MockSystem stores but never dereferences; suppressed inline with
a sentinel comment naming the constraint and the refactor that would
remove the suppression (real Engine instantiation requires GL +
audio + physics contexts that the headless CI runner cannot stand
up). Local Tier 1 audit now exits 0; previous run exited 1 with 10
gating findings.

## [2.17.0] - 2026-04-21

### Changed — three more clang-tidy checks disabled (identifier-length + magic-numbers)

Follow-up to 2.16.0. Once braces-around-statements was suppressed, a
new wave of annotations surfaced. Two categories:

**Permanent suppression (pure style noise):**

- **`readability-identifier-length`** — wants every identifier ≥3
  chars. Flags universal C++ idioms: loop counters (`i`/`j`/`k`),
  math locals (`x`/`y`/`z`/`s`/`t`), standard abbreviations
  (`Hz`/`ts`/`it`), iterators. No major C++ style guide enforces
  this blanket rule. CODING_STANDARDS.md §2 Variables now documents
  the permitted short-identifier idioms.

**Hybrid adoption (same model as braces / trailing-return):**

- **`cppcoreguidelines-avoid-magic-numbers`** and
- **`readability-magic-numbers`** — genuinely useful for business-
  logic values but flag every numeric literal including legitimate
  math / graphics constants (matrix strides 9 / 12, obvious ratios
  0.5 / 0.25, small dimension counts). Default ignore list is too
  narrow. Apply named constants for **business-logic** values
  (safe-preset multipliers, game-tuning scalars) but accept inline
  literals for **obvious-context math / graphics** values. The
  check fires both, so the blanket version drowns the genuine
  cases. Applied in new code, gradually during edits, never forced
  codebase-wide.
  
  Fresh site fixed in this same commit:
  `post_process_accessibility.cpp` — the `0.5f` I introduced in
  2026-04-21's fog-foundation commit (54e6a05) is now named
  `SAFE_PRESET_FOG_INTENSITY` in a file-local anonymous namespace.
  This is the template for how future edits should treat
  business-logic literals.

CODING_STANDARDS.md gains a new §2 "Magic Numbers — Named Constants
for Business Logic" section with ✓/✗ examples and explicit
exceptions.

Updated the same three config sites:
- `tools/audit/lib/config.py`
- `tools/audit/lib/auto_config.py`
- `tools/audit/audit_config.yaml`

Each exclusion is annotated at the call site with the reason.

### Meta

Cleans up every clang-tidy annotation that surfaced in CI run
24711430010. The next run should be annotation-free for the audit
Tier 1 job.

## [2.16.0] - 2026-04-21

### Changed — four more clang-tidy checks disabled

Follow-up to 2.15.0. Post-`modernize-use-trailing-return-type`, the
audit run surfaced four more checks that were previously hidden
behind the 664-finding flood. After the same community-consensus /
best-practice analysis as 2.15.0:

- **`modernize-return-braced-init-list`** disabled. Stylistic
  preference for `return {x, y, z}` over `return Type(x, y, z)`;
  community is split, the project keeps explicit types.
- **`readability-uppercase-literal-suffix`** disabled. Wants `1.0F`
  over `1.0f`. Pure noise — lowercase `f` is universal in real C++.
- **`bugprone-easily-swappable-parameters`** disabled. Flags any two
  adjacent same-type parameters as a caller-swap risk. Extremely
  high FP rate — signal hides in the noise. Re-evaluate when LLVM
  upstream improves the heuristic.
- **`readability-braces-around-statements`** disabled (hybrid
  adoption). The *policy* is braces-always (CODING_STANDARDS.md §3
  Brace Style documents the goto-fail rationale), but enforcement
  follows the same hybrid model as 2.15.0's trailing-return rule:
  suppress the blanket check, adopt the pattern in new code and
  opportunistically during edits, never force a codebase-wide
  rewrite. Attempted bulk `clang-tidy --fix` produced ugly
  `if (x) { stmt;\n}` single-line braces violating Allman style;
  running `clang-format` to repair it triggered a ~20k-line diff
  across 133 files (the full sweep that `.clang-format` deliberately
  defers). Reverted both passes. Re-enable the clang-tidy check
  once the unbraced sites have been cleaned up through the hybrid
  adoption path or a future dedicated clang-format sweep — not
  blocking on either.

Updated the same three config sites:
- `tools/audit/lib/config.py`
- `tools/audit/lib/auto_config.py`
- `tools/audit/audit_config.yaml`

Each exclusion is annotated at the call site with a one-line reason
and a pointer to `CODING_STANDARDS.md` for the project convention.

`CODING_STANDARDS.md` §3 "Brace Style" documents braces-always as
style guidance for new code with an explicit "gated on bulk sweep"
note so reviewers know enforcement isn't automatic today.

### Meta

Cleans up every remaining clang-tidy annotation that surfaced in CI
run 24709674848 after 2.15.0 suppressed the trailing-return flood.
Three are genuinely noise (suppressed permanently); one
(braces-around-statements) is a deferred bulk cleanup that needs to
happen alongside a full clang-format pass.

## [2.15.0] - 2026-04-21

### Changed — disable `modernize-use-trailing-return-type` in clang-tidy configs

The 664 findings that `modernize-use-trailing-return-type` produces
against the engine are noise against Vestige's established convention
(classical return types everywhere except templates / lambdas / nested-
type scoping — see `CODING_STANDARDS.md` §2). The rule is also the
most controversial in `modernize-*`: LLVM, Chromium, Unreal, Godot,
and Folly all leave it off. Enforcing it would rewrite every function
declaration in the engine for zero benefit, lock the project into
trailing-return as mandatory, and break git blame on a massive diff.

Updated three config sites:

- `tools/audit/lib/config.py` — default clang-tidy checks now
  `"bugprone-*,performance-*,modernize-*,-modernize-use-trailing-return-type"`.
- `tools/audit/lib/auto_config.py` — same exclusion in the C++
  language profile used by `audit init`.
- `tools/audit/audit_config.yaml` — same exclusion in the shipped
  default config (which also had `readability-*` +
  `cppcoreguidelines-*`).

The rest of `modernize-*` stays active — `use-nullptr`,
`use-override`, `use-auto`, `use-emplace`, `deprecated-headers`,
`loop-convert`, etc. all continue to fire.

`CODING_STANDARDS.md` §2 now documents the project convention
("classical by default, trailing where it helps") with the three
cases where trailing-return is legitimately useful: templates with
dependent returns, lambdas, nested-type scoping.

### Meta — CI annotation reduction

Resolves the one `clang-tidy` annotation surfacing in every recent CI
run (`modernize-use-trailing-return-type` fired against
`engine/animation/animation_clip.cpp:13` and 663 other locations but
only one surfaced in the CI annotation list at a time).

## [2.14.1] - 2026-04-20

### Fixed — `c_style_cast` false positives (parameter decls, function-pointer types)

The tier-2 `c_style_cast` regex was firing on two patterns that look
like `(type)` but aren't casts. During the 2026-04-20 audit all 19
Memory-Safety matches were FPs of these shapes:

1. **Parameter decls with commented-out names.**
   `void RigidBody::update(float /*deltaTime*/)` — the `skip_comments`
   preprocessor strips `/*deltaTime*/` first, leaving `(float )`,
   which matched `\(\s*float\s*\*?\s*\)`. 7 hits across `rigid_body`,
   `camera_component`, `first_person_controller`, `model_viewer_panel`, etc.
2. **Function-pointer type syntax.**
   `using EasingFunc = float (*)(float);` — the trailing `(float)` in
   the signature matched the same pattern. 1 hit in `easing.cpp`,
   plus similar shapes elsewhere.

**Fix:** require the closing `)` to be followed by an operand-start —
identifier, nested `(`, unary operator, or signed-number prefix —
using the suffix `\s*[A-Za-z_(+\-!~]`. Real casts are *always* applied
to something, so keying on operand-start eliminates both FP classes
without losing `(int)x` / `(float)-1` / `(int)(expr)` signal. Verified
6/6 real-cast samples still match and 5/5 parameter/function-pointer
samples now miss. Tier-2 total for Vestige dropped 231 → 212 with zero
lost signal.

## [2.14.0] - 2026-04-19

### Added (Batch 7 detector rules — final close-out from 2.12.0/2.13.0 queue)

Three new tier-4 detectors, closing out the last queued items from
`AUDIT_TOOL_IMPROVEMENTS.md` "Still queued (audit 2.14.0+)" — ideas
#18, #25, and #28. Each needed a different shape of analysis (loop-aware
scan, cross-file grep, token-shingle hashing) that didn't fit as a
one-line tier-2 regex.

- **`per_frame_heap_alloc`** (`lib/tier4_per_frame_alloc.py` ·
  `PerFrameAllocResult`, severity **MEDIUM** in-loop / **LOW** otherwise,
  category `performance`) — detector **#18**. Walks every C++ function
  whose name matches one of the configured per-frame patterns
  (default: `render`, `draw`, `update`, `onframe`, `onupdate`, `tick`)
  and flags heap allocations inside the body. Tracks brace-balanced
  loop nesting so allocations inside `for`/`while`/`do` get MEDIUM
  while non-loop allocations get LOW. Allocation kinds detected: `new`,
  `std::make_unique`, `std::make_shared`, sized `std::vector` ctor,
  sized `std::string` ctor, and the `"..." + std::to_string(...)`
  string-concat pattern. Honours `// ALLOC-OK` and `// per-frame-ok`
  reviewer-ack markers and skips `static const` / `static inline`
  one-shot initialisers.

- **`dead_public_api`** (`lib/tier4_dead_public_api.py` ·
  `DeadPublicApiResult`, severity **LOW**, category `dead_code`) —
  detector **#25**. Scans every public header for class/struct
  definitions and free-function declarations, then greps the full
  source corpus for word-bounded matches. Symbols whose total
  occurrence count is ≤ 1 (only the declaration itself) are flagged as
  candidates for removal. Built-in name blocklist skips noisy verbs
  (`init`/`run`/`begin`/`end`/`size`/...) and short identifiers (< 4
  chars). Extra blocklist entries can be added via
  `tier4.dead_public_api.name_blocklist`.

- **`token_shingle_similarity`** (`lib/tier4_token_shingle.py` ·
  `TokenShingleResult`, severity **LOW**, category `duplication`) —
  detector **#28**. Tokenises each source file (comments and string
  literals stripped), hashes overlapping K-token windows (default
  K=7), and reports file pairs whose Jaccard similarity exceeds
  `similarity_threshold` (default 0.6). Complements the existing
  line-based `tier4_duplication` Rabin-Karp scan — catches
  near-duplicates that the line-aligned scan misses (reflowed
  formatting, copy-pasted bodies whose statement boundaries shifted).

All three plug into `tier4_stats.py` alongside the existing tier-4
submodules; their output is exposed on `AuditData.per_frame_alloc`,
`AuditData.dead_public_api`, `AuditData.token_shingle`. 45 new unit
tests in `tests/test_tier4_{per_frame_alloc,dead_public_api,token_shingle}.py`.

Smoke run against the engine codebase produces sane volume:
- per_frame_alloc: 63 findings across 238 per-frame functions
- dead_public_api: 4 dead / 2398 public symbols (~0.17%)
- token_shingle: 5 similar pairs across 597 files

### Updated

- `AUDIT_TOOL_IMPROVEMENTS.md` — ideas #18, #25, #28 moved from "Still
  queued" to shipped. The 2026-04-19 detector-ideas list is now fully
  closed out.

## [2.13.0] - 2026-04-19

### Added (Batch 6 detector rules — queue close-out from 2.12.0)

Three new tier-4 detectors, closing out ideas #10, #26, and #27 from
`AUDIT_TOOL_IMPROVEMENTS.md` "Still queued (audit 2.13.0+)". These
needed either multi-line window analysis or cross-file grep logic and
didn't fit as one-line tier-2 regex rules, which is why they deferred
from 2.12.0.

- **`file_read_no_gcount`** (`lib/tier4_file_read_gcount.py` ·
  `FileReadGcountResult`, severity **MEDIUM**, category `bug`) —
  detector **#10**. Flags `stream.read(buf, N)` call-sites with no
  `.gcount()` / `.good()` / `.fail()` / `.eof()` reference in the
  following N-line window (default 20, configurable via
  `tier4.file_read_gcount.window_lines`). Binary reads on
  `std::istream` silently truncate on short reads; without one of
  those post-checks the caller operates on stale buffer memory.
  Excludes `.read_text()`, `fs::read`, `std::filesystem`, the
  rule-source files (`auto_config.py`, `tier2_patterns.py`, this
  detector itself), and `.read(` tokens sitting inside double-quoted
  string literals (avoids flagging embedded Python snippets passed
  to subprocesses, e.g. the `sys.stdin.read()` payload in
  `tests/test_async_driver.cpp`).

- **`dead_shader`** (`lib/tier4_dead_shaders.py` · `DeadShaderResult`,
  severity **LOW**, category `dead_code`) — detector **#26**. Flags
  `.glsl` files under `shader_dirs` whose basename does not appear as
  a substring anywhere in the `source_dirs` corpus. Substring match,
  not regex — this is deliberate to avoid the 2026-04-19 FP where
  `ssr.frag.glsl` was incorrectly flagged because its only reference
  was via `shaderDir + "ssr.frag"`. The detector now accepts
  `ssr.frag.glsl`, `ssr.frag`, **or** `ssr` as evidence of use.

- **`missing_copyright_header`** (`lib/tier4_copyright.py` ·
  `CopyrightResult`, severity **LOW**, category `copyright`) —
  detector **#27**. Verifies every source file's first 3 lines
  (shebang-adjusted: shifts to lines 2–4 when line 1 starts with
  `#!`) contain a `Copyright (c) <YEAR> <NAME>` line and an
  `SPDX-License-Identifier` line. Accepts `//`, `#`, and `--`
  comment tokens so C/C++, GLSL, Python, shell, CMake, Lua, and SQL
  are all covered. Exempts `__init__.py` (package markers commonly
  empty) and non-`CMakeLists.txt` `.txt` files.

All three plug into `tier4_stats.py` alongside the existing tier-4
submodules; their output is exposed on `AuditData.file_read_gcount`,
`AuditData.dead_shaders`, `AuditData.copyright_audit`. 35 new unit
tests in `tests/test_tier4_{file_read_gcount,dead_shaders,copyright}.py`.

### Updated

- `AUDIT_TOOL_IMPROVEMENTS.md` — ideas #10, #26, #27 moved from "Still
  queued" to shipped. Remaining queued items (#18 per-frame-heap-alloc,
  #25 dead-public-API cross-repo grep, #28 DRY token-shingle hashing).

## [2.12.0] - 2026-04-19

### Added (Batch 5 detector rules — from 2026-04-19 audit report)

Six new tier-2 regex detectors, all sourced from the 2026-04-19 manual
audit's "30 consolidated ideas" list. Each rule's original finding
would have been caught had the rule existed at the time.

- `json_parse_no_size_cap` (medium) — detector #8. Flags
  ``json::parse(<identifier>)`` when the line doesn't mention
  ``JsonSizeCap`` / ``loadJsonWithSizeCap`` / ``file_size``. Folds
  call sites into the new ``Vestige::JsonSizeCap`` helper. Fires on
  H4 (scene loader), M17–M23, and M26 JSON loaders.
- `text_load_no_size_cap` (medium) — detector #16. Flags the
  ``stream << file.rdbuf()`` idiom used for reading text assets.
  Excludes the ``loadTextFileWithSizeCap`` helper path. Caught the
  shader-loader finding (M26 shader.cpp).
- `uniform_long_literal` (low) — detector #19. Flags shader
  ``set*("u_...")`` calls with literal names ≥16 chars, which defeat
  libstdc++'s small-string-optimization threshold and heap-allocate
  per call. Use the ``string_view`` overload or pre-cache a
  ``const char*``. Caught H6, H7, M31, M32.
- `string_concat_to_string_in_loop` (low) — detector #20. Flags
  ``"..." + std::to_string(i)`` patterns; the caller should be
  checked for a hot-path ``for`` loop.
- `eventbus_subscribe_this` (low) — detector #1. Flags
  ``m_eventBus.subscribe<T>([this] ...)`` — a prompt to manually
  verify the owning class's destructor unsubscribes. Caught M9
  (``Renderer`` was subscribed but not unsubscribed).
- `gamepad_axis_no_clamp` (low) — detector #15. Flags
  ``state.axes[GLFW_GAMEPAD_AXIS_*]`` reads that don't mention
  ``clamp`` or ``isfinite`` on the same line. Caught M28.

10 new unit tests under ``TestCppAudit202604019Rules`` exercise each
rule's positive + exclude paths.

### Updated

- `AUDIT_TOOL_IMPROVEMENTS.md` — Batch 5 entries moved from "queued"
  to "shipped". Remaining ideas (per-frame-heap-alloc detector,
  state-machine predicate audit, dead-public-API cross-repo grep,
  DRY token-shingle hashing) still queued as audit 2.13.0+ work.

## [2.11.0] - 2026-04-18

### Added (triage-noise close-out — tasks A1, A2, A3)

Closes the three deferred items from the 2026-04-16 `ants-audit`
triage that wouldn't have bitten Vestige's current config but made
the tool misbehave when pointed at arbitrary projects. All three
shipped together because they share the "make tier-2 behave on
Python codebases" theme.

**A1 — rule-source file exclusion** (`tier2_patterns.py`). The
previously-declared-but-never-read `project.exclude_file_patterns`
config key is now honoured (basename glob match). A built-in
exclusion for `auto_config.py` is also applied unconditionally —
it's the audit tool's own rule-source file, and the noise pattern
(description strings self-matching the rules they describe) is
inherent, not a config mistake. A project that ships its own
`auto_config.py` gets the same protection for free. Skipped files
are logged at INFO so the exclusion is never silent.

**A2 — `skip_comments` now understands Python and shell syntax**
(`tier2_patterns._classify_line_python`). The C/C++ classifier
handled `//` and `/* */`; it didn't handle `#` comments or
triple-quoted strings, so `skip_comments: true` silently did
nothing on `.py` / `.sh` / `.yaml` / `.toml` / `.cfg` files. The
new Python classifier masks `#` comments, single-quoted strings,
and triple-quoted strings (multi-line state carried across lines
via a `(inside_triple, quote_char)` tuple). `_scan_file` dispatches
by file extension — `.py / .pyi / .pyx / .sh / .bash / .zsh / .yaml
/ .yml / .toml / .ini / .cfg / .rb` get the Python path; everything
else keeps the C/C++ path.

**A3 — `utils.enumerate_files` prefers `git ls-files` when
available.** Parallels the Ants-side rule fix shipped on
2026-04-17. When the root is a git checkout, enumeration defers to
`git ls-files --cached --others --exclude-standard` so
`.gitignore`'d paths (`__pycache__/*.pyc`, Claude worktrees under
`.claude/`, build artefacts not on `exclude_dirs`) drop out for
free. Falls back to the original `rglob` logic when git is
unavailable or the root isn't a checkout. Tested against a real
mini-repo: enumeration correctly returns `src/real.py` and
omits `src/__pycache__/real.cpython-311.pyc`.

### Added tests

- **`tests/test_tier2_python_and_excludes.py`** — 21 Google-style
  pytest cases covering all three changes:
  - `_is_python_like` extension detection
  - `_classify_line_python` hash comments, single/triple strings,
    multi-line triple state carry-over, "word in comment"
    regression test
  - `_scan_file` dispatch (Python vs C++ files)
  - Rule-source exclusion (built-in + user pattern)
  - `_git_ls_files` fallback on non-git roots
  - `enumerate_files` full integration test against a real git
    repo with a `.gitignore`'d `__pycache__`

Full suite: 754 passing (+21 from 733).

### Deferred (tracked)

Nothing from the 2026-04-16 triage is now outstanding — the
original list is fully addressed across audit 2.9.0 / 2.10.0 /
2.11.0 and the Ants 2026-04-17 rule fixes. See
`docs/research/self_learning_roadmap.md` for items in adjacent areas
(Phase 3 "propose-fix" suggestion layer, unified pattern
write-up).

## [2.10.0] - 2026-04-17

### Added (self-learning Phase 2 — feedback-driven severity demotion)

Completes the loop started in 2.9.0. Phase 1 accumulated per-rule
`hits / verified / suppressed` counters in `.audit_stats.json`. Phase
2 reads those counters and automatically lowers the severity of
findings whose rule has crossed a noise threshold on prior runs —
the loudest false-positive sources stop polluting the top of the
report on the next audit, without requiring a human to hand-edit
`severity_overrides`.

**Added**
- **`lib.stats.compute_demotions(stats, policy)`** — returns
  `{rule_id: severity_steps}` for rules meeting policy. Default
  policy is "≥10 hits, ≥90 % noise, 0 verified" — tight enough
  that a rule with even one verified hit is spared.
- **`lib.findings.apply_auto_demotions(findings, demotions)`** —
  mutates severity in place, clamped at `Severity.INFO`. Returns a
  `{rule_id: count}` map of what actually got demoted this run.
- **`auto_demote` config section** with five knobs: `enabled`,
  `min_hits`, `noise_threshold`, `demote_steps`,
  `require_zero_verified`, `exempt`. Defaults conservative.
- **16 new tests** in `tests/test_stats.py` covering the policy
  gates (min_hits, threshold, verified-as-safety, exempt list,
  steps) and the mutation path (single-step, multi-step,
  clamp-at-INFO, non-matching finding untouched).

**Changed**
- **`lib/runner.py`** — inserts `compute_demotions` +
  `apply_auto_demotions` between `apply_severity_overrides` and the
  verified-tag pass. Ordering matters: user `severity_overrides`
  run first and win, so an explicit user choice is never
  overridden by the automated demoter. Every demotion logs a line
  of the form `"Auto-demoted N findings under rule 'X' (historical
  noise 97% across 120 hits)"` so the user can always see WHY a
  rule moved.

**Safety model.** The demoter never silences a finding — it only
lowers severity. `Severity.INFO` is the floor; beyond that the
finding still appears in the report, just at the bottom.
`require_zero_verified: true` by default means any verified hit
blocks demotion; a rule that's produced even one real find is
not automatically demoted. Opt in to verified-tolerant demotion
(`require_zero_verified: false`) only after a rule has clearly
regressed in quality.

**Verified end-to-end** against Vestige tier-2: seeded
`.audit_stats.json` with a 100%-noise rule, re-ran the audit, 38
findings for that rule correctly dropped from MEDIUM to LOW. The
log emitted `"Auto-demoted 38 findings under rule 'global_gl_state'
(historical noise 100% across 100 hits)"` — transparent, reversible
(reset via `--stats-reset`), and bounded to the exact rules the
numbers call out.

## [2.9.0] - 2026-04-17

### Added (self-learning Phase 1 — per-rule statistics + self-triage)

First half of the self-learning loop sketched in
`docs/research/formula_workbench_self_learning_design.md` §6. The audit tool
now persists per-rule `hits / verified / suppressed` counters into
`.audit_stats.json` after every run, and a new `--self-triage`
subcommand emits a ranked markdown report — the automated equivalent
of the hand-written `AUDIT_TOOL_IMPROVEMENTS.md` that caught the
4 × 30 = 110 FPs in the 2026-04-16 Vestige triage.

**Added**
- **`lib/stats.py`** — `RuleStat`, `RunSummary`, `AuditStats`
  dataclasses + `load_stats` / `save_stats` / `update_stats` /
  `render_triage_markdown`. Schema versioned (v1); corrupt or
  unknown-schema files start fresh rather than misparse.
- **`--self-triage`** — prints a markdown report ranking rules by
  `noise_ratio × hits`. Rules with ≥90 % noise over ≥10 hits surface
  in a "Recommended actions" section. Separate "Not yet ranked"
  list captures rules with <5 hits so they aren't lost.
- **`--stats-show`** — dump the raw `.audit_stats.json` JSON.
- **`--stats-reset`** — delete the stats file (for when a major
  rule rewrite makes the prior counters misleading).
- **`tests/test_stats.py`** — 23 tests covering the ratio maths,
  corrupt-file recovery, run-history capping, verified/suppressed
  counter increments, and triage-markdown rendering.

**Changed**
- **`lib/runner.py`** — hooks `update_stats` into the pipeline
  immediately before `filter_suppressed` runs. Ordering matters:
  pattern_names that get suppressed still need to increment their
  rule's `suppressed` counter, otherwise a rule with 100 % noise
  would look the same as a rule that never fired. Stats failures
  are caught and logged — they never break the run.

**Rolling history cap** — `MAX_RUN_HISTORY = 50`. Per-rule counters
are cumulative and never truncated; only the `runs[]` list rolls.
Keeps the file small on long-running CI pipelines.

**Not yet done (Phase 2, tracked)** — feeding `noise_ratio` back
into automatic severity demotion on the next run. Phase 1 is the
data collection layer; Phase 2 is the decision layer that reads
from it. Landing Phase 1 independently means the counters start
accumulating now, so when Phase 2 lands it has real data to act on.

## [2.8.1] - 2026-04-15

### Changed (open-source prep — self-referential path scrub)

The 2.4.1 CHANGELOG entry that documented the personal-path
scrub ironically quoted the literal path it was describing as
removed, so a raw machine-mount-pattern grep over the tree still
hit in the remediation entry itself. Rewrote that bullet to
describe the manual-audit-prompt reference generically. Doc-only —
no runtime or behaviour change. Part of `docs/PRE_OPEN_SOURCE_AUDIT.md`
§3 (personal / machine-specific data sweep).

## [2.8.0] - 2026-04-15

### Improved (auto_config — CMake pinned-version extraction)

`_detect_cmake_deps` previously returned every `FetchContent_Declare`
name with a blank version. Two real-world consequences:
- `audit.py --init` generated NVD configs that couldn't filter
  CVE results to the actual pinned versions.
- Maintainers had to manually keep `research.nvd.dependencies`
  versions in sync with `external/CMakeLists.txt` `GIT_TAG` lines.

This release fixes both by extracting the version from each block:
- **`GIT_TAG <version>`** — preferred form. Captures `3.4`, `v2.9.4`,
  `VER-2-13-3` (FreeType), branch names like `master`/`docking`
  verbatim. Downstream NVD lookup treats unparseable versions as
  "no version filter" rather than failing.
- **`URL https://.../v3.12.0/...`** — used by tarball-based fetches
  (e.g. `nlohmann/json` release downloads). Captures the
  version-shaped path component.

### Improved (auto_config — recursion noise filtering)

`rglob("CMakeLists.txt")` previously walked into `build/`, `_deps/`,
nested `external/<dep>/`, and other build-artifact directories where
third-party libraries' own `find_package` probes for system libraries
(SDL2, OpenGL, ALSA, PulseAudio, etc.) were being misreported as
project deps.

New `_is_in_artifact_dir` helper skips:
- `build/`, `out/`, `_deps/`, `__pycache__/`, `node_modules/`, `.git/`, `.cache/`
- `build_*/`, `cmake-build-*/` patterns (multi-config builds)
- `external/<dep>/` nested vendored CMakeLists (top-level
  `external/CMakeLists.txt` is preserved — that's where projects
  declare their FetchContent deps)

Real-world impact on Vestige: 65 reported deps → 16 reported deps,
matching the actual count of `FetchContent_Declare` blocks in
`external/CMakeLists.txt`.

### Tests
+17 new tests (677 → 694 total, all passing).
- TestDetectCmakeDeps: 14 tests covering find_package, GIT_TAG (with
  `v` prefix, FreeType-style, branch names), URL form, multi-block
  parsing, mixed forms, deduplication (case-insensitive, first-wins),
  recursion, and the no-runaway-across-blocks regex guarantee.
- 3 additional tests for the artifact-dir filtering: build/ is
  skipped, external/ top-level is preserved, build_*/cmake-build-*/
  patterns are skipped.

### Migration
Backwards compatible. `audit.py --init` now generates richer NVD
dependency blocks out of the box, but existing hand-maintained
configs (like `tools/audit/audit_config.yaml` for Vestige) are
untouched.

## [2.7.0] - 2026-04-15

### Added (D5 — Tier 6 subsystem keyword map)
- **`tier6.subsystem_keywords`** — per-subsystem extra filename prefixes
  that count as test coverage. Closes a real-world false-negative
  pattern: feature-named tests that don't `#include` production code
  directly (because they mirror logic from shaders or test pure math)
  weren't credited to the subsystem they actually test.

  Example: `tests/test_bloom.cpp` mirrors renderer math without
  `#include "engine/renderer/..."`. Listing `bloom` under
  `renderer:` in the keyword map now counts it as renderer coverage.

  Configuration shape:
  ```yaml
  tier6:
    subsystem_keywords:
      renderer:
        - bloom
        - ssao
        - shadow_map
      audio:
        - lip_sync
  ```

  Matching: prefix-style — a test counts if its filename starts with
  `test_<keyword>`. Each test still counts at most once per subsystem
  regardless of how many signals it satisfies (we measure breadth,
  not signal strength).

### Impact on Vestige
- Tier 6 finding count dropped from 13 to 4 (9 false-negative MEDIUMs
  + 1 false-negative INFO cleared). The remaining 4 findings are
  genuine gaps:
  - `navigation` (no tests)
  - `audio` (1 test: lip_sync)
  - `profiler` (1 test: cpu_profiler)
  - `ui` (2 tests: file_menu, editor_viewers)

### Default config
`audit_config.yaml` now ships a Vestige-specific keyword map covering
~11 subsystems and 60+ test-name keywords. Other projects starting
from this config can edit or empty the map as appropriate.

### Tests
+8 new tests (677 total, was 669).
- TestCountCoverageForSubsystem: 5 new tests covering the
  `extra_keywords` parameter (filename match, prefix match, no-match,
  no-double-count, empty-list-is-noop).
- TestRun: 3 new tests covering the keyword map flowing through
  config (promotes uncovered → covered, dict-shape per subsystem,
  default-empty fallback preserves prior behaviour).

### Migration
Backwards compatible. Existing configs without `subsystem_keywords`
behave exactly as before. Add the key to silence false-negative
findings without touching the actual test count.

## [2.6.1] - 2026-04-14

### Added — `--nvd-test` CLI flag (NVD API key activation prep)

Standalone smoke test for the NVD API key without running a full audit.
Useful for validating the key on its activation day (reference memory
notes key activation expected around 2026-04-18) and for CI pipelines
that want to fail fast if a key goes stale.

Usage:
```
$ export NVD_API_KEY='your-key-here'
$ python3 tools/audit/audit.py --nvd-test
NVD API key: OK (authenticated access confirmed).
Authenticated rate limit: 50 requests per 30 seconds (vs 5 unauthenticated).
```

Exit codes:
- `0` — key accepted by NVD (authenticated access works)
- `1` — no `NVD_API_KEY` in environment (unauthenticated)
- `2` — key present but rejected (bad shape OR server rejected: not
  yet activated, revoked, quota exhausted)

Existing NVD machinery (rate limiting, shape validation, env-var
resolution) is unchanged. This flag is just a thin CLI wrapper around
the already-private `_resolve_api_key` and `_validate_api_key` helpers
in `lib/tier5_nvd.py`.

### Tests
- `tests/test_audit_cli.py`: +3 hermetic tests for the three exit-code
  paths (help text, missing key, malformed key). Live server
  validation is deliberately not tested unit-level; the server-rejects
  path is covered by existing `_validate_api_key` tests.

Totals: 666 → 669 tests passing.

## [2.6.0] - 2026-04-14

### Added (D4 — Tier 6: Feature Coverage)
- **New `lib/tier6_coverage.py` module.** Heuristic sweep that flags
  engine subsystems lacking test coverage. A subsystem (a top-level
  `engine/<name>/` directory) is considered "covered" when at least one
  test file under `tests/` references it via either:
  - `#include "engine/<name>/..."` / `<engine/<name>/...>`, or
  - A filename starting with `test_<name>`

  Coverage thresholds:
  - **0 test files** → MEDIUM finding (`tier6_no_coverage`)
  - **1 to (thin_threshold-1) test files** → INFO finding (`tier6_thin_coverage`)
  - **≥ thin_threshold** → silent (adequately covered)

  This is a *breadth* signal, not line/branch coverage. Its value is
  surfacing subsystems that nobody has written a single test for —
  closing another rigour gap versus the manual audit prompt, which asks
  reviewers to walk every subsystem and check for tests.

### Config
- New `tier6` section in `audit_config.yaml` / `DEFAULTS`:
  ```yaml
  tier6:
    enabled: true
    engine_dir: "engine"
    tests_dir: "tests"
    thin_threshold: 3
    excluded_subsystems: []   # on top of built-in ["testing"]
  ```
- Default `tiers` list now `[1, 2, 3, 4, 5, 6]`.

### Pipeline integration
- Tier 6 joins the parallel-tier thread pool (with tiers 2, 3, 4) since
  it's filesystem-only and independent of other tiers' findings.
- `Finding.source_key` fallback (`f"tier{N}"`) already correctly maps
  tier-6 findings to `tier6`, so they don't cross-corroborate with
  other tiers. No changes to the corroboration layer.

### Rendering
- New `_build_tier6_section()` in `lib/report.py`. Produces a compact
  two-table section: uncovered subsystems (MEDIUM) and thin coverage
  (INFO). Section header documents the heuristic so readers understand
  that visible but unused tests (math mirrored from shaders, etc.)
  legitimately won't be detected.

### Tests
- `tests/test_tier6_coverage.py` — 24 tests covering subsystem
  discovery, coverage counting (via include, via filename prefix,
  both signals), and the `run()` integration (disabled, no engine
  dir, zero/thin/adequate coverage, custom exclusions, threshold
  tuning, source_tier/source_key correctness).

Totals: 604 (2.4.0) → 642 (2.5.0) → **666 tests passing** (2.6.0).

### Migration
Existing configs that pre-date Tier 6 pick up the new defaults
automatically. To disable the new tier:
```yaml
tier6:
  enabled: false
```
Or drop `6` from the `tiers` list. No behaviour change to tiers 1-5.

## [2.5.0] - 2026-04-14

### Added (D3 — Human-review verification layer)
- **`.audit_verified` file + `[VERIFIED]` tag.** Maintainers who review a
  report and confirm a finding is real can now persist that decision
  across runs. Matching findings render with a `[VERIFIED]` prefix in
  tier tables and surface as `verified: true` in JSON/SARIF output.

  Verification is a **tag, not a filter** — verified findings stay
  visible. The tag lets reviewers distinguish "reviewed and real, still
  needs fixing" from "not yet looked at" without losing the finding.
  Suppression (`.audit_suppress`) is the existing filter; a finding can
  legitimately be both verified (yes, real) and suppressed (but hide it
  anyway), in which case suppression still wins.

  Pipeline ordering:
  1. deduplicate
  2. corroborate  (D2, 2.4.0)
  3. severity_overrides
  4. **verified tagging**  (D3, 2.5.0)
  5. suppression filter

### CLI
- `--verified-show` — list currently verified keys and exit
- `--verified-add KEY` — add a dedup_key to `.audit_verified` and exit
- `--verified-remove KEY` — remove a key from `.audit_verified` and exit

Mirrors the existing `--suppress-show` / `--suppress-add` pattern.

### Changed
- `lib/findings.py`:
  - `Finding` gained a `verified: bool = False` field.
  - `to_dict()` surfaces `verified: true` only when True (compact output
    preserved for the common unverified case).
  - `deduplicate()` merges the `verified` flag across same-dedup_key
    entries so a verified tag isn't silently lost on a tier-ordering
    swap (same shape as the `corroborated_by` merge from 2.4.0).
- `lib/report.py`:
  - `_corr_prefix()` now renders `[VERIFIED][CORROB]` combinations,
    with `[VERIFIED]` first because human review is the stronger
    signal than mere multi-tool agreement.
  - Executive Summary JSON now carries a `verified` count alongside
    the existing `corroborated` count.
- `lib/runner.py`: added verified-tagging step between
  severity_overrides and suppression.

### New files
- `lib/verified.py` — `load_verified`, `apply_verified_tags`,
  `save_verified`, `remove_verified`. Mirrors `lib/suppress.py`.
- `tests/test_verified.py` — 25 tests covering file I/O, tagging,
  dedup flag preservation.

### Tests
- `tests/test_findings.py`: +3 tests for the `verified` field on
  Finding / `to_dict()`.
- `tests/test_report.py`: +4 tests for `[VERIFIED]` rendering and the
  new `verified` executive-summary count.

### Migration
No config changes required. The feature is dormant until you start
adding keys to `.audit_verified` (or use `--verified-add`). Existing
`.audit_suppress` workflows are unchanged.

## [2.4.1] - 2026-04-14

### Changed (open-source prep — personal-path scrub)
- `lib/agent_playbook.py`, `web/app.py`, `AUDIT_TOOL_STANDARDS.md`: removed
  hardcoded absolute machine paths from docstrings, comments, and example
  code. No behaviour change — the runtime code in `web/app.py` was already
  portable via `AUDIT_ROOT.parent.parent`; only the trailing explanatory
  comment leaked the path.
- `CHANGELOG.md`: rewrote the 2.4.0 manual-audit-prompt reference
  generically, so the historical entry no longer leaks the
  maintainer's filesystem layout.

Part of the pre-open-source audit checklist (§3 Personal / Machine-Specific
Data). See `docs/PRE_OPEN_SOURCE_AUDIT.md`.

## [2.4.0] - 2026-04-14

### Added (D2 — Cross-source corroboration layer)
- **Findings flagged by two or more independent sources at the same
  `(file, line)` are now tagged `[CORROB]` and, by default, promoted
  one severity level.** Closes the biggest remaining rigour gap versus
  the manual audit prompt, which explicitly weights findings by how
  many independent signals converge on the same location.

  Conversely, *solo* (uncorroborated) hits whose `pattern_name` is in
  the configured `demoted_patterns` list are demoted to INFO — these
  are the known-noisy tier-2 patterns (`std_endl`, `push_back_loop`,
  `todo_fixme`, `dead_code_markers`, `shared_ptr`) where a single match
  in isolation is rarely actionable and drowns out real issues.

  Severity adjustments run **before** `severity_overrides` and
  `suppressions`, so an explicit user override or a SUPPRESS.yaml entry
  still has the final say.

### Changed
- `lib/findings.py`:
  - `Finding` gained two new fields:
    - `corroborated_by: list[str]` — sorted list of other `source_key`
      values that flagged the same `(file, line)`. Empty list = solo
      finding.
    - `source_key` (computed property) — stable identifier used by the
      corroboration layer to decide whether two findings came from
      *independent* mechanisms. Mapping: tier 1 cppcheck → `cppcheck`,
      tier 1 clang-tidy → `clang_tidy`, other tier 1 → `build`, tier 2
      (all patterns) → `pattern_scan` (same grep-based mechanism,
      intentionally not self-corroborating), tier 3 → `tier3_diff`,
      tier 4 → `tier4_{category}` (each submodule distinct), tier 5 →
      `tier5_research`.
  - `to_dict` surfaces `corroborated_by` only when non-empty, keeping
    the JSON sidecar and SARIF output compact for solo findings.
  - `deduplicate` now merges `corroborated_by` across collapsed
    duplicates so dedup-ordering swaps don't lose signal.
- `lib/corroboration.py` (new module):
  - `corroborate(findings, config)` groups findings by `(file, line)`,
    tags any with ≥2 distinct `source_key` values, applies
    `promote_level` severity bump (clamped at CRITICAL), and demotes
    solo `demoted_patterns` hits to INFO.
  - `promote_level=0` → tag-only mode (no severity change).
  - `enabled: false` → full no-op.
  - Findings without a line number can't be positionally corroborated
    and skip both promotion and demotion.
- `lib/runner.py`:
  - Pipeline reordered to `dedup → corroborate → overrides → suppress`
    so user overrides remain the final arbiter of severity.
  - `ReportBuilder.build()` still calls `deduplicate()` (idempotent —
    protects future callers that bypass the runner pipeline).
- `lib/report.py`:
  - Tier 1 cppcheck/clang-tidy tables, Tier 2 pattern table, and Tier 3
    diff-security table all render `[CORROB]` on corroborated entries
    (short tag to minimise token-cost inflation).
  - Executive Summary JSON gained `findings.corroborated` count so the
    downstream agent can see the multi-source-signal total at a glance.
- `audit_config.yaml`:
  - New `corroboration:` block: `enabled` (default `true`),
    `promote_level` (default `1`), `demoted_patterns` (seeded with the
    five tier-2 patterns above).

### Tests
- `tests/test_findings.py` — 14 new cases covering:
  - `source_key` mapping for all five tiers (cppcheck, clang_tidy,
    build default, pattern_scan, tier3_diff, per-category tier 4,
    tier5_research, unknown-tier fallback).
  - `corroborated_by` omission when empty / inclusion when populated.
  - `deduplicate` merging `corroborated_by` when swapping the kept
    finding and when keeping the first finding.
- `tests/test_corroboration.py` (new file) — 23 cases covering:
  - Solo / same-source / different-line / different-file / `None`-line
    findings do NOT corroborate.
  - cppcheck + pattern, three-source, and tier-4 submodule corroboration.
  - Severity promotion (`MEDIUM→HIGH`, `LOW→MEDIUM`, `promote_level=2`,
    CRITICAL clamping, `promote_level=0` tag-only, solo not promoted).
  - Demotion of noisy solo patterns, non-demotion when corroborated,
    non-touching of non-noisy patterns or already-INFO findings.
  - `enabled=false` no-op, `None` config defaults to enabled, empty
    list, in-place identity, merging with preexisting tags.

### Migration notes
- Existing `audit_config.yaml` files without a `corroboration:` block
  pick up the default behaviour (enabled, `promote_level=1`, empty
  `demoted_patterns` — so no automatic demotion, but corroboration
  still tags+promotes). To opt out entirely, set `corroboration:
  {enabled: false}`.

## [2.3.0] - 2026-04-14

### Added (D6 — Version-scoped NVD queries / `affects_pinned` tag)
- **Each NVD CVE is now tagged with whether the project's pinned
  dependency version actually falls into its affected-version range.**
  Turns Tier 5 from "here are CVEs that mention the keyword GLFW" into
  "here are CVEs that *actually affect* GLFW 3.4 as pinned in
  `external/CMakeLists.txt`" — the biggest signal-to-noise win in
  Tier 5 since cache-backed research landed.

  Three-state tag (`True`/`False`/`None`):
  - `[AFFECTS PINNED 3.4]` title prefix — the pinned version falls in
    at least one vulnerable cpeMatch range; review is warranted.
  - `[unaffected@3.4]` title prefix — configurations parsed cleanly and
    the pinned version is *not* in any vulnerable range; keyword-match
    noise, de-emphasised.
  - No prefix — unknown (no pinned version supplied, or no parseable
    CPE configurations in the CVE).

  CVEs are sorted so `affects_pinned=True` leads each NVD query,
  secondary-sorted by CVSS descending.

### Changed
- `lib/tier5_nvd.py`:
  - New helpers: `parse_semver` (handles `3.4`, `v2.9.4`, `VER-2-13-3`,
    `1.24.1`; returns `None` for `master`/`docking`), `version_in_range`
    (mirrors NVD's four-bound `cpeMatch` shape — `versionStartIncluding`,
    `versionStartExcluding`, `versionEndIncluding`, `versionEndExcluding`,
    with fallthrough to exact-pin), `_extract_cpe_version` (field 5 of
    CPE 2.3 URI), and `cve_affects_version` (tri-state decision over a
    CVE's full `configurations` tree).
  - `CVEResult` gained `affects_pinned: bool | None` and
    `pinned_version: str` fields. `to_dict` surfaces both the title
    prefix and the raw fields (so downstream consumers can filter).
  - `query_nvd` accepts `pinned_version`, parses CVE `configurations`,
    computes `affects_pinned` per result, and returns the list
    pre-sorted (affects-pinned first, then by CVSS descending).
  - `run_nvd_queries` accepts either string-form deps (legacy) or
    dict-form `{name, version}`. Malformed entries (int/list/None,
    dicts without a name) are logged and skipped — no crash. Cache
    key incorporates the pinned version so a version bump busts the
    cache cleanly.
- `audit_config.yaml`:
  - Vestige's NVD dependency list switched to dict form with pinned
    versions tracking `external/CMakeLists.txt` as of 2026-04-14:
    GLFW 3.4, FreeType 2.13.3 (from GIT_TAG `VER-2-13-3`), OpenAL 1.24.1,
    nlohmann/json 3.12.0, JoltPhysics 5.2.0, Recast 1.6.0, tinygltf 2.9.4,
    googletest 1.15.2.
  - Added the four newly-scanned deps (JoltPhysics, Recast, tinygltf,
    googletest) — previously only keyword-matched via web search; now
    CPE-filtered for pinned-version relevance.
  - `stb image` kept as a legacy string entry (header-only, no
    published version to pin against).

### Tests
- `tests/test_tier5_nvd.py` — 47 new cases covering:
  - `parse_semver` across all observed GIT_TAG formats + unparseables.
  - `version_in_range` over all four bound combinations plus
    start-excluding / end-including / exact-only / unparseable-bound
    edge cases.
  - `_extract_cpe_version` shape handling (wildcards, short strings).
  - `cve_affects_version` tri-state over: in/above/below range, no
    pinned version, unparseable pinned, no configurations, non-
    vulnerable cpeMatch nodes ignored, exact CPE-version match,
    multiple-nodes any-match wins.
  - `CVEResult.to_dict` title-prefix rendering for True/False/None +
    edge case (affects_pinned=True with empty pinned_version → no
    trailing-space artefact).
  - `query_nvd` sort order: affects-pinned first even when secondary
    CVSS is lower; no-pinned-version falls through to CVSS-descending.
  - `run_nvd_queries`: dict form passes pinned_version through; string
    form passes None; mixed forms all run; malformed entries skipped;
    dicts without `name` skipped; cache key changes with version
    (version bump busts cache).
- Full audit suite: 568 passed.

### Design notes
- Auto-detection of pinned versions from `external/CMakeLists.txt`
  `FetchContent_Declare GIT_TAG` was explicitly kept out of scope for
  D6. That detector belongs in `lib/auto_config.py` (where project
  scanning already lives) and would ship as a separate follow-up;
  D6 just gives the audit config the shape it needs to accept the
  data.
- Tri-state `affects_pinned` (`True`/`False`/`None`) is deliberate.
  Conflating False with None (the "couldn't decide" case) would mask
  missing-data situations and let a potentially-relevant CVE slip past
  review unflagged. The title-prefix renderer uses only confident
  verdicts; None gets no prefix, preserving the caller's visibility.
- `parse_semver` is intentionally permissive (extracts digit runs) so
  it handles FreeType's `VER-N-N-N` tag style without a custom parser,
  while still keeping the resulting tuple comparable. Pre-release
  suffixes (`-rc1`) keep their numeric prefix; this is fine for NVD
  range filtering which always uses plain numeric versions.

## [2.2.0] - 2026-04-14

### Added (D5 — Baseline Comparison)
- **Run-over-run delta block at the top of every report.** New
  `_build_baseline_section` in `lib/report.py` answers "what changed
  since the last audit?" without forcing reviewers to diff JSON sidecars
  by hand. Rendered automatically on any run with at least one prior
  trend snapshot — no `--diff` flag required, no opt-in config knob.

  Section content (only non-zero deltas rendered, to keep noise low):
  - **Build** — the previous→current transition (`OK→FAILED`, `FAILED→OK`)
    or a single label when unchanged.
  - **Tests** — passed/failed pass-count deltas.
  - **LOC / Files / Duration** — codebase metric deltas.
  - **Findings** — total delta + by-severity breakdown
    (critical → high → medium → low → info).
  - **Top movers** — up to 5 categories with the largest absolute change.

  When the previous snapshot is a legacy (pre-2.2.0) record without
  baseline metadata, build/test/LOC lines are suppressed so we don't
  report a misleading "+100 tests passed" diff against zeros. The build
  status, when known, still surfaces with a "no prior baseline" caveat.

### Changed
- `lib/trends.py`:
  - `TrendSnapshot` extended with optional baseline fields: `build_ok`
    (`bool | None` — None means "not captured"), `build_warnings`,
    `build_errors`, `tests_passed`, `tests_failed`, `tests_skipped`,
    `total_loc`, `file_count`, `duration_seconds`. All defaulted; older
    snapshot files deserialize cleanly via `from_dict`.
  - `save_snapshot` accepts new optional kwargs: `tier1_summary`,
    `audit_data`, `duration`. Legacy callers (no kwargs) still work; the
    snapshot just won't carry baseline info, which the comparator
    detects.
  - New `BaselineComparison` dataclass + `compute_baseline_comparison`
    function. Compares newest vs second-newest snapshot (immediate
    run-over-run delta), distinct from the existing `compute_trends`
    which does newest-vs-oldest (long-horizon trajectory).
- `lib/runner.py`:
  - `run()` now passes `tier1_summary`, `audit_data`, and `duration`
    into `save_snapshot` so each snapshot captures baseline metadata.
  - `build_report()` loads snapshots, computes the comparison, and
    forwards it to `ReportBuilder.build()`.
- `lib/report.py`:
  - `ReportBuilder.build()` accepts a new optional `baseline_comparison`
    parameter; the renderer is a no-op when None (first run case).
  - Helpers `_signed`/`_signed_float` for delta formatting.

### Tests
- `tests/test_trends.py` — 16 new cases covering snapshot baseline-field
  round-trip, save_snapshot capture, missing-key safety, and
  `compute_baseline_comparison` over six scenarios (single snapshot,
  finding delta, severity deltas, category movers, build transitions,
  legacy previous, test/LOC deltas).
- `tests/test_report.py` — 10 new cases on the rendered section: absent
  on first run, present + headers when comparison provided, build
  transition rendering, test/LOC delta rendering, no-op suppression,
  legacy-previous caveat path, severity ordering, top-mover cap, and
  total-report token budget.

### Design notes
- The `Differential Report` (opt-in, finding-level new/resolved) and
  `Finding Trends` (long-horizon trajectory) sections remain unchanged.
  The new Baseline Comparison fills the immediate-delta gap that used
  to require visual inspection of two consecutive reports.
- Section position: directly after Executive Summary, before Diff. The
  ordering reads as "current state → what changed since last → which
  findings are new specifically".
- Backwards compatibility is preserved both ways: legacy snapshots load
  with neutral defaults, and legacy callers of `save_snapshot` keep
  working without recompile.

## [2.1.0] - 2026-04-14

### Added (D1 — Agent Playbook)
- **Inline 5-phase audit prompt at the top of every report.** New
  `lib/agent_playbook.py` renders a "Read This First" section above the
  Executive Summary that instructs the downstream LLM consumer (a Claude
  Code session handed this report) to follow Baseline → Verify → Cite →
  Approval Gate → Implement+Test rather than jumping straight to fixes.
  Closes the largest rigour gap between the automated report output and
  the manual-audit prompt used when running audits by hand.

  The playbook is parameterised by:
  - `tier1_summary` — if build failed or tests failed > 0, a
    **Baseline is already broken** callout opens the section so the agent
    surfaces pre-existing breakage before running Phase 2.
  - Approval-gate threshold — controls the "wait for user approval at
    {severity} or higher" sentence in Phase 4.

  Size: ~600 tokens, well inside the 800-token budget asserted in
  `tests/test_agent_playbook.py::TestBuildTokenBudget`. 25 new tests
  cover threshold parsing, phase rendering, baseline-broken branching,
  parametrised threshold phrasing, and the token ceiling.

### New config knobs (default both enabled)
- `report.include_playbook: true` — set to `false` to skip the playbook
  (e.g. for downstream consumers that already have the instructions).
- `report.approval_gate_threshold: "medium"` — one of `critical`, `high`,
  `medium`, `low`, `info`. Findings below this severity may be auto-fixed
  by the agent without waiting for user approval. Default `medium` mirrors
  the manual audit's implicit threshold.

### Design notes
- Renderer is pure (no I/O, no mutation) so unit tests are trivial.
- Import in `lib/report.py` is `from . import agent_playbook` so the
  renderer is called as `agent_playbook.build(...)` — mirrors the
  existing tier module style.
- Findings list is accepted but not inlined — counts already live in the
  Executive Summary below the playbook, so duplication is avoided.
- Pinned-version CVE scoping and finding corroboration (planned D2 / D6)
  will build on this scaffold: the playbook content is a pure function of
  inputs, so later tiers can pass a richer `tier1_summary`-like dict
  without changing the callers.

## [2.0.12] - 2026-04-14

### Fixed
- **CI `audit-tool-tier1` job reported 4 Timer test failures** after the
  2.0.11 parallelism fix let ctest complete: `TimerTest.InitialState`,
  `.UpdateReturnsDeltaTime`, `.DeltaTimeIsClamped`, `.ElapsedTimeIncreases`.
  Root cause: `test_timer.cpp` calls `glfwInit()` in SetUp, which fails
  in a headless environment. `linux-build-test` avoids this by wrapping
  ctest with `xvfb-run --auto-servernum`; the audit job never got the
  same treatment. Previous job failures (timeout, cppcheck HIGHs) were
  tripping earlier, so this regression didn't surface until now. See CI
  run 24395499747.

### Changed
- `.github/workflows/ci.yml` `audit-tool-tier1` job:
  1. Apt-installs `xvfb` alongside other build deps.
  2. Wraps the `python3 tools/audit/audit.py -t 1 --ci --no-color`
     invocation in `xvfb-run --auto-servernum`, matching linux-build-test.
  The audit tool itself / `audit_config.yaml` stays untouched — the
  display requirement is Vestige-test-specific, handled in the workflow
  rather than leaked into the generic audit config.

### Follow-up (out of scope)
- `engine/core/timer.{h,cpp}` uses `glfwGetTime()` for delta/FPS. Swap
  to `std::chrono::steady_clock` so `test_timer.cpp` doesn't need a
  display. Behaviour is identical on Linux (both ultimately read
  `clock_gettime(CLOCK_MONOTONIC)`). Deferred to avoid scope creep.

## [2.0.11] - 2026-04-14

### Fixed
- **Tier 1 `test_cmd` ran ctest serially**, taking ~9-10 min on GH free
  runners (1768 tests × ~0.3 s each) and tripping the 600 s audit-internal
  subprocess timeout. Tests reported as `0 passed, 0 failed, 0 skipped`
  because ctest was killed before it could produce any result. The fix
  is an invocation change, not a ceiling bump: pass `-j $(nproc)` so
  tests run in parallel (they complete in ~42 s locally). Fixtures are
  parallel-safe after the 2026-04-14 tmpdir fix (`test_scene_serializer.cpp`,
  `test_file_menu.cpp`). See CI run 24394450313.

### Changed
- `static_analysis.clang_tidy.timeout`: `600` → `1200` s. 50 files × 5
  heavy check categories (bugprone-*, performance-*, modernize-*,
  readability-*, cppcoreguidelines-*) finishes in ~3 min locally but
  takes ~10+ min on GH free runners. The old ceiling was tripping
  mid-run. Legitimate bump per CLAUDE.md rule #10 — the work is real,
  not redundant, and not masking a bug.

## [2.0.10] - 2026-04-14

### Changed
- `audit_config.yaml` — updated the `--inline-suppr` comment to reflect
  the current false-positive sites after engine-side fixes landed:
  `engine/scene/entity.cpp` (return-ptr-after-std::move) and
  `engine/formula/node_graph.cpp` (post-resize access). Previous comment
  referenced stale line numbers.

### Notes
- The `--ci` exit-code contract (0 clean / 1 HIGH / 2 CRITICAL) did its
  job this release: it surfaced three pre-existing HIGH cppcheck findings
  in engine source that inline suppressions were supposed to silence but
  weren't attaching to the right lines. Engine-side fix shipped in the
  same commit as this bump (see repo history). No tool change required.

## [2.0.9] - 2026-04-14

### Fixed
- **CI `audit-tool-tier1` job hit its 20-min job ceiling before clang-tidy
  could finish**, cancelling the run. The 2.0.8 fix (explicit Build step +
  FetchContent cache) did its job — audit-internal `cmake --build` was a
  warm 5-second no-op, cppcheck completed in ~1.5 min — but the cold
  Debug build itself takes ~12 min on GH free runners and clang-tidy over
  50 files × 5 heavy check categories (bugprone-*, performance-*,
  modernize-*, readability-*, cppcoreguidelines-*) needs ~8-10 min on
  top. Total cold-start cost ~22 min; 20-min ceiling was never going to
  hold. See milnet01/Vestige CI run 24391001628 / job.

### Changed
- `.github/workflows/ci.yml` `audit-tool-tier1.timeout-minutes`:
  `20` → `45` (matching `linux-build-test`). Legitimate ceiling bump per
  CLAUDE.md rule #10 — the work inside the job is real (cold build +
  heavy static analysis), not redundant or masking a bug. Warm runs
  finish much faster thanks to the `build/_deps` cache added in 2.0.8.

## [2.0.8] - 2026-04-14

### Fixed
- **CI `audit-tool-tier1` job was failing with false Build/Test
  failures.** The job configured `build/` but never ran a build step.
  When `audit.py -t 1` subsequently invoked `cmake --build build 2>&1`
  (per `audit_config.yaml` `build.build_cmd`), it hit a cold build of
  the engine + FetchContent deps from scratch inside its own 300 s
  subprocess timeout. The timeout tripped, `Build: FAILED, 0 warnings,
  0 errors` was reported (though the build would succeed given more
  time), and the subsequent test step saw only 3 tests (0/1/2) because
  the test binary was never produced — masking the fact that the
  project has 1768 tests. Clang-tidy then ran against 50 files cold
  and also hit its 600 s ceiling. See milnet01/Vestige CI run
  24385438965 / job 71218095739.

### Changed
- `.github/workflows/ci.yml` `audit-tool-tier1` job now:
  1. Restores the `build/_deps` FetchContent cache (same pattern
     `linux-build-test` already uses) so GLFW / glm / JoltPhysics /
     etc. don't re-download from scratch every run.
  2. Runs `cmake --build build -j $(nproc)` as an explicit native CI
     step **before** invoking the audit tool. The native step has no
     internal subprocess timeout, so cold builds finish. When
     `audit.py` subsequently runs its own `cmake --build build`, the
     tree is warm and the invocation is a no-op, leaving budget for
     cppcheck + clang-tidy.

  Root-cause fix, not a timeout bump — per CLAUDE.md rule #10,
  raising the 300 s ceiling would have masked the real issue
  (redundant cold build inside the audit job).

## [2.0.7] - 2026-04-14

### Fixed
- **CI Tier 1 job was failing on every push to `main`** with
  `audit.py: error: unrecognized arguments: --no-color`. The
  `.github/workflows/ci.yml` "Audit tool Tier 1 (static)" step invokes
  `python3 tools/audit/audit.py -t 1 --no-color`, but argparse didn't
  define `--no-color`, so the step exited non-zero before any audit ran
  (and the artifact upload subsequently reported "No files were found",
  masking the root cause as a missing-report issue). Run IDs on
  milnet01/Vestige: 24368940403, 24362882238, and every push since the
  workflow landed the flag.

### Added
- `--no-color` CLI flag implementing the
  [NO_COLOR](https://no-color.org) convention. When set (or when
  `NO_COLOR` is already present in the environment, or stdout is not
  attached to a TTY), the flag writes `NO_COLOR=1` into `os.environ`
  so that child subprocesses — cppcheck, clang-tidy, git — inherit
  the preference and suppress their own ANSI escape sequences. The
  audit tool itself currently emits no ANSI; suppression is delegated
  to children, which is the useful behaviour for CI log readability.
- `apply_no_color(explicit, env, stdout_is_tty)` helper in `audit.py`,
  exposed for unit testing. Kept as a free function (not a class
  method) so tests can inject `env` and `stdout_is_tty` without
  constructing a full argparse namespace.
- `tests/test_audit_cli.py` — 9 tests covering explicit flag, env-var
  inheritance, non-TTY auto-detection, empty-string edge case, and an
  end-to-end `subprocess` check that the exact failing CI invocation
  (`-t 1 --no-color`) now parses without `unrecognized arguments`.

### Changed
- `.github/workflows/ci.yml` Tier 1 step now invokes
  `audit.py -t 1 --ci --no-color` (previously `-t 1 --no-color`).
  Adding `--ci` aligns the workflow with the design in
  `AUDIT.md §M25`, `EXPERIMENTAL.md`, and `FIXPLAN.md:248`: per-finding
  `::error::` / `::warning::` annotations, a step summary written to
  `$GITHUB_STEP_SUMMARY`, and severity-keyed exit codes (0 clean / 1
  HIGH / 2 CRITICAL). As a side-benefit, `--ci` always invokes
  `runner.build_report`, so the artifact-upload step no longer logs
  `No files were found with the provided path:
  docs/AUTOMATED_AUDIT_REPORT.md`.

## [2.0.6] - 2026-04-13

### Audit fallout (AUDIT.md §L7, §M19, §M21, §M23, §L9 / FIXPLAN J + I5)

- **§L7**: NVD response body capped at 16 MB. `tier5_nvd.query_keyword`
  was previously unbounded; a compromised proxy or gzip bomb could wedge
  the process.
- **§M19 / §J5**: subprocess output capped at 64 MB per stream. cppcheck
  on large codebases used to be able to emit 100+ MB of XML into stderr
  and blow past `capture_output`'s default memory. Helper `_capped()`
  in `utils.py` logs a warning when truncation occurs.
- **§M21 / §J7**: pattern-scanner false-positive fixes:
  - `raw_new` Qt-widget exclude now lists the actual Qt classes instead
    of `new Q\\w+\\(` (which swallowed ordinary types starting with 'Q').
  - `predictable_temp` anchored with `\\b` so `my_mktemp_wrapper(` no
    longer false-positives.
  - `null_macro` excludes `#define FOO_NULL 0` and `*_NULL` tokens.
- **§M23 / §J4**: SARIF output now emits `run.originalUriBaseIds` with
  a `SRCROOT` binding (uriBaseId: `SRCROOT`, not `%SRCROOT%`). Fixes
  GitHub Advanced Security and VS Code SARIF viewer rejection.
- **§L9 / §I5**: new `--keep-snapshots N` CLI flag. When set, the trend
  snapshot saver retains only the N most recent `trend_snapshot_*.json`
  files in `docs/`. Default behaviour is unchanged (keep all).

## [2.0.5] - 2026-04-13

### Security
- **CRITICAL: Subprocess shell=False refactor** (AUDIT.md §C1 / FIXPLAN C1b). `run_cmd` previously defaulted to `shell=True` and took a single command string; callers built that string with f-strings from YAML-supplied values, giving any reader of `audit_config.yaml` an injection vector through `binary:`, `args:`, and `build_dir:` — and any caller of `POST /api/run` an injection vector through `base_ref`.
  - Split into two explicit functions: `run_cmd(cmd: list[str], …)` is now the type-enforced default (refuses strings via `TypeError`), and `run_shell_cmd(cmd: str, …)` is the opt-in for user-authored strings that legitimately need shell interpretation (`build_cmd: "cd build && ctest"`, `test_cmd`).
  - Updated all internal callers to use argv lists: `tier1_cppcheck`, `tier1_clangtidy` (both cmake auto-gen and the main call), and `tier3_changes` (four git invocations).
  - `tier1_build` routes user-authored strings through `run_shell_cmd` explicitly — combined with the C1a validation guards, shell=True is still used for `build_cmd`/`test_cmd` but the paths reaching it are named, auditable, and non-attacker-steerable.
- Added 7 tests in `tests/test_utils_subprocess.py` covering both positives and the specific negative case of "metacharacter in argument does not spawn a subshell". The `touch /tmp/pwn_c1b_refactor_test` probe confirms shell metachars are literal strings under the new contract.

## [2.0.4] - 2026-04-13

### Security
- **HIGH: Input-validation guards at web UI `/api/run`** (AUDIT.md §C1 / FIXPLAN C1a). `base_ref` is now matched against `^[A-Za-z0-9._/~^-]{1,128}$`, `project_root` and `config_path` checked via `_is_safe_path()`, and `tiers` shape-validated (must be list[int] in [1,5]). This narrows the command-injection surface that `shell=True` in `run_cmd` exposes; the full `shell=False` refactor is deferred to the upcoming C1b.
- **HIGH: NVD API key shape validation** (AUDIT.md §H4 / FIXPLAN C1c). `_resolve_api_key()` now rejects keys that don't match `^[A-Za-z0-9-]{16,64}$`, preventing CRLF header injection via a malicious `NVD_API_KEY` env var. Existing `TestResolveApiKey` tests updated to use realistic UUID-shaped keys; three new tests cover CRLF, too-short, and space-containing keys.
- Added 6 new tests (`test_api_run_rejects_injection_in_base_ref`, `test_api_run_rejects_backtick_in_base_ref`, `test_api_run_accepts_normal_git_refs`, `test_api_run_rejects_bad_tiers`, and NVD rejection cases). Full suite: 453 passing.

## [2.0.3] - 2026-04-13

### Security
- **HIGH: Path-traversal fix in web UI GET/POST endpoints** (AUDIT.md §H1-H3). Three routes accepted a user-supplied path without containment: `GET /api/report`, `GET /api/config`, and `POST /api/init`. The sibling PUT `/api/config` was hardened in 2.0.0 but its three siblings were overlooked — an attacker on 127.0.0.1:5800 (e.g. a malicious local site via CSRF) could read arbitrary files (`/etc/passwd`, SSH keys) and overwrite files outside the project tree. Introduced `_is_safe_path()` helper that canonicalises via `Path.resolve()` + `is_relative_to()` against the allowed-root list, and refactored all four endpoints to use it. Added 11 tests in `tests/test_web_app.py`.

## [2.0.2] - 2026-04-13

### Fixed
- **False-positive flood**: cppcheck now runs with `--inline-suppr` (in both the existing `audit_config.yaml` and the `--init` template via `auto_config.py`). In-source `// cppcheck-suppress <rule>` comments are now honoured, eliminating ~6 HIGH findings per run at `engine/formula/node_graph.cpp:495`, `engine/scene/entity.cpp:60,79`, and `tests/test_command_history.cpp:244-246` that were correctly suppressed in source but re-reported every audit (AUDIT.md finding AT-A1).

## [2.0.1] - 2026-04-13

### Security
- **CRITICAL: Scrubbed committed NVD API key** from `audit_config.yaml:272` (audit finding C2). Literal `api_key:` field is now `null` by default; use the `NVD_API_KEY` env var only. `_resolve_api_key` emits a warning if a future committer re-adds a literal.

## [2.0.0] - 2026-04-11

### Added
- **Cognitive complexity analysis (Tier 4)**: New `tier4_cognitive.py` module implementing SonarSource's cognitive complexity algorithm — per-function scoring with nesting penalty, logical operator tracking, and control flow break counting for C/C++, Python, Rust, Go, Java, JS, TS
- **SARIF 2.1.0 output**: New `sarif_output.py` module and `--sarif` CLI flag — generates industry-standard SARIF JSON for GitHub Code Scanning and VS Code integration
- **Buffer overflow detection (Tier 2)**: 8 new patterns — `gets` (CWE-242), `strcpy`/`strcat`/`sprintf`/`vsprintf` (CWE-120), `scanf` family (CWE-120), format string injection (CWE-134), off-by-one `<= .size()` (CWE-193)
- **Memory leak detection (Tier 2)**: `malloc`/`calloc`/`realloc` (CWE-401), `fopen` without RAII (CWE-772), use-after-`std::move` (CWE-416)
- **Modern C++ best practices (Tier 2)**: 8 new patterns — deprecated `auto_ptr`/`random_shuffle`/`bind1st`, deprecated throw spec, throw in destructor, catch by value (slicing), raw mutex lock (CWE-667), non-const mutable statics (CWE-362)
- **Python best practices (Tier 2)**: 5 new patterns — mutable default arguments, wildcard imports, builtin shadowing, `== None` (PEP 8), assert in production
- **Secret/credential detection (Tier 2)**: 5 patterns — hardcoded passwords (CWE-798), private keys (CWE-321), AWS access keys, GitHub tokens, generic API keys
- **Performance anti-patterns (Tier 2)**: `std::string`/`std::vector` passed by value, `.size() == 0` vs `.empty()`
- **Include ordering analysis (Tier 4)**: Checks C++ source files for Google-style include order (corresponding header → C system → C++ stdlib → third-party → project)
- **Deep circular dependency detection (Tier 4)**: Upgraded from direct A↔B detection to full Tarjan's SCC algorithm for multi-file cycles (A→B→C→A)
- **Configurable cognitive complexity threshold** in audit_config.yaml (`tier4.cognitive.threshold`, default 15)
- Test suites: `test_tier4_cognitive.py`, `test_sarif_output.py`, `test_tier4_includes_extended.py`

### Fixed
- **Path traversal in `/api/config` PUT** — replaced `str.startswith()` with `Path.is_relative_to()` for proper canonicalization
- **Unbounded event queue** — `Queue(maxsize=1000)` prevents memory growth on SSE disconnect
- **Regex compilation in Tier 2** — patterns pre-compiled once before file loop (~15% faster)

### Changed
- Web UI security headers added: `X-Frame-Options: DENY`, `X-Content-Type-Options: nosniff`, `Referrer-Policy`
- C-style cast pattern expanded to include GL types (`GLuint`, `GLint`, `GLfloat`, etc.)
- Report builder adds Cognitive Complexity and Include Order Violations sections
- AuditData extended with `cognitive_complexity` field

## [1.9.0] - 2026-04-11

### Added
- **Code duplication detection (Tier 4)**: New `tier4_duplication.py` module using Rabin-Karp rolling hash to detect Type-1 (exact) and Type-2 (renamed variable) code clones across all supported languages — pure Python, no external dependencies
- **Refactoring opportunity analysis (Tier 4)**: New `tier4_refactoring.py` module detects 5 code smells:
  - **Long parameter lists**: functions with >5 params (configurable), per-language regex with Python `self`/`cls`/`*args` exclusion
  - **God files**: files with >15 function definitions (configurable)
  - **Large switch/if-else chains**: >7 case labels or >5 elif/else-if branches (configurable)
  - **Deep nesting**: >4 levels of brace/indentation nesting (configurable), brace-counting for C-family, indentation for Python
  - **Similar function signatures**: cross-file functions with identical parameter type lists
- Per-language detection for C/C++, Python, Rust, Go, Java, JavaScript, TypeScript
- Configurable thresholds for all detectors (`tier4.duplication.*`, `tier4.refactoring.*`)
- Test suites: `test_tier4_duplication.py` (23 tests) and `test_tier4_refactoring.py` (38 tests)

### Changed
- AuditData extended with `duplication` and `refactoring` fields
- Report builder adds Code Duplication and Refactoring Opportunities sections
- Tier 4 log summary includes clone pair and refactoring smell counts

## [1.8.0] - 2026-04-11

### Added
- **Security pattern category (Tier 2)**: 9 new patterns covering path traversal, command injection, missing O_CLOEXEC, decompression bombs, socket permissions, unsafe deserialization, unbounded buffers, predictable temp files, missing null checks — all with CWE references
- **Dead code detection (Tier 4)**: New `tier4_deadcode.py` module with per-language analyzers:
  - **C/C++**: unused function declarations, unreferenced definitions, unused `#include` directives (Qt-aware: skips signals, slots, virtual overrides)
  - **Python**: unused private functions, unused `import` statements
  - **Rust**: unreferenced `fn` definitions (skips trait impls, test functions)
  - **JS/TS**: unused `import` statements (named and default imports)
- **Build system audit (Tier 4)**: New `tier4_build_audit.py` module checks CMakeLists.txt for 8 security hardening flags (stack protector, FORTIFY_SOURCE, RELRO, PIE, etc.), 3 warning flags (-Wall, -Wextra, -Wpedantic), and 3 CMake best practices — with CWE references for each missing flag
- **Diff-aware security scanning (Tier 3)**: Scans added lines in git diffs for 9 security-sensitive patterns (new system calls, shell command concatenation, path traversal, SQL injection, deserialization, fork without FD cleanup)
- **Domain-specific security research (Tier 5)**: Auto-detects application domain (terminal emulator, Qt app, Lua scripting, network/IPC, web server, crypto, database, game engine) and generates targeted security research queries (terminal CVEs, PTY security, Qt injection, Lua sandbox escapes, etc.)
- **Search result quality filtering (Tier 5)**: Filters non-English results (Chinese, Japanese, Korean, Arabic, Cyrillic), spam, and irrelevant domains; uses `region=us-en` for DuckDuckGo queries; requests 2x results to compensate for filtering
- Security patterns added to auto-config defaults for C++, Python, JavaScript/TypeScript

### Fixed
- **raw_new false positives**: Qt parent-child allocations (`new QWidget(parent)`, layouts, actions, labels) now excluded from raw_new pattern — eliminates ~100 false positives on Qt projects
- Tier 5 research returning non-English results (Chinese zhihu.com, Japanese qiita.com, etc.)
- Tier 5 research returning irrelevant results (caching StackOverflow posts for CVE queries)

### Changed
- Tier 3 `run()` now returns `tuple[ChangeSummary, list[Finding]]` (was just `ChangeSummary`) to include diff security findings
- AuditData extended with `dead_code` and `build_audit` fields
- Report builder adds Dead Code, Build System Audit, and Diff Security Scan sections

## [1.7.0] - 2026-04-11

### Added
- **Parallel Tier 1**: build, cppcheck, and clang-tidy now run concurrently via ThreadPoolExecutor(max_workers=3), matching tiers 2-4 parallelization
- **NVD API key support**: config-driven API key with environment variable fallback (`NVD_API_KEY`), key validation on startup, adjusted rate limits (0.6s authenticated vs 7.0s unauthenticated)
- **Configurable severity overrides**: per-project `severity_overrides` in config to promote/demote finding severities by pattern_name
- **Finding trend tracking**: `lib/trends.py` module saves snapshots after each audit, computes improving/worsening/stable trends per category across runs
- **HTML report output**: `--html` flag generates a self-contained HTML report with dark theme, sortable findings table, severity badges, tier breakdown cards, and SVG trend chart
- **Expanded test suite**: 9 new test files (187+ new tests) covering suppress, ci_output, diff_report, tier5_nvd, tier5_research, tier5_improvements, auto_config, trends, html_report

### Changed
- `severity_overrides` applied after all tiers run but before suppression filtering
- Report builder accepts optional `trend_report` parameter for trend section rendering
- NVD rate limiting reduced from 0.7s to 0.6s with API key (safely under 50 req/30s)

## [1.6.1] - 2026-04-10

### Fixed
- **Path traversal in /api/reports**: used `relative_to()` check instead of string prefix matching
- **Arbitrary file write in /api/config PUT**: restricted writes to project root, YAML files only
- **Workbench CSV bare catch(...)**: replaced with specific `std::invalid_argument` + `std::out_of_range`
- **NVD API rate limiting**: increased delay to 7s unauthenticated (safely under 5 req/30s limit), added HTTP 429 detection
- **Suppress file robustness**: added defensive check for malformed lines

### Changed
- **Workbench performance**: moved VariableMap allocation outside curve sampling loop (100x fewer allocations), added `reserve()` for synthetic data vectors
- **Removed dead code**: unused `#include <cstring>`, `#include "formula/lut_generator.h"` from workbench.cpp, unused `POINTER_REF_RE`/`TEMPLATE_USE_RE` from tier4_includes.py
- **Type annotation**: fixed `tier4_stats.run()` return type to `tuple[AuditData, list]`
- **NVD error handling**: specific exception types (`urllib.error.HTTPError`, `URLError`) instead of generic `Exception`

## [1.6.0] - 2026-04-10

### Added
- **Formula Workbench improvements** (10 enhancements):
  - **#2 File dialog**: native KDE/GNOME file picker for CSV import via kdialog/zenity
  - **#3 Quality tier comparison**: overlay FULL vs APPROXIMATE curves in the visualizer
  - **#4 Coefficient bounds**: min/max constraints on LM optimizer to prevent unphysical values
  - **#5 Convergence history**: ImPlot chart showing R-squared vs iteration during fitting
  - **#6 Multi-variable synthetic data**: sweep all variables in a grid with configurable count/noise
  - **#8 Batch fitting**: fit all formulas in a category at once with aggregate statistics
  - **#9 Undo/redo**: 50-level undo stack for coefficient changes, with Edit menu and buttons
  - **#10 Stability warnings**: detects NaN, exp overflow, div-by-zero, sqrt-of-negative risks
  - **#11 Export to C++/GLSL**: copy fitted formulas as inline code snippets to clipboard
- **Phase 9E roadmap**: added Formula Node Editor section for visual formula composition

### Changed
- **workbench.cpp** grew from 1043 to 1802 lines with all improvements
- **workbench.h** updated with new data members for bounds, convergence, undo, stability

## [1.5.0] - 2026-04-10

### Added
- **Technology detection**: auto-scans codebase for 35+ known techniques (SSAO, PBR, XPBD, motion matching, cloth simulation, etc.) and generates targeted improvement research queries
- **Improvement research**: Tier 5 now searches for better approaches, newer algorithms, and improved implementations for detected technologies
- **Best practices research**: auto-generates "best practices / common mistakes / pitfalls" queries for the top 8 most-used technologies in the codebase
- **Report split**: Tier 5 report separates "Improvement Opportunities" from "Security & CVE Research" for clarity
- **Versioning & Changelog standards**: section 10 in AUDIT_TOOL_STANDARDS.md mandates changelog updates with every code change

### Changed
- **Tier 5 research** now runs both configured queries AND auto-detected improvement + best practices queries
- **Config**: new `research.improvements.enabled` and `research.improvements.max_queries` settings

## [1.4.0] - 2026-04-10

### Added
- **Copy Claude Prompt** button: generates a ready-to-paste prompt with timestamped report path, finding summary, date/time, and step-by-step fix instructions
- **Auto-detect on project change**: changing the Project Root field triggers automatic project detection (language, build system, source dirs, tools, dependencies)
- **Visual Config Builder**: Config tab replaced with a categorized visual editor showing auto-detected settings with toggles, dropdowns, and threshold inputs; "Edit Raw YAML" button for full control
- **/api/detect** endpoint: returns structured project detection results for the config builder
- **Version control**: clickable version badge in header opens changelog modal
- **CHANGELOG.md**: full release history viewable from the web UI
- **/api/version** endpoint: returns version string and changelog content

### Changed
- Config path auto-updates when switching projects (finds existing config or generates new path)
- Claude prompt now references the timestamped report filename and includes generation date/time
- Report filenames always include date-time (`AUTOMATED_AUDIT_REPORT_2026-04-10_150340.md`)

## [1.3.0] - 2026-04-10

### Added
- **17 improvements** implemented across 5 batches
- **Test suite**: 120 tests across 7 files (findings, config, tier2, report, runner)
- **Suppress file**: `.audit_suppress` with `--suppress-show` and `--suppress-add` CLI flags
- **Auto-generate compile_commands.json**: detects missing file, runs cmake automatically for clang-tidy
- **Differential reporting**: `--diff` flag compares against previous audit, shows new/resolved findings
- **Smart comment/string detection**: state machine handles mid-line `/* */`, string literals, escapes
- **Cross-line pattern matching**: `multiline: true` config flag with `re.DOTALL` and 1MB cap
- **Uniform-shader sync check**: cross-references GLSL `uniform` declarations with C++ `setUniform` calls
- **Include dependency analysis**: detects heavy headers, forward-declaration candidates, circular includes
- **Complexity metrics**: cyclomatic complexity via lizard (per-function, threshold-based)
- **NVD API integration**: queries NIST CVE database directly with structured results and caching
- **CI mode**: `--ci` flag emits GitHub Actions `::error`/`::warning` annotations
- **Pattern presets**: `--patterns strict|relaxed|security|performance`
- **Web UI report history**: History tab lists all timestamped reports
- **Web UI config editor**: Config tab with inline YAML editor, validation, backup-on-save
- **Parallel tier execution**: Tiers 2+3+4 run concurrently via ThreadPoolExecutor

## [1.2.0] - 2026-04-10

### Added
- Comprehensive `AUDIT_TOOL_STANDARDS.md` covering 11 sections (code quality, config, patterns, reports, testing, performance, web UI, security, extensibility, release checklist)
- Recent projects dropdown with localStorage persistence (last 10 paths remembered)
- Full `README.md` documentation (CLI, Web UI, config, patterns, languages, architecture)

## [1.1.0] - 2026-04-10

### Added
- Web UI (Flask) at `http://127.0.0.1:5800` with real-time SSE progress streaming
- Dark theme single-page app with config panel, per-tier progress bars
- Tabbed results: Summary cards, sortable/filterable findings table, Changes, Stats, Research
- Live log viewer with auto-scroll and level color-coding
- SVG favicon for browser tab / taskbar identification
- Page reload recovery (restores last results)
- Progress callback and cancel_event support in AuditRunner

### Changed
- Port changed from 5000 to 5800
- Percentage progress indicators on each tier and overall badge

## [1.0.0] - 2026-04-10

### Added
- Initial release of the automated audit tool
- 5-tier audit system matching AUDIT_STANDARDS.md:
  - Tier 1: Build warnings, tests, cppcheck (XML), clang-tidy
  - Tier 2: Configurable regex pattern scanning with comment skipping
  - Tier 3: Git diff analysis (changed files, functions, subsystems)
  - Tier 4: LOC stats, Rule-of-Five audit, event lifecycle, large files
  - Tier 5: Web research via DuckDuckGo with file-based caching
- `--init` flag auto-detects language, build system, source dirs, dependencies
- Support for C++, C, Python, Rust, Go, Java, JavaScript, TypeScript
- Condensed markdown report (~3K tokens for 95K LOC codebase)
- Timestamped report filenames to preserve audit history
- YAML-based configuration with sensible defaults
- Graceful degradation when tools or network unavailable
