# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""Tests for lib.tier1_build — the build step's findings."""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent.parent))


from lib import tier1_build
from lib.config import DEFAULTS, Config, _deep_merge
from lib.findings import Severity


def _build(tmp_path: Path, monkeypatch, rc: int, output: str):
    raw = _deep_merge(DEFAULTS, {
        "project": {"name": "test", "root": str(tmp_path)},
        "build": {"build_cmd": "make"},
    })
    monkeypatch.setattr(tier1_build, "run_shell_cmd",
                        lambda *_args, **_kwargs: (rc, output, ""))
    return tier1_build.run_build(Config(raw=raw, root=tmp_path))


def test_a_failed_link_is_reported(tmp_path, monkeypatch):
    # A linker error carries no file:line, so it added to the error count but
    # made no finding, and the count then suppressed "Build failed" too: a
    # failed build produced no finding at all.
    findings, summary = _build(
        tmp_path, monkeypatch, 1,
        "/usr/bin/ld: error: undefined reference to `foo()'\n"
        "collect2: error: ld returned 1 exit status\n")
    assert summary["build_ok"] is False
    assert [f.pattern_name for f in findings] == ["build_failure"]
    assert findings[0].severity is Severity.CRITICAL


def test_a_compile_error_with_a_location_is_reported_once(tmp_path, monkeypatch):
    findings, _ = _build(tmp_path, monkeypatch, 1,
                         "engine/a.cpp:10:5: error: 'x' was not declared\n")
    assert [(f.pattern_name, f.file, f.line) for f in findings] == [
        ("compiler", "engine/a.cpp", 10)]


def _config(root: Path) -> Config:
    return Config(raw=_deep_merge(DEFAULTS, {
        "project": {"name": "test", "root": str(root), "exclude_dirs": [".claude/", "build/"]},
        "build": {"build_cmd": "make", "test_cmd": "ctest"},
    }), root=root)


def test_an_excluded_folder_is_matched_under_the_project_only(tmp_path, monkeypatch):
    """3D_E-1688: a checkout below a folder named .claude or build."""
    root = tmp_path / ".claude" / "build" / "repo"
    (root / "engine" / "build").mkdir(parents=True)
    output = "".join(f"{root}/{path}:1:2: warning: w\n" for path in (
        "engine/kept.cpp", "engine/build/kept.cpp", "build/_deps/x.h", ".claude/y.cpp"))
    monkeypatch.setattr(tier1_build, "run_shell_cmd", lambda *_a, **_k: (0, output, ""))
    findings, summary = tier1_build.run_build(_config(root))
    assert [f.file for f in findings] == [
        f"{root}/engine/kept.cpp", f"{root}/engine/build/kept.cpp"]
    assert summary["warnings"] == 2


def test_an_excluded_folder_is_matched_from_the_build_folder_too(tmp_path, monkeypatch):
    """3D_E-1688: Meson runs the compiler in the build folder, and a linker
    names a library with no line number."""
    for folder in ("builddir", "external", "src"):
        (tmp_path / folder).mkdir()
    (tmp_path / "external" / "x.c").touch()
    (tmp_path / "src" / "a.c").touch()
    monkeypatch.setattr(tier1_build, "run_shell_cmd", lambda *_a, **_k: (0, (
        "../external/x.c:1:2: warning: theirs\n"
        "../src/a.c:1:2: warning: ours\n"
        "ld: warning: external/libx.a: theirs\n"
        "ld: warning: ours\n"), ""))
    config = Config(raw=_deep_merge(DEFAULTS, {
        # The build folder is excluded too: a source path must not count as in it.
        "project": {"name": "test", "exclude_dirs": ["external/", "builddir/"]},
        "build": {"build_cmd": "meson", "build_dir": "builddir"}}), root=tmp_path)
    findings, summary = tier1_build.run_build(config)
    assert [f.file for f in findings] == ["../src/a.c"]
    assert summary["warnings"] == 2


def _run_tests(tmp_path, monkeypatch, output: str):
    monkeypatch.setattr(tier1_build, "run_shell_cmd", lambda *_a, **_k: (8, output, ""))
    return [f.title for f in tier1_build.run_tests(_config(tmp_path))[0]]


# ctest 4's own lines, with the test names shortened.
CTEST_FAILURES = (
    "1/6 Test #1: Suite.Fine ..........   Passed    0.01 sec\n"
    "2/6 Test #2: Suite.Fails .........***Failed    0.10 sec\n"
    "3/6 Test #3: Suite.Aborts ........Subprocess aborted***Exception:   0.10 sec\n"
    "4/6 Test #4: Suite.Missing .......***Not Run   0.00 sec\n"
    "5/6 Test #5: Suite.Off ...........***Not Run (Disabled)   0.00 sec\n"
    "6/6 Test #6: Suite.Skips .........***Skipped   0.01 sec\n\n")


def test_aborted_and_missing_tests_are_named(tmp_path, monkeypatch):
    """3D_E-1688: they were left out beside an ordinary failure."""
    titles = _run_tests(tmp_path, monkeypatch, CTEST_FAILURES
                        + "40% tests passed, 3 tests failed out of 5\n")
    assert titles == ["Test failed: Suite.Fails", "Test failed: Suite.Aborts",
                      "Test failed: Suite.Missing"]


def test_a_failure_the_output_does_not_name_is_counted(tmp_path, monkeypatch):
    titles = _run_tests(tmp_path, monkeypatch, CTEST_FAILURES
                        + "0% tests passed, 5 tests failed out of 5\n")
    assert titles[3:] == ["2 more failed test(s) that the test output does not name"]
