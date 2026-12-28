# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""Tests for audit.py CLI entry-point helpers.

Covers ``apply_no_color`` — the NO_COLOR convention handler wired into
``audit.py --no-color``. The audit tool itself emits no ANSI today, but
it spawns cppcheck, clang-tidy, and git as subprocesses; the flag's job
is to set ``NO_COLOR=1`` in the environment so those children inherit
the preference. See https://no-color.org.
"""

from __future__ import annotations

import json
import os
import subprocess
import sys
from pathlib import Path

import pytest


# audit.py lives one level above tools/audit/tests/
SCRIPT_DIR = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(SCRIPT_DIR))

from audit import apply_no_color  # noqa: E402


@pytest.fixture(scope="module")
def help_run() -> subprocess.CompletedProcess:
    return subprocess.run(
        [sys.executable, str(SCRIPT_DIR / "audit.py"), "--help"],
        capture_output=True, text=True, timeout=30,
    )


class TestApplyNoColor:
    """apply_no_color should honour explicit flag, env var, and non-TTY stdout."""

    def test_explicit_flag_sets_no_color(self):
        env: dict[str, str] = {}
        assert apply_no_color(explicit=True, env=env, stdout_is_tty=True) is True
        assert env["NO_COLOR"] == "1"

    def test_no_flag_with_tty_leaves_env_untouched(self):
        env: dict[str, str] = {}
        assert apply_no_color(explicit=False, env=env, stdout_is_tty=True) is False
        assert "NO_COLOR" not in env

    def test_non_tty_stdout_triggers_no_color(self):
        """CI and piped invocations default to no colour."""
        env: dict[str, str] = {}
        assert apply_no_color(explicit=False, env=env, stdout_is_tty=False) is True
        assert env["NO_COLOR"] == "1"

    def test_preexisting_no_color_is_respected(self):
        """If NO_COLOR is already set to any non-empty value, stay disabled."""
        env = {"NO_COLOR": "yes-please"}
        assert apply_no_color(explicit=False, env=env, stdout_is_tty=True) is True
        # Preserved (we normalise on disable but the important bit is it's set)
        assert env["NO_COLOR"] == "1"

    def test_empty_no_color_env_is_not_triggered(self):
        """Per spec: presence with non-empty value signals disable. Empty = not set."""
        env = {"NO_COLOR": ""}
        assert apply_no_color(explicit=False, env=env, stdout_is_tty=True) is False
        # Empty string is left as-is; we only write "1" when we decide to disable
        assert env.get("NO_COLOR", "") == ""

    def test_explicit_beats_everything(self):
        """Explicit flag disables even with a TTY and an empty env var."""
        env = {"NO_COLOR": ""}
        assert apply_no_color(explicit=True, env=env, stdout_is_tty=True) is True
        assert env["NO_COLOR"] == "1"

    def test_default_env_is_os_environ(self, monkeypatch):
        """Smoke-test that the default ``env=None`` path hits os.environ."""
        # Set then delete, so monkeypatch removes what the call writes.
        monkeypatch.setenv("NO_COLOR", "")
        monkeypatch.delenv("NO_COLOR")
        # Force non-TTY deterministically via the kwarg so this test doesn't
        # depend on how pytest captures stdout.
        result = apply_no_color(explicit=True, stdout_is_tty=False)
        assert result is True
        import os
        assert os.environ.get("NO_COLOR") == "1"


class TestAuditCliAcceptsNoColor:
    """End-to-end: the failing CI invocation ``-t 1 --no-color`` no longer
    raises ``unrecognized arguments``. We only check argparse acceptance
    here (via ``--help``-style early exit), not the full audit run, which
    is covered by the runner tests."""

    def test_no_color_in_help_text(self, help_run):
        """``--help`` should mention the new flag."""
        assert help_run.returncode == 0
        assert "--no-color" in help_run.stdout

    def test_no_color_parses_without_error(self, tmp_path):
        """``--no-color`` combined with a harmless early-exit flag
        (``--list-patterns``) must not trigger the argparse error that
        was failing CI."""
        # Minimal config so load_config + --list-patterns short-circuits cleanly.
        cfg = tmp_path / "audit_config.yaml"
        cfg.write_text(
            "project:\n"
            "  name: TestProject\n"
            f"  root: {tmp_path}\n"
            "  source_dirs: [src/]\n"
            "  source_extensions: ['.cpp', '.h']\n"
            "tiers: [1]\n"
            "patterns:\n"
            "  memory: []\n"
            "report:\n"
            "  output_path: out.md\n"
        )
        (tmp_path / "src").mkdir()

        result = subprocess.run(
            [
                sys.executable, str(SCRIPT_DIR / "audit.py"),
                "-c", str(cfg),
                "--list-patterns",
                "--no-color",
            ],
            capture_output=True,
            text=True,
            timeout=30,
        )
        # The critical assertion: no argparse rejection.
        assert "unrecognized arguments" not in result.stderr


class TestNvdTestCli:
    """--nvd-test flag: validate NVD API key without running a full audit.

    We exercise the error paths (key missing, key shape invalid) without
    hitting the real NVD service, so the tests stay fast and hermetic.
    A shape-valid-but-server-rejected key would require a live network
    call and is left to integration testing.
    """

    def test_nvd_test_in_help_text(self, help_run):
        """--help should mention the new flag."""
        assert help_run.returncode == 0
        assert "--nvd-test" in help_run.stdout

    def test_missing_key_exits_one(self, monkeypatch):
        """No NVD_API_KEY → exit 1 with an actionable message on stderr."""
        env = {**__import__("os").environ}
        env.pop("NVD_API_KEY", None)
        result = subprocess.run(
            [sys.executable, str(SCRIPT_DIR / "audit.py"), "--nvd-test"],
            capture_output=True,
            text=True,
            timeout=30,
            env=env,
        )
        assert result.returncode == 1
        assert "No NVD_API_KEY" in result.stderr
        assert "export NVD_API_KEY" in result.stderr  # actionable hint

    def test_malformed_key_exits_two(self, monkeypatch):
        """NVD_API_KEY with bad shape (CRLF/whitespace) → exit 2."""
        env = {**__import__("os").environ,
               "NVD_API_KEY": "bad key with spaces"}
        result = subprocess.run(
            [sys.executable, str(SCRIPT_DIR / "audit.py"), "--nvd-test"],
            capture_output=True,
            text=True,
            timeout=30,
            env=env,
        )
        assert result.returncode == 2
        assert "fails the shape check" in result.stderr


def test_each_regenerated_config_keeps_the_version_it_replaces(tmp_path):
    """3D_E-1682: only the first one was ever kept."""
    config = tmp_path / "audit_config.yaml"
    versions = ["tiers: [1]\n", "tiers: [2]\n", "tiers: [3]\n"]
    for text in [*versions, versions[0]]:
        config.write_text(text)
        done = subprocess.run(
            [sys.executable, str(SCRIPT_DIR / "audit.py"), "--init", "--force",
             "-r", str(tmp_path)], capture_output=True, text=True, timeout=30)
        assert done.returncode == 0, done.stderr
    assert (tmp_path / "audit_config.yaml.bak").read_text() == versions[0]
    kept = [p.read_text() for p in tmp_path.glob("audit_config.yaml*.bak")]
    assert sorted(kept) == versions


class TestCiModeStillWritesRequestedReports:
    """3D_E-0874: ``--ci`` returned before the ``--html`` and ``--sarif``
    blocks, so neither file was written and nothing said so."""

    def test_ci_with_sarif_and_html_writes_both(self, tmp_path):
        cfg = tmp_path / "audit_config.yaml"
        cfg.write_text(
            "project:\n"
            "  name: TestProject\n"
            f"  root: {tmp_path}\n"
            "  source_dirs: [src/]\n"
            "  source_extensions: ['.cpp', '.h']\n"
            "tiers: [2]\n"
            "patterns:\n"
            "  memory: []\n"
            "report:\n"
            "  output_path: out.md\n"
        )
        (tmp_path / "src").mkdir()
        (tmp_path / "src" / "a.cpp").write_text("int main() { return 0; }\n")

        result = subprocess.run(
            [
                sys.executable, str(SCRIPT_DIR / "audit.py"),
                "-c", str(cfg),
                "--ci", "--sarif", "--html",
            ],
            capture_output=True,
            text=True,
            timeout=120,
            cwd=tmp_path,
        )
        assert result.returncode == 0, result.stderr
        assert list(tmp_path.rglob("*.sarif")), result.stderr
        assert list(tmp_path.rglob("*.html")), result.stderr


class TestExitCodes:
    """3D_E-1660: the nightly job tells findings from a broken audit by the
    exit code, and CI reads the same code whatever the output format."""

    def _run(self, tmp_path: Path, *flags: str, config: str = "") -> subprocess.CompletedProcess:
        (tmp_path / "src").mkdir(exist_ok=True)
        (tmp_path / "src" / "a.cpp").write_text("int danger;\n")
        cfg = tmp_path / "audit_config.yaml"
        cfg.write_text(config or (
            "project: {source_dirs: [src/]}\n"
            "tiers: [2]\n"
            "patterns: {x: [{name: x, pattern: danger, severity: high, description: Danger}]}\n"
            "report: {output_path: out/R.md}\n"))
        env = {k: v for k, v in os.environ.items() if k != "GITHUB_STEP_SUMMARY"}
        return subprocess.run(
            [sys.executable, str(SCRIPT_DIR / "audit.py"), "-c", str(cfg), *flags],
            capture_output=True, text=True, timeout=30, env=env)

    @pytest.mark.parametrize("flags", [[], ["--json"], ["--html"], ["--sarif"],
                                       ["--json", "--html", "--sarif"]])
    def test_high_findings_fail_ci_with_any_output(self, tmp_path, flags):
        done = self._run(tmp_path, "--ci", *flags)
        assert done.returncode == 1, done.stderr
        if "--json" in flags:
            assert json.loads(done.stdout)["findings"][0]["severity"] == "high"
            assert "::error" in done.stderr
        else:
            assert "::error" in done.stdout
        written = {p.suffix for p in (tmp_path / "out").iterdir()}
        assert {f".{flag[2:]}" for flag in flags} - {".json"} <= written
        assert ".md" in written

    def test_json_alone_writes_no_report_and_passes(self, tmp_path):
        done = self._run(tmp_path, "--json")
        assert done.returncode == 0
        assert list((tmp_path / "out").glob("*.md")) == []

    @pytest.mark.parametrize("config", [
        "tiers: 2\n", "a: [\n",
        # An excluded folder that is a number: it crashes outside the tiers' own guard.
        "project: {source_dirs: [src/], exclude_dirs: [5]}\ntiers: [2]\n"])
    def test_a_broken_config_is_not_a_severity_code(self, tmp_path, config):
        assert self._run(tmp_path, "--ci", config=config).returncode == 3

    def test_a_missing_config_or_wrong_option_is_not_a_severity_code(self, tmp_path):
        assert self._run(tmp_path, "-c", str(tmp_path / "none.yaml")).returncode == 3
        wrong = self._run(tmp_path, "--no-such-option")
        assert wrong.returncode == 3 and "--no-such-option" in wrong.stderr

    def test_a_crash_while_importing_is_not_a_severity_code(self, tmp_path, monkeypatch):
        (tmp_path / "packages").mkdir()
        (tmp_path / "packages" / "yaml.py").write_text("raise ImportError('no yaml here')")
        monkeypatch.setenv("PYTHONPATH", str(tmp_path / "packages"))
        done = self._run(tmp_path)
        assert done.returncode == 3 and "no yaml here" in done.stderr
