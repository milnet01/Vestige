#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""List every file of a staged Windows release with its SHA-256.

Writes release-manifest.txt into the folder, one "<sha256>  <path>" line per
file, paths with forward slashes, in UTF-8. After an update the new version
reads the old one's list to tell the user's own files from shipped ones
(engine/update/update_carry.h, 3D_E-0729 spec section 4.6).

Usage: python3 scripts/write_release_manifest.py <staged folder>
"""
import hashlib
import pathlib
import sys

MANIFEST_NAME = "release-manifest.txt"


def manifest_text(folder: pathlib.Path) -> str:
    """Return the list for every file under folder, the list itself left out."""
    lines = []
    for path in folder.rglob("*"):
        name = path.relative_to(folder).as_posix()
        if path.is_symlink():
            raise ValueError(f"a release holds no links: {name}")
        if not path.is_file() or name == MANIFEST_NAME:
            continue
        if "\n" in name or "\r" in name:
            raise ValueError(f"a file name holds a line break: {name!r}")
        digest = hashlib.sha256(path.read_bytes()).hexdigest()
        lines.append((name, f"{digest}  {name}\n"))
    if not lines:
        raise ValueError(f"no files in {folder}")
    return "".join(line for _, line in sorted(lines))


def main() -> int:
    if len(sys.argv) != 2 or not pathlib.Path(sys.argv[1]).is_dir():
        print("usage: write_release_manifest.py <staged folder>", file=sys.stderr)
        return 2
    folder = pathlib.Path(sys.argv[1])
    try:
        text = manifest_text(folder)
    except ValueError as error:
        print(f"write_release_manifest: {error}", file=sys.stderr)
        return 1
    (folder / MANIFEST_NAME).write_bytes(text.encode("utf-8"))
    print(f"{MANIFEST_NAME}: {text.count(chr(10))} files")
    return 0


if __name__ == "__main__":
    sys.exit(main())
