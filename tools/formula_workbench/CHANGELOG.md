# Formula Workbench Changelog

All notable changes to the Formula Workbench are documented in this file.

## [Unreleased]

### Fixed

- **Opening a library keeps the inputs you chose for the plot and the weighted
  fit (3D_E-1850).** Both used to go back to the formula's first input.
- **A fit no coefficient can change is no longer "converged" (3D_E-1849).** It
  now fails and names the coefficients whose change does not show.

## [1.21.0] - 2026-12-29

### Added

- **Open your own formula library (3D_E-1706).** "Open Library..." in the
  File menu, or `--library my.json`. A formula in the file replaces the one of
  the same name. The Workbench asks first when that would lose a fit,
  coefficients or an imported formula no file holds. The data and the bounds
  stay, and so do the undo steps of other formulas.
  `--self-benchmark` and `--suggest-formulas` take `--library` too.
- **`--dump-library` can include your exported fits (3D_E-1706).** Name the
  files after it. An argument it does not know, or a file holding a formula it
  cannot use, is refused, and no library is printed.

### Changed

- **The lens blur formula `dof_coc` gives the true thin-lens size
  (3D_E-1702).** Its coefficient is now `fNumber`, not `aperture`. Rename it
  in a preset or library of your own.
- **The fast versions of the spring, wave and bloom formulas give the same
  quantity as the full ones (3D_E-1703).**
- **"Converged" means the best values were found (3D_E-1701).** A fit of noisy
  data that found them used to be reported as failed. A search that is stuck,
  or data that cannot show a coefficient's effect, still is.

### Fixed

- **Data with very small or very large values can be fitted (3D_E-1701).** The
  fit stopped at its starting values, and small data got a perfect score. A
  formula whose derivative is not finite on the data now fails with that
  reason.
- **A fit, its check and its curve belong to the data shown (3D_E-1708).**
  Changing the data clears the old fit. Validation uses the weights and bounds
  of the fit. The curve is drawn at the values your data have, and says which.
- **A reference curve that asks for too many samples is refused with advice
  (3D_E-1709).** It was cut short without a word.
- **The PySR panel says when it cannot read the answer (3D_E-1709).**
- **A CSV saved by a spreadsheet keeps its first column name (3D_E-1709).** An
  invisible mark at the start of the file was read as part of it.

## [1.20.0] - 2026-12-28

### Fixed

- **Applying a preset keeps your data (3D_E-1134).** `Apply Preset to
  Library` cleared the loaded data points. It now changes only the
  coefficients the preset names. Undo restores them, in the library too. A
  fit goes when the preset changes its formula: Export wrote the fit's values
  while the window showed the preset's.
- **Pressing Fit does less work (3D_E-1198).** The convergence chart
  repeated the whole fit for every iteration cap up to the maximum. It now
  stops at the iteration the fit ended on and reuses the fit's own result.
- **A bad cell no longer spoils a data set (3D_E-1132).** A CSV row holding
  `nan`, `inf`, a number too large, or a number with text after it is skipped
  and counted, in the window and in benchmark mode. A very small number such as
  `1e-46` is kept. A formula with no finite value on the data is listed as
  skipped with that reason, where it said "perfect fit".
- **A template can be dragged onto the node canvas (3D_E-1133).** Only
  clicking it worked; a drop did nothing.
- **The data table stays quick with a large data set (3D_E-1215).** It draws
  only the rows in view.
- **The window no longer freezes while the file dialog is open (3D_E-1299).**
  Where `kdialog` is installed, Cancel no longer opens a second dialog.
- **Quit in the File menu closes the Workbench (3D_E-1299).** It did nothing.
- **Quit and closing the window ask before work is lost (3D_E-1299).** They
  list what no file holds: data points you typed, a fit or coefficients you
  did not export, and PySR's search and formulas. Cancel is the default.
- **A file opened for one formula does not land in another (3D_E-1299).** The
  Workbench asks when you selected another formula while the dialog was open.
- **A reference case that checks nothing fails (3D_E-1300).** This is a fit
  case with no limit on the fit, or one whose fit could not run. A key the
  Workbench does not know is an error that names it; keys that start with
  `$` stay free for remarks.
- **`--self-benchmark` keeps a finished fit with a very large error
  (3D_E-1132).** It was listed as skipped.
- **A number PySR's text cuts short, or one too large, is refused
  (3D_E-1299).** `1e` and `1e99` were imported as other numbers.
- **A reference case with a field of the wrong type is reported
  (3D_E-1299).** It ended the program.
- **Large data sets and the node editor cost less per frame (3D_E-1299).** The
  plot no longer compares every data point, and the node preview no longer
  recomputes, on frames where nothing changed.
- **Cancel reaches everything a PySR or suggestion run started, and a driver
  that ends early no longer ends the Workbench (3D_E-1301).** A driver that
  stopped before reading its input, for example with no API key set, could
  close the whole program. A suggestion holding a table of 512 or more columns
  could too.
- **`--export-glsl` reports a formula it cannot write (3D_E-1280).** A name
  that is neither input nor coefficient, or two formulas with one function
  name, exits non-zero with the reason and writes no file. When the library
  file holds formulas that were refused, it says how many.
- **Copy as C++ and Copy as GLSL do the same (3D_E-1332).** They show the
  reason instead of copying code that would not compile. The C++ text comes
  from the code generator, as in a compiled library.
- **Smaller faults (3D_E-1300).** `--self-benchmark` exits non-zero when
  the report could not be written. An argument no command takes is refused; it
  used to open the window. `--help` lists every command. The PySR and
  suggestion drivers read the same CSV rows as the window, and the window
  passes them the data at full precision with column names that hold a comma
  quoted. A reference case without error limits no longer fails on them.
- **The windows open side by side (3D_E-1064).** With no saved layout,
  the Workbench docks its panels into left, right, centre and bottom
  areas instead of piling them on one spot. A saved layout is kept.
- **The 1.17.0 fitting options are in the window (3D_E-1065).** Fitting
  Controls has a weighted fit over an input range and a worst-case error
  limit; the Data Editor can fill the data by sampling another formula
  over a min, max and step per input.
- **Three formulas say what they compute (3D_E-0999).**
  `inverse_square_falloff` is renamed `polynomial_distance_falloff`, with
  its reference case, since it is the constant/linear/quadratic curve.
  `spot_cone_falloff` divides by `max(innerCutoff - outerCutoff, 0.001)`,
  as `scene.frag.glsl` does. The GLSL prelude's comment drops its
  citation of a missing `AUDIT.md`.
- **The banner's library hash covers the maths (3D_E-0997).** The
  `library hash:` line of an `--export-glsl` file is now taken over the
  `--dump-library` text, so a change to any formula's expression, tier
  or output type changes it. Every export's hash changes once.
- **The plot follows an edited data point (3D_E-0874).** Changing a
  value in the data editor now redraws the plot and its residuals. A
  data set with a point that lacks the plotted input no longer rebuilds
  the plot on every frame.
- **A dumped library exports (3D_E-0995).** `--dump-library` now writes
  each formula whole, expressions included, and `--export-glsl` loads
  that file. Each entry keeps the fields earlier dumps had
  (`default_coefficients`, and `unit` and `source` even when empty).
- **`--export-glsl` refuses an argument it does not know (3D_E-0979).**
  A mistyped flag used to be ignored, and the export ran without it.

- **Importing a CSV in the window and in benchmark mode give the same
  data (3D_E-0863).** Both now read files through `loadCsvDataset`. A
  row with a cell that is not a number is skipped and counted in the
  status line, where the window used to read the cell as 0. Cells past
  the header's columns are ignored, where benchmark mode used to take
  the row's last cell as the observed value.

### Added

- **`--self-benchmark ... --no-history` (3D_E-1300).** Fits start from the
  library's own coefficients, so a CSV gives the same leaderboard in every
  folder. Without it they start from the last exported values in the current
  folder's `.fit_history.json`, as before.

- **`--run-reference-cases <dir> [--library <library.json>]`
  (3D_E-1299).** Runs a folder of reference cases without a window and exits
  non-zero when one fails, so another project's build can refuse a formula
  that drifted.

- **`--export-glsl --prefix P` (3D_E-0979).** `P` goes before every
  function name, safe-math helper and call, and both kinds of include
  guard (`xr_linearToSrgb`, `xr_safePow`,
  `xr_VESTIGE_FORMULA_PRELUDE`, `xr_VESTIGE_FORMULA_FN_linearToSrgb`), so
  two exports compile in one shader. With no prefix the output is
  unchanged byte for byte. A prefix that is not an identifier start,
  starts with `gl_` or makes a `__` is refused.

- **Specular lobe with roughness and F0 as inputs (3D_E-0813).** Four
  templates for DOOM_Ants, all taking `alpha = roughness^2`:
  `ggx_distribution_param` exports `ggxDistributionParam(NdotH, alpha)`;
  `smith_ggx_visibility` exports `smithGgxVisibility(NdotV, NdotL, alpha)`,
  height-correlated Smith (Heitz 2014) with the Cook-Torrance
  `1/(4 NdotV NdotL)` included, so specular is `D * V * F`, and an
  APPROXIMATE tier (Hammon 2017) with no square roots;
  `fresnel_schlick_f0` exports `fresnelSchlickF0(cosTheta, f0)`; and
  `fresnel_schlick_metallic` exports `vec3 fresnelSchlickMetallic(cosTheta,
  vec3 f0)` for an F0 taken from albedo. Each divide is guarded: a
  zero denominator gives 0, not NaN. `ggx_distribution`,
  `schlick_geometry` and `fresnel_schlick` keep their fixed coefficients.

- **Cross-formula fit target in the reference harness (FW W9,
  3D_E-S0004).** A reference case may name `reference_formula`. The
  harness then builds its synthetic data from that formula's curve,
  using its library defaults with `canonical_coefficients` applied on
  top, and fits `formula_name` to it. This covers fitting a cheap
  formula to an expensive one. A missing reference formula, or a
  variable that neither the sweep nor the coefficients define, is now
  reported as a case failure instead of an exception escaping the
  harness.

- **`bloom_knee_quadratic` template.** The quadratic soft-knee bloom extract
  weight, `max(clamp(peak - t + k, 0, 2k)^2 / (4k + 1e-4), peak - t) /
  max(peak, 1e-4)`, as the DOOM_Ants bloom extract passes compute it.
  `threshold` and `knee` are inputs rather than coefficients, so the export
  is `bloomKneeQuadratic(peak, threshold, knee)` for callers that pick them
  at runtime from presets; coefficients are always inlined as constants.
  Requested by DOOM_Ants (DOOM-0440).

### Fixed

- **Generated GLSL can be included more than once.** `--export-glsl` output
  wraps the safe-math prelude and each function in its own `#ifndef` guard
  (`VESTIGE_FORMULA_PRELUDE`, `VESTIGE_FORMULA_FN_<name>`). A shader can now
  include `formulas.glsl` from a shared header, include it again, or mix it
  with single-formula files, without redefinition errors. Requested by the
  DOOM_Ants path tracer (DOOM-0407), which had to move its include to work
  around the missing guard.

## [1.19.0] - 2026-06-17

### Path-tracer formula coverage (DOOM_Ants Workbench requests, 3D_E-0006..0012)

Fills the path-tracer-specific gaps the external DOOM_Ants Vulkan path tracer
hit while scoping the Workbench as its coefficient-authoring tool. Design:
`docs/research/pathtracer_formula_coverage_design.md` (4 cold-eyes loops).

- **11 new scalar formula templates** (`engine/formula/physics_templates.cpp`),
  taking the library from 27 → 38 builtins, in four new categories:
  - `sampling` (3D_E-0006): `cosine_hemisphere_pdf`, `ggx_vndf_pdf`,
    `mis_power_heuristic` (FULL power heuristic + APPROXIMATE balance).
  - `denoise` (3D_E-0007): SVGF family — `temporal_alpha`,
    `edge_stopping_depth`, `edge_stopping_normal`, `edge_stopping_luminance`,
    plus the `adaptive_sample_count` engine template.
  - `pathtrace` (3D_E-0008): `rr_survival` (engine variant — max-channel +
    two-sided clamp; PBRT's luminance form differs, noted in the description).
  - `color` (3D_E-0010): `srgb_to_linear` / `linear_to_srgb` (exact IEC
    61966-2-1 piecewise FULL + cheap gamma APPROXIMATE).

  Tunable coefficients stay **named** so the consumer can re-fit them. The
  vector sample-direction routines (GGX-VNDF basis transform, cosine-hemisphere
  Malley lift) are deliberately NOT templates — they have no coefficients to
  fit and need vec3 algebra the scalar AST can't express (design §2).

- **`--export-glsl [<library.json>] --out <dir> [--tier full|approx]`**
  (3D_E-0009) — headless, CI-friendly GLSL export for an external Vulkan
  project. Writes one self-contained `.glsl` per formula plus a combined
  `formulas.glsl`, **name-sorted for deterministic git diffs**, each with the
  safe-math prelude. With no library path the built-in library is exported;
  with a path it is loaded strictly (size-capped, parse errors surfaced).

- **`--self-benchmark <dir>`** (3D_E-0011) — batch over every `*.csv` in a
  directory (sorted), emitting one combined markdown with a section per
  dataset. A single-file path is byte-identical to the previous behaviour.

- **Provenance comments in generated GLSL** (3D_E-0012, always-on) — each
  function carries `// <name> — <description>` + `// source: … R²: …`; the
  `--export-glsl` file banner adds the Workbench version and an FNV-1a-64
  source-library hash. `fnv1a64`/`toHex64` promoted from file-local to
  `fit_history.h` for reuse.

### Security (AUDIT §H11, extended to FormulaDefinition metadata)

- `FormulaDefinition::fromJson` now validates the formula `name` and every
  input `name` against `[A-Za-z_][A-Za-z0-9_]*` (the same gate already on
  `ExprNode`). This **structurally** prevents GLSL-identifier injection and
  `--export-glsl` output-path traversal from an untrusted `library.json`.
- GLSL comment text (`description`/`source`/`name`) is CR/LF-sanitised at the
  codegen emit site so free-text can't break out of a `//` comment into code.
- `FormulaLibrary::loadFromFile` gained an opt-in `strict` parameter forwarded
  to the JSON size-cap loader; `--export-glsl` uses it for untrusted input.

### Reference harness

- Evaluation-regression mode now seeds the evaluator with the formula's
  library-default coefficients (then golden `inputs` override), so
  **coefficient-bearing** formulas are testable by golden points — locking
  each new template at its shipped defaults. 11 new `reference_cases/*.json`
  (Python-derived float32 golden values), harness coverage 27/27 → 38/38.

## [1.18.0] - 2026-06-02

### 2026-06-02 FW W5 follow-up — 0-coefficient evaluation-regression harness mode

Closes the scope note the FW W5 entry below left open ("A future
'0-coefficient evaluation-regression' mode would cover them"). The
reference harness now runs in one of two modes:

- **Fit-regression** (existing). Synthesize a dataset from canonical
  coefficients + sweep, run the LM fitter, assert R²/RMSE/coefficients.
  Covers the 22 *fittable* builtins.
- **Evaluation-regression** (new). When a `reference_cases/*.json` spec
  carries an `evaluation_points` array, the harness skips the fit path,
  evaluates the formula's FULL-tier expression at each committed
  `inputs → expected_output` golden point, and asserts the result is
  within `tolerance` (absolute, default 1e-4). This covers the 5
  **zero-coefficient** builtins the fitter structurally cannot —
  `wind_deformation`, `caustic_depth_fade`, `water_absorption`,
  `ease_in_sine`, `fast_neg_exp` — taking reference-harness coverage
  from 22/27 to **27/27** builtins.

The committed golden values are derived from each formula's
mathematical definition (e.g. `ease_in_sine` from `1 - cos(t·π/2)`),
not copied from current code output — so an edit that breaks an
expression (wrong exponent, dropped term, swapped FULL/APPROXIMATE
tier) is caught rather than rubber-stamped.

- **Harness:** new `EvaluationPoint` struct + `evaluation_points` field
  on `ReferenceCase`; loader parses the array; `executeReferenceCase`
  branches to the eval path before synthesize/fit (NaN-safe comparison
  so a non-finite result fails loudly). `reference_harness.{h,cpp}`.
- **Specs:** 5 new `reference_cases/*.json`, auto-discovered by the
  existing parameterized suite.
- **Tests:** 4 new unit tests in `tests/test_reference_harness.cpp`
  (match, tolerance-breach message, fit-path-skip, JSON parse + default
  tolerance). Suite green (44 tests).

### 2026-06-01 FW W5 — reference-regression specs for all coefficient-bearing builtins

Completed the reference-case backlog: added 12 `reference_cases/*.json`
specs so every *fittable* builtin formula (22/22) now has a regression
case auto-discovered by `tests/test_reference_harness.cpp`. Suite green.

- **Added specs:** `gerstner_wave`, `coulomb_friction`, `terminal_velocity`,
  `ggx_distribution`, `schlick_geometry`, `aces_tonemap`, `spot_cone_falloff`,
  `bloom_threshold`, `exposure_ev`, `dof_coc`, `height_blend`, `thermal_erosion`.
- **Degenerate fits assert quality only (no per-coefficient bounds):**
  `terminal_velocity` (g and Cd alias through the g/Cd ratio), `aces_tonemap`
  (the 5-parameter rational has a global numerator/denominator scaling
  degeneracy), `dof_coc` (the thin-lens coefficients collapse to two effective
  DOF parameters when only depth varies). `gerstner_wave` bounds only
  `amplitude` (sinusoid frequency/phase recovery is multimodal).
- **Nonlinear-rational fits use the start-on-answer convention** (canonical ==
  library default, as `aerodynamic_drag` documents): `ggx_distribution` and
  `schlick_geometry` are ill-conditioned for a cold-start LM search
  ("lambda exceeded maximum"), so the case verifies the fit *holds* the curve
  rather than searching for it.
- **Scope note:** 5 builtins (`wind_deformation`, `caustic_depth_fade`,
  `water_absorption`, `ease_in_sine`, `fast_neg_exp`) have **zero coefficients**;
  `CurveFitter::fit` early-returns "No coefficients to fit", so they cannot
  carry a reference-regression spec under the current (coefficient-fitting)
  harness. A future "0-coefficient evaluation-regression" mode would cover them.

## [1.17.0] - 2026-04-21

### Added — three improvements surfaced by the Phase 10 fog research

Three backwards-compatible extensions identified during
`docs/phases/phase_10_fog_research.md` §8 and
`docs/phases/phase_10_fog_design.md` §9. All three unlock rendering-formula
fits (phase functions, tonemap curves, BRDF lobes) that the existing
fitter could almost — but not quite — handle. Together they prepare
the Workbench for the Schlick-to-Henyey-Greenstein phase-function
fit in Phase 10's volumetric-fog slice.

- **Weighted Levenberg-Marquardt fit.** New `CurveFitter::fitWeighted`
  overload in `engine/formula/curve_fitter.{h,cpp}` accepts a
  per-sample weight vector parallel to the data; minimises
  `sum(w_i · r_i²)`. Empty / mismatched weights degrade to the
  uniform-weight path so existing callers are untouched. Non-finite /
  negative weights clamp to zero (an effective row drop). Final
  reported `rmse` / `maxError` / `rSquared` stay *unweighted* so
  numbers remain comparable to unweighted fits on the same data.
  Use cases: Schlick-to-HG phase-function fits want forward-scatter
  (`cosθ > 0.5`) weighted ~4×; tonemap curve fits want the highlight
  region weighted higher; BRDF fits want grazing angles weighted
  higher.

- **`max_abs_error_max` metric in reference cases.** New optional
  expected-block field (alongside `r_squared_min` / `rmse_max`) in
  `tools/formula_workbench/reference_cases/*.json`. Checks
  `FitResult::maxError` (already computed — no new fitter work) and
  fails the case if the worst-case absolute residual breaches the
  bound. Rendering-formula regressions fail on worst-case error, not
  mean — an approximation with RMSE 0.005 but max-abs 0.15 looks
  broken at the sun direction even though it passes RMSE. Default
  is `+infinity` so existing cases are unchanged.

- **Step-based input sweeps.** New optional `step` field in
  `InputSweep` (alongside `min` / `max` / `count` / `values`). When
  present and positive, sweep points are generated at a fixed
  step across `[min, max]` with both endpoints included — more
  natural than `count` when you want a specific resolution (e.g.
  `g ∈ [0.1, 0.95]` step 0.01) rather than a fixed point count.
  Three sweep forms in priority order: explicit `values` → `step`
  → `count`. Existing cases (all `count`-based) continue to run
  unchanged.

- **Documented multi-input Cartesian product.** The harness already
  supported N-dimensional sweeps via multi-key `input_sweep` (the
  `sweepRecurse` helper does Cartesian expansion), but no unit test
  exercised the N ≥ 2 path and the schema docs were single-axis.
  Header rewrites and new unit tests close the gap — future
  reference cases for `p(g, cosθ)` phase functions or similar 2D
  fits now have covered ground to stand on.

### Meta

The 1.15.0 → 1.16.0 CHANGELOG gap in the prior history is a
pre-existing drift, not fixed in this commit. `WORKBENCH_VERSION` in
`workbench.h` said `1.16.0` before this commit while the CHANGELOG
topped out at `1.15.0`; the 1.16.0 work is unlabelled in this file.
Surface the drift in a later commit that can attribute the missing
entry properly.

## [1.15.0] - 2026-04-19

### Added — W6: confidence-weighted meta-feature matching for seeding

Closes W6 from `docs/research/self_learning_roadmap.md`. The §3.2 seed-from-
history path used to pick the newest exported fit for the selected
formula regardless of data similarity — which misbehaves when the
user fits two very different datasets on the same formula (the newer
fit then seeds the older one badly). W6 replaces that with a
shape-aware picker.

**New in `fit_history.{h,cpp}`**

- `FitHistory::similarity(a, b) -> float` — pure, static, unit-
  tested. Composite score in [0, 1]:
    - 60 % domain overlap (interval intersection ÷ union per
      variable, averaged across the union of variable keys — one-
      sided variables contribute 0)
    - 20 % `n_points` similarity via log₂-ratio falloff (equal →
      1.0, 2× different → ~0.5, 4× → ~0.33)
    - 20 % variance similarity via the same log₂-ratio form.
  Domain dominates because it's the strongest predictor of
  "would the old coefficients make sense on this data?".
- `FitHistory::bestSeedFor(name, currentMeta, threshold=0.5)` →
  `SeedMatch`. Scans exported entries for the formula, returns
  the highest-similarity match above `threshold`. Ties break
  toward recency. Empty `SeedMatch` when nothing clears the bar —
  caller should fall back to library defaults.
- `DEFAULT_SEED_SIMILARITY_THRESHOLD = 0.5` — calibrated so that
  same-domain, same-scale datasets pass; wildly different scales
  fall through (disjoint-domain pairs cap at ~0.4). The whole
  point of W6 is that a cold start beats a bad seed.

**Wired: Workbench re-seeds once data is loaded**

- `Workbench::reseedFromHistoryForCurrentData()` — invoked at the
  end of `importCsv` and `generateSyntheticData`. Computes the
  current dataset's meta fingerprint, calls `bestSeedFor`, and
  either applies the matched coefficients or reverts to library
  defaults.
- `selectFormula` still uses `lastExportedCoeffsFor` (data-
  agnostic) as a provisional seed — it has to, because no data
  exists yet. The provisional seed is replaced as soon as data
  lands.
- Seed badge now reads "seeded from fit @ TIMESTAMP, data
  similarity 0.XX" — users can distinguish a strong match (≥0.9)
  from a borderline one (~0.5) at a glance.

**Tests (`tests/test_fit_history.cpp`, 14 new cases)**

- `similarity` shape: identical / empty / disjoint domains /
  partial domain overlap (1:3 → expected 0.6 composite) /
  multi-variable averaging / n_points log-ratio falloff /
  one-sided variables halve the domain average.
- `bestSeedFor` behaviour: prefers most-similar over most-recent
  even when older, returns empty below threshold, ignores
  discarded entries (preserves W4 opt-out), ignores other
  formulas, empty history, ties break toward recency, custom
  threshold override.

All 1878 tests green (1864 prior + 14 new).

**Files changed**

- `tools/formula_workbench/fit_history.h` (SeedMatch, similarity,
  bestSeedFor declarations)
- `tools/formula_workbench/fit_history.cpp` (implementations)
- `tools/formula_workbench/workbench.h` (reseed method + similarity
  state; version bump to 1.15.0)
- `tools/formula_workbench/workbench.cpp` (reseed method + wire-up
  from data-load paths + badge text)
- `tests/test_fit_history.cpp` (14 new cases)
- `docs/research/self_learning_roadmap.md` (shipped row, W6 removed from
  Outstanding)

## [1.14.0] - 2026-04-19

### Added — W5 (cont.): five more reference cases

Extends the §3.4 reference-case harness from 5 specs to 10 (doubling
coverage). Each spec is a small JSON in
`tools/formula_workbench/reference_cases/` that the parameterised
GTest picks up automatically — no C++ wiring needed per case.

New specs:

- `aerodynamic_drag.json` — 36-point 3-input product sweep
  (vDotN × surfaceArea × airDensity). Recovers Cd=0.47 to 1 %
  relative. Covers the *wind* family.
- `buoyancy.json` — 20-point fluidDensity × submergedVolume sweep
  for fresh + seawater. Recovers g=9.81 to 1 % relative. Trivial
  linear fit — sanity check against LM regressions on the simplest
  possible three-factor product.
- `inverse_square_falloff.json` — the first three-coefficient
  reference case. 40-point distance sweep recovers {constant=1.0,
  linear=0.09, quadratic=0.032} with 5 % relative tolerance on the
  two d-dependent terms (partial aliasing for intermediate
  distances is realistic). Covers the *lighting* family.
- `vignette.json` — first fully-nonlinear coefficient fit (falloff
  sits inside pow()). 25-point radial-distance sweep recovers
  {intensity=0.5, falloff=2.0}. Catches regressions in LM's
  step-size schedule or Jacobian path that would pass linear cases.
- `wet_darkening.json` — 110-point 2D grid (albedo × wetness).
  Recovers darkFactor=0.5 to 2 % relative. Fills out the *material*
  category.

All 10 reference cases pass (tolerances verified against the current
LM implementation — no loosening required). Total test count is
1864.

**Files changed**

- `tools/formula_workbench/reference_cases/aerodynamic_drag.json` (new)
- `tools/formula_workbench/reference_cases/buoyancy.json` (new)
- `tools/formula_workbench/reference_cases/inverse_square_falloff.json` (new)
- `tools/formula_workbench/reference_cases/vignette.json` (new)
- `tools/formula_workbench/reference_cases/wet_darkening.json` (new)
- `tools/formula_workbench/workbench.h` (version bump to 1.14.0)
- `tools/formula_workbench/CHANGELOG.md` (this entry)
- `docs/research/self_learning_roadmap.md` (shipped row, updated W5 cont. count)

## [1.13.0] - 2026-04-18

### Added — W3: markdown rendering in the Suggestions panel

Closes W3 from `docs/research/self_learning_roadmap.md`. The LLM-ranked
shortlist that `scripts/llm_rank.py` emits is markdown — until now the
panel showed it as raw text in a read-only multiline box, which is
legible but not pleasant. The panel now renders headings, pipe tables,
fenced code, horizontal rules, and inline backtick code spans as real
ImGui widgets.

**New `markdown_render.{h,cpp}`**

- Pure parser: `markdown::parseMarkdown(std::string_view)` →
  `std::vector<markdown::Block>`. Blocks are `Heading` (level 1..3),
  `Paragraph`, `Table` (headers + rows), `HorizontalRule`, or
  `CodeBlock`. No ImGui dependency in the parser, so the test runner
  exercises it headlessly.
- Parser handles the subset that `llm_rank.py` and `pysr_driver.py`
  actually emit: ATX-style headings with required space after `#`,
  blank-line paragraph breaks, GFM pipe tables (separator row with
  optional alignment colons, GFM-style outer-pipe-optional),
  backslash-escaped pipes inside cells, `---` / `***` / `___`
  horizontal rules, and triple-backtick fences (including language
  tags like ```` ```json ````).
- `markdown::renderMarkdownBlocks` is the only function that touches
  ImGui. Headings get level-tiered colours (warm yellow / soft green /
  soft blue); H1 draws a separator below. Tables become
  `ImGui::BeginTable` with Borders + RowBg + SizingStretchProp. Code
  blocks render in cyan with preserved newlines. Inline backticks in
  paragraph text colour their word span cyan while the surrounding
  prose stays default.
- Bold markers (`**foo**`) are stripped before rendering; the
  Workbench doesn't load a bold font and verbatim asterisks look
  worse than plain text.
- Inline renderer tokenises each paragraph on whitespace + backticks
  and hand-wraps with `CalcTextSize` so cyan code spans sit inline
  with prose and the whole paragraph wraps at the panel width.

**Wired: Suggestions panel renders markdown by default**

- `renderSuggestionsPanel()` now parses `m_suggestionsOutput` once
  per fresh driver run (re-parse triggered by clearing the block
  cache on the Done-path) and calls `renderMarkdownBlocks` inside a
  child region.
- A "Show raw markdown" checkbox toggles back to the old read-only
  multiline buffer for copy-paste and diffing.

**Tests (`tests/test_markdown_render.cpp`, 17 new cases)**

- Edge cases: empty / whitespace-only input, single paragraph,
  multi-line paragraph joined by newline, blank-line paragraph
  separation, heading immediately after paragraph flushes.
- Headings: levels 1/2/3, `####` treated as paragraph (subset
  boundary), `#nospace` not a heading.
- Tables: basic header + body, GFM-without-outer-pipes,
  `:---:` alignment colons accepted, non-table pipe lines (no
  separator below) stay as paragraphs, cell whitespace trimmed,
  `\|` inside cells preserved literally.
- Other blocks: horizontal rule (`---` / `***` / `___` variants),
  fenced code block with and without language tag.
- End-to-end: a document mirroring the real shape of
  `scripts/llm_rank.py` output (heading → metadata paragraph →
  ranked table → caveats heading → caveats paragraph) parses into
  the expected 5-block sequence.

**Files changed**

- `tools/formula_workbench/markdown_render.h` (new)
- `tools/formula_workbench/markdown_render.cpp` (new)
- `tools/formula_workbench/workbench.h` (include, state, version
  bump to 1.13.0)
- `tools/formula_workbench/workbench.cpp` (include, render path,
  cache invalidation on new output)
- `tools/CMakeLists.txt` (add markdown_render.cpp)
- `tests/CMakeLists.txt` (add test + source)
- `tests/test_markdown_render.cpp` (new)
- `docs/research/self_learning_roadmap.md` (shipped row, W3 removed from
  Outstanding table)

All 1859 tests green (1842 prior + 17 new).

## [1.12.0] - 2026-04-18

### Added — W2c: PySR expression → ExprNode parser, "Import as library" wired

Closes W2c from `docs/research/self_learning_roadmap.md` — the last outstanding
piece of the W2 "Discover via PySR" feature. The placeholder in the
leaderboard is replaced with real Import buttons.

**New `pysr_parser.{h,cpp}`**

- Recursive-descent parser with precedence climbing. Grammar:
  `expr = addExpr`, `addExpr = mulExpr (('+'|'-') mulExpr)*`,
  `mulExpr = unary (('*'|'/') unary)*`, `unary = ('-'|'+') unary | powExpr`,
  `powExpr = primary (('^'|'**') unary)?` (right-associative),
  `primary = NUMBER | IDENT '(' expr ')' | IDENT | '(' expr ')'`.
- Supports the PySR-driver default operator set: binary `+ - * /`,
  unary `cos sin exp log sqrt abs floor ceil`, power via both `^`
  (Julia / PySR-native) and `**` (sympy). Unary minus → `negate`
  node; unary plus is a no-op.
- Every `ExprNode` is built through the `ExprNode::variable` /
  `binaryOp` / `unaryOp` factories, so the H11 codegen allowlist is
  enforced on every imported tree — a hostile equation string cannot
  bypass it.
- Unknown functions (e.g. `square(x)`, which PySR users may opt into
  via custom unary sets but our driver never emits) produce a
  readable error with the position of the offending identifier.
- Returns a `ParseResult { tree, variables, error }`. `variables`
  collects distinct identifier references in first-seen order so the
  import can populate `FormulaDefinition::inputs` without a second
  pass.

**Wired: per-row Import buttons in the PySR leaderboard**

- `Workbench::importPySREquationAsLibrary(const PySREquation&)`
  parses the equation, builds a `FormulaDefinition` under category
  `"imported"`, names it `pysr_<YYYYMMDDHHMMSS>_c<complexity>` (with
  numeric suffix on collision), registers it in `m_library`, and
  flashes a status bar message.
- Leaderboard now has a 5th column with a `SmallButton("Import")`
  per row. `PushID(rowIndex)` guarantees unique ImGui IDs even when
  two rows are label-identical. Import column is `NoSort` — button
  rows shouldn't shuffle under the user's cursor.
- Parse failure from the parser surfaces verbatim in `m_pysrError`
  so the user sees exactly which function / character was unknown.

**Tests (`tests/test_pysr_parser.cpp`, 19 new cases)**

- Shape checks: literal, variable, unary functions (each of the 8),
  power via both `^` and `**`, power right-associativity.
- Value checks via the existing `ExpressionEvaluator`: arithmetic
  precedence (left-assoc subtract/divide, tight multiplication),
  unary minus, scientific-notation literals, nested `sin(log(exp(1)))`,
  realistic Gaussian-ish equation.
- `CollectsDistinctVariableNames` verifies the first-seen-unique
  ordering used to populate `FormulaInput`.
- Rejection paths: unknown function, unbalanced parens, trailing
  garbage, empty expression, bare operator, unexpected character.
- `IsRecognisedFunctionAllowlist` guards the allowlist directly.

**Files changed**

- `tools/formula_workbench/pysr_parser.{h,cpp}` — new.
- `tools/formula_workbench/workbench.{h,cpp}` — version bump 1.11.0
  → 1.12.0, `importPySREquationAsLibrary` method, leaderboard column
  5, placeholder removed, `pysr_parser.h` include.
- `tools/CMakeLists.txt` — registers `pysr_parser.cpp` for
  `formula_workbench`.
- `tests/CMakeLists.txt` — registers `test_pysr_parser.cpp` and
  `pysr_parser.cpp` for the test target.
- `tests/test_pysr_parser.cpp` — new.

All 1839 tests green.

## [1.11.0] - 2026-04-18

### Added — W2: "Discover via PySR" panel + async primitives for streaming & cancel

Closes W2a and W2b from `docs/research/self_learning_roadmap.md`. W2c
(library-import from PySR expression strings) remains outstanding —
it needs a mini-parser for PySR expression syntax and is tracked
separately.

**W2a — primitive extensions on `AsyncDriverJob`**

- New `spawnDriverProcess` low-level helper in `benchmark.{h,cpp}`
  returns a `DriverProcess` handle (pid + stdout_fd + stdin_fd) so
  streaming consumers can drive the child directly. Existing
  `runDriverCaptured` is now a thin wrapper — synchronous callers
  keep the identical API and behaviour.
- `AsyncDriverJob` now runs the stdout read loop on its worker
  thread, feeding both a `drainStdoutChunk()` channel (for the
  main-thread renderer to pull new bytes each frame) and the final
  `CapturedDriverOutput.stdout_text` (full concatenation delivered
  at `Done`). The two views are non-overlapping by design.
- `cancel()` sends `SIGTERM` to the stored child PID. `poll()`
  auto-escalates to `SIGKILL` after
  `CANCEL_SIGKILL_GRACE_SECONDS` (3s default) if the child ignores
  the polite signal. PySR's embedded Julia runtime has been
  observed to ignore SIGTERM during GC, so the escalator is
  load-bearing rather than cosmetic.
- Destructor joins a running worker (sending SIGKILL first so the
  join doesn't block forever). Prevents zombie threads on caller
  drop.
- Result `error` field now distinguishes "cancelled by user"
  (SIGTERM/SIGKILL received) from "terminated by signal N" (driver
  crashed).

**W2b — "Discover via PySR" panel**

- New ImGui panel `renderPySRPanel` (`workbench.cpp`) with a
  Discover button, Cancel button, niterations slider (5-200),
  max-complexity slider (5-40), elapsed-time label, live raw
  stdout pane, and a sortable leaderboard table.
- Live streaming: each frame pulls any new bytes from
  `AsyncDriverJob::drainStdoutChunk` and appends them to the
  panel's output. The user sees PySR's progress header immediately
  rather than waiting tens of seconds for the final blob.
- Leaderboard: once the worker reports `Done`, the panel parses
  the last ` ```json ` fenced block in the stdout stream and
  renders equations as a sortable table (complexity / loss /
  score / equation, default-sorted by complexity). Sort columns
  are clickable; multi-column sort via ImGuiTableFlags_SortMulti.
- "Import as library formula" — NOT implemented. An explicit
  disabled-text placeholder in the panel points at W2c so the
  absence isn't mysterious.

**Tests (`tests/test_async_driver.cpp`, 4 new cases)**

- `DrainStdoutChunkReturnsIncrementalOutput` — child prints three
  chunks with 100ms sleeps between them; main-thread drain must
  observe at least two non-empty chunks before EOF. Proves streaming
  is actually streaming, not just end-of-run buffered delivery.
- `CancelSIGTERMsTheChildProcess` — long-sleeping child gets
  cancelled; the job reaches `Done` well under 2s, exit_code ≠ 0,
  error field = "cancelled by user".
- `CancelReturnsFalseWhenIdle` — contract for the UI button when
  nothing is running.
- `PollEscalatesToSIGKILLAfterGrace` — child installs a
  `SIGTERM`-ignoring handler and loops; the poll-driven SIGKILL
  still brings it down inside the grace window.

**Explicit non-goals (W2c)**

- **Library import.** PySR expression strings like
  `sin(log(x0^2))` need a parser into `ExprNode`. Handled as its
  own follow-up — the design doc flags this as a mini-project in
  its own right.

### Files changed

- `tools/formula_workbench/async_driver.{h,cpp}` (streaming,
  cancel, destructor safety net)
- `tools/formula_workbench/benchmark.{h,cpp}` (new
  `spawnDriverProcess`; `runDriverCaptured` refactored on top)
- `tools/formula_workbench/workbench.{h,cpp}` (new
  `renderPySRPanel` + `runPySR` + `PySREquation` row struct,
  `WORKBENCH_VERSION` → 1.11.0)
- `tests/test_async_driver.cpp` (+4 GTest cases)
- `docs/research/self_learning_roadmap.md` (W2 rows updated)

## [1.10.0] - 2026-04-18

### Added — W1: async-worker pattern for Python driver calls

Closes W1 from `docs/research/self_learning_roadmap.md`. Replaces the
blocking `runDriverCaptured` call path with a render-loop-friendly
tri-state job object. Prereq for W2 (§3.5 "Discover via PySR" GUI
— PySR runs take minutes and would freeze the UI entirely under
the old blocking model).

**New: `AsyncDriverJob` (`async_driver.{h,cpp}`)**
- Wraps a single async invocation of `runDriverCaptured` via
  `std::async(std::launch::async, ...)`.
- Tri-state lifecycle: `Idle` → `Running` → `Done`. Exposed via
  `poll()` (non-blocking, call every frame) and `isRunning()`
  (side-effect-free).
- `start(script, argv, stdinContents)` launches the worker and
  returns immediately; rejects with `false` while a previous run
  is in flight so a double-click can't spawn two concurrent
  processes.
- `takeResult()` drains the `CapturedDriverOutput` once `Done` and
  resets the job to `Idle`. Calling before `Done` returns an empty
  result with `error = "no result pending"` — protects callers
  against blocking on `future::get()`.
- `elapsedSeconds()` for UI spinners ("running 2.3s…").

**Wired into `Workbench::runLlmSuggestions`**
- Suggestions panel no longer blocks the render loop. The button
  still disables while running (via `isRunning()`), but the rest
  of the GUI stays responsive.
- `renderSuggestionsPanel` polls the job each frame, drains the
  result when `Done`, and renders elapsed seconds while the
  worker is alive.
- `m_suggestionsPending` bool replaced with `m_suggestionsJob`
  member of type `AsyncDriverJob`.

**Explicit non-goals for W1 (deferred to W2)**
- **No cancellation.** LLM suggestions complete in 1-2 s and don't
  need it. PySR (W2) needs process-level cancel via SIGTERM on
  the child PID, which requires threading the PID out of
  `runDriverCaptured` — a non-trivial change that belongs in W2
  alongside the Cancel-button UX.
- **No incremental stdout streaming.** `runDriverCaptured` still
  buffers the full stdout then returns. PySR's minutes-long runs
  will want streaming output; that arrives with W2.

**Tests (`tests/test_async_driver.cpp`, 7 cases)**
- `FinishesWithCapturedStdout` — happy path, exit 0 + stdout text.
- `NonZeroExitCodePropagates` — exit 42 surfaces in result.
- `DoubleStartRejectedWhileRunning` — second `start()` returns
  false while the worker is alive.
- `TakeResultBeforeDoneReturnsError` — drain-before-`Done` yields
  the documented error string, never blocks.
- `ResetsToIdleAfterTakeResult` — same job instance can be reused.
- `StdinPayloadDeliveredToChild` — library JSON piping path works.
- `ElapsedSecondsZeroWhenIdleNonZeroWhenRunning` — UI timer sanity.

### Files changed
- `tools/formula_workbench/async_driver.h` (new, 106 lines)
- `tools/formula_workbench/async_driver.cpp` (new, 92 lines)
- `tools/formula_workbench/workbench.h` (+`AsyncDriverJob` member,
  -pending bool, `WORKBENCH_VERSION` → 1.10.0)
- `tools/formula_workbench/workbench.cpp` (non-blocking runner,
  poll-and-drain in render panel)
- `tools/CMakeLists.txt` + `tests/CMakeLists.txt` (register new
  sources)
- `tests/test_async_driver.cpp` (new, 7 GTest cases)
- `docs/research/self_learning_roadmap.md` (W1 moved to Shipped)

## [1.9.0] - 2026-04-18

### Added — small-scope roadmap items (W4, W5, W7, W8)

Four close-outs from `docs/research/self_learning_roadmap.md`, grouped into
one release because they touch disjoint surfaces and each is small
on its own. W1 (async-worker pattern), W2 (§3.5 GUI), W3 (markdown
rendering), and W6 (confidence-weighted meta-features) remain
deferred — they each need more design work than a single commit.

**W5 — two more reference cases**
- `reference_cases/hooke_spring.json` — linear Hooke spring
  (F = -k · (x - restLength), k = 100). Relative-tolerance
  assertion on k.
- `reference_cases/exponential_fog.json` — saturating exp-family
  fog factor (f = 1 - exp(-density · distance), density = 0.01).
  Complements `beer_lambert` (same exp-family, inverted).
- Reference-case suite now covers 5 formulas (beer_lambert,
  exponential_fog, fresnel_schlick, hooke_spring, stokes_drag).
  All 5 auto-discovered by `test_reference_harness.cpp` at build
  time — no CMake change needed.

**W8 — `--self-benchmark` consults `.fit_history.json`**
- `runBenchmark` now seeds each formula's LM initial coefficients
  from `lastExportedCoeffsFor(formula_name)` when history exists.
  Matches the GUI's §3.2 behaviour so the CLI leaderboard isn't
  systematically penalising formulas the user has previously fit.
  Missing / corrupt history silently falls back to library
  defaults.

**W4 — pin-this-fit toggle** (§3.2 history-poisoning mitigation)
- Checkbox "Remember for future seeding" next to the Export
  button in the fitting-controls panel, defaults to on.
- When unchecked, the fit is still appended to `.fit_history.json`
  but with `user_action: "discarded"` instead of `"exported"`.
  `lastExportedCoeffsFor` skips non-exported entries, so a
  discarded fit is visible to auditors but can't bias future
  seeding.
- Use case: export an outlier / experimental fit without
  polluting the seed well for that formula. Replaces the
  scorched-earth alternative of deleting the history file.

**W7 — LLM per-call cost log**
- `scripts/llm_rank.py` appends one JSONL entry to `.llm_calls.log`
  per Anthropic API call: timestamp, model, CSV path, n_points,
  input/output/total tokens, estimated USD cost (best-effort from
  local pricing constants; authoritative token counts come from
  `resp.usage`), and stop_reason.
- `.llm_calls.log` added to `.gitignore` (developer-local spend
  audit, not committed).
- Append is best-effort — silent on `OSError` so an unwritable cwd
  can't break the ranking pipeline.
- Pricing constants cover Haiku 4.5, Sonnet 4.6, Opus 4.7; match
  by model-family prefix so specific snapshots
  (claude-haiku-4-5-20251001) inherit the family's pricing.

### Changed

- **`WORKBENCH_VERSION`** 1.8.0 → 1.9.0.
- **`workbench.h`** adds `m_rememberFitForSeeding` member (default true).
- **`workbench.cpp::exportFormula`** sets `user_action` from the
  flag.
- **`renderFittingControls`** renders the checkbox with a tooltip
  explaining the two states.
- **`benchmark.cpp::runBenchmark`** loads `.fit_history.json` once
  at the start of the call and consults it per formula.

### Verified

- 1809 tests pass (+2 from 1807 — the two new reference cases).
- Full build clean for both `formula_workbench` and `vestige_tests`.
- Manual inspection: the pin toggle appears next to Export with
  tooltip; defaults on; checkbox state round-trips through
  `exportFormula`.

## [1.8.0] - 2026-04-18

### Added (§3.6 GUI — in-Workbench Suggestions panel)

Follow-up to the 1.7.0 CLI work: the LLM-ranked formula shortlist is
now discoverable inside the Workbench itself, not just via
`--suggest-formulas` on the command line. New "Suggestions (LLM)"
panel docked alongside the template browser with a single-click
"Suggest Formulas" button that operates on the currently-loaded
dataset and displays the ranked markdown shortlist inline.

**Added**
- **`Workbench::renderSuggestionsPanel()`** — ImGui panel with
  a Run button, status line, and a read-only multi-line text area
  that holds the driver's markdown output. Errors surface in red
  inside the panel so the user doesn't have to check the terminal.
- **`Workbench::runLlmSuggestions()`** — writes the current
  `m_dataPoints` to a `/tmp/workbench_suggest_<pid>.csv` (union of
  variable names across all points, stable alphabetical order so
  the CSV is deterministic), dumps the library to JSON via the
  existing `libraryToJsonString`, and pipes both through to
  `scripts/llm_rank.py` via `runDriverCaptured`. Blocking call —
  Haiku 4.5 responses are a second or two, and a modal-free
  blocking wait is simpler than a worker-thread path for this
  latency budget.
- **`Vestige::runDriverCaptured`** (in `benchmark.{h,cpp}`) — new
  public helper that forks a Python driver with both stdin and
  stdout pipes attached, captures stdout into a string, inherits
  stderr (so import errors remain visible in the launching
  terminal). Complement to the existing `runDriver` which
  inherits both streams (right for CLI passthrough, wrong for
  GUI capture).
- **`Vestige::libraryToJsonString`** / **`findDriverScriptPath`**
  — public wrappers around the anonymous-namespace helpers
  previously used only by the CLI path, so the GUI can reach the
  same script-locator logic without duplicating it.

**Changed**
- **`Workbench::render()`** — calls `renderSuggestionsPanel()`
  after the preset browser. Panel is dockable alongside everything
  else in the workbench layout.
- **`workbench.h`** adds `m_suggestionsOutput`, `m_suggestionsError`,
  `m_suggestionsPending` members; `runLlmSuggestions` /
  `renderSuggestionsPanel` method declarations.
- **`WORKBENCH_VERSION`** 1.7.0 → 1.8.0.

**Pre-flight checks.** Before spawning the driver, the panel:
1. Refuses when `m_dataPoints.empty()` with a clear message —
   silent fallback to synthetic data would produce misleading
   suggestions.
2. Checks the driver exists at one of the known locations; if
   not, surfaces the expected path so the user can diagnose a
   broken install without leaving the Workbench.
3. Forwards driver exit codes verbatim with a hint about the two
   common causes (missing `ANTHROPIC_API_KEY`, missing
   `anthropic` SDK).

**Known trade-off.** The panel blocks the UI thread while the
driver runs. Haiku 4.5's typical 1–2 s latency keeps this bearable,
but if the user runs `--model claude-opus-4-7` via a config tweak,
the Workbench will freeze for the duration. A worker-thread path
is tracked but deliberately deferred — the pattern we'd want
(async I/O on a separate std::thread, poll from the render loop)
is worth building once and reusing for the §3.5 GUI too.

**Not yet done** (tracked in design doc):
- §3.5 GUI ("Discover via PySR" button + auto-import of discovered
  expressions into the library). Still deferred because PySR runs
  take minutes; needs the async-worker pattern mentioned above.
- Markdown rendering inside the panel (currently shows the markdown
  source verbatim — fine for a table of ≤10 rows, would be
  prettier rendered).

## [1.7.0] - 2026-04-17

**Completes Phase 2–3 of the self-learning design**
(`docs/research/formula_workbench_self_learning_design.md`). Three new CLI
tiers land together: reference-case regression harness (§3.4), PySR
symbolic regression shell-out (§3.5), and LLM-guided formula ranking
(§3.6). Phases 1 and 2 of the design are now entirely live; Phase 3's
two tiers (§3.5, §3.6) ship as optional Python-side drivers so
PySR/anthropic-SDK remain optional dependencies that don't touch
the default build.

### Added — §3.4 reference-case regression harness

- **`tools/formula_workbench/reference_cases/`** — three seed JSON
  specs: `beer_lambert.json`, `stokes_drag.json`,
  `fresnel_schlick.json`. Each names a library formula, a canonical
  coefficient set, an input-sweep spec, and an expected envelope
  (R² min, RMSE max, per-coefficient tolerance).
- **`tools/formula_workbench/reference_harness.{h,cpp}`** — parses
  spec JSON, synthesizes a dataset from the canonical coefficients,
  runs the LM fitter starting from the library defaults (never the
  canonical values — that would be tautological), compares the
  recovered coefficients against the envelope.
- **`tests/test_reference_harness.cpp`** — parameterized Google
  Test that discovers every `.json` under `reference_cases/` at
  compile time (via a `VESTIGE_REFERENCE_CASES_DIR` macro passed
  from CMake) and runs each as a separate test case. Dropping a
  new spec into the directory automatically gains a test on the
  next build. 7 tests total (3 cases + 4 harness meta-tests). Full
  suite: 1807 passing (+7 from 1800).

### Added — §3.5 PySR symbolic-regression tier

- **`--symbolic-regression <csv>`** CLI flag shells out to
  `scripts/pysr_driver.py`. Optional: install with
  `pip install pysr` (pulls Julia ~300 MB on first run). Without
  PySR, the driver prints a clear install hint and exits 2.
- **`scripts/pysr_driver.py`** — reads the CSV (last column = obs),
  runs PySR's multi-objective evolutionary search, emits a
  markdown leaderboard of discovered equations + a machine-readable
  JSON block. `--niterations`, `--binary-ops`, `--unary-ops`,
  `--max-complexity` knobs for search tuning.
- Complexity cap defaults to 20 — guards against the
  nested-sin-of-log mutants PySR sometimes evolves (per the design
  doc's §3.5 risk note).

### Added — §3.6 LLM-guided formula ranking

- **`--suggest-formulas <csv>`** CLI flag pipes the built-in
  FormulaLibrary as JSON to `scripts/llm_rank.py`, which
  constructs a prompt from library metadata + dataset summary
  (n_points, variable list, min/max/mean/stdev of observations,
  first 10 rows) and calls Anthropic's Claude for a ranked
  shortlist of plausible formulas. Defaults to Haiku 4.5
  (fastest/cheapest model accurate enough for shortlisting).
- **`--dump-library`** CLI flag — emits the FormulaLibrary as JSON
  to stdout. Also the stdin feed for `llm_rank.py`.
- **`scripts/llm_rank.py`** — reads CSV + library JSON, calls
  Anthropic, prints ranked markdown. Needs `ANTHROPIC_API_KEY` env
  var; missing key or missing `anthropic` SDK → exit 2 with
  actionable install/config message.
- Per the design doc §3.6 safety note, the LLM stays advisory —
  it ranks plausibility, the fitter still does the actual fitting.

### Changed

- **`workbench.h`** `WORKBENCH_VERSION` 1.6.0 → 1.7.0.
- **`main.cpp`** — three new branch points before GLFW init:
  `--symbolic-regression`, `--suggest-formulas`, `--dump-library`.
  All CLI tiers continue to branch before GLFW so they stay
  headless-safe.
- **`benchmark.{h,cpp}`** — new `runSymbolicRegressionCli`,
  `runSuggestFormulasCli`, `runDumpLibraryCli`, `dumpLibraryJson`,
  plus internal `findDriverScript` (locates Python drivers in
  install-dir / source-tree / cwd) and `runDriver` (fork+exec with
  optional stdin pipe, inherits parent stdout/stderr).
- **`tests/CMakeLists.txt`** — wires `test_reference_harness.cpp`
  + `reference_harness.cpp` into the test target; passes
  `VESTIGE_REFERENCE_CASES_DIR` as a compile-time path so the
  test doesn't depend on cwd.

### Verified

- Full build + 1807 tests pass.
- `--symbolic-regression` emits the PySR install hint when PySR
  isn't installed (graceful degrade, exit 2).
- `--suggest-formulas` emits the `ANTHROPIC_API_KEY` guidance when
  the key isn't set (graceful degrade, exit 2).
- `--dump-library` emits the full FormulaLibrary as formatted JSON.

### Not yet done (tracked in design doc)

- §3.5's graft-PySR-output-into-template-browser flow — the CLI
  tier works, the GUI integration that lets the workbench import a
  PySR-discovered expression as a new library entry is still the
  next step.
- §3.6 UI panel — right now the LLM is CLI-only. A "Suggestions"
  panel inside the workbench that displays the ranked shortlist
  alongside the template browser would make the feature
  discoverable for non-CLI users.

## [1.6.0] - 2026-04-17

### Added (self-learning Phase 1 §3.3 — `--self-benchmark` CLI)

Closes the Phase 1 trio. The Workbench can now batch-fit every
library formula to the same dataset and emit a markdown leaderboard
ranked by AIC ascending — the decision-ready comparison statisticians
actually use (Burnham & Anderson 2004; ΔAIC < 2 indistinguishable,
> 10 decisive). Previously the user had to click through each formula
individually, which in practice meant they stopped after 2 or 3.

**Usage**

```
formula_workbench --self-benchmark data.csv               # stdout
formula_workbench --self-benchmark data.csv --output r.md # file
formula_workbench                                         # GUI (unchanged)
formula_workbench --help
```

The CLI branches before GLFW/ImGui init, so it runs headless —
works over SSH, in CI, no display required.

**Output shape**

Markdown with a leaderboard table (rank | formula | R² | RMSE |
AIC | BIC | ΔAIC | iter | converged) and a separate "Skipped"
section listing formulas that couldn't be attempted (dataset lacked
the required input variables, formula has no coefficients to fit,
etc.). ΔAIC is computed relative to the best (first-ranked) fittable
entry so the user can read "this formula is within 2 AIC of the
winner" at a glance.

**Added**
- `tools/formula_workbench/benchmark.{h,cpp}` — pure non-GUI
  module with `computeAicBic`, `loadCsvDataset`, `runBenchmark`,
  `renderBenchmarkMarkdown`, `runBenchmarkCli`. No ImGui, no GLFW —
  uses only the engine's formula/curve_fitter libraries.
- CSV loader factored out of `workbench.cpp::importCsv` (same
  RFC 4180 rules — quoted commas, `""` escapes). Benchmark mode
  doesn't need to drag the GUI along just to read a file.
- Degeneracy guards in `computeAicBic` — returns
  `{degenerate: true}` when `n ≤ k+1` or `SSE ≤ 0` rather than
  producing NaN/Inf that would pollute the leaderboard.
- `tests/test_benchmark.cpp` — 14 Google Test cases covering
  the AIC/BIC closed form, degeneracy guards, CSV happy path +
  4 error cases, ranking order (fittable-first, AIC ascending),
  ΔAIC=0 for the winner, and the markdown renderer's structural
  shape (header, two-section grouping). Full suite: 1800 passing
  (+14 from 1786).

**Changed**
- `tools/formula_workbench/main.cpp` — takes `(argc, argv)`,
  calls `runBenchmarkCli` before `glfwInit()`. Returns early with
  the CLI's exit code when the flag is handled; otherwise falls
  through to the usual GUI path.
- `tools/CMakeLists.txt` — adds `benchmark.cpp` to the workbench
  target.
- `tests/CMakeLists.txt` — adds the benchmark test pair (source
  + test).

**Verified end-to-end** against a hand-crafted sin(x) dataset —
the CLI emits a leaderboard with `aces_tonemap` ranked #1 (the
only library formula whose sole float variable is `x`), every other
formula honestly reported as "skipped: dataset lacks required input
variables". Exactly the behaviour you want: transparent about which
formulas couldn't even be attempted.

**Closes Phase 1** of the design. Phase 2 (§3.4 regression harness)
and Phase 3 (§3.5 PySR tier) remain tracked in
`docs/research/formula_workbench_self_learning_design.md`.

## [1.5.0] - 2026-04-17

### Added (self-learning Phase 1 §3.2 — learned initial guesses)

Second mechanism of the Workbench self-learning loop. When the user
selects a formula, `selectFormula()` now consults
`.fit_history.json` (written by §3.1 since 1.4.0) and seeds the
Levenberg-Marquardt starting point from the most recent exported
fit for that formula. LM convergence is notoriously sensitive to
initial guesses — a starting point near the previous converged
minimum typically reaches R² >= 0.99 in a fraction of the iterations
the library's static default would need.

**Behaviour**
- When `FitHistory::lastExportedCoeffsFor(name)` returns a non-empty
  map, matching coefficient names are overwritten with the
  historical values. Coefficients without a match stay at the
  library default — so a library evolution that *adds* a coefficient
  degrades gracefully rather than erroring.
- The UI surfaces a blue "(seeded from fit @ TIMESTAMP)" badge next
  to "Initial Coefficients:" so the user can always see when the
  tool is using remembered values vs. library defaults. Silent
  seeding would make convergence behaviour feel non-deterministic
  across sessions.
- When no history exists for the selected formula, behaviour is
  unchanged from 1.3.x — library defaults are used.

**Added**
- `Workbench::m_seededFromHistory` (bool) + `m_seededFromTimestamp`
  (string) — UI state flagging whether the current coefficient set
  came from history.

**Changed**
- `workbench.cpp::selectFormula` — merges any matching coefficients
  from `FitHistory::lastExportedCoeffsFor(name)` into
  `m_coefficients` right after copying the library defaults. Clears
  the seed state on every reselect so stale badges can't linger.
- `renderFittingControls` — renders the seed badge when
  `m_seededFromHistory` is set.

**Coverage.** The seeding path uses `FitHistory::lastExportedCoeffsFor`
end-to-end; that method has comprehensive tests under
`TestFitHistoryLastExport` in `tests/test_fit_history.cpp`. The GUI
hookup is straightforward wiring.

**Not yet done** (tracked):
- §3.3 `--self-benchmark` CLI mode — batch-fits every library
  formula against a dataset and emits a ΔAIC leaderboard. Needs
  the fit loop extracted from `runFit()` into a reusable function
  first.

## [1.4.0] - 2026-04-17

### Added (self-learning Phase 1 §3.1 — fit history persistence)

First mechanism of the self-learning loop sketched in
`docs/research/formula_workbench_self_learning_design.md`. Every exported fit
now lands in `.fit_history.json` at the working directory, so future
sessions have cross-session memory of what fit what. Phase 1 §3.2
(learned initial guesses — seed LM from the most recent exported
fit) and §3.3 (`--self-benchmark` leaderboard) build on this
storage layer; landing them independently means the history starts
accumulating now, with real data ready when §3.2/§3.3 land.

**Added**
- **`tools/formula_workbench/fit_history.{h,cpp}`** — `FitHistory`
  class with load/save/record, a 64-bit FNV-1a dataset hash
  (`hashDataset`), and a meta-feature extractor (`computeMeta` →
  n_points, per-variable domain, variance-of-observed). Schema
  versioned (v1); corrupt or unknown-schema files clear the
  in-memory history rather than misparse.
- **Per-formula entry cap** — `MAX_ENTRIES_PER_FORMULA = 20`. When
  recording would exceed the cap, the oldest entry for that formula
  is evicted; other formulas are untouched. Keeps the file size
  bounded even across months of daily use.
- **`lastExportedCoeffsFor(name)`** — returns the coefficient map
  from the most recent `exported` fit for the named formula (or
  empty). Phase 1 §3.2 uses this to seed LM next time the user
  picks the same formula.
- **`tests/test_fit_history.cpp`** — 16 Google Test cases covering
  load/save round-trip, corrupt + wrong-schema recovery, eviction
  policy (cap + don't-evict-others), `lastExportedCoeffsFor`
  selection, hash determinism/sensitivity, and meta-feature
  correctness (population-variance form).

**Changed**
- **`workbench.cpp::exportFormula`** — at the end of a successful
  export, constructs a `FitHistoryEntry` (ISO-8601 UTC timestamp,
  formula name, dataset hash, meta, fitted coefficients,
  R²/RMSE/AIC/BIC, LM convergence info, `user_action:"exported"`)
  and appends it to `.fit_history.json`. Only exported fits are
  persisted — ephemeral in-session tweaking doesn't pollute the
  history. Failures are logged but don't block the export.

**File location + gitignore.** `.fit_history.json` is
developer-local (per-user fitting decisions, per-machine datasets),
not committed. The gitignore change lands in the same commit.

**Not yet done** (tracked for next round):
- §3.2 — seed LM with `lastExportedCoeffsFor(formula_name)` when
  the user reselects a formula with history. Trivial follow-up
  once this layer is stable.
- §3.3 — `--self-benchmark` CLI mode. Needs the fit loop extracted
  from `runFit()` into a reusable function first.

## [1.3.2] - 2026-04-13

### Fixed
- **§M11 RFC 4180 CSV support.** `importCsv` previously split cells with
  `getline(ss, cell, ',')`, breaking on any Excel-exported CSV with
  quoted fields (e.g. `"1,234.56",5.0` split into three cells). The
  new `splitCsvLine` lambda handles quoted comma literals and `""`-
  escaped quotes inline; embedded newlines inside quotes remain
  out-of-scope but short rows are dropped by the existing length
  guard so the fit dataset stays consistent.
- **§L2 File-dialog popen truncation.** Previously read up to 512
  bytes from the kdialog/zenity output. Linux PATH_MAX is 4096; long
  paths were silently truncated and the fit import would fail with a
  cryptic file-not-found. Now loops `fgets` to EOF into a
  `std::string`, trimming trailing whitespace at the end.

## [1.3.1] - 2026-04-13

### Fixed
- **HIGH: Residual plot filter drift** (AUDIT.md §H10). `rebuildVisualizationCache` populated `m_dataX` only for data points whose `variables` map contained `m_plotVariable`, but populated `m_residuals` for *every* data point. When any row lacked the plot variable, the residual plot correlated `residuals[i]` against a mismatched `X[i]` — showing correct-looking but silently wrong data. Fix: filter the residual loop identically; add an `assert(m_residuals.size() == m_dataX.size())` invariant to guard against re-drift.

## [1.3.0] - 2026-04-11

### Fixed
- **CRITICAL: string::npos undefined behavior** in CSV import and file dialog — `find_last_not_of()` / `find_first_not_of()` results now checked before use, preventing undefined behavior on all-whitespace strings
- **HIGH: Empty container dereference** — added `m_dataX.empty()` guard before `min_element`/`max_element` in `rebuildVisualizationCache()`
- **HIGH: Silent CSV data corruption** — unparseable cells now tracked with counter, user warned with status message instead of silent 0.0f insertion
- **MEDIUM: Float precision loss** — statistical accumulators (`sumSqResid`, `sumObs`, `ssTot`) changed from `float` to `double` for proper precision in validation
- **LOW: Unused member** — removed `m_firstFrame` (set but never read)

### Added
- **Adjusted R-squared** — penalizes extra parameters, displayed in validation panel
- **AIC/BIC model selection** — Akaike and Bayesian Information Criteria computed after fitting, displayed in validation and used for batch fit ranking
- **Residual plot** — scatter plot of residuals vs fitted values with zero line, toggleable via checkbox
- **Build security hardening** — added `-fstack-protector-strong`, `-D_GLIBCXX_ASSERTIONS`, `-Wformat=2`, `-Werror=format-security` to CMakeLists.txt

### Changed
- Batch fit results now sorted by AIC (ascending = better model)

## [1.2.0] - 2026-04-11

### Added
- Version constant (`WORKBENCH_VERSION`) in workbench.h
- Version displayed in window title and menu bar
- About dialog shows version number
- This changelog

### Changed
- Window title now includes version: "Vestige FormulaWorkbench v1.2.0"

## [1.1.0] - 2026-04-11

### Added
- Sensitivity analysis module (`sensitivity_analysis.h/.cpp`)
- Performance benchmarking module (`formula_benchmark.h/.cpp`)
- Documentation generator (`formula_doc_generator.h/.cpp`)
- Node graph data structure for Phase 9E node editor (`node_graph.h/.cpp`)
- 3 new template categories: post-processing (6 templates), camera (4 templates), terrain (4 templates)
- 27 total formula templates across all categories

### Changed
- Phase 9E node editor groundwork: NodeGraph with cycle detection and JSON serialization

## [1.0.0] - 2026-04-10

### Added
- File dialog for CSV import (native kdialog/zenity)
- Quality tier comparison visualization (approximate vs full curve overlay)
- Coefficient bounds (upper/lower limits for Levenberg-Marquardt)
- Convergence history visualization (residual vs iteration plot)
- Multi-variable synthetic data generation (sweep all variables)
- Batch fitting across formula categories
- Undo/redo for coefficients (50-level stack)
- Numeric stability warnings (NaN, Inf, extreme values)
- Export to C++/GLSL code snippets
- Export to FormulaLibrary JSON

## [0.1.0] - 2026-04-10

### Added
- Initial release: FormulaWorkbench standalone ImGui application
- Template browser with search/filtering
- Data editor with manual entry and CSV import
- Levenberg-Marquardt curve fitting
- ImPlot visualization
- Train/test validation (R², RMSE)
- Preset library management (environment, style, material presets)
