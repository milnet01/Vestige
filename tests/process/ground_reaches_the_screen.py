#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""Whole-program test: painted scatter and hill shadows reach the engine's picture.

vestige_tests writes a scene with hills and painted rocks; the real vestige
binary then takes the same two pictures three times: as it is, with the scatter off
and with the terrain's shadow off. Each must change a picture, or the engine
does not hand that part to its renderer (3D_E-1554, 3D_E-1630).

Usage: ground_reaches_the_screen.py VESTIGE_BINARY TESTS_BINARY ASSET_DIR WORK_DIR
Needs a display (ctest runs under xvfb-run in CI).
"""

import os
import shutil
import struct
import subprocess
import sys
import zlib

WRITER = "GroundSceneTest.HillsPondAndScatterSurviveSavingAndLoading_1554"
# Three meters above the painted ground, and high above bare hills.
SPOTS = "rocks 0 13.5 5 -90 -15\nhills 60 35 70 -90 -30\n"
# The share of one of the pictures each feature must change.
LEAST_CHANGE = {"scatter": 0.02, "terrain-shadow": 0.01}


def read_png(path):
    """The rows of an 8-bit RGB or RGBA picture, as (bytes per pixel, rows)."""
    with open(path, "rb") as f:
        data = f.read()
    at, packed = 8, b""
    width = height = channels = 0
    while at < len(data):
        size, kind = struct.unpack(">I4s", data[at:at + 8])
        body = data[at + 8:at + 8 + size]
        if kind == b"IHDR":
            width, height, depth, colour = struct.unpack(">IIBB", body[:10])
            assert depth == 8 and colour in (2, 6), f"{path}: not 8-bit RGB"
            channels = 3 if colour == 2 else 4
        elif kind == b"IDAT":
            packed += body
        at += 12 + size
    raw = zlib.decompress(packed)
    stride = width * channels
    rows, above = [], bytearray(stride)
    for y in range(height):
        start = y * (stride + 1)
        method = raw[start]
        row = bytearray(raw[start + 1:start + 1 + stride])
        for i in range(stride):
            left = row[i - channels] if i >= channels else 0
            up = above[i]
            corner = above[i - channels] if i >= channels else 0
            if method == 1:
                add = left
            elif method == 2:
                add = up
            elif method == 3:
                add = (left + up) // 2
            elif method == 4:
                guess = left + up - corner
                add = min((left, up, corner), key=lambda v: abs(guess - v))
            else:
                break
            row[i] = (row[i] + add) & 255
        rows.append(row)
        above = row
    return channels, rows


def changed_share(first, second):
    """The share of pixels whose green differs by more than a tenth of full."""
    channels, a = first
    b = second[1]
    changed = total = 0
    for row_a, row_b in zip(a, b):
        for i in range(1, len(row_a), channels):
            total += 1
            changed += abs(row_a[i] - row_b[i]) > 25
    return changed / total


def main() -> int:
    if len(sys.argv) != 5:
        print(__doc__)
        return 2
    binary, tests, assets, work = sys.argv[1:]

    shutil.rmtree(work, ignore_errors=True)
    config = os.path.join(work, "config")
    os.makedirs(config)
    scene = os.path.join(work, "dense.scene")
    stills = os.path.join(work, "one.stills")
    with open(stills, "w", encoding="utf-8") as f:
        f.write(SPOTS)

    env = dict(os.environ)
    env["VESTIGE_CONFIG_DIR"] = config
    env["XDG_CONFIG_HOME"] = config
    env["VESTIGE_GROUND_SCENE"] = scene
    # LeakSanitizer would set an exit code of its own over the GL driver's
    # process-lifetime allocations (see tests/lsan_guard.h).
    env["ASAN_OPTIONS"] = ":".join(filter(None, [env.get("ASAN_OPTIONS"), "detect_leaks=0"]))

    def run(command, cwd):
        done = subprocess.run(command, cwd=cwd, env=env, capture_output=True, text=True,
                              timeout=600, check=False)
        if done.returncode != 0:
            print(f"FAIL: exit {done.returncode} from {command}. Console ends:")
            print((done.stdout + done.stderr)[-4000:])
        return done.returncode == 0

    if not run([tests, "--gtest_filter=" + WRITER], work):
        return 1
    if not os.path.exists(scene):
        print("SKIP: no OpenGL context, so no scene was written")
        return 77

    pictures = {}
    for off in ("", *LEAST_CHANGE):
        folder = os.path.join(work, off or "everything")
        os.makedirs(folder)
        command = [binary, "--assets", assets, "--play", "--scene", scene, "--stills", stills,
                   "--window-size=640x360"]
        if off:
            command.append("--isolate-feature=" + off)
        if not run(command, folder):
            return 1
        found = sorted(os.path.join(at, name) for at, _, names in os.walk(folder)
                       for name in names if name.endswith(".png"))
        if len(found) != 2:
            print(f"FAIL: expected two pictures in {folder}, found {found}")
            return 1
        pictures[off] = [read_png(path) for path in found]

    failed = False
    for off, least in LEAST_CHANGE.items():
        share = max(changed_share(*pair) for pair in zip(pictures[""], pictures[off]))
        print(f"{off}: changes {share:.1%} of a picture, at least {least:.0%} expected")
        failed = failed or share < least
    print("FAIL: part of the ground is missing" if failed else "PASS")
    return int(failed)


if __name__ == "__main__":
    sys.exit(main())
