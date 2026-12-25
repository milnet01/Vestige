#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""scripts/write_release_manifest.py: what it lists, and that the release runs it.

fixtures/release_manifest/expected.txt is the list for the small release below.
tests/test_update_carry.cpp builds the same release and reads the same list, so
the script and the C++ reader cannot drift apart.

Run: python3 -I tests/test_release_manifest.py
"""
import pathlib
import subprocess
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "scripts" / "write_release_manifest.py"
EXPECTED = ROOT / "tests" / "fixtures" / "release_manifest" / "expected.txt"
RELEASE = {
    "vestige.exe": b"program",
    "assets/shaders/scene.vert": b"void main() {}\n",
    "assets/models/דגם.glb": b"model",
    "assets/empty.txt": b"",
}


class ReleaseManifest(unittest.TestCase):
    def run_script(self, folder):
        return subprocess.run([sys.executable, str(SCRIPT), str(folder)],
                              capture_output=True, text=True, check=False)

    def test_lists_every_file_and_a_second_run_changes_nothing(self):
        with tempfile.TemporaryDirectory() as temp:
            folder = pathlib.Path(temp)
            for name, data in RELEASE.items():
                (folder / name).parent.mkdir(parents=True, exist_ok=True)
                (folder / name).write_bytes(data)
            for _ in range(2):
                result = self.run_script(folder)
                self.assertEqual(result.returncode, 0, result.stderr)
                written = (folder / "release-manifest.txt").read_bytes()
                self.assertEqual(written.decode("utf-8"), EXPECTED.read_text(encoding="utf-8"))
                self.assertNotIn(b"\r", written)

    def test_an_empty_folder_is_an_error(self):
        with tempfile.TemporaryDirectory() as temp:
            self.assertEqual(self.run_script(temp).returncode, 1)

    def test_the_windows_release_lists_its_files_just_before_zipping(self):
        text = (ROOT / ".github" / "workflows" / "release.yml").read_text(encoding="utf-8")
        zipping = text.index('powershell -NoProfile -Command "Compress-Archive')
        listing = text.index('python scripts/write_release_manifest.py "$STAGE"')
        self.assertLess(listing, zipping)
        self.assertNotIn('"$STAGE/', text[listing:zipping], "a file is staged after the list")


if __name__ == "__main__":
    unittest.main()
