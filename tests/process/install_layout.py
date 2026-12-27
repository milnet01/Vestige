#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""Whole-program test: `cmake --install` gives a copy that can find its assets and libraries.

Installs the built tree (without the asset folder, which is 2.5 GB) into a
scratch prefix and checks:
  - the launcher, the editor's desktop entry, icon and scene MIME type land;
  - `ldd <prefix>/bin/vestige` finds every library (OpenAL Soft is a shared
    library built here, so it must ship in <prefix>/lib);
  - no third-party headers, static libraries, CMake package files or
    pkg-config files come along;
  - the install rules put the assets in <prefix>/share/vestige/assets, the
    place engine/utils/asset_locator.cpp looks for `<prefix>/bin/../share/vestige/assets`.
    That one is read from app/cmake_install.cmake rather than run.

(3D_E-1049, 3D_E-1050.)

Usage: install_layout.py CMAKE BUILD_DIR WORK_DIR
"""

import os
import re
import shutil
import subprocess
import sys


def main() -> int:
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    cmake, build, work = sys.argv[1:]
    prefix = os.path.join(work, "prefix")
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(prefix)

    failures = []

    # The assets rule: src bin/assets -> share/vestige, in component vestige_assets.
    with open(os.path.join(build, "app", "cmake_install.cmake"), encoding="utf-8") as f:
        rules = f.read()
    # CMake 3.21 writes the comparison as "x${CMAKE_INSTALL_COMPONENT}x" STREQUAL "xvestige_assetsx".
    if not re.search(r'CMAKE_INSTALL_COMPONENT(?:\}x")? STREQUAL "x?vestige_assetsx?"[^\n]*\n\s*'
                     r'file\(INSTALL DESTINATION "[^"]*/share/vestige" TYPE DIRECTORY '
                     r'FILES "[^"]*/bin/assets"\)', rules):
        failures.append("no install rule puts the build tree's bin/assets in share/vestige "
                        "(component vestige_assets)")

    run = subprocess.run([cmake, "--install", build, "--prefix", prefix,
                          "--component", "Unspecified"],
                         capture_output=True, text=True, check=False)
    if run.returncode != 0:
        print("FAIL: cmake --install exited %d\n%s%s"
              % (run.returncode, run.stdout[-2000:], run.stderr[-2000:]))
        return 1

    def need(rel: str) -> None:
        if not os.path.exists(os.path.join(prefix, rel)):
            failures.append("missing from the install: " + rel)

    need("bin/vestige")
    need("bin/vestige-editor")
    need("share/applications/vestige-editor.desktop")
    need("share/icons/hicolor/512x512/apps/vestige.png")
    need("share/mime/packages/vestige-scene.xml")

    binary = os.path.join(prefix, "bin", "vestige")
    if os.path.exists(binary):
        ldd = subprocess.run(["ldd", binary], capture_output=True, text=True, check=False)
        for line in ldd.stdout.splitlines():
            if "not found" in line:
                failures.append("the installed binary cannot load: " + line.strip())
            # OpenAL Soft is built here, so the install must carry and use its own
            # copy, not whatever the machine running the test happens to have.
            if line.strip().startswith("libopenal.so") and "=>" in line:
                where = line.split("=>")[1].split("(")[0].strip()
                if not os.path.realpath(where).startswith(os.path.realpath(prefix) + os.sep):
                    failures.append("the installed binary loads OpenAL from outside the install: "
                                    + line.strip())

    # Only OpenAL Soft's shared library may sit in lib/.
    for top, dirs, files in os.walk(prefix):
        rel = os.path.relpath(top, prefix)
        for d in dirs:
            if d == "include" or d == "cmake" or d == "pkgconfig":
                failures.append("third-party files were installed: " + os.path.join(rel, d) + "/")
        for name in files:
            path = os.path.join(rel, name)
            if name.endswith(".a"):
                failures.append("a static library was installed: " + path)
            elif rel in ("lib", "lib64") and not name.startswith("libopenal.so"):
                failures.append("unexpected library in the install: " + path)

    shutil.rmtree(work, ignore_errors=True)
    if failures:
        print("FAIL:\n  " + "\n  ".join(failures))
        return 1
    print("PASS: the install loads its libraries and ships nothing third-party")
    return 0


if __name__ == "__main__":
    sys.exit(main())
