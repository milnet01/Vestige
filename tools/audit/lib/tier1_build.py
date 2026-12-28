# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""Tier 1: build compilation and test execution."""

from __future__ import annotations

import logging
import re

from .config import Config
from .findings import Finding, Severity
from .utils import in_excluded_dir, run_shell_cmd

log = logging.getLogger("audit")

# One test's result line in ctest's output when the test did not pass:
#   3/9 Test #3: Name .......***Failed  0.10 sec
#   4/9 Test #4: Name .......Subprocess aborted***Exception:  0.10 sec
#   5/9 Test #5: Name .......***Not Run  0.00 sec
# A test disabled in CMake also reads "Not Run"; ctest does not count it failed.
_CTEST_FAILURE_RE = re.compile(
    r"\s*\d+/\d+ Test\s+#\d+:\s+(\S+)\s+\.+.*?"
    r"\*\*\*(?:Failed|Exception|Timeout|Not Run(?! \(Disabled\)))")


def run_build(config: Config) -> tuple[list[Finding], dict]:
    """Run the build command and parse warnings/errors.

    Returns (findings, summary_dict).
    """
    findings: list[Finding] = []
    summary = {"warnings": 0, "errors": 0, "build_ok": False}

    build_cmd = config.get("build", "build_cmd")
    if not build_cmd:
        log.info("No build command configured — skipping build check")
        config.add_gap(1, "build", "no build command configured", failed=False)
        return findings, {}

    # build_cmd is user-authored (e.g. "cmake --build build 2>&1"); shell
    # interpretation is legitimately needed for redirection / chaining.
    # Use run_shell_cmd so the shell=True surface is explicit + auditable.
    log.info("Running build...")
    timeout = config.get("build", "build_timeout", default=300)
    rc, stdout, stderr = run_shell_cmd(build_cmd, cwd=config.root, timeout=timeout)
    timed_out = rc == -1 and stderr.startswith("TIMEOUT")
    output = stdout + "\n" + stderr
    warning_regex = config.get("build", "warning_regex", default=r"warning:|error:")

    for line in output.splitlines():
        if re.search(warning_regex, line, re.IGNORECASE):
            # Skip diagnostics from excluded directories
            where = re.match(r"(.+?):\d+:", line)
            if where:
                excluded = in_excluded_dir(where.group(1), config.root, config.exclude_dirs,
                                           config.build_dir)
            else:
                # Such as a linker's message: it names a library, not a source line.
                excluded = any(folder in line for folder in config.exclude_dirs)
            if excluded:
                continue
            is_error = "error:" in line.lower()
            if is_error:
                summary["errors"] += 1
            else:
                summary["warnings"] += 1

            # Try to extract file:line from the warning
            m = re.match(r"(.+?):(\d+):\d*:?\s*(warning|error):\s*(.*)", line)
            if m:
                findings.append(Finding(
                    file=m.group(1),
                    line=int(m.group(2)),
                    severity=Severity.HIGH if is_error else Severity.MEDIUM,
                    category="build",
                    source_tier=1,
                    title=m.group(4).strip()[:120],
                    detail=line.strip(),
                    pattern_name="compiler",
                ))

    summary["build_ok"] = (rc == 0)
    # A linker error has no file:line, so it is counted but makes no finding.
    # Report the failure unless some error already has a finding of its own.
    located_error = any(f.severity is Severity.HIGH for f in findings)
    if timed_out:
        config.add_gap(1, "build", f"timed out after {timeout}s")
    if rc != 0 and (timed_out or not located_error):
        findings.append(Finding(
            file="",
            line=None,
            severity=Severity.CRITICAL,
            category="build",
            source_tier=1,
            title=(f"Build timed out after {timeout}s" if timed_out
                   else "Build failed with non-zero exit code"),
            detail=f"Exit code: {rc}",
            pattern_name="build_failure",
        ))

    log.info("Build: %s, %d warnings, %d errors",
             "OK" if summary["build_ok"] else "FAILED",
             summary["warnings"], summary["errors"])
    return findings, summary


def run_tests(config: Config) -> tuple[list[Finding], dict]:
    """Run the test suite and parse results.

    Returns (findings, summary_dict).
    """
    findings: list[Finding] = []
    summary = {"passed": 0, "failed": 0, "skipped": 0, "total": 0, "tests_ok": False}

    test_cmd = config.get("build", "test_cmd")
    if not test_cmd:
        log.info("No test command configured — skipping tests")
        config.add_gap(1, "tests", "no test command configured", failed=False)
        return findings, {}

    # Configurable via build.test_timeout in audit_config.yaml.
    # Default 1800 s: an ASan test run on a CI runner passes 600 s.
    test_timeout = config.get("build", "test_timeout", default=1800)

    # test_cmd is user-authored (e.g. "cd build && ctest ..."); see build.
    log.info(f"Running tests (timeout {test_timeout}s)...")
    rc, stdout, stderr = run_shell_cmd(test_cmd, cwd=config.root, timeout=test_timeout)
    output = stdout + "\n" + stderr

    # Parse ctest summary line: "X% tests passed, N tests failed out of M"
    m = re.search(r"(\d+)% tests passed,\s*(\d+) tests failed out of (\d+)", output)
    if m:
        summary["failed"] = int(m.group(2))
        summary["total"] = int(m.group(3))
        summary["passed"] = summary["total"] - summary["failed"]

    # Count skipped (ctest marks as "Not Run")
    skipped = re.findall(r"Not Run", output)
    summary["skipped"] = len(skipped)

    summary["tests_ok"] = (rc == 0)

    # Find individual test failures
    named: set[str] = set()
    for line in output.splitlines():
        fail_match = _CTEST_FAILURE_RE.match(line)
        if fail_match:
            named.add(fail_match.group(1))
            findings.append(Finding(
                file="tests/",
                line=None,
                severity=Severity.HIGH,
                category="tests",
                source_tier=1,
                title=f"Test failed: {fail_match.group(1)}",
                detail=line.strip(),
                pattern_name="test_failure",
            ))

    unnamed = summary["failed"] - len(named)
    if named and unnamed > 0:
        findings.append(Finding(
            file="tests/",
            line=None,
            severity=Severity.HIGH,
            category="tests",
            source_tier=1,
            title=f"{unnamed} more failed test(s) that the test output does not name",
            pattern_name="test_failure_unnamed",
        ))

    timed_out = rc == -1 and stderr.startswith("TIMEOUT")
    if timed_out or (rc != 0 and not m):
        config.add_gap(1, "tests", f"timed out after {test_timeout}s" if timed_out
                       else f"no result summary, exit code {rc}")
    if rc != 0 and not findings:
        findings.append(Finding(
            file="tests/",
            line=None,
            severity=Severity.HIGH,
            category="tests",
            source_tier=1,
            title=(f"Test run timed out after {test_timeout}s" if timed_out
                   else f"Test run failed (exit code {rc}) without naming a test"),
            pattern_name="test_run_failure",
        ))

    log.info("Tests: %d passed, %d failed, %d skipped",
             summary["passed"], summary["failed"], summary["skipped"])
    return findings, summary


def run(config: Config) -> tuple[list[Finding], dict]:
    """Run all Tier 1 build checks. Returns (findings, summary).

    Honours `--no-tests` (audit.py flag, threaded into config as
    `runtime.skip_tests`): the build pass always runs, but the test
    pass is skipped when the caller has already verified the suite
    elsewhere (e.g. the CI Linux Debug job's ctest step — see
    `.github/workflows/ci.yml`). Skipping avoids running the same
    suite twice in the same CI pipeline.
    """
    all_findings: list[Finding] = []
    summary: dict = {}

    build_findings, build_summary = run_build(config)
    all_findings.extend(build_findings)
    summary["build"] = build_summary

    if config.get("runtime", "skip_tests", default=False):
        log.info("Skipping test step (--no-tests / runtime.skip_tests=true)")
        summary["tests"] = {"skipped_by_request": True}
        config.add_gap(1, "tests", "skipped by request (--no-tests)", failed=False)
    else:
        test_findings, test_summary = run_tests(config)
        all_findings.extend(test_findings)
        summary["tests"] = test_summary

    return all_findings, summary
