# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""Tests for lib.report — ReportBuilder.build() output format and constraints."""

from __future__ import annotations

import json
from pathlib import Path


from lib.config import Config, DEFAULTS, _deep_merge
from lib.findings import (
    AuditData,
    ChangeSummary,
    Finding,
    Severity,
)
from lib.report import ReportBuilder
from lib.trends import BaselineComparison
from lib.utils import estimate_tokens


def _make_config(tmp_path: Path, **overrides) -> Config:
    """Helper to create a Config pointing at tmp_path."""
    raw = _deep_merge(DEFAULTS, {
        "project": {
            "name": "ReportTestProject",
            "root": str(tmp_path),
        },
        "report": {
            "output_path": "docs/AUTOMATED_AUDIT_REPORT.md",
            "include_json_blocks": True,
            "include_token_estimate": True,
        },
    })
    raw = _deep_merge(raw, overrides)
    return Config(raw=raw, root=tmp_path)


def _baseline_block(report: str) -> str:
    """Extract just the '## Baseline Comparison' section from a report.

    Used to scope assertions so they don't accidentally match strings
    elsewhere in the report (e.g. the Tier 1 section legitimately
    contains a `**Tests:**` line for the current run).
    """
    start = report.index("## Baseline Comparison")
    # Next H2 (or end of report) marks the section boundary.
    end = report.find("\n## ", start + 1)
    return report[start:end] if end != -1 else report[start:]


def _build_report(
    tmp_path: Path,
    findings: list[Finding] | None = None,
    config_overrides: dict | None = None,
    baseline_comparison: BaselineComparison | None = None,
) -> str:
    """Convenience wrapper to build a report and return the text."""
    cfg = _make_config(tmp_path, **(config_overrides or {}))
    builder = ReportBuilder(cfg)
    return builder.build(
        findings=findings or [],
        tier1_summary={"build": {"build_ok": True, "warnings": 0, "errors": 0},
                       "tests": {"passed": 10, "failed": 0, "skipped": 1}},
        change_summary=ChangeSummary(
            changed_files=[{"file": "a.cpp", "status": "M", "added": 5, "removed": 2}],
            subsystems_touched=["core"],
            total_added=5,
            total_removed=2,
        ),
        audit_data=AuditData(total_loc=1000, file_count=20),
        research_results=[],
        tiers_run=[1, 2, 3, 4],
        duration=1.5,
        baseline_comparison=baseline_comparison,
    )


# ---------------------------------------------------------------------------
# Report structure
# ---------------------------------------------------------------------------


class TestReportStructure:
    """ReportBuilder.build() should produce valid markdown."""

    def test_starts_with_h1(self, tmp_path: Path):
        report = _build_report(tmp_path)
        assert report.startswith("# ")

    def test_contains_project_name(self, tmp_path: Path):
        report = _build_report(tmp_path)
        assert "ReportTestProject" in report

    def test_contains_tier_headings(self, tmp_path: Path):
        report = _build_report(tmp_path)
        assert "## Tier 1" in report
        assert "## Tier 2" in report
        assert "## Tier 3" in report
        assert "## Tier 4" in report

    def test_tier5_not_present_when_not_run(self, tmp_path: Path):
        """Tier 5 section should not appear if tier 5 was not in tiers_run."""
        report = _build_report(tmp_path)
        assert "## Tier 5" not in report


# ---------------------------------------------------------------------------
# Executive summary JSON block
# ---------------------------------------------------------------------------


class TestExecutiveSummary:
    """The executive summary should contain a JSON block."""

    def test_contains_json_block(self, tmp_path: Path):
        report = _build_report(tmp_path)
        assert "```json" in report

    def test_json_block_is_valid(self, tmp_path: Path):
        report = _build_report(tmp_path)
        # Extract JSON block
        start = report.index("```json") + len("```json")
        end = report.index("```", start)
        json_text = report[start:end].strip()
        data = json.loads(json_text)
        assert "findings" in data
        assert "build" in data
        assert "tests" in data
        assert "duration_seconds" in data

    def test_json_findings_counts(self, tmp_path: Path):
        findings = [
            Finding("a.cpp", 1, Severity.CRITICAL, "cat", 1, "crit"),
            Finding("b.cpp", 2, Severity.HIGH, "cat", 1, "high"),
            Finding("c.cpp", 3, Severity.INFO, "cat", 2, "info"),
        ]
        report = _build_report(tmp_path, findings=findings)
        start = report.index("```json") + len("```json")
        end = report.index("```", start)
        data = json.loads(report[start:end].strip())
        assert data["findings"]["critical"] == 1
        assert data["findings"]["high"] == 1
        assert data["findings"]["info"] == 1
        assert data["findings"]["total"] == 3


# ---------------------------------------------------------------------------
# Token estimate footer
# ---------------------------------------------------------------------------


class TestTokenEstimate:
    """The report footer should include an estimated token count."""

    def test_token_estimate_present(self, tmp_path: Path):
        report = _build_report(tmp_path)
        assert "Estimated tokens:" in report

    def test_token_estimate_disabled(self, tmp_path: Path):
        report = _build_report(
            tmp_path,
            config_overrides={
                "report": {
                    "include_token_estimate": False,
                    "output_path": "docs/AUTOMATED_AUDIT_REPORT.md",
                },
            },
        )
        assert "Estimated tokens:" not in report


# ---------------------------------------------------------------------------
# Report size constraint
# ---------------------------------------------------------------------------


class TestReportSize:
    """A report with 100 synthetic findings should stay under 5000 tokens."""

    def test_100_findings_under_5000_tokens(self, tmp_path: Path):
        findings = []
        for i in range(100):
            sev = [Severity.HIGH, Severity.MEDIUM, Severity.LOW, Severity.INFO][i % 4]
            findings.append(Finding(
                file=f"src/module_{i % 10}.cpp",
                line=i + 1,
                severity=sev,
                category="pattern_scan",
                source_tier=2,
                title=f"Finding {i}: some issue description",
                detail=f"Detail line content for finding number {i}",
                pattern_name=f"pat_{i % 5}",
            ))

        report = _build_report(tmp_path, findings=findings)
        tokens = estimate_tokens(report)
        assert tokens < 5000, (
            f"Report with 100 findings is ~{tokens} tokens, exceeds 5000 limit"
        )


# ---------------------------------------------------------------------------
# Report file writing
# ---------------------------------------------------------------------------


class TestReportFileWriting:
    """build() should write the report to disk."""

    def test_writes_to_configured_path(self, tmp_path: Path):
        _build_report(tmp_path)
        expected = tmp_path / "docs" / "AUTOMATED_AUDIT_REPORT.md"
        assert expected.exists()
        content = expected.read_text()
        assert content.startswith("# ")

    def test_writes_timestamped_copy(self, tmp_path: Path):
        _build_report(tmp_path)
        docs = tmp_path / "docs"
        md_files = list(docs.glob("AUTOMATED_AUDIT_REPORT_*.md"))
        assert len(md_files) >= 1


# ---------------------------------------------------------------------------
# D5 — Baseline Comparison section
# ---------------------------------------------------------------------------


class TestBaselineSection:
    """The Baseline Comparison section is rendered when comparison provided."""

    def test_section_absent_when_no_comparison(self, tmp_path: Path):
        report = _build_report(tmp_path, baseline_comparison=None)
        assert "## Baseline Comparison" not in report

    def test_section_present_when_comparison_provided(self, tmp_path: Path):
        comp = BaselineComparison(
            previous_timestamp="2026-04-13T10:00:00",
            current_timestamp="2026-04-14T10:00:00",
            finding_delta=2,
            severity_deltas={"high": 2},
            previous_captured_baseline=True,
            build_status_change="OK",
        )
        report = _build_report(tmp_path, baseline_comparison=comp)
        assert "## Baseline Comparison" in report
        assert "Compared against:** previous run at `2026-04-13T10:00:00`" in report
        assert "**Findings:** +2 total" in report
        assert "high +2" in report

    def test_build_status_transition_rendered(self, tmp_path: Path):
        comp = BaselineComparison(
            previous_timestamp="t1",
            current_timestamp="t2",
            finding_delta=0,
            build_status_change="OK→FAILED",
            previous_captured_baseline=True,
        )
        report = _build_report(tmp_path, baseline_comparison=comp)
        assert "**Build:** OK→FAILED" in report

    def test_test_delta_rendered(self, tmp_path: Path):
        comp = BaselineComparison(
            previous_timestamp="t1",
            current_timestamp="t2",
            finding_delta=0,
            test_passed_delta=-3,
            test_failed_delta=2,
            previous_captured_baseline=True,
        )
        report = _build_report(tmp_path, baseline_comparison=comp)
        assert "**Tests:** passed -3, failed +2" in report

    def test_loc_and_file_deltas_rendered(self, tmp_path: Path):
        comp = BaselineComparison(
            previous_timestamp="t1",
            current_timestamp="t2",
            finding_delta=0,
            loc_delta=250,
            file_count_delta=-2,
            previous_captured_baseline=True,
        )
        report = _build_report(tmp_path, baseline_comparison=comp)
        assert "**LOC:** +250" in report
        assert "**Files:** -2" in report

    def test_unchanged_metrics_omit_lines(self, tmp_path: Path):
        """No-op deltas must not emit visual noise.

        Note: assertions are scoped to the Baseline Comparison section
        only — the Tier 1 section legitimately includes a `**Tests:**`
        line for the current run.
        """
        comp = BaselineComparison(
            previous_timestamp="t1",
            current_timestamp="t2",
            finding_delta=0,
            previous_captured_baseline=True,
            build_status_change="OK",
        )
        report = _build_report(tmp_path, baseline_comparison=comp)
        section = _baseline_block(report)
        assert "Tests:**" not in section  # 0/0 deltas suppressed
        assert "LOC:**" not in section
        assert "Files:**" not in section

    def test_legacy_previous_suppresses_test_loc_lines(self, tmp_path: Path):
        comp = BaselineComparison(
            previous_timestamp="t1",
            current_timestamp="t2",
            finding_delta=4,
            severity_deltas={"high": 4},
            build_status_change="OK",
            test_passed_delta=100,  # noise from legacy zero-baseline
            loc_delta=10000,
            previous_captured_baseline=False,
        )
        report = _build_report(tmp_path, baseline_comparison=comp)
        section = _baseline_block(report)
        # Test/LOC lines should be suppressed when baseline wasn't captured
        # (otherwise we'd report misleading 100-test "improvements").
        assert "Tests:**" not in section
        assert "LOC:**" not in section
        # But the build label still surfaces with the caveat.
        assert "no prior baseline" in section

    def test_severity_delta_ordering(self, tmp_path: Path):
        comp = BaselineComparison(
            previous_timestamp="t1",
            current_timestamp="t2",
            finding_delta=0,
            severity_deltas={"low": -2, "critical": 1, "high": 3},
            previous_captured_baseline=True,
        )
        report = _build_report(tmp_path, baseline_comparison=comp)
        # Severity order must follow the Severity enum: critical, high, low.
        idx_crit = report.index("critical +1")
        idx_high = report.index("high +3")
        idx_low = report.index("low -2")
        assert idx_crit < idx_high < idx_low

    def test_top_movers_capped_at_5(self, tmp_path: Path):
        """Long category lists should not blow the report up."""
        comp = BaselineComparison(
            previous_timestamp="t1",
            current_timestamp="t2",
            finding_delta=0,
            category_deltas={f"cat_{i}": (i + 1) for i in range(20)},
            previous_captured_baseline=True,
        )
        report = _build_report(tmp_path, baseline_comparison=comp)
        line = next(row for row in report.splitlines() if "top movers:" in row)
        # The five biggest movers, and no more.
        assert line.split("top movers:")[1].strip() == ", ".join(
            f"cat_{i} +{i + 1}" for i in (19, 18, 17, 16, 15))

    def test_section_under_token_budget(self, tmp_path: Path):
        """The baseline section must stay compact (~100 tokens or so)."""
        comp = BaselineComparison(
            previous_timestamp="2026-04-13T10:00:00",
            current_timestamp="2026-04-14T10:00:00",
            finding_delta=10,
            severity_deltas={"critical": 1, "high": 3, "medium": 2, "low": 4, "info": 0},
            category_deltas={f"cat_{i}": i for i in range(20)},
            build_status_change="OK→FAILED",
            test_passed_delta=-5,
            test_failed_delta=3,
            loc_delta=500,
            file_count_delta=2,
            duration_delta=10.5,
            previous_captured_baseline=True,
        )
        report = _build_report(tmp_path, baseline_comparison=comp)
        # Whole report still under the 5K ceiling that test_report enforces.
        assert estimate_tokens(report) < 5000


# ---------------------------------------------------------------------------
# D3 — [VERIFIED] prefix rendering
# ---------------------------------------------------------------------------


class TestVerifiedPrefix:
    """`[VERIFIED]` + `[CORROB]` should render in report tables and JSON summary."""

    def test_verified_prefix_appears_in_title(self, tmp_path: Path):
        f = Finding("a.cpp", 10, Severity.HIGH, "cppcheck", 1, "a real bug")
        f.verified = True
        report = _build_report(tmp_path, findings=[f])
        assert "[VERIFIED]" in report

    def test_no_verified_prefix_when_unverified(self, tmp_path: Path):
        f = Finding("a.cpp", 10, Severity.HIGH, "cppcheck", 1, "some issue")
        report = _build_report(tmp_path, findings=[f])
        assert "[VERIFIED]" not in report

    def test_verified_and_corrob_both_render(self, tmp_path: Path):
        """When both tags apply, both prefixes must appear."""
        f = Finding("a.cpp", 10, Severity.HIGH, "cppcheck", 1, "dual-tagged",
                    corroborated_by=["pattern_scan"])
        f.verified = True
        report = _build_report(tmp_path, findings=[f])
        assert "[VERIFIED]" in report
        assert "[CORROB]" in report
        # Verified comes first (human review is the stronger signal)
        v_pos = report.index("[VERIFIED]")
        c_pos = report.index("[CORROB]")
        assert v_pos < c_pos

    def test_verified_count_in_executive_summary(self, tmp_path: Path):
        """The executive summary JSON should carry a `verified` count."""
        f1 = Finding("a.cpp", 10, Severity.HIGH, "cppcheck", 1, "v1")
        f1.verified = True
        f2 = Finding("b.cpp", 20, Severity.LOW, "cppcheck", 1, "v2")
        f2.verified = True
        f3 = Finding("c.cpp", 30, Severity.INFO, "cppcheck", 1, "unverified")
        report = _build_report(tmp_path, findings=[f1, f2, f3])
        # Grab the executive summary JSON block
        import re
        match = re.search(r"```json\s*\n(\{.*?\n\})\s*\n```", report, re.DOTALL)
        assert match is not None, "Expected a JSON block in the report"
        payload = json.loads(match.group(1))
        assert payload["findings"]["verified"] == 2
        assert payload["findings"]["total"] == 3


class TestEveryCountedFindingIsShown:
    """3D_E-1680: some findings raised the totals and appeared nowhere."""

    def _tier1(self, category: str, title: str, severity=Severity.HIGH, line: int = 3):
        return Finding(file="engine/a.cpp", line=line, severity=severity, category=category,
                       source_tier=1, title=title, pattern_name=category)

    def test_build_errors_and_failed_tests_are_named(self, tmp_path: Path):
        report = _build_report(tmp_path, findings=[
            self._tier1("build", "'x' was not declared"),
            self._tier1("build", "unused variable", Severity.MEDIUM, line=9),
            self._tier1("tests", "Test failed: Suite.Broken")])
        tier1 = report[report.index("## Tier 1"):report.index("## Tier 2")]
        assert "'x' was not declared" in tier1 and "Suite.Broken" in tier1
        assert "### build (2 findings: 1 high, 1 medium)" in tier1
        assert "*1 additional MEDIUM/LOW/INFO findings omitted" in tier1

    def test_every_tier_4_check_is_counted_and_an_unlisted_one_is_shown(self, tmp_path: Path):
        import re
        lib = Path(__file__).resolve().parent.parent / "lib"
        checks = {name for source in lib.glob("tier4_*.py")
                  for name in re.findall(r'pattern_name="(\w+)"', source.read_text())}
        assert {"dead_shader", "code_clone"} <= checks
        findings = [Finding(file=f"{check}.h", line=n + 1, severity=Severity.LOW,
                            category="x", source_tier=4, title=f"{check} a|b",
                            pattern_name=check) for check in sorted(checks) for n in range(7)]
        report = _build_report(tmp_path, findings=findings)
        tier4 = report[report.index("## Tier 4"):]
        assert f"### Findings by Check ({len(findings)} findings)" in tier4
        assert [c for c in checks if f"{c}: 7" not in tier4] == []
        for check in ("missing_copyright_header", "dead_shader", "file_read_no_gcount",
                      "per_frame_heap_alloc", "dead_public_api", "token_shingle_similarity"):
            assert tier4.count(f"| LOW | {check} | `{check}.h` |") == 5
            assert f"| ... | {check} | | | *(2 more)* |" in tier4
