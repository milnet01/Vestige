#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""
Vestige Audit Tool — automated code audit with LLM-optimized reporting.

Usage:
    python3 tools/audit/audit.py                       # Full audit with defaults
    python3 tools/audit/audit.py -t 1 2                # Just build + patterns
    python3 tools/audit/audit.py -b v0.9.0             # Diff against a tag
    python3 tools/audit/audit.py -c other_config.yaml  # Different project
    python3 tools/audit/audit.py --json                # Raw JSON output
    python3 tools/audit/audit.py --no-research         # Skip web research
    python3 tools/audit/audit.py --no-color            # Disable ANSI (CI-friendly)

Exit codes:
    0  completed, no critical findings
    1  with --ci, HIGH findings; without a run, a command that failed
    2  critical findings
    3  incomplete: a check that should have run did not, or the audit could
       not start or crashed (outranks 0-2)
"""

from __future__ import annotations

import argparse
import json
import logging
import os
import sys
import traceback
from collections.abc import MutableMapping
from pathlib import Path
from typing import NoReturn

# Ensure the lib package is importable
SCRIPT_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(SCRIPT_DIR))

# The audit checked less than it should have, or nothing. Never a severity
# code: the nightly job lets those pass with a warning.
EXIT_INCOMPLETE = 3

try:
    from lib.config import ConfigError, load_config
    from lib.runner import AuditRunner
except Exception:  # a package that is not installed, or an error in lib/ itself
    if __name__ != "__main__":
        raise
    # Python's own exit code here is 1, which a caller would read as HIGH findings.
    traceback.print_exc()
    sys.exit(EXIT_INCOMPLETE)


class _Parser(argparse.ArgumentParser):
    """argparse exits 2 on a wrong option, the code for critical findings."""

    def error(self, message: str) -> NoReturn:
        self.print_usage(sys.stderr)
        self.exit(EXIT_INCOMPLETE, f"{self.prog}: error: {message}\n")


def find_default_config() -> Path:
    """Look for audit_config.yaml next to this script."""
    default = SCRIPT_DIR / "audit_config.yaml"
    if default.exists():
        return default
    # Also check current working directory
    cwd_config = Path.cwd() / "audit_config.yaml"
    if cwd_config.exists():
        return cwd_config
    return default  # Will error in load_config if missing


def apply_no_color(
    explicit: bool,
    env: MutableMapping[str, str] | None = None,
    stdout_is_tty: bool | None = None,
) -> bool:
    """Apply the [NO_COLOR](https://no-color.org) convention for this process
    and any subprocesses it spawns.

    Returns True if color output should be suppressed. When True, sets
    ``NO_COLOR=1`` in ``env`` (default: ``os.environ``) so child tools
    (cppcheck, clang-tidy, git, etc.) inherit the preference — the audit
    tool itself currently emits no ANSI, so suppression is delegated to
    children.

    Color is suppressed if any of the following holds:

    * ``explicit`` is True (``--no-color`` CLI flag passed)
    * ``NO_COLOR`` is already set to a non-empty value in ``env``
      (per the no-color.org spec: presence is the signal, regardless
      of value)
    * stdout is not attached to a TTY (piped, redirected, or CI)

    The ``env`` and ``stdout_is_tty`` parameters are injection points for
    tests; production callers should leave them at their defaults.
    """
    if env is None:
        # os.environ is an os._Environ, not a dict; MutableMapping is the
        # type that actually covers both it and the dicts the tests pass, so
        # the assignment no longer needs an ignore.
        env = os.environ
    if stdout_is_tty is None:
        stdout_is_tty = sys.stdout.isatty()

    env_no_color = env.get("NO_COLOR", "")
    disable = explicit or bool(env_no_color) or not stdout_is_tty
    if disable:
        env["NO_COLOR"] = "1"
    return disable


def main() -> int:
    parser = _Parser(
        description="Automated code audit tool with LLM-optimized reporting",
        formatter_class=argparse.RawDescriptionHelpFormatter,
        epilog=__doc__,
    )
    parser.add_argument(
        "--config", "-c",
        default=None,
        help="Path to audit_config.yaml (default: tools/audit/audit_config.yaml)",
    )
    parser.add_argument(
        "--tiers", "-t",
        nargs="+",
        type=int,
        default=None,
        help="Run only specific tiers (e.g., -t 1 2)",
    )
    parser.add_argument(
        "--output", "-o",
        default=None,
        help="Override report output path",
    )
    parser.add_argument(
        "--base-ref", "-b",
        default=None,
        help="Git ref for Tier 3 diff (e.g., v0.9.0, HEAD~5)",
    )
    parser.add_argument(
        "--project-root", "-r",
        default=None,
        help="Override project root directory",
    )
    parser.add_argument(
        "--no-research",
        action="store_true",
        help="Skip Tier 5 (web research)",
    )
    parser.add_argument(
        "--verbose", "-v",
        action="store_true",
        help="Print progress and timing to stderr",
    )
    parser.add_argument(
        "--dry-run",
        action="store_true",
        help="Show what would run without executing",
    )
    parser.add_argument(
        "--json",
        action="store_true",
        dest="json_output",
        help="Output raw JSON instead of markdown report",
    )
    parser.add_argument(
        "--list-patterns",
        action="store_true",
        help="Print all configured grep patterns and exit",
    )
    parser.add_argument(
        "--init",
        action="store_true",
        help="Auto-detect project settings and generate audit_config.yaml",
    )
    parser.add_argument(
        "--force",
        action="store_true",
        help="With --init, replace an existing config file",
    )
    parser.add_argument(
        "--suppress-show",
        action="store_true",
        help="Print current suppressions from .audit_suppress and exit",
    )
    parser.add_argument(
        "--suppress-add",
        metavar="KEY",
        default=None,
        help="Add a dedup_key to .audit_suppress and exit",
    )
    parser.add_argument(
        "--verified-show",
        action="store_true",
        help="Print current verified keys from .audit_verified and exit (D3)",
    )
    parser.add_argument(
        "--verified-add",
        metavar="KEY",
        default=None,
        help="Add a dedup_key to .audit_verified and exit. Findings with "
             "this key will carry a [VERIFIED] tag on future runs. (D3)",
    )
    parser.add_argument(
        "--verified-remove",
        metavar="KEY",
        default=None,
        help="Remove a dedup_key from .audit_verified and exit. (D3)",
    )
    parser.add_argument(
        "--nvd-test",
        action="store_true",
        help="Validate the NVD API key (from NVD_API_KEY env or config) "
             "with a single test query and exit. Exit code 0 = authenticated, "
             "1 = unauthenticated/no key, 2 = key present but rejected.",
    )
    parser.add_argument(
        "--diff",
        action="store_true",
        help="Include differential report comparing against previous audit results",
    )
    parser.add_argument(
        "--ci",
        action="store_true",
        help="CI mode: emit GitHub Actions annotations and set exit code by severity",
    )
    parser.add_argument(
        "--patterns",
        choices=["strict", "relaxed", "security", "performance"],
        default=None,
        help="Use a pattern preset instead of config patterns",
    )
    parser.add_argument(
        "--html",
        action="store_true",
        help="Also generate a self-contained HTML report",
    )
    parser.add_argument(
        "--sarif",
        action="store_true",
        help="Also generate a SARIF 2.1.0 report",
    )
    parser.add_argument(
        "--self-triage",
        action="store_true",
        help="Emit a per-rule noise-ratio triage report from .audit_stats.json "
             "and exit. The report ranks rules by (noise_ratio × hits) so "
             "loud false-positive sources surface first — the automated "
             "equivalent of a hand-written AUDIT_TOOL_IMPROVEMENTS.md. "
             "Needs the history of at least one earlier run.",
    )
    parser.add_argument(
        "--stats-show",
        action="store_true",
        help="Print the raw .audit_stats.json contents (cumulative per-rule "
             "counters + rolling run history) and exit.",
    )
    parser.add_argument(
        "--propose-fixes-show",
        action="store_true",
        dest="propose_fixes_show",
        help="Print the most recent .audit_propose_fixes.md (Phase 3 of the "
             "self-learning loop) and exit. The file is regenerated at the end "
             "of every run once enough history has accumulated; this flag just "
             "displays it without re-running the audit.",
    )
    parser.add_argument(
        "--stats-reset",
        action="store_true",
        help="Delete .audit_stats.json and exit. Use when a major rule "
             "rewrite makes the prior counters misleading.",
    )
    parser.add_argument(
        "--keep-snapshots",
        type=int,
        default=None,
        metavar="N",
        help="Retain only the N most recent trend_snapshot_*.json files "
             "in the report folder (default: keep all).",
    )
    parser.add_argument(
        "--no-color",
        action="store_true",
        dest="no_color",
        help="Disable ANSI colour in output and in child tools (cppcheck, "
             "clang-tidy, git). Sets NO_COLOR=1 in the environment so all "
             "spawned subprocesses inherit the preference. Auto-enabled "
             "when stdout is not a TTY or NO_COLOR is already set. "
             "See https://no-color.org.",
    )
    parser.add_argument(
        "--no-tests",
        action="store_true",
        dest="no_tests",
        help="Skip the Tier 1 ctest step. Use in CI when another job has "
             "already run the same test suite against the same build "
             "(the GitHub Actions Linux Debug job's ctest pass) so we "
             "don't double-charge the runner. Build / cppcheck / clang-tidy run as normal.",
    )

    args = parser.parse_args()

    # Apply the NO_COLOR convention before anything else runs — this must
    # happen before subprocesses are spawned so they inherit the env var.
    apply_no_color(args.no_color)

    # Setup logging
    log_level = logging.DEBUG if args.verbose else logging.INFO
    logging.basicConfig(
        level=log_level,
        force=True,
        format="%(asctime)s [%(levelname)s] %(message)s",
        datefmt="%H:%M:%S",
        stream=sys.stderr,
    )
    log = logging.getLogger("audit")

    # Suppress verbose HTTP/library debug output
    logging.getLogger("httpx").setLevel(logging.WARNING)
    logging.getLogger("httpcore").setLevel(logging.WARNING)
    logging.getLogger("primp").setLevel(logging.WARNING)
    logging.getLogger("duckduckgo_search").setLevel(logging.WARNING)

    # The maintenance commands below read and write files at the project root:
    # resolve it the way an audit run does.
    def project_root_dir() -> Path:
        if args.project_root:
            return Path(args.project_root).resolve()
        config_path = Path(args.config) if args.config else find_default_config()
        if args.config or config_path.exists():
            return load_config(config_path).root
        return Path.cwd()

    maintenance = (args.suppress_show or args.suppress_add or args.verified_show
                   or args.verified_add or args.verified_remove or args.stats_show
                   or args.propose_fixes_show or args.stats_reset or args.self_triage)
    if maintenance:
        try:
            root = project_root_dir()
        except ConfigError as e:
            print(e, file=sys.stderr)
            return 1

    # --suppress-show: print current suppressions and exit
    if args.suppress_show:
        from lib.suppress import load_suppressions
        keys = load_suppressions(root)
        if not keys:
            print("No suppressions configured (no .audit_suppress file or it is empty).")
        else:
            print(f"{len(keys)} suppressed finding(s):")
            for k in sorted(keys):
                print(f"  {k}")
        return 0

    # --suppress-add: add a key and exit
    if args.suppress_add:
        from lib.suppress import save_suppression
        save_suppression(root, args.suppress_add, annotation="added via --suppress-add")
        print(f"Added suppression: {args.suppress_add}")
        return 0

    # --verified-show: print current verified keys and exit (D3)
    if args.verified_show:
        from lib.verified import load_verified
        keys = load_verified(root)
        if not keys:
            print("No verified findings (no .audit_verified file or it is empty).")
        else:
            print(f"{len(keys)} verified finding(s):")
            for k in sorted(keys):
                print(f"  {k}")
        return 0

    # --verified-add: add a key and exit (D3)
    if args.verified_add:
        from lib.verified import save_verified
        save_verified(root, args.verified_add, annotation="added via --verified-add")
        print(f"Verified: {args.verified_add}")
        return 0

    # --stats-show: print raw stats JSON and exit
    if args.stats_show:
        from lib.stats import load_stats
        stats = load_stats(root)
        print(json.dumps(stats.to_dict(), indent=2, sort_keys=True))
        return 0

    # --propose-fixes-show: print the last Phase 3 report and exit
    if args.propose_fixes_show:
        path = root / ".audit_propose_fixes.md"
        if path.exists():
            print(path.read_text())
        else:
            print(f"No propose-fix report at {path}. Run an audit first; the "
                  "file is generated once enough run history has accumulated.",
                  file=sys.stderr)
            return 1
        return 0

    # --stats-reset: delete the stats file and exit
    if args.stats_reset:
        path = root / ".audit_stats.json"
        if path.exists():
            path.unlink()
            print(f"Removed {path}")
        else:
            print(f"No stats file at {path} — nothing to remove.")
        return 0

    # --self-triage: emit the triage markdown and exit
    if args.self_triage:
        from lib.stats import load_stats, render_triage_markdown
        stats = load_stats(root)
        if not stats.rules:
            print("No stats recorded yet. Run an audit first:",
                  file=sys.stderr)
            print(f"  python3 {sys.argv[0]}", file=sys.stderr)
            return 1
        print(render_triage_markdown(stats))
        return 0

    # --verified-remove: remove a key and exit (D3)
    if args.verified_remove:
        from lib.verified import remove_verified
        if remove_verified(root, args.verified_remove):
            print(f"Removed verified: {args.verified_remove}")
            return 0
        else:
            print(f"Key not found in .audit_verified: {args.verified_remove}",
                  file=sys.stderr)
            return 1

    # --nvd-test: validate the NVD API key and exit
    if args.nvd_test:
        from lib.tier5_nvd import _resolve_api_key, _validate_api_key
        # Build a minimal nvd_config from env var (no config file needed).
        env_var = os.environ.get("NVD_API_KEY")
        if not env_var:
            print("No NVD_API_KEY in environment.", file=sys.stderr)
            print("To activate authenticated NVD queries (50 req/30s "
                  "instead of 5 req/30s), export the key:",
                  file=sys.stderr)
            print("  export NVD_API_KEY='your-key-here'", file=sys.stderr)
            return 1
        key = _resolve_api_key({"api_key": None, "api_key_env": "NVD_API_KEY"})
        if key is None:
            # _resolve_api_key may have rejected the key on shape grounds
            print("NVD_API_KEY rejected — fails the shape check "
                  "(CRLF / non-alphanumeric characters). "
                  "Check for copy-paste whitespace or newlines.",
                  file=sys.stderr)
            return 2
        if _validate_api_key(key):
            print("NVD API key: OK (authenticated access confirmed).")
            print("Authenticated rate limit: 50 requests per 30 seconds "
                  "(vs 5 unauthenticated).")
            return 0
        else:
            print("NVD API key: REJECTED by the server.", file=sys.stderr)
            print("The key has the right shape but the server "
                  "returned a non-200 response. Possible causes: "
                  "not yet activated, revoked, or quota exhausted.",
                  file=sys.stderr)
            return 2

    # --init: auto-generate config and exit
    if args.init:
        from lib.auto_config import generate_config
        from lib.utils import backup_replaced
        project_root = Path(args.project_root).resolve() if args.project_root else Path.cwd()
        output = Path(args.config) if args.config else project_root / "audit_config.yaml"
        if output.exists() and not args.force:
            print(f"{output} already exists; --init would replace it. "
                  "Use --force to overwrite.", file=sys.stderr)
            return 1
        backup_replaced(output)
        generate_config(project_root, output)
        print(f"Config generated: {output}")
        print(f"Review it, then run: python3 {sys.argv[0]}")
        return 0

    # Load config
    config_path = args.config or find_default_config()
    try:
        config = load_config(config_path, project_root=args.project_root)
    except ConfigError:
        return EXIT_INCOMPLETE

    # Apply CLI overrides
    if args.tiers:
        config.raw["tiers"] = args.tiers
    if args.output:
        config.raw["report"]["output_path"] = args.output
    if args.base_ref:
        config.raw["changes"]["base_ref"] = args.base_ref
    if args.no_research:
        config.raw["research"]["enabled"] = False
    if args.no_tests:
        # Surface the flag inside the config so tier1_build.run() picks
        # it up via Config.get('runtime', 'skip_tests'). Keep the flag
        # scoped to a `runtime` namespace so it's clearly a per-run
        # decision, not a stored config field.
        config.raw.setdefault("runtime", {})["skip_tests"] = True

    # --patterns preset: override patterns from config
    if args.patterns:
        from lib.config import apply_pattern_preset
        apply_pattern_preset(config.raw, args.patterns, config.language)

    # --list-patterns: print patterns and exit
    if args.list_patterns:
        patterns = config.patterns
        for cat, pats in patterns.items():
            if not isinstance(pats, list):
                continue
            print(f"\n=== {cat} ===")
            for p in pats:
                print(f"  [{p.get('severity', '?')}] {p.get('name', '?')}: /{p.get('pattern', '')}/ — {p.get('description', '')}")
        return 0

    # --dry-run: show config and exit
    if args.dry_run:
        print("=== Dry Run ===")
        print(f"Project: {config.project_name}")
        print(f"Root: {config.root}")
        print(f"Language: {config.language}")
        print(f"Tiers: {config.enabled_tiers}")
        print(f"Report: {config.report_path}")
        print(f"Source dirs: {config.source_dirs}")
        print(f"Exclude dirs: {config.exclude_dirs}")

        sa = config.get("static_analysis", default={})
        print(f"cppcheck: {'enabled' if sa.get('cppcheck', {}).get('enabled') else 'disabled'}")
        print(f"clang-tidy: {'enabled' if sa.get('clang_tidy', {}).get('enabled') else 'disabled'}")
        print(f"Research: {'enabled' if config.get('research', 'enabled') else 'disabled'}")
        return 0

    # Run the audit
    runner = AuditRunner(config, verbose=args.verbose,
                         keep_snapshots=args.keep_snapshots)
    results = runner.run()

    # Compute differential report if requested
    diff = None
    if args.diff:
        from lib.diff_report import (compute_diff, find_previous_sidecar,
                                     load_previous_results)
        report_dir = config.report_path.parent
        current_stem = config.report_path.stem
        sidecar = find_previous_sidecar(report_dir, current_stem)
        previous = load_previous_results(report_dir, current_stem, sidecar)
        if previous is not None:
            diff = compute_diff(previous, results.findings)
            diff.previous_path = str(sidecar)
            log.info("Diff: %d new, %d resolved, %d persistent",
                     len(diff.new_findings), len(diff.resolved_findings),
                     diff.persistent_count)
        else:
            log.info("No previous results found — skipping differential report")

    ci_exit_code = None
    if args.json_output:
        # JSON output to stdout
        output_data = results.to_dict()
        if diff is not None:
            output_data["diff"] = diff.to_dict()
        print(json.dumps(output_data, indent=2))
    if args.ci:
        # CI mode: emit annotations. The exit code is CI's own (HIGH fails
        # too); --html and --sarif below still run.
        from lib.ci_output import format_github_annotations, write_step_summary, get_exit_code
        annotations = format_github_annotations(results.findings, gaps=results.gaps)
        if annotations:
            # GitHub reads both streams; with --json, stdout is the JSON alone.
            print(annotations, file=sys.stderr if args.json_output else sys.stdout)
        write_step_summary(results.to_dict())
        # Still generate the markdown report
        runner.build_report(results, diff=diff)
        ci_exit_code = get_exit_code(results.findings)
    elif not args.json_output:
        # Build markdown report
        runner.build_report(results, diff=diff)
        log.info("Done. Report: %s", config.report_path)

    # Generate HTML report if requested
    if args.html:
        from lib.html_report import generate_html_report
        try:
            from lib.trends import load_snapshots, compute_trends
            report_dir = config.report_path.parent
            snapshots = load_snapshots(report_dir)
            trend_report = compute_trends(snapshots) if len(snapshots) >= 2 else None
        except Exception:
            trend_report = None

        html_content = generate_html_report(results, config, trend_report=trend_report)
        base_path = config.report_path
        timestamp = __import__("datetime").datetime.now().strftime("%Y-%m-%d_%H%M%S")
        html_path = base_path.parent / f"{base_path.stem}_{timestamp}.html"
        html_path.parent.mkdir(parents=True, exist_ok=True)
        html_path.write_text(html_content)
        log.info("HTML report written to %s", html_path)

    # Generate SARIF report if requested
    if args.sarif:
        from lib.sarif_output import write_sarif
        sarif_path = config.report_path.with_suffix(".sarif")
        write_sarif(results.findings, sarif_path, gaps=results.gaps)
        log.info("SARIF report written to %s", sarif_path)

    # Exit code. An incomplete run outranks the severity codes: whoever reads
    # the code must not take a run that skipped a check for a full one.
    if results.incomplete:
        log.error("Audit INCOMPLETE: %s",
                  "; ".join(g.describe() for g in results.gaps if g.failed))
        return EXIT_INCOMPLETE
    if ci_exit_code is not None:
        return ci_exit_code
    if results.has_critical:
        return 2
    return 0


def run_command() -> int:
    """``main``, with a crash as exit 3: Python's own code for one is 1, which
    a caller would read as HIGH findings."""
    try:
        return main()
    except Exception:
        logging.getLogger("audit").exception("The audit crashed")
        return EXIT_INCOMPLETE


if __name__ == "__main__":
    sys.exit(run_command())
