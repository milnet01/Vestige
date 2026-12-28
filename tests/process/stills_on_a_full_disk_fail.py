#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""Whole-program test: a --stills run that cannot save its picture exits with 1.

Runs the real vestige binary with a limit on the size of any file, so the
picture stops part-way as on a full disk. Scripts read the exit code, so a run
with a missing picture must not look like a good one.

Usage: stills_on_a_full_disk_fail.py VESTIGE_BINARY ASSET_DIR WORK_DIR
Needs a display (ctest runs under xvfb-run in CI).
"""

import os
import resource
import shutil
import subprocess
import sys

MISSING_PICTURE = "Not every picture was saved"
# Far below a 1280x720 picture of the demo scene.
LARGEST_FILE = 64 * 1024


def limit_file_size() -> None:
    resource.setrlimit(resource.RLIMIT_FSIZE, (LARGEST_FILE, LARGEST_FILE))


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

    env = dict(os.environ)
    env["VESTIGE_CONFIG_DIR"] = config
    env["XDG_CONFIG_HOME"] = config
    # LeakSanitizer would set an exit code of its own over the GL driver's
    # process-lifetime allocations (see tests/lsan_guard.h).
    env["ASAN_OPTIONS"] = ":".join(filter(None, [env.get("ASAN_OPTIONS"), "detect_leaks=0"]))
    run = subprocess.run(
        [binary, "--assets", assets, "--material-demo", "--stills", stills],
        cwd=work, env=env, capture_output=True, text=True, timeout=300, check=False,
        # Python ignores SIGXFSZ; the engine keeps that, so a write past the
        # limit fails instead of ending the process.
        restore_signals=False, preexec_fn=limit_file_size)

    console = run.stdout + run.stderr
    print(f"exit code {run.returncode}")
    if run.returncode != 1 or MISSING_PICTURE not in console:
        print(f"FAIL: expected exit code 1 and {MISSING_PICTURE!r} on the console. Console ends:")
        print(console[-4000:])
        return 1
    pictures = [name for _, _, names in os.walk(os.path.join(work, "Testing"))
                for name in names if name.endswith(".png")]
    if pictures:
        print(f"FAIL: cut-off pictures were left behind: {pictures}")
        return 1
    print("PASS: a run without its picture ends with exit code 1 and says so")
    return 0


if __name__ == "__main__":
    sys.exit(main())
