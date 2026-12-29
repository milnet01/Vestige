# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""A check that did not run is shown as not run, in every output."""

from __future__ import annotations

import json
import subprocess
import sys
from pathlib import Path

import pytest
import yaml

import audit
from lib import (tier1_build, tier1_clangtidy, tier1_cppcheck, tier2_patterns,
                 tier3_changes)
from lib.ci_output import format_step_summary
from lib.config import Config
from lib.findings import Finding, Severity
from lib.runner import AuditRunner


def _config(tmp_path: Path, **raw) -> Config:
    raw.setdefault("project", {"name": "P", "source_dirs": ["."]})
    raw.setdefault("report", {"output_path": "out/R.md"})
    return Config(raw=raw, root=tmp_path)


def _boom(*a, **k):
    raise RuntimeError("scanner broke")


def _reasons(config: Config) -> list[str]:
    return [g.check for g in config.gaps if g.failed]


class TestCrashedTier:
    def _main(self, tmp_path: Path, monkeypatch, *flags: str) -> int:
        cfg = tmp_path / "audit_config.yaml"
        cfg.write_text(yaml.safe_dump({"tiers": [2, 6], "report": {"output_path": "out/R.md"}}))
        (tmp_path / "src").mkdir()
        (tmp_path / "src" / "a.cpp").write_text("int a;\n")
        monkeypatch.setattr(tier2_patterns, "run", _boom)
        monkeypatch.delenv("GITHUB_STEP_SUMMARY", raising=False)
        monkeypatch.setenv("NO_COLOR", "1")
        monkeypatch.setattr(sys, "argv",
                            ["audit.py", "-c", str(cfg), "-r", str(tmp_path), *flags])
        return audit.main()

    def test_report_html_and_sarif_say_it_failed(self, tmp_path: Path, monkeypatch):
        assert self._main(tmp_path, monkeypatch, "--html", "--sarif") == 3
        report = (tmp_path / "out/R.md").read_text()
        assert "## NOT CHECKED" in report
        assert "TIER FAILED: Tier 2" in report
        assert "No pattern matches found" not in report
        html = next((tmp_path / "out").glob("R_*.html")).read_text()
        assert "TIER FAILED: Tier 2" in html
        assert "<p>No findings.</p>" not in html
        run = json.loads((tmp_path / "out/R.sarif").read_text())["runs"][0]
        invocation = run["invocations"][0]
        assert invocation["executionSuccessful"] is False
        assert "scanner broke" in invocation["toolExecutionNotifications"][0]["message"]["text"]

    def test_json_says_it_failed(self, tmp_path: Path, monkeypatch, capsys):
        assert self._main(tmp_path, monkeypatch, "--json") == 3
        data = json.loads(capsys.readouterr().out)
        assert data["complete"] is False
        assert data["not_checked"][0]["check"] == "tier"

    def test_ci_mode_annotates_and_exits_3(self, tmp_path: Path, monkeypatch, capsys):
        assert self._main(tmp_path, monkeypatch, "--ci") == 3
        assert "::error title=Audit incomplete::TIER FAILED" in capsys.readouterr().out

    def test_step_summary_lists_it_and_does_not_claim_a_build(self):
        text = format_step_summary({"findings": [], "not_checked": [
            {"tier": 2, "check": "tier", "reason": "x", "failed": True}]})
        assert "INCOMPLETE" in text
        assert "| Build | Not run |" in text

    def test_runner_does_not_carry_gaps_between_runs(self, tmp_path: Path, monkeypatch):
        config = _config(tmp_path, tiers=[2])
        (tmp_path / "a.cpp").write_text("int a;\n")
        monkeypatch.setattr(tier2_patterns, "run", _boom)
        assert AuditRunner(config).run().incomplete
        monkeypatch.setattr(tier2_patterns, "run", lambda c: [])
        assert not AuditRunner(config).run().incomplete

    def test_crashed_build_step_is_not_a_passing_baseline(self, tmp_path: Path, monkeypatch):
        config = _config(tmp_path, tiers=[1])
        monkeypatch.setattr(tier1_build, "run", _boom)
        runner = AuditRunner(config)
        results = runner.run()
        report = runner.build_report(results)
        assert "build" in [g.check for g in results.gaps if g.failed]
        assert "did not run" in report
        assert results.tier1_summary.get("build", {}).get("build_ok") is not True
        assert "**Build:** Clean" not in report

    def test_crashed_research_tier_keeps_the_other_results(self, tmp_path: Path, monkeypatch):
        config = _config(tmp_path, tiers=[2, 5])
        (tmp_path / "a.cpp").write_text("int a;\n")
        found = Finding("a.cpp", 1, Severity.HIGH, "bug", 2, "a real finding")
        monkeypatch.setattr(tier2_patterns, "run", lambda c: [found])
        monkeypatch.setattr("lib.tier5_research.run", _boom)
        results = AuditRunner(config).run()
        assert results.incomplete
        assert [f.title for f in results.findings] == ["a real finding"]


class TestSourceFolders:
    """3D_E-1683: a run with nothing to read looked clean."""

    @pytest.mark.parametrize("project, check, named", [
        ({"source_dirs": ["src/", "scr/"]}, "source folder", "scr/"),
        ({"source_dirs": ["src/"], "shader_dirs": ["shadres/"]}, "source folder", "shadres/"),
        ({"source_dirs": ["src/"], "source_extensions": [".cxx"]}, "source files", "no source"),
    ])
    @pytest.mark.parametrize("is_git", [True, False])
    def test_nothing_to_read_exits_3(self, tmp_path: Path, monkeypatch, capsys,
                                     project, check, named, is_git):
        if is_git:
            subprocess.run(["git", "init", "-q", str(tmp_path)], check=True)
        cfg = tmp_path / "audit_config.yaml"
        cfg.write_text(yaml.safe_dump({
            "project": project, "tiers": [2], "report": {"output_path": "out/R.md"},
            "patterns": {"x": [{"name": "x", "pattern": "never there"}]}}))
        (tmp_path / "src").mkdir()
        (tmp_path / "src" / "a.cpp").write_text("int a;\n")
        monkeypatch.setenv("NO_COLOR", "1")
        monkeypatch.setattr(sys, "argv", ["audit.py", "-c", str(cfg), "--json"])
        assert audit.main() == 3
        gaps = json.loads(capsys.readouterr().out)["not_checked"]
        assert [g["check"] for g in gaps if g["failed"]] == [check]
        assert named in gaps[0]["reason"]

    @pytest.mark.parametrize("source_dirs", [None, ["main.cpp"], ["main.cpp/", "src/"]],
                             ids=["--init", "by hand", "as an older --init wrote it"])
    @pytest.mark.parametrize("is_git", [True, False])
    def test_a_source_file_in_the_project_root_is_read(self, tmp_path: Path, monkeypatch,
                                                       capsys, source_dirs, is_git):
        if is_git:
            subprocess.run(["git", "init", "-q", str(tmp_path)], check=True)
        (tmp_path / "src").mkdir()
        (tmp_path / "src" / "a.cpp").write_text("int a;\n")
        (tmp_path / "main.cpp").write_text("int danger;\n")
        cfg = tmp_path / "audit_config.yaml"
        monkeypatch.setenv("NO_COLOR", "1")
        if source_dirs is None:
            monkeypatch.setattr(sys, "argv", ["audit.py", "--init", "-r", str(tmp_path)])
            assert audit.main() == 0
            source_dirs = yaml.safe_load(cfg.read_text())["project"]["source_dirs"]
            assert source_dirs == ["main.cpp", "src/"]
        cfg.write_text(yaml.safe_dump({
            "project": {"source_dirs": source_dirs}, "report": {"output_path": "out/R.md"},
            "patterns": {"x": [{"name": "x", "pattern": "danger"}]}}))
        monkeypatch.setattr(sys, "argv", ["audit.py", "-c", str(cfg), "-t", "2", "--json"])
        capsys.readouterr()
        assert audit.main() == 0
        shown = json.loads(capsys.readouterr().out)
        assert [g for g in shown["not_checked"] if g["failed"]] == []
        assert [f["file"] for f in shown["findings"]] == ["main.cpp"]


class TestTier1:
    def test_ctest_crash_and_timeout_lines_are_findings(self, tmp_path: Path, monkeypatch):
        output = ("1/3 Test #1: a ....***Exception: SegFault  0.1 sec\n"
                  "2/3 Test #2: b ....***Timeout   9.0 sec\n")
        monkeypatch.setattr(tier1_build, "run_shell_cmd", lambda *a, **k: (8, output, ""))
        findings, _ = tier1_build.run_tests(_config(tmp_path, build={"test_cmd": "t"}))
        assert [f.title for f in findings] == ["Test failed: a", "Test failed: b"]

    def test_failed_test_run_with_no_test_lines_is_a_finding(self, tmp_path: Path, monkeypatch):
        monkeypatch.setattr(tier1_build, "run_shell_cmd",
                            lambda *a, **k: (-1, "", "TIMEOUT after 1800s"))
        config = _config(tmp_path, build={"test_cmd": "t"})
        findings, _ = tier1_build.run_tests(config)
        assert "timed out" in findings[0].title
        assert _reasons(config) == ["tests"]

    def test_build_timeout_is_configurable_and_named(self, tmp_path: Path, monkeypatch):
        seen = {}

        def fake(cmd, cwd, timeout):
            seen["timeout"] = timeout
            return -1, "", f"TIMEOUT after {timeout}s"

        monkeypatch.setattr(tier1_build, "run_shell_cmd", fake)
        config = _config(tmp_path, build={"build_cmd": "b", "build_timeout": 7})
        findings, _ = tier1_build.run_build(config)
        assert seen["timeout"] == 7
        assert findings[0].title == "Build timed out after 7s"
        assert _reasons(config) == ["build"]

    def _analyser(self, tmp_path: Path, **ct) -> Config:
        (tmp_path / "engine").mkdir(exist_ok=True)
        for name in ("a.cpp", "b.cpp"):
            (tmp_path / "engine" / name).write_text("int x;\n")
        (tmp_path / ".clang-tidy").write_text("Checks: 'bugprone-*'\n")
        return _config(tmp_path, static_analysis={
            "clang_tidy": {"enabled": True, "binary": "no-such-clang-tidy", **ct},
            "cppcheck": {"enabled": True, "binary": "no-such-cppcheck"}},
            build={"system": "none"})

    def test_missing_clang_tidy_is_not_a_clean_result(self, tmp_path: Path):
        config = self._analyser(tmp_path)
        findings = tier1_clangtidy.run(config)
        assert any("did not run" in f.title for f in findings)
        assert "clang-tidy" in _reasons(config)

    def test_missing_cppcheck_is_not_a_clean_result(self, tmp_path: Path):
        config = self._analyser(tmp_path)
        findings = tier1_cppcheck.run(config)
        assert any("did not run" in f.title for f in findings)
        assert _reasons(config) == ["cppcheck"]

    @pytest.mark.parametrize("module, name", [
        (tier1_cppcheck, "cppcheck"), (tier1_clangtidy, "clang-tidy")])
    def test_tool_not_on_path_is_recorded(self, tmp_path: Path, module, name):
        key = name.replace("-", "_")
        config = _config(tmp_path, static_analysis={key: {"enabled": False, "missing": True}})
        module.run(config)
        assert _reasons(config) == [name]

    def test_capped_clang_tidy_says_how_many(self, tmp_path: Path, monkeypatch):
        config = self._analyser(tmp_path, max_files=1)
        monkeypatch.setattr(tier1_clangtidy, "run_cmd", lambda *a, **k: (0, "", ""))
        findings = tier1_clangtidy.run(config)
        assert "analysed 1 of 2" in findings[0].title
        assert any("1 of 2" in g.reason and not g.failed for g in config.gaps)

    def test_clean_cppcheck_run_with_no_errors(self, tmp_path: Path):
        xml = '<?xml version="1.0"?><results version="2"><errors></errors></results>'
        assert tier1_cppcheck._parse_xml(xml, _config(tmp_path)) == []

    def test_unbalanced_quote_in_cppcheck_args(self, tmp_path: Path):
        config = self._analyser(tmp_path)
        config.raw["static_analysis"]["cppcheck"]["args"] = '-DX="'
        tier1_cppcheck.run(config)  # must not raise

    def test_compile_db_with_an_unbalanced_quote_falls_back(self, tmp_path: Path):
        (tmp_path / "compile_commands.json").write_text(
            json.dumps([{"file": "a.cpp", "command": 'c++ -DX="'}]))
        assert tier1_clangtidy._write_pch_free_compile_db(tmp_path, tmp_path / "d") is None

    def test_unwritable_compile_db_falls_back(self, tmp_path: Path):
        (tmp_path / "compile_commands.json").write_text(
            json.dumps([{"file": "a.cpp", "command": "c++ -c a.cpp"}]))
        blocker = tmp_path / "file"
        blocker.write_text("")
        assert tier1_clangtidy._write_pch_free_compile_db(tmp_path, blocker / "d") is None


class TestOtherTiers:
    def test_base_ref_that_does_not_resolve(self, tmp_path: Path):
        import subprocess
        subprocess.run(["git", "init", "-q", str(tmp_path)], check=True)
        config = _config(tmp_path, changes={"base_ref": "HEAD~1"})
        _, findings = tier3_changes.run(config)
        assert any("did not run" in f.title for f in findings)
        assert _reasons(config) == ["changed files"]

    def test_invalid_pattern_is_recorded(self, tmp_path: Path):
        config = _config(tmp_path, patterns={"c": [{"name": "bad", "pattern": "("}]})
        tier2_patterns.run(config)
        assert _reasons(config) == ["pattern bad"]
