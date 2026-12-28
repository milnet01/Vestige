# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""Tier 1 clang-tidy: compile-database sanitising and abandoned-run detection.

Both behaviours here exist because of 3D_E-0637. The build precompiles its
headers with GCC; clang-tidy cannot read a GCC PCH, the project builds with
-Werror, and the resulting diagnostic carries no ``file:line:col:`` prefix --
so every translation unit was abandoned, the parser matched nothing, and the
run reported zero findings and exited clean.
"""

from __future__ import annotations

import json

import pytest

import lib.tier1_clangtidy as clangtidy
from lib.config import DEFAULTS, Config, _deep_merge
from lib.findings import Severity
from lib.tier1_clangtidy import (
    FALLBACK_CHECKS,
    _clangtidy_workers,
    _detect_analysis_failures,
    _resolve_checks,
    _write_pch_free_compile_db,
)


def _entry(command: str, file: str = "/repo/a.cpp") -> dict:
    return {"directory": "/repo", "file": file, "command": command,
            "output": "a.o"}


def test_pch_flags_are_stripped_from_the_analysis_database(tmp_path):
    src = tmp_path / "build"
    src.mkdir()
    command = ("/usr/bin/c++ -DFOO -Winvalid-pch -include "
               "/repo/build/CMakeFiles/x.dir/cmake_pch.hxx -O2 -c /repo/a.cpp")
    (src / "compile_commands.json").write_text(json.dumps([_entry(command)]))

    out = _write_pch_free_compile_db(src, tmp_path / "analysis")

    assert out is not None
    written = json.loads((out / "compile_commands.json").read_text())
    got = written[0]["command"]
    assert "-Winvalid-pch" not in got
    assert "cmake_pch.hxx" not in got
    # Only the PCH flags go; every real compile flag survives.
    assert "-DFOO" in got and "-O2" in got and "/repo/a.cpp" in got


def test_an_unrelated_include_flag_is_kept(tmp_path):
    src = tmp_path / "build"
    src.mkdir()
    command = "/usr/bin/c++ -include /repo/forced_prelude.h -c /repo/a.cpp"
    (src / "compile_commands.json").write_text(json.dumps([_entry(command)]))

    out = _write_pch_free_compile_db(src, tmp_path / "analysis")

    written = json.loads((out / "compile_commands.json").read_text())
    assert "forced_prelude.h" in written[0]["command"]


def test_the_arguments_form_is_sanitised_too(tmp_path):
    src = tmp_path / "build"
    src.mkdir()
    entry = {
        "directory": "/repo", "file": "/repo/a.cpp", "output": "a.o",
        "arguments": ["/usr/bin/c++", "-Winvalid-pch", "-include",
                      "/repo/build/cmake_pch.hxx", "-c", "/repo/a.cpp"],
    }
    (src / "compile_commands.json").write_text(json.dumps([entry]))

    out = _write_pch_free_compile_db(src, tmp_path / "analysis")

    args = json.loads((out / "compile_commands.json").read_text())[0]["arguments"]
    assert args == ["/usr/bin/c++", "-c", "/repo/a.cpp"]


def test_a_missing_database_is_reported_rather_than_guessed(tmp_path):
    assert _write_pch_free_compile_db(tmp_path / "nope", tmp_path / "out") is None


def test_an_abandoned_translation_unit_becomes_a_finding():
    # Verbatim clang-tidy output: the error line carries no file:line:col:
    # prefix, which is why the diagnostic parser never saw it.
    output = (
        "28 warnings and 1 error generated.\n"
        "Error while processing /repo/engine/a.cpp.\n"
        "error: precompiled header '/repo/build/cmake_pch.hxx.gch' was ignored "
        "because it is not a clang PCH file [clang-diagnostic-ignored-gch]\n"
        "Found compiler error(s).\n"
    )

    findings = _detect_analysis_failures(output)

    assert findings, "an abandoned run must not look like a clean one"
    assert any("/repo/engine/a.cpp" in (f.title + str(f.file)) for f in findings)


def test_a_silent_zero_becomes_a_finding():
    # clazy's shape: the PCH error is its ENTIRE output and it exits 0, so
    # nothing downstream can tell this from a clean run.
    output = (
        "error: precompiled header '/repo/build/cmake_pch.hxx.gch' was ignored "
        "because it is not a clang PCH file [-Werror,-Wignored-gch]\n"
    )

    findings = _detect_analysis_failures(output)

    assert len(findings) == 1
    assert "not a clang PCH file" in findings[0].title


def test_a_clean_run_produces_no_failure_finding():
    output = ("/repo/a.cpp:10:5: warning: something [bugprone-thing]\n"
              "1 warning generated.\n")
    assert _detect_analysis_failures(output) == []


# --- Check-set resolution (3D_E-0654) ---------------------------------------
#
# clang-tidy with no check set enables NOTHING and still exits 0, so a tree
# with neither .clang-tidy nor a configured list reports a clean run having
# analysed nothing. These pin which of the three sources wins.


def test_an_explicit_configured_check_set_is_passed_through(tmp_path):
    got = _resolve_checks({"checks": "bugprone-*"}, tmp_path)

    assert got == "bugprone-*"


def test_an_empty_check_set_defers_to_a_present_clang_tidy_file(tmp_path):
    (tmp_path / ".clang-tidy").write_text("Checks: 'bugprone-*'\n")

    # None means "omit --checks", which is the only way .clang-tidy governs:
    # a command-line --checks overrides that file wholesale.
    assert _resolve_checks({"checks": ""}, tmp_path) is None
    assert _resolve_checks({}, tmp_path) is None
    assert _resolve_checks({"checks": "   "}, tmp_path) is None


def test_a_configured_set_still_wins_over_the_file(tmp_path):
    (tmp_path / ".clang-tidy").write_text("Checks: 'bugprone-*'\n")

    assert _resolve_checks({"checks": "readability-*"}, tmp_path) == "readability-*"


def test_a_missing_clang_tidy_file_falls_back_rather_than_analysing_nothing(
        tmp_path, caplog):
    assert not (tmp_path / ".clang-tidy").exists()

    with caplog.at_level("WARNING", logger="audit"):
        got = _resolve_checks({"checks": ""}, tmp_path)

    assert got == FALLBACK_CHECKS
    # The fallback is a degraded mode, so it must not be silent.
    assert ".clang-tidy is missing" in caplog.text


def test_the_job_cap_from_the_environment_limits_the_workers(monkeypatch):
    # local-ci.sh passes its job cap so clang-tidy (about 2 GB per worker)
    # stays inside the gate's share of a shared machine (3D_E-0966).
    monkeypatch.setenv("AUDIT_CLANG_TIDY_JOBS", "1")
    assert _clangtidy_workers({}) == 1


def test_the_default_never_passes_the_shared_worker_cap(monkeypatch):
    # A big machine still gets at most 4 workers by default ("Share the
    # machine", ~/.claude/standards/coding.md § 6).
    monkeypatch.delenv("AUDIT_CLANG_TIDY_JOBS", raising=False)
    monkeypatch.setattr("os.cpu_count", lambda: 64)
    assert _clangtidy_workers({}) <= 4


def test_a_configured_job_count_still_wins_over_the_environment(monkeypatch):
    monkeypatch.setenv("AUDIT_CLANG_TIDY_JOBS", "1")
    assert _clangtidy_workers({"jobs": 3}) == 3


def test_target_files_are_ordered_by_their_path_under_the_root(
        tmp_path, monkeypatch):
    """The engine/app/tests split reads the path under the root: a root that
    itself contains engine/ must not pull every file into the engine list,
    and tests/engine/x.cpp is a test, listed once."""
    from types import SimpleNamespace

    root = tmp_path / "engine" / "proj"
    files = [root / "tests" / "engine" / "x.cpp",
             root / "app" / "main.cpp",
             root / "engine" / "a.cpp"]
    for f in files:
        f.parent.mkdir(parents=True, exist_ok=True)
        f.write_text("")
    monkeypatch.setattr(clangtidy, "enumerate_files", lambda **_: files)
    config = SimpleNamespace(root=root, source_dirs=["."], exclude_dirs=[])

    assert clangtidy._get_target_files(config, max_files=10) == [
        "engine/a.cpp", "app/main.cpp", "tests/engine/x.cpp"]


# --- A run that died (3D_E-1688) ---------------------------------------------


def _run(root, monkeypatch, returncode: int, output: str):
    (root / "src").mkdir(parents=True, exist_ok=True)
    (root / "src" / "a.cpp").write_text("int a;\n")
    (root / "compile_commands.json").write_text("[]")
    config = Config(raw=_deep_merge(DEFAULTS, {
        "project": {"source_dirs": ["src/"]},
        "static_analysis": {"clang_tidy": {
            "enabled": True, "binary": "clang-tidy", "checks": "x",
            "compile_commands": "compile_commands.json"}},
    }), root=root)
    monkeypatch.setattr(clangtidy, "run_cmd", lambda *_a, **_k: (returncode, output, ""))
    return clangtidy.run(config), config.gaps


@pytest.mark.parametrize("returncode", [-9, 127, 1])
def test_a_clang_tidy_that_died_is_a_gap(tmp_path, monkeypatch, returncode):
    findings, gaps = _run(tmp_path, monkeypatch, returncode, "")
    assert [(f.severity, f.pattern_name) for f in findings] == [
        (Severity.HIGH, "clangtidy_died")]
    assert f"exit code {returncode}" in findings[0].title
    assert [g.check for g in gaps if g.failed] == ["clang-tidy"]


def test_what_a_clang_tidy_reported_before_it_died_is_kept(tmp_path, monkeypatch):
    findings, _ = _run(tmp_path, monkeypatch, -11,
                       f"{tmp_path}/src/a.cpp:1:5: warning: w [bugprone-x]\n")
    assert {f.pattern_name for f in findings} == {"clangtidy_died", "clang-tidy:bugprone-x"}


@pytest.mark.parametrize("returncode, output", [
    (0, ""), (1, "/r/src/a.cpp:1:5: error: e [bugprone-x,-warnings-as-errors]\n")])
def test_a_finished_clang_tidy_leaves_no_gap(tmp_path, monkeypatch, returncode, output):
    _, gaps = _run(tmp_path, monkeypatch, returncode, output)
    assert not any(g.failed for g in gaps)


def test_a_diagnostic_in_a_checkout_below_dot_claude_is_kept(tmp_path, monkeypatch):
    root = tmp_path / ".claude" / "repo"
    findings, _ = _run(root, monkeypatch, 0, "".join(
        f"{root}/{path}:1:5: warning: w [bugprone-x]\n"
        for path in ("engine/kept.cpp", "external/x.h", ".claude/y.cpp")))
    assert [f.file for f in findings] == [f"{root}/engine/kept.cpp"]
