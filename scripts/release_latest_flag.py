#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""Say whether the release for a tag may be marked Latest (3D_E-1099).

Latest feeds the download page, the AppImage update channel and the engine's
update check, so only the highest version may hold it. Rebuilding an older tag
must not take it.

Usage: release_latest_flag.py TAG  (published release tags on stdin, one a line)
Prints --latest or --latest=false, for `gh release edit`.
"""
import re
import sys

# Two parts or three: v1.0 is v1.0.0. The release workflow runs on any v* tag.
_TAG = re.compile(r"^v(\d+)\.(\d+)(?:\.(\d+))?(?:-([0-9A-Za-z.-]+))?$")


def version_key(tag: str):
    """Sort key in Semantic Versioning order, or None if tag is no version."""
    m = _TAG.match(tag)
    if not m:
        return None
    core = tuple(int(n or 0) for n in m.group(1, 2, 3))
    suffix = m.group(4)
    if suffix is None:
        return core, (1,)  # a release sorts after its own pre-releases
    parts = tuple((0, int(p), "") if p.isdigit() else (1, 0, p) for p in suffix.split("."))
    return core, (0, parts)


def is_candidate(tag: str) -> bool:
    """An -rc tag is a rehearsal and never holds Latest."""
    return "-rc" in tag


def latest_flag(tag: str, published: list) -> str:
    key = version_key(tag)
    if key is None:
        raise ValueError(f"not a version tag: {tag!r}")
    if is_candidate(tag):
        return "--latest=false"
    others = (version_key(t) for t in published if not is_candidate(t))
    if any(o is not None and o > key for o in others):
        return "--latest=false"
    return "--latest"


def main(argv: list) -> int:
    if len(argv) != 1:
        print("usage: release_latest_flag.py TAG < published-tags", file=sys.stderr)
        return 2
    print(latest_flag(argv[0], sys.stdin.read().split()))
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv[1:]))
