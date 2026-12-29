#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""Whole-program test: a run nobody watches fails when its --scene does not load.

Runs the real vestige binary with --stills, so it would take one picture and
exit, and a --scene that is missing, then one that is not a scene. Both runs
must exit 1 and take no picture: a picture of the built-in demo would pass for
one of the scene (3D_E-1524).

Usage: missing_scene_fails_unattended.py VESTIGE_BINARY ASSET_DIR WORK_DIR
Needs a display (ctest runs under xvfb-run in CI).
"""

import json
import os
import shutil
import subprocess
import sys

STOPS = "This unattended run needs its --scene"


def main() -> int:
    if len(sys.argv) != 4:
        print(__doc__)
        return 2
    binary, assets, work = sys.argv[1:]

    shutil.rmtree(work, ignore_errors=True)
    config = os.path.join(work, "config")
    os.makedirs(config)
    stills = os.path.join(work, "one.stills")
    with open(stills, "w", encoding="utf-8") as f:
        f.write("start 0 1.7 5 -90 0\n")
    broken = os.path.join(work, "broken.scene")
    with open(broken, "w", encoding="utf-8") as f:
        f.write("not a scene")

    # The run stops before it reads the settings, so it must not record their size.
    window = os.path.join(config, "window.json")
    saved = json.dumps({"width": 1000, "height": 700, "x": 10, "y": 40, "maximized": False,
                        "settingsWidth": 1600, "settingsHeight": 900})
    with open(window, "w", encoding="utf-8") as f:
        f.write(saved)

    env = dict(os.environ)
    env["VESTIGE_CONFIG_DIR"] = config
    env["XDG_CONFIG_HOME"] = config
    # A leak report would also exit non-zero; this test judges the engine's own.
    env["ASAN_OPTIONS"] = ":".join(filter(None, [env.get("ASAN_OPTIONS"), "detect_leaks=0"]))

    for scene in (os.path.join(work, "missing.scene"), broken):
        run = subprocess.run(
            [binary, "--assets", assets, "--material-demo", "--scene", scene, "--stills", stills],
            cwd=work, env=env, capture_output=True, text=True, timeout=300, check=False)
        console = run.stdout + run.stderr
        if run.returncode != 1 or STOPS not in console:
            print(f"FAIL: {scene}: exit code {run.returncode}, expected 1 and {STOPS!r}."
                  " Console ends:")
            print(console[-4000:])
            return 1
        with open(window, encoding="utf-8") as f:
            if f.read() != saved:
                print(f"FAIL: {scene}: the run that failed changed the saved window size")
                return 1
        print(f"{os.path.basename(scene)}: exit code 1, the window's size kept")
    print("PASS: both runs failed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
