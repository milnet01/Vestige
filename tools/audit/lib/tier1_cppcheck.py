# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""Tier 1: cppcheck static analysis with XML output parsing."""

from __future__ import annotations

import logging

from .config import Config
from .findings import Finding, Severity
from .utils import in_excluded_dir, run_cmd, split_args

log = logging.getLogger("audit")


def run(config: Config) -> list[Finding]:
    """Run cppcheck and parse results into findings."""
    findings: list[Finding] = []
    cpp_config = config.get("static_analysis", "cppcheck", default={})

    if not cpp_config.get("enabled", False):
        if cpp_config.get("missing"):
            config.add_gap(1, "cppcheck", "enabled in the config but not installed")
        log.info("cppcheck disabled — skipping")
        return findings

    binary = cpp_config.get("binary", "cppcheck")
    args = cpp_config.get("args", "")
    targets = cpp_config.get("targets", [])
    timeout = cpp_config.get("timeout", 600)

    # Build argv list for shell=False execution.
    # `args` is authored in audit_config.yaml as a shell-shaped string; split
    # it with shlex so embedded quotes and escape sequences behave the same
    # as they would under a shell but without shell metachar interpretation
    # in the overall command line. `targets` is a YAML list of source dirs.
    cmd: list[str] = [binary, "--xml", "--xml-version=2"]
    if args:
        cmd.extend(split_args(args))
    if isinstance(targets, str):
        cmd.extend(split_args(targets))
    else:
        cmd.extend(targets)

    log.info("Running cppcheck...")
    rc, stdout, stderr = run_cmd(cmd, cwd=config.root, timeout=timeout)

    if rc == -1 and "TIMEOUT" in stderr:
        config.add_gap(1, "cppcheck", f"timed out after {timeout}s")
        findings.append(Finding(
            file="",
            line=None,
            severity=Severity.HIGH,
            category="cppcheck",
            source_tier=1,
            title=f"cppcheck timed out after {timeout}s",
            pattern_name="cppcheck_timeout",
        ))
        return findings

    # cppcheck writes XML to stderr
    if rc != -1:
        findings.extend(_parse_xml(stderr, config))

        if "<?xml" not in stderr:
            # Not XML (an older cppcheck, or args overriding --xml): read text.
            # XML whose findings were all filtered is a clean result, not this.
            findings.extend(_parse_text(stderr, config))

    if rc == -1 or ("<?xml" not in stderr and not findings):
        reason = " ".join((stderr or stdout).split())[:200] or f"no output, exit code {rc}"
        config.add_gap(1, "cppcheck", reason)
        findings.append(Finding(
            file="",
            line=None,
            severity=Severity.HIGH,
            category="cppcheck",
            source_tier=1,
            title=f"cppcheck did not run: {reason}",
            pattern_name="cppcheck_not_run",
        ))

    log.info("cppcheck: %d findings", len(findings))
    return findings


def _parse_xml(xml_text: str, config: Config) -> list[Finding]:
    """Parse cppcheck XML v2 output."""
    findings: list[Finding] = []
    try:
        import xmltodict
    except ImportError:
        log.warning("xmltodict not installed — cppcheck XML output not read")
        config.add_gap(1, "cppcheck", "xmltodict not installed, results not read")
        return findings

    if "<?xml" not in xml_text:
        return findings

    try:
        parsed = xmltodict.parse(xml_text)
    except Exception as e:
        log.warning("Failed to parse cppcheck XML: %s", e)
        config.add_gap(1, "cppcheck", f"output could not be read: {e}")
        return findings

    # xmltodict gives None for an empty element.
    results = parsed.get("results") or {}
    errors = (results.get("errors") or {}).get("error") or []

    # xmltodict returns a single dict if there's only one error
    if isinstance(errors, dict):
        errors = [errors]

    for err in errors:
        err_id = err.get("@id", "")
        severity_str = err.get("@severity", "information")
        msg = err.get("@msg", "")
        verbose = err.get("@verbose", msg)

        # Get location
        location = err.get("location", {})
        if isinstance(location, list):
            location = location[0] if location else {}
        file_path = location.get("@file", "")
        line_num = location.get("@line")

        # Skip external files
        if in_excluded_dir(file_path, config.root, config.exclude_dirs,
                                      config.build_dir):
            continue

        # Skip certain noisy IDs
        if err_id in ("missingIncludeSystem", "unusedFunction", "unmatchedSuppression"):
            continue

        line = int(line_num) if line_num else None
        rel_file = file_path

        findings.append(Finding(
            file=rel_file,
            line=line,
            severity=Severity.from_string(severity_str),
            category="cppcheck",
            source_tier=1,
            title=f"[{err_id}] {msg[:120]}",
            detail=verbose[:200] if verbose != msg else "",
            pattern_name=f"cppcheck:{err_id}",
        ))

    return findings


def _parse_text(text: str, config: Config) -> list[Finding]:
    """Fallback: parse cppcheck plain text output."""
    import re
    findings: list[Finding] = []

    for line in text.splitlines():
        # Format: [file:line]: (severity) message
        m = re.match(r"\[(.+?):(\d+)\]:\s*\((\w+)\)\s*(.*)", line)
        if not m:
            continue

        file_path = m.group(1)
        if in_excluded_dir(file_path, config.root, config.exclude_dirs,
                                      config.build_dir):
            continue

        findings.append(Finding(
            file=file_path,
            line=int(m.group(2)),
            severity=Severity.from_string(m.group(3)),
            category="cppcheck",
            source_tier=1,
            title=m.group(4).strip()[:120],
            pattern_name="cppcheck",
        ))

    return findings
