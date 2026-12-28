#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""Checks on the CI workflow files that no compiler or runner would catch (3D_E-1263).

* Release builds do not compile the test suite or the test-only seam (C-324).
* The step that holds the update signing key installs only hashed packages (C-672).
* The gitleaks download is checked against a pinned sha256 before it is unpacked (C-673).

Run: python3 -I scripts/test_workflow_hardening.py
"""
import pathlib
import re
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
RELEASE = (ROOT / ".github" / "workflows" / "release.yml").read_text(encoding="utf-8")
SECRET_SCAN = (ROOT / ".github" / "workflows" / "secret-scan.yml").read_text(encoding="utf-8")
SIGN_REQS = ROOT / "tools" / "sign_release_requirements.txt"


def step_run_block(text: str, step_name: str) -> list:
    """Return the run: block of every step called step_name (one string each)."""
    blocks = []
    for m in re.finditer(r"^( *)- name: " + re.escape(step_name) + r"\s*$", text, re.M):
        start = m.end()
        nxt = re.search(r"^ *- name: ", text[start:], re.M)
        body = text[start:start + nxt.start()] if nxt else text[start:]
        blocks.append(body)
    return blocks


class ReleaseWorkflow(unittest.TestCase):
    def test_release_configure_steps_turn_tests_off(self):
        blocks = step_run_block(RELEASE, "Configure (Release)")
        self.assertEqual(len(blocks), 2, "expected a Linux and a Windows Configure step")
        for b in blocks:
            self.assertIn("-DVESTIGE_BUILD_TESTS=OFF", b)

    def test_every_pip_install_requires_hashes(self):
        installs = [line for line in RELEASE.splitlines() if "pip install" in line]
        self.assertEqual(len(installs), 2, "expected the Linux and the Windows signing installs")
        for line in installs:
            self.assertIn("--require-hashes", line)
            self.assertNotIn("cryptography==", line)

    def test_signing_requirements_are_all_hashed(self):
        text = SIGN_REQS.read_text(encoding="utf-8")
        names = re.findall(r"^([A-Za-z0-9_.-]+)==", text, re.M)
        self.assertEqual(sorted(names), ["cffi", "cryptography", "pycparser"])
        for chunk in re.split(r"\n\s*\n", text):
            if "==" in chunk:
                self.assertRegex(chunk, r"--hash=sha256:[0-9a-f]{64}")


class SecretScanWorkflow(unittest.TestCase):
    def test_gitleaks_download_is_checked_before_unpacking(self):
        self.assertRegex(SECRET_SCAN, r'GITLEAKS_SHA256: "[0-9a-f]{64}"')
        check = SECRET_SCAN.find("sha256sum -c")
        unpack = SECRET_SCAN.find("tar -xzf")
        self.assertGreater(check, 0, "no sha256sum -c in secret-scan.yml")
        self.assertLess(check, unpack, "checksum must come before tar")


if __name__ == "__main__":
    unittest.main()
