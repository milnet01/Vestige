#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""Whole-program test: a --stills run that saves no picture exits with code 1.

Runs the real vestige binary in a folder where a file stands at the place of
the pictures' folder. Scripts read the exit code, so a run that saved nothing
must not look like a good one.

Usage: stills_without_a_picture_fail.py VESTIGE_BINARY ASSET_DIR WORK_DIR
Needs a display (ctest runs under xvfb-run in CI).
"""

import os
import shutil
import subprocess
import sys

NO_PICTURE = "no picture was saved"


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
    with open(os.path.join(work, "Testing"), "w", encoding="utf-8") as f:
        f.write("a file, so no folder can be made here\n")

    env = dict(os.environ)
    env["VESTIGE_CONFIG_DIR"] = config
    env["XDG_CONFIG_HOME"] = config
    # LeakSanitizer would set an exit code of its own over the GL driver's
    # process-lifetime allocations (see tests/lsan_guard.h).
    env["ASAN_OPTIONS"] = ":".join(filter(None, [env.get("ASAN_OPTIONS"), "detect_leaks=0"]))
    run = subprocess.run(
        [binary, "--assets", assets, "--material-demo", "--stills", stills],
        cwd=work, env=env, capture_output=True, text=True, timeout=300, check=False)

    console = run.stdout + run.stderr
    print(f"exit code {run.returncode}")
    if run.returncode != 1 or NO_PICTURE not in console:
        print(f"FAIL: expected exit code 1 and {NO_PICTURE!r} on the console. Console ends:")
        print(console[-4000:])
        return 1
    print("PASS: a run without a picture ends with exit code 1 and says so")
    return 0


if __name__ == "__main__":
    sys.exit(main())
