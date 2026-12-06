#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""make_ambient_loop.sh treats its arguments, and ffmpeg's output, as data (3D_E-1296).

A stub ffmpeg stands in for the real one; no audio is processed.
Run: python3 -I tools/audio/tests/test_make_ambient_loop.py
"""
import os
import pathlib
import subprocess
import tempfile
import unittest

SCRIPT = pathlib.Path(__file__).resolve().parents[1] / "make_ambient_loop.sh"


class MakeAmbientLoop(unittest.TestCase):
    def run_script(self, length, loudness_token):
        with tempfile.TemporaryDirectory() as d:
            root = pathlib.Path(d)
            stub = root / "bin" / "ffmpeg"
            stub.parent.mkdir()
            marker = root / "ran"
            env = dict(os.environ, PATH=f"{stub.parent}:{os.environ['PATH']}")
            length = length.replace("MARKER", str(marker))
            loudness_token = loudness_token.replace("MARKER", str(marker))
            stub.write_text("#!/bin/sh\necho '    I:         " + loudness_token + " LUFS' >&2\n")
            stub.chmod(0o755)
            subprocess.run(["bash", str(SCRIPT), "in.wav", str(root / "o.ogg"), "0", length],
                           env=env, capture_output=True, text=True)
            return marker.exists()

    def test_length_argument_is_not_run_as_awk_code(self):
        self.assertFalse(self.run_script('0+system("touch${IFS}MARKER")', "-23.0"))

    def test_measured_loudness_is_not_run_as_awk_code(self):
        self.assertFalse(self.run_script("10", 'system("touch${IFS}MARKER")'))


if __name__ == "__main__":
    unittest.main()
