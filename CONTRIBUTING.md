# Contributing to Vestige

Thank you for your interest in contributing! Vestige is a solo-maintained,
open-source 3D engine ([MIT License](LICENSE)). Contributions are welcome,
and this document explains how to participate effectively.

> **Not a developer?** You can still help — Vestige needs **testers** on
> GPUs and OSes the maintainer doesn't own. See [`TESTING.md`](TESTING.md)
> for a 10-minute smoke-test script and how to file reports. No build
> environment required; pre-built binaries ship on every release.

> **Project status**: Vestige is early-stage. The API is unstable until 1.0.
> Expect breaking changes between minor versions during the 0.x series.
> See [ROADMAP.md](ROADMAP.md) for the current direction.

---

## TL;DR for first-time contributors

1. **Discuss first** — open an issue describing what you'd like to change before
   investing significant time. Avoids wasted effort on changes that don't fit
   the architecture or roadmap.
2. **Build it from source** (instructions below). Confirm the engine compiles
   and the tests pass on your machine.
3. **Make your change** following the [Coding Standards](CODING_STANDARDS.md)
   and the [project rules in CLAUDE.md](CLAUDE.md).
4. **Add tests** for new features and bug fixes ([Tests](#tests)).
5. **Run the audit tool** locally and confirm it reports nothing new from
   your change ([how](#run-the-audit-tool-before-opening-a-pr)).
6. **Sign off** every commit (`git commit -s`) — this is the DCO (Developer
   Certificate of Origin) attestation. See [DCO Sign-Off](#dco-sign-off) below.
7. **Open a PR**: fork the repository, work on a branch in your fork, and
   open the pull request against `main`. Describe *what* changed and *why*.
   No commit-subject format is required.

---

## Building from source

### Requirements

- **C++17** compiler with selectively-adopted C++20 features (see CODING_STANDARDS §0):
  **GCC 13+**, **Clang 18+**, or **MSVC 19.36+** (Visual Studio 2022 17.6+).
- **CMake** 3.21 or newer
- **OpenGL 4.5** capable GPU and driver
- **Linux packages** and **Windows build commands**: see
  [README § Requirements](README.md#requirements)

### Quick build

```bash
git clone https://github.com/milnet01/Vestige.git
cd Vestige
cmake -B build -S . -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
```

The first build pulls third-party deps via CMake `FetchContent` and takes
several minutes. Subsequent builds are incremental.

### Running the demo scene

```bash
./build/bin/vestige
```

Note: a fresh public clone may render with placeholder materials for two
demo blocks (Gold, Wood) because their original textures are not
redistributable in the open-source repo. See [ASSET_LICENSES.md](ASSET_LICENSES.md).

---

## Coding standards

All C++ code must follow [CODING_STANDARDS.md](CODING_STANDARDS.md):

- Files: `snake_case.cpp` / `snake_case.h`, one class per file
- Classes: `PascalCase`
- Functions: `camelCase`
- Members: `m_camelCase`
- Constants: `UPPER_SNAKE_CASE` or `kCamelCase` (match the file you are in)
- Braces: Allman style (opening brace on new line)
- Indentation: 4 spaces
- `#pragma once` for include guards

In addition, the project rules in [CLAUDE.md](CLAUDE.md) apply to all
contributors (not just AI-assisted work):

- **Research before implementation** — major features start with a design
  document before code is written.
- **No workarounds without root-cause investigation** — symptom-suppressing
  patches (capping iterations, swallowing exceptions, disabling checks)
  require explicit justification and a comment explaining why a clean fix
  is not possible.
- **60 FPS minimum** — rendering and per-frame logic must sustain ≥60 FPS
  on the reference hardware (AMD RX 6600 / Ryzen 5 5600).
- **Use the Formula Workbench** for numerical formulas instead of
  hand-coded magic constants. A normal build makes it: run
  `./build/bin/formula_workbench` (it opens a window). See
  [its README](tools/formula_workbench/README.md).
- **Security first** — see [SECURITY.md](SECURITY.md). Memory safety,
  input validation at boundaries, no shell injection.

---

## Tests

Every new feature or bug fix must ship with tests. We use **Google Test**.

```bash
# Build and run all tests
ctest --test-dir build --output-on-failure

# Run a specific test
./build/bin/vestige_tests --gtest_filter='YourTestName*'
```

Test files live in `tests/` and follow `test_<thing>.cpp` naming. Each
top-level engine subsystem (`engine/<name>/`) should be referenced by at
least one test file. The audit tool's Tier 6 sweep flags subsystems
that lack coverage.

For UI/visual changes, run the engine and verify the change on-screen
(or capture a screenshot for the PR) — automated tests verify code
correctness, not visual correctness.

---

## Run the audit tool before opening a PR

The repository ships with a custom audit tool at `tools/audit/`. Run it
against your change to catch issues before review. It needs Python 3 with
PyYAML (the `python3-yaml` package). Its
[README](tools/audit/README.md#audit-tiers) lists the tiers; `-t 6` runs one
tier alone.

```bash
# Quick local check (tier 1 build + static analysis, 2 pattern scan, 3 git diff)
python3 tools/audit/audit.py -t 1 2 3

# Full audit (adds statistics + research + feature coverage)
python3 tools/audit/audit.py
```

Reports go to `docs/AUTOMATED_AUDIT_REPORT.md`. To see what is new, run the
tool before your change and again after it with `--diff`. PRs that add or modify
audit-tool code must also bump the tool's `VERSION` and `CHANGELOG.md`.

### One command for the whole CI gate

You do not need this to open a PR: CI runs on every pull request. It needs
`podman` (the Linux stages run in a container), `gitleaks` at the version
`secret-scan.yml` pins, and, for the Windows stage, Wine with msvc-wine.

To run everything CI runs — both build configs, the full test suite, the
Tier-1 audit, the gitleaks secret scan, the actionlint workflow lint and the
declared-minimum CMake build — in a single pass before pushing:

```bash
scripts/local-ci.sh                    # full mirror — the push gate
scripts/local-ci.sh --quick            # Debug build+test + gitleaks (fast smoke)
scripts/local-ci.sh --no-windows       # skip the MSVC-under-Wine stage
scripts/local-ci.sh --no-cmake-compat  # skip the CMake stages
scripts/local-ci.sh -j 8               # parallel jobs (default: half the threads)
```

Every job in `.github/workflows/ci.yml` now has a local stage, so a clean run
means a green push:

| local-ci stage | ci.yml job |
|---|---|
| Debug build+test | `linux-build-test (Debug)` |
| Release build+test | `linux-build-test (Release)` |
| Windows MSVC build+test | `windows-build-test` |
| Tier-1 audit | `audit-tool-tier1` |
| gitleaks | `secret-scan` |
| actionlint | `workflow-lint` |
| CMake 3.21.0 compat | `cmake-compat` (`3.21.0` leg) |
| CMake latest compat | `cmake-compat` (`latest` leg) |

The pinned 3.21.0
toolchain is downloaded once, checksum-verified, into the gitignored
`.ci-tools/`.

**Exit codes.** `0` = full mirror passed (safe to push). `1` = a stage failed.
`2` = every stage that ran passed, but one was **skipped** (a missing optional
tool) or clang-tidy was absent — a *partial* mirror, which is not a verified
push. The distinction matters: a partial green is what once let three
`containerOutOfBounds` pushes through.

### The pre-push hook

`.githooks/pre-push` runs the full mirror automatically before anything reaches
`origin`, so the gate is enforced rather than remembered. Enable it once per
clone:

```bash
git config core.hooksPath .githooks
```

**Documentation-only pushes skip it.** No job in `ci.yml` builds, tests or lints
prose, so a push touching only `*.md`, `docs/`, `LICENSE`, `.gitignore` or
`CODEOWNERS` cannot change a CI outcome, and charging it a multi-config build is
what teaches people to reach for `--no-verify`. A single non-doc path in the
push arms the gate. Anything the pattern does not recognise is treated as code —
a new file type is gated by default rather than silently exempt.

To bypass deliberately, prefer the greppable form over disabling all hooks:

```bash
VESTIGE_SKIP_LOCAL_CI=1 git push   # skips this gate only
git push --no-verify               # skips every hook; last resort
```

A partial mirror (exit 2) does **not** block the push — a box simply lacking
msvc-wine should not be stuck — but the hook says so loudly, so the unverified
gap is a choice rather than a surprise when CI reddens.

If the audit tool flags something in your change that you believe is a
false positive, you can suppress it via `.audit_suppress` (with
justification) — see `tools/audit/lib/suppress.py`. If the audit
flags something that is intentional but worth tracking, mark it
verified via `--verified-add <key>` instead.

### Windows GL coverage on real hardware

*Maintainer only: `wintest` is the maintainer's own test machine. Skip this
section.*

`local-ci.sh --windows` runs the Windows suite under Wine, where there is no
GL 4.5 context, so **every GL test self-skips** — same as the GitHub
`windows-2022` runner. A green Windows stage therefore says nothing about the
graphics code.

To actually exercise it, run the cross-built binaries on the `wintest` box (a
real Windows 10 machine with a GTX 1050, in `~/.ssh/config`):

```bash
scripts/local-ci.sh --windows          # build first — wintest.sh does not build
scripts/wintest.sh                     # stage + run the whole suite + report
scripts/wintest.sh --filter 'IBL*'     # a gtest filter
scripts/wintest.sh --no-stage          # reuse what is already on the box
```

A user must be logged in at the console on that box: Windows OpenSSH runs in
session 0, which has no interactive desktop, and GL context creation fails
there. The script checks, launches the run into the logged-on session, and
warns loudly rather than reporting a green run in which everything skipped.
Its header comment records the rest of the mechanics.

---

## DCO sign-off

Vestige uses the **Developer Certificate of Origin** (DCO) instead of a
heavyweight Contributor License Agreement (CLA). Every commit must
include a `Signed-off-by:` line attesting that you have the right to
contribute the code:

```
Signed-off-by: Your Name <your.email@example.com>
```

The easiest way to add it is to commit with `-s`:

```bash
git commit -s -m "your commit message"
```

By signing off, you confirm the [DCO 1.1 statement](https://developercertificate.org/):
that the contribution was created in whole or in part by you and you
have the right to submit it under MIT.

PRs without sign-off will be asked to add it before merging.

---

## AI-assisted contributions (welcome, must be disclosed)

Vestige itself is developed with heavy use of Anthropic's Claude Code,
and AI-assisted contributions are explicitly welcome. Two things are
expected:

1. **Disclose** AI use in the PR description. A one-line note like
   "drafted with Claude Code, reviewed and tested locally by me" is
   sufficient.
2. **You own the outcome.** "The AI wrote it" is never an excuse for an
   unreviewed change. The committer is expected to have read,
   understood, and validated every line they sign off on. AI is a
   tool, not a contributor — you are the contributor.

This is a transparency norm, not a filter. AI-assisted PRs are evaluated
on the same merits as any other PR.

---

## What to expect after opening a PR

- **Triage cadence**: this is a solo-maintained project. Expect a first
  response within a week or so. No formal SLA.
- **CI must be green** before review. Push fixes if CI fails.
- **Focused, narrow PRs** are easier to review than sweeping refactors.
  If your change touches many subsystems, consider splitting it.
- **Constructive feedback** — reviewers will ask for revisions. Don't
  take it personally; the goal is a maintainable engine, not a
  competition.

---

## What kinds of contributions are most useful

In rough order of usefulness:

1. **Bug fixes** with reproducer tests
2. **Platform compatibility** — getting Vestige building/running on
   GPUs and OS configurations the maintainer doesn't have access to
3. **Performance improvements** with profiler measurements
4. **Test coverage** for under-tested subsystems (see audit tool's Tier 6)
5. **Documentation** improvements
6. **New features** — discuss in an issue first; not all features fit
   the architecture or roadmap

---

## Reporting security issues

**Do not** open a public issue for security vulnerabilities. See
[SECURITY.md](SECURITY.md) for the disclosure process.

---

## License

By contributing to Vestige, you agree that your contribution is
licensed under the MIT License (see [LICENSE](LICENSE)) and you have
attested to the [DCO](https://developercertificate.org/) by signing
off your commits. The project will not be relicensed away from MIT —
contributors can rely on their work staying under permissive open-source
terms.
