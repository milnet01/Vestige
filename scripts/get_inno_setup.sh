#!/usr/bin/env bash
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
#
# get_inno_setup.sh — put Inno Setup, which makes the Windows setup .exe, into a
# folder of its own (3D_E-S0803). Nothing else on the computer is changed.
# Works on Windows (Git Bash, as in the workflows) and on Linux with Wine and
# xvfb-run; there set WINEPREFIX first, and give a folder inside it.
#
# Usage: scripts/get_inno_setup.sh <new folder>
# The compiler is then <new folder>/ISCC.exe.
set -euo pipefail

# The latest release on 2026-12-29. A version bump needs its new hash here, and its
# Files/Languages/Unofficial/Greek.isl copied to packaging/windows/.
VERSION=7.1.1
SHA256=8a5a6711c3766a6e5fb74f280ba0e3551e719ce94538d901fdbd1f8f9920b3f0

[[ $# -eq 1 && ! -e "$1" ]] || { echo "usage: get_inno_setup.sh <new folder>" >&2; exit 2; }
download="$(mktemp -d)"
trap 'rm -rf "$download"' EXIT
installer="$download/innosetup-$VERSION-x64.exe"
curl -fsSL --retry 3 -o "$installer" \
    "https://github.com/jrsoftware/issrc/releases/download/is-${VERSION//./_}/innosetup-$VERSION-x64.exe"
echo "$SHA256  $installer" | sha256sum -c -
mkdir -p "$1"

# /PORTABLE: only the folder, no entry in the list of apps and no file types.
options=(/VERYSILENT /SUPPRESSMSGBOXES /NORESTART /CURRENTUSER /PORTABLE=1)
if [[ "$(uname -s)" == Linux ]]; then
    xvfb-run -a wine "$installer" "${options[@]}" "/DIR=$(winepath -w "$1" 2>/dev/null)"
    wineserver -w
else
    # Without this, Git Bash takes the options for paths and rewrites them.
    MSYS2_ARG_CONV_EXCL='*' "$installer" "${options[@]}" "/DIR=$(cygpath -w "$1")"
fi
[[ -f "$1/ISCC.exe" ]] || { echo "get_inno_setup: no ISCC.exe in $1" >&2; exit 1; }
echo "Inno Setup $VERSION is in $1"
