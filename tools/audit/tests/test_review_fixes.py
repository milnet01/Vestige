# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""Regression tests for the 2026-12-03 code review findings in the audit tool."""

from __future__ import annotations

import json
import logging
import os
import subprocess
import sys
import time
from pathlib import Path

import pytest
import yaml

import audit
from lib import (tier2_patterns, tier4_dead_public_api, tier4_duplication,
                 tier4_includes, tier4_per_frame_alloc, tier4_stats,
                 tier4_uniforms, tier6_coverage, trends)
from lib.config import Config, ConfigError, load_config
from lib.stats import AuditStats, load_stats, save_stats
from lib.utils import _git_ls_files, run_cmd


def _main(monkeypatch, *args: str) -> int:
    monkeypatch.setenv("NO_COLOR", "1")
    monkeypatch.setattr(sys, "argv", ["audit.py", *args])
    return audit.main()


class TestStatsFile:
    @pytest.mark.parametrize("content", [
        "not json", '{"schema_version": 99, "rules": {}}',
        '{"schema_version": 1, "rules": {"a": {}}}'])
    def test_unreadable_history_is_backed_up_before_it_is_replaced(self, tmp_path: Path, content):
        path = tmp_path / ".audit_stats.json"
        path.write_text(content)
        save_stats(load_stats(tmp_path), tmp_path)
        backups = list(tmp_path.glob(".audit_stats.json.unreadable*"))
        assert [b.read_text() for b in backups] == [content]

    def test_interrupted_write_keeps_the_old_file(self, tmp_path: Path, monkeypatch):
        save_stats(AuditStats(), tmp_path)
        before = (tmp_path / ".audit_stats.json").read_text()

        def fail(*a, **k):
            raise OSError("disk full")

        monkeypatch.setattr(os, "replace", fail)
        with pytest.raises(OSError):
            save_stats(AuditStats(), tmp_path)
        assert (tmp_path / ".audit_stats.json").read_text() == before
        assert [p.name for p in tmp_path.iterdir()] == [".audit_stats.json"]


class TestCommandLine:
    def _project(self, tmp_path: Path) -> Path:
        tool = tmp_path / "tools" / "audit"
        tool.mkdir(parents=True)
        cfg = tool / "audit_config.yaml"
        cfg.write_text(yaml.safe_dump({"project": {"root": "../.."}}))
        return cfg

    def test_suppress_add_writes_where_the_audit_reads(self, tmp_path: Path, monkeypatch):
        cfg = self._project(tmp_path)
        monkeypatch.chdir(cfg.parent)
        assert _main(monkeypatch, "-c", str(cfg), "--suppress-add", "abc123") == 0
        assert "abc123" in (tmp_path / ".audit_suppress").read_text()

    def test_init_refuses_to_replace_a_config(self, tmp_path: Path, monkeypatch):
        cfg = tmp_path / "audit_config.yaml"
        cfg.write_text("mine: true\n")
        assert _main(monkeypatch, "--init", "-r", str(tmp_path)) == 1
        assert cfg.read_text() == "mine: true\n"
        assert _main(monkeypatch, "--init", "-r", str(tmp_path), "--force") == 0
        assert "mine" not in cfg.read_text()

    def test_diff_names_the_sidecar_it_read(self, tmp_path: Path, monkeypatch, capsys):
        out = tmp_path / "out"
        out.mkdir()
        (out / "R_old_results.json").write_text("[]")
        cfg = tmp_path / "c.yaml"
        cfg.write_text(yaml.safe_dump({"tiers": [6], "report": {"output_path": "out/R.md"}}))
        _main(monkeypatch, "-c", str(cfg), "-r", str(tmp_path), "--diff", "--json")
        assert json.loads(capsys.readouterr().out)["diff"]["previous_path"].endswith(
            "R_old_results.json")

    @pytest.mark.parametrize("text", ["- a\n- b\n", "just text\n", "a: [\n"])
    def test_malformed_config_is_a_config_error(self, tmp_path: Path, monkeypatch, text):
        cfg = tmp_path / "c.yaml"
        cfg.write_text(text)
        with pytest.raises(ConfigError):
            load_config(cfg)
        assert _main(monkeypatch, "-c", str(cfg)) == 3  # not a severity code (3D_E-1660)


class TestDetectors:
    def test_loop_with_brace_on_the_next_line(self):
        body = "{\n    for (int i = 0; i < n; ++i)\n    {\n        auto* p = new Foo();\n    }\n    auto* q = new Foo();\n}"
        assert [h[3] for h in tier4_per_frame_alloc._scan_body(body, 1)] == [True, False]

    def test_loop_without_braces_ends_with_its_statement(self):
        body = "{\n    for (auto x : xs)\n        auto* p = new Foo(x);\n    auto* q = new Foo();\n}"
        assert [h[3] for h in tier4_per_frame_alloc._scan_body(body, 1)] == [True, False]

    def test_gpu_class_without_destructor_fails_and_is_named(self, tmp_path: Path):
        header = tmp_path / "a.h"
        header.write_text("class Other;\nenum class Kind { A };\n"
                          "class Buffer\n{\n    GLuint m_id = 0;\n};\n")
        rows = tier4_stats._audit_rule_of_five([header], r"GLuint\s+m_", Config(root=tmp_path))
        assert [(r["class"], r["status"]) for r in rows] == [("Buffer", "NO_DESTRUCTOR")]

    def test_a_block_cloned_many_ways_is_counted_once_per_copy(self, tmp_path: Path):
        block = "".join(f"int value_{i} = compute_{i}(input, {i});\n" for i in range(12))
        for name in "abcd":
            (tmp_path / f"{name}.cpp").write_text(block)
        config = Config(raw={"project": {"source_dirs": ["."]}}, root=tmp_path)
        result, _ = tier4_duplication.analyze_duplication(config)
        assert result.duplicated_lines == 48
        assert result.duplication_pct == 100

    def test_removed_comment_does_not_join_tokens(self):
        assert tier4_duplication._strip_comments("a/*x*/b", ".cpp").split() == ["a", "b"]

    def test_include_needs_a_path_boundary(self):
        graph = {"engine/compute_shader.h": [], "engine/shader.h": []}
        assert tier4_includes._resolve_include("shader.h", graph) == "engine/shader.h"

    def test_setter_through_a_pointer(self):
        assert tier4_uniforms.CPP_SETTER_RE.findall('s->setMat4("u_model", m)') == ["u_model"]

    def test_include_far_down_a_test_counts(self, tmp_path: Path):
        test = tmp_path / "test_x.cpp"
        test.write_text("// pad\n" * 900 + '#include "physics/world.h"\n')
        assert tier6_coverage._count_coverage_for_subsystem("physics", [test]) == 1

    def test_common_method_names_are_checked(self):
        assert not {"update", "render", "load", "save"} & tier4_dead_public_api._NAME_BLOCKLIST

    def test_bad_exclude_pattern_is_logged(self, tmp_path: Path, caplog):
        config = Config(raw={"patterns": {"c": [
            {"name": "p", "pattern": "x", "exclude_pattern": "("}]}}, root=tmp_path)
        with caplog.at_level(logging.WARNING, logger="audit"):
            tier2_patterns.run(config)
        assert "exclude_pattern" in caplog.text


class TestSubprocess:
    def test_timeout_kills_what_the_command_started(self, tmp_path: Path):
        marker = tmp_path / "late"
        child = f"import time,pathlib; time.sleep(3); pathlib.Path({str(marker)!r}).write_text('x')"
        parent = ("import subprocess,sys,time; "
                  f"subprocess.Popen([sys.executable, '-c', {child!r}]); time.sleep(30)")
        assert run_cmd([sys.executable, "-c", parent], timeout=1)[0] == -1
        time.sleep(4)
        assert not marker.exists()

    def test_non_ascii_file_names_are_listed(self, tmp_path: Path):
        subprocess.run(["git", "init", "-q", str(tmp_path)], check=True)
        name = "caf" + chr(233) + ".cpp"
        (tmp_path / name).write_text("")
        assert _git_ls_files(tmp_path) == [name]


class TestTrendsOfPartialRuns:
    def test_values_not_collected_give_no_delta(self, tmp_path: Path):
        full = trends.TrendSnapshot(build_ok=True, tests_passed=10, total_loc=500, file_count=5)
        partial = trends.save_snapshot(tmp_path, [], tier1_summary={
            "tests": {"skipped_by_request": True}})
        assert partial.tests_passed is None and partial.total_loc is None
        comp = trends.compute_baseline_comparison([partial, full])
        assert (comp.test_passed_delta, comp.loc_delta, comp.file_count_delta) == (None, None, None)

    def test_an_incomplete_run_is_not_compared_as_progress(self, tmp_path: Path):
        partial = trends.save_snapshot(tmp_path, [], complete=False)
        previous = trends.TrendSnapshot(finding_count=9)
        assert not trends.compute_baseline_comparison([partial, previous]).comparable
        assert trends.compute_trends([partial, previous]).direction == "unknown"
