#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""Checks on the CI workflow files that no compiler or runner would catch (3D_E-1263).

* Release builds do not compile the test suite or the test-only seam (C-324).
* The step that holds the update signing key installs only hashed packages (C-672).
* The gitleaks download is checked against a pinned sha256 before it is unpacked (C-673).
* Every package that ships OpenAL Soft also ships its LGPL text (3D_E-1794).
* Inno Setup is checked against a pinned sha256 before it runs, and the setup .exe, as the .msi, is
  made from the zip's files, tried out, signed and attached (3D_E-S0803).

Run: python3 -I scripts/test_workflow_hardening.py
"""
import pathlib
import re
import subprocess
import tempfile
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


class PackagedLicences(unittest.TestCase):
    SCRIPT = ROOT / "packaging" / "copy_openal_licences.sh"
    LICENCES = ["COPYING", "BSD-3Clause", "LICENSE-pffft", "fmt-1.0/LICENSE", "gsl/LICENSE"]

    def test_every_package_gets_the_licences_before_it_is_packed(self):
        packing = [("Stage release tree", 'tar --sort=name'), ("Build AppImage", '"$APPDIR" "$OUT"'),
                   ("Stage release tree", "Compress-Archive -Path")]
        for step, pack in packing:
            with self.subTest(pack=pack):
                blocks = [b for b in step_run_block(RELEASE, step) if pack in b]
                self.assertEqual(len(blocks), 1)
                copy = blocks[0].find("packaging/copy_openal_licences.sh build/_deps/openal-soft-src")
                self.assertGreater(copy, -1, "ships OpenAL Soft without its licence")
                self.assertLess(copy, blocks[0].find(pack))
                self.assertIn("set -euo pipefail", blocks[0])

    def test_the_copy_stops_when_a_licence_is_missing(self):
        for missing in [None] + self.LICENCES:
            with self.subTest(missing=missing), tempfile.TemporaryDirectory() as tmp:
                source, target = pathlib.Path(tmp, "openal"), pathlib.Path(tmp, "out")
                for name in self.LICENCES:
                    if name != missing:
                        path = source / name
                        path.parent.mkdir(parents=True, exist_ok=True)
                        path.write_text("licence " + name, encoding="utf-8")
                run = subprocess.run(["bash", str(self.SCRIPT), str(source), str(target)],
                                     capture_output=True, check=False)
                if missing is None:
                    self.assertEqual(run.returncode, 0, run.stderr)
                    self.assertEqual((target / "LGPL.txt").read_text(encoding="utf-8"), "licence COPYING")
                    self.assertEqual(len(list(target.iterdir())), len(self.LICENCES))
                else:
                    self.assertNotEqual(run.returncode, 0)


class WindowsSetup(unittest.TestCase):
    def test_inno_setup_is_checked_before_it_runs(self):
        text = (ROOT / "scripts" / "get_inno_setup.sh").read_text(encoding="utf-8")
        self.assertRegex(text, r"(?m)^SHA256=[0-9a-f]{64}$")
        check = text.find("sha256sum -c")
        self.assertGreater(check, text.find("curl "))
        self.assertLess(check, text.find('"$installer" "${options[@]}"'))

    def test_the_setup_exe_goes_through_every_step_in_order(self):
        steps = ["Stage release tree", "Build the setup .exe", "Install and uninstall it",
                 "Sign release assets", "Attach to GitHub Release"]
        windows = RELEASE[RELEASE.index("\n  windows-release:"):RELEASE.index("\n  publish:")]
        places = [windows.find(f"- name: {step}\n") for step in steps]
        self.assertNotIn(-1, places)
        self.assertEqual(places, sorted(places))
        for step in steps[3:]:
            with self.subTest(step=step):
                self.assertIn("vestige-*-windows-x86_64-setup.exe", step_run_block(windows, step)[0])
        self.assertIn("vestige-*-windows-x86_64-setup.exe.sig", windows)

    def test_no_file_of_the_installers_gets_among_vestiges_own(self):
        cmake = (ROOT / "app" / "CMakeLists.txt").read_text(encoding="utf-8")
        places = re.findall(r"LIBRARY_OUTPUT_DIRECTORY (\S+)", cmake)
        self.assertEqual(places, ["${INSTALLER_DIR}"])
        self.assertIn("set(INSTALLER_DIR ${CMAKE_BINARY_DIR}/installer)", cmake)
        block = next(b for b in step_run_block(RELEASE, "Stage release tree") if "Compress-Archive" in b)
        copy = block[block.index('find "$EXE_DIR"'):]
        copy = copy[:copy.index("\n          fi\n") + len("\n          fi\n")]
        for name, passes in [("OpenAL32.dll", True), ("vestige-setup-actions.dll", False)]:
            with self.subTest(name=name), tempfile.TemporaryDirectory() as tmp:
                for folder in ["bin", "stage"]:
                    pathlib.Path(tmp, folder).mkdir()
                pathlib.Path(tmp, "bin", name).touch()
                run = subprocess.run(["bash", "-euo", "pipefail", "-c", copy], capture_output=True, check=False,
                                     env={"PATH": "/usr/bin:/bin", "EXE_DIR": f"{tmp}/bin", "STAGE": f"{tmp}/stage"})
                self.assertEqual(run.returncode == 0, passes, run.stderr)

    def test_the_msi_goes_through_every_step_in_order(self):
        steps = ["Stage release tree", "Build WiX from its source", "Build the .msi",
                 "Install and uninstall the .msi", "Sign release assets", "Upload as workflow artifact",
                 "Attach to GitHub Release"]
        windows = RELEASE[RELEASE.index("\n  windows-release:"):RELEASE.index("\n  publish:")]
        places = [windows.find(f"- name: {step}\n") for step in steps]
        self.assertNotIn(-1, places)
        self.assertEqual(places, sorted(places))
        for step, start, end in zip(steps, places, [*places[1:], len(windows)], strict=True):
            if step in steps[4:]:
                with self.subTest(step=step):
                    self.assertIn("vestige-*-windows-x86_64.msi", windows[start:end])
        self.assertEqual(windows.count("vestige-*-windows-x86_64.msi.sig\n"), 2)


class SecretScanWorkflow(unittest.TestCase):
    def test_gitleaks_download_is_checked_before_unpacking(self):
        self.assertRegex(SECRET_SCAN, r'GITLEAKS_SHA256: "[0-9a-f]{64}"')
        check = SECRET_SCAN.find("sha256sum -c")
        unpack = SECRET_SCAN.find("tar -xzf")
        self.assertGreater(check, 0, "no sha256sum -c in secret-scan.yml")
        self.assertLess(check, unpack, "checksum must come before tar")


if __name__ == "__main__":
    unittest.main()
