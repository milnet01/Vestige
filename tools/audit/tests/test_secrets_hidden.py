# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""3D_E-1687: a finding about a secret says where it is, never what it is."""

from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path

import pytest
import yaml

from lib.diff_report import compute_diff
from lib.findings import Finding, Severity
from lib.stats import AuditStats, RuleStat, RunSummary, compute_proposals

AUDIT = Path(__file__).resolve().parent.parent / "audit.py"
# Built here, so no secret scanner takes this file for one that holds a key.
FAKE_KEY = "AK" + "IA" + "ABCD" * 4


@pytest.fixture
def project(tmp_path: Path) -> Path:
    (tmp_path / "src").mkdir()
    (tmp_path / "src" / "a.cpp").write_text(
        f'int a;\nauto key = "{FAKE_KEY}"; // TODO: move\n')
    # Lines the Tier 4 allocation and read checks quote.
    (tmp_path / "src" / "b.cpp").write_text(
        f'void update()\n{{\n    auto key = std::string("{FAKE_KEY}");\n'
        f'    in.read(at("{FAKE_KEY}"), 4);\n}}\n')
    (tmp_path / "audit_config.yaml").write_text(yaml.safe_dump({
        "project": {"source_dirs": ["src/"]},
        "tiers": [2, 4],
        "patterns": {
            "secrets": [{"name": "aws", "pattern": "AK" + "IA[0-9A-Z]{16}",
                         "severity": "critical", "description": "AWS access key"}],
            "code_quality": [{"name": "todo", "pattern": "TODO",
                              "severity": "critical", "description": "Deferred work"}],
        },
        "report": {"output_path": "out/R.md"},
    }))
    return tmp_path


def _older_results(project: Path) -> None:
    """The results file a version that quoted the line would have left."""
    old = {"file": "src/b.cpp", "line": 3, "severity": "critical", "source_tier": 2,
           "title": "gone", "detail": f'x = "{FAKE_KEY}"'}
    (project / "out").mkdir()
    (project / "out" / "R_2026-01-01_000000_results.json").write_text(json.dumps([
        {**old, "category": "secrets", "dedup_key": "0" * 16},
        {**old, "category": "code_quality", "dedup_key": "1" * 16}]))


@pytest.mark.parametrize("flags", [["--html", "--sarif"], ["--json", "--diff"], ["--ci"]])
def test_no_output_holds_the_secret(project, flags):
    if "--diff" in flags:
        _older_results(project)
    before = set(project.rglob("*"))
    run = subprocess.run(
        [sys.executable, str(AUDIT), "-c", str(project / "audit_config.yaml"), *flags],
        capture_output=True, text=True, timeout=60)

    outputs = {str(p): p.read_text() for p in set(project.rglob("*")) - before if p.is_file()}
    outputs["console"] = run.stdout + run.stderr
    assert [name for name, text in outputs.items() if FAKE_KEY in text] == []
    # The secret and the marker beside it are still reported, with their line.
    told = "".join(outputs.values())
    assert "src/a.cpp" in told and "AWS access key" in told and "Deferred work" in told
    assert "Per-frame heap alloc" in told and "without .gcount()" in told


def test_an_old_results_file_is_not_quoted(project):
    _older_results(project)
    previous = json.loads(next((project / "out").iterdir()).read_text())
    diff = compute_diff(previous, [])
    assert len(diff.resolved_findings) == 2
    assert FAKE_KEY not in json.dumps(diff.to_dict())


def test_hidden_text_makes_no_exclude_proposal():
    """All hidden lines read alike, which would look like one false positive."""
    findings = [Finding(file="a.cpp", line=n, severity=Severity.HIGH, category="secrets",
                        source_tier=2, title="AWS access key", detail=FAKE_KEY,
                        pattern_name="aws") for n in range(12)]
    stats = AuditStats()
    stats.rules["aws"] = RuleStat(rule_id="aws", hits=12, suppressed=12)
    stats.runs += [RunSummary(timestamp="t", total_findings=12, duration_s=1.0)] * 3
    assert compute_proposals(stats, findings, {f.dedup_key for f in findings},
                             {"secrets": [{"name": "aws"}]}) == []
