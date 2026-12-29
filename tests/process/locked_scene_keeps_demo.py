#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""Whole-program test: a --scene path the engine may not read keeps the demo scene.

Runs the real vestige binary with --scene pointing into a folder it may not
read and the small --material-demo scene. The engine must log that the path
cannot be read and start with the demo scene, not stop at start-up
(3D_E-1002). Once it has started, the test ends it. A run nobody watches does
stop: missing_scene_fails_unattended.py.

Usage: locked_scene_keeps_demo.py VESTIGE_BINARY ASSET_DIR WORK_DIR
Needs a display (ctest runs under xvfb-run in CI). Exit 77 means skipped.
"""

import os
import shutil
import stat
import subprocess
import sys
import threading

CANNOT_READ = "--scene path cannot be read"
STARTED = "Engine initialized successfully"
FATAL = "Engine initialization failed"


def main() -> int:
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    binary, assets, work = sys.argv[1:]

    if os.geteuid() == 0:
        print("SKIP: root can read a locked folder, so the error cannot be caused")
        return 77

    locked = os.path.join(work, "locked")
    if os.path.isdir(locked):
        os.chmod(locked, stat.S_IRWXU)
    shutil.rmtree(work, ignore_errors=True)
    config = os.path.join(work, "config")
    os.makedirs(locked)
    os.makedirs(config)
    scene = os.path.join(locked, "x.scene")
    os.chmod(locked, 0)

    env = dict(os.environ)
    env["VESTIGE_CONFIG_DIR"] = config
    env["XDG_CONFIG_HOME"] = config
    lines = []
    with subprocess.Popen(
            [binary, "--assets", assets, "--material-demo", "--scene", scene],
            cwd=work, env=env, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
            text=True) as run:
        too_long = threading.Timer(300, run.kill)
        too_long.start()
        try:
            for line in run.stdout:
                lines.append(line)
                if STARTED in line or FATAL in line:
                    break
        finally:
            too_long.cancel()
            run.kill()
            os.chmod(locked, stat.S_IRWXU)
    console = "".join(lines)

    if STARTED not in console:
        print("FAIL: start-up ended instead of keeping"
              " the demo scene. Console ends:")
        print(console[-4000:])
        return 1
    if CANNOT_READ not in console:
        print(f"FAIL: the console does not say {CANNOT_READ!r}. Console ends:")
        print(console[-4000:])
        return 1
    said = next(line for line in console.splitlines() if CANNOT_READ in line)
    print("console: " + said)
    if scene not in said:
        print("FAIL: the error does not name the --scene path")
        return 1
    print("PASS: the locked --scene path was reported and the demo scene ran")
    return 0


if __name__ == "__main__":
    sys.exit(main())
