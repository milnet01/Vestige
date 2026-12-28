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

from lib.config import Config, apply_pattern_preset
from lib.diff_report import compute_diff
from lib.findings import HIDDEN_TEXT, Finding, Gap, Severity
from lib.secret_lines import hide_secrets
from lib.stats import AuditStats, RuleStat, RunSummary, compute_proposals

AUDIT = Path(__file__).resolve().parent.parent / "audit.py"
# Built here, so no secret scanner takes this file for one that holds a key.
FAKE_KEY = "AK" + "IA" + "ABCD" * 4


CAP = 100  # The default of report.max_findings_per_category.
# What an older version, which knew no rule for this line, quoted from it.
OLD_LINE = 'password = "' + "hunter" + '22 long"; // TODO'

# Stands in for the compiler and cppcheck, each with messages about a line that
# holds a key.
FAKE_TOOL = """
import sys
from pathlib import Path
key, root = sys.argv[1], Path(__file__).resolve().parent
if sys.argv[2] == "build":
    # The start of a key, which no rule matches: only the line tells.
    message = f'2:12: warning: cut off "{key[:12]}'
    print(f'{root}/src/a.cpp:{message}')
    print(f'../src/a.cpp:{message}')  # from the build folder, as Meson prints it
    print(f'src\\\\a.cpp:{message}')   # on Windows
    print(f'src/a.cpp:{message}')
else:
    sys.stderr.write(f'''<?xml version="1.0"?><results version="2"><errors>
<error id="literal" severity="warning" msg="Conversion of string literal &quot;{key}&quot; to bool">
<location file="src/a.cpp" line="2"/></error>
<error id="cut" severity="warning" msg="Compares &quot;{key[:12]}">
<location file="src/a.cpp" line="2"/></error></errors></results>''')
"""


def _git(project: Path, *args: str) -> None:
    subprocess.run(["git", "-c", "user.name=t", "-c", "user.email=t@example.com",
                    "-c", "commit.gpgsign=false", *args],
                   cwd=project, check=True, capture_output=True, timeout=60)


@pytest.fixture
def project(tmp_path: Path) -> Path:
    """A project whose every tier 1 to 4 has a finding about a line with a key."""
    (tmp_path / "src").mkdir()
    (tmp_path / "build").mkdir()
    (tmp_path / "src" / "a.cpp").write_text("int a;\n")
    _git(tmp_path, "init", "-q")
    _git(tmp_path, "add", ".")
    _git(tmp_path, "commit", "-qm", "first")
    # Line 3 is one Tier 3 quotes as a new system() call.
    (tmp_path / "src" / "a.cpp").write_text(
        f'int a;\nauto key = "{FAKE_KEY}"; // TODO: move\nint r = system("{FAKE_KEY}");\n')
    # Lines the Tier 4 allocation and read checks quote.
    (tmp_path / "src" / "b.cpp").write_text(
        f'void update()\n{{\n    auto key = std::string("{FAKE_KEY}");\n'
        f'    in.read(at("{FAKE_KEY}"), 4);\n}}\n')
    # More keys than the cap, so the secrets rule never reaches z.cpp. A finding
    # quotes 200 characters of its line, which end inside the key.
    (tmp_path / "src" / "m.cpp").write_text(f'auto k = "{FAKE_KEY}";\n' * (CAP + 5))
    (tmp_path / "src" / "z.cpp").write_text(
        f'int none;\n{"auto /* TODO */ k =":<185}"{FAKE_KEY}";\n')
    (tmp_path / "tool.py").write_text(FAKE_TOOL)
    fake = [sys.executable, str(tmp_path / "tool.py"), FAKE_KEY]
    (tmp_path / "cppcheck").write_text(
        "#!/bin/sh\nexec " + " ".join(f"'{part}'" for part in fake) + " cppcheck\n")
    (tmp_path / "cppcheck").chmod(0o755)
    (tmp_path / "audit_config.yaml").write_text(yaml.safe_dump({
        "project": {"source_dirs": ["src/"]},
        "tiers": [1, 2, 3, 4],
        "build": {"build_cmd": " ".join(f"'{part}'" for part in fake) + " build",
                  "test_cmd": "true"},
        "static_analysis": {
            "cppcheck": {"enabled": True, "binary": str(tmp_path / "cppcheck"), "targets": ["src/"]},
            "clang_tidy": {"enabled": False}},
        "changes": {"base_ref": "HEAD"},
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
    """The results file of a version that quoted lines and knew no secrets."""
    old = {"file": "src/b.cpp", "line": 3, "severity": "critical"}
    (project / "out").mkdir()
    (project / "out" / "R_2026-01-01_000000_results.json").write_text(json.dumps([
        {**old, "category": "code_quality", "source_tier": 2, "dedup_key": "1" * 16,
         "title": "Deferred work", "detail": OLD_LINE},
        {**old, "category": "cppcheck", "source_tier": 1, "dedup_key": "2" * 16,
         "title": f"[id] Literal {OLD_LINE[11:-9]} is unused", "detail": ""}]))


def _shown(text: str) -> list[str]:
    """Which of the secrets, or the start of the key, the text holds."""
    return [secret for secret in (FAKE_KEY[:12], OLD_LINE[12:22]) if secret in text]


@pytest.mark.skipif(sys.platform == "win32", reason="the stand-in cppcheck is a shell script")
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
    assert {name: _shown(text) for name, text in outputs.items() if _shown(text)} == {}
    # The secret and what is beside it are still reported, with their line.
    told = "".join(outputs.values())
    assert "src/a.cpp" in told and "AWS access key" in told and "Deferred work" in told
    assert "Per-frame heap alloc" in told and "without .gcount()" in told
    if "--json" in flags:
        data = json.loads(run.stdout)
        assert {f["source_tier"] for f in data["findings"]} == {1, 2, 3, 4}
        hidden = {(f["pattern_name"], f["file"], f["line"]) for f in data["findings"]
                  if "text hidden" in f["title"] + f["detail"]}
        assert {("compiler", "../src/a.cpp", 2), ("compiler", "src\\a.cpp", 2),
                ("compiler", f"{project}/src/a.cpp", 2), ("compiler", "src/a.cpp", 2),
                ("cppcheck:literal", "src/a.cpp", 2), ("cppcheck:cut", "src/a.cpp", 2),
                ("todo", "src/z.cpp", 2)} <= hidden
        assert any(f["source_tier"] == 3 and f["line"] == 3 for f in data["findings"])
        assert sum(f["category"] == "secrets" for f in data["findings"]) == CAP
        assert [r["title"] for r in data["diff"]["resolved_findings"]] == [
            "Deferred work", '[id] Literal "..." is unused']


def test_an_old_results_file_is_not_quoted(project):
    _older_results(project)
    previous = json.loads(next((project / "out").iterdir()).read_text())
    diff = compute_diff(previous, [])
    assert len(diff.resolved_findings) == 2
    assert _shown(json.dumps(diff.to_dict())) == []


def _hide(project: Path, line: int, patterns: dict, file: str = "src/s.cpp",
          detail: str = "beside it", preset: str = "") -> str:
    """The detail left of a finding on this line of the file."""
    raw = {"patterns": patterns}
    if preset:
        apply_pattern_preset(raw, preset, "cpp")
    finding = Finding(file=file, line=line, severity=Severity.LOW, category="x",
                      source_tier=4, title="Long line", detail=detail)
    hide_secrets(Config(raw=raw, root=project), [finding], None, [])
    return finding.detail


OWN_RULE = {"name": "own", "pattern": "OWN-[0-9]{6}"}


def test_a_key_is_hidden_without_secrets_rules_in_the_config(project):
    """Such as this project's own config, which leaves the search to gitleaks."""
    own = yaml.safe_load((AUDIT.parent / "audit_config.yaml").read_text(encoding="utf-8"))
    assert "secrets" not in own["patterns"]
    for patterns in (own["patterns"], {}):
        assert _hide(project, 2, patterns, "src/a.cpp") == HIDDEN_TEXT
        assert _hide(project, 1, patterns, "src/a.cpp") == "beside it"


@pytest.mark.parametrize("preset", ["", "strict", "relaxed", "security", "performance"])
def test_no_preset_takes_away_what_the_configs_own_rules_hide(project, preset):
    (project / "src" / "s.cpp").write_text('id("OWN-123456");\nid(1);\n')
    patterns = {"secrets": [OWN_RULE]}
    assert _hide(project, 1, patterns, preset=preset) == HIDDEN_TEXT
    assert _hide(project, 2, patterns, preset=preset) == "beside it"


def test_a_faulty_exclusion_leaves_the_rule(project):
    (project / "src" / "s.cpp").write_text('id("OWN-123456");\nid(1);\n')
    faulty = {"secrets": [{**OWN_RULE, "exclude_pattern": "test("}]}
    assert _hide(project, 1, faulty) == HIDDEN_TEXT
    # A faulty rule hides nothing, and the others still work.
    faulty["secrets"].insert(0, {"name": "bad", "pattern": "("})
    assert _hide(project, 1, faulty) == HIDDEN_TEXT
    assert _hide(project, 2, faulty) == "beside it"


def test_every_line_of_a_match_over_several_lines_is_hidden(project):
    (project / "src" / "s.cpp").write_text(
        'int a;\nown =\n\n    "OWN-123456"; // TODO\nint b;\n')
    patterns = {"secrets": [{"name": "own", "pattern": 'own =\\s+"OWN-[0-9]+"', "multiline": True}]}
    assert [_hide(project, line, patterns) for line in range(1, 6)] == [
        "beside it", HIDDEN_TEXT, HIDDEN_TEXT, HIDDEN_TEXT, "beside it"]


def test_a_secret_is_hidden_when_tier_2_did_not_run(project):
    config = Config(raw={"patterns": {"secrets": [{"name": "aws", "pattern": "AK" + "IA\\w{16}"}]}},
                    root=project)
    beside = Finding(file="src/a.cpp", line=2, severity=Severity.LOW, category="x", source_tier=4,
                     title="Long line", detail="auto key")
    gap = Gap(1, "cppcheck", f'cannot read "{FAKE_KEY}"')
    hide_secrets(config, [beside], None, [gap])
    assert (beside.title, beside.detail, gap.reason) == ("Long line", HIDDEN_TEXT, HIDDEN_TEXT)


def test_hidden_text_makes_no_exclude_proposal():
    """All hidden lines read alike, which would look like one false positive."""
    findings = [Finding(file="a.cpp", line=n, severity=Severity.HIGH, category="secrets",
                        source_tier=2, title="AWS access key", detail=HIDDEN_TEXT,
                        pattern_name="aws") for n in range(12)]
    stats = AuditStats()
    stats.rules["aws"] = RuleStat(rule_id="aws", hits=12, suppressed=12)
    stats.runs += [RunSummary(timestamp="t", total_findings=12, duration_s=1.0)] * 3
    assert compute_proposals(stats, findings, {f.dedup_key for f in findings},
                             {"secrets": [{"name": "aws"}]}) == []
