#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""What tools/localization_audit.py, tools/shader_lint.py and the version-drift
hook must not let through (3D_E-1296).

Run: python3 -I tests/test_tool_lints.py
"""
import json
import os
import pathlib
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
TOOLS = ROOT / "tools"


class Folder(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory()
        self.addCleanup(tmp.cleanup)
        self.dir = pathlib.Path(tmp.name)

    def lint(self, script, *args):
        return subprocess.run([sys.executable, "-I", str(TOOLS / script), "--root", str(self.dir), *args],
                              capture_output=True, text=True)


class LocalizationAudit(Folder):
    def audit(self, source: bytes):
        (self.dir / "a.cpp").write_bytes(source)
        ref = self.dir / "en.json"
        ref.write_text(json.dumps({"ui.a": "A"}), encoding="utf-8")
        return self.lint("localization_audit.py", "--reference", str(ref), "--secondary", str(ref))

    def test_a_source_that_cannot_be_decoded_fails(self):
        r = self.audit(b'// \xff\n')
        self.assertEqual(r.returncode, 1, r.stdout)
        self.assertIn("unreadable", r.stdout)

    def test_a_literal_beside_a_tr_call_is_flagged(self):
        r = self.audit(b'row.add(tr("ui.a"), makeLabel("Hello"));\n')
        self.assertEqual(r.returncode, 1, r.stdout)

    def test_a_literal_inside_a_tr_call_is_not(self):
        r = self.audit(b'label.setText(tr("ui.a"));\nsetText(tr(pick(")", x)));\n')
        self.assertEqual(r.returncode, 0, r.stdout)


class ShaderLint(Folder):
    def test_a_shader_with_no_version_line_fails(self):
        (self.dir / "a.frag.glsl").write_text("void main() {}\n", encoding="utf-8")
        r = self.lint("shader_lint.py")
        self.assertEqual(r.returncode, 1, r.stdout)
        self.assertIn("no #version line", r.stdout)

    def test_a_shader_that_cannot_be_decoded_fails(self):
        (self.dir / "a.frag.glsl").write_bytes(b"#version 450 core\n// \xff\n")
        r = self.lint("shader_lint.py")
        self.assertEqual(r.returncode, 1, r.stdout)
        self.assertIn("cannot be read", r.stdout)

    def test_a_missing_validator_is_reported(self):
        (self.dir / "a.frag.glsl").write_text("#version 450 core\n", encoding="utf-8")
        r = self.lint("shader_lint.py", "--glslang", str(self.dir / "nothing"))
        self.assertEqual(r.returncode, 2, r.stdout + r.stderr)
        self.assertIn("not found", r.stderr)


@unittest.skipUnless(os.name == "posix" and all(map(shutil.which, ("bash", "git", "jq", "gawk"))),
                     "the hook needs bash, git, jq and gawk")
class VersionHook(Folder):
    def hook(self, cmake_version):
        (self.dir / "tools").mkdir()
        shutil.copy(TOOLS / "hook-on-version-edit.sh", self.dir / "tools")
        (self.dir / "CMakeLists.txt").write_text(f"project(X\n    VERSION {cmake_version}\n)\n")
        (self.dir / "CHANGELOG.md").write_text("## [Unreleased]\n\n## [0.1.5] - 2026-01-01\n")
        subprocess.run(["git", "init", "-q", str(self.dir)], check=True)
        edited = json.dumps({"tool_input": {"file_path": str(self.dir / "CMakeLists.txt")}})
        return subprocess.run(["bash", str(self.dir / "tools" / "hook-on-version-edit.sh")], input=edited,
                              capture_output=True, text=True, check=True).stdout

    def test_drift_from_the_last_release_is_reported_past_unreleased(self):
        self.assertIn("version drift", self.hook("0.1.6"))

    def test_a_version_matching_the_last_release_is_quiet(self):
        self.assertEqual(self.hook("0.1.5"), "")


if __name__ == "__main__":
    unittest.main()
