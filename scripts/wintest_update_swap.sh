#!/usr/bin/env bash
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
#
# wintest_update_swap.sh — run the Windows update helper on the real `wintest`
# box, on small fake installs whose vestige.exe is a harmless stand-in. The
# helper is PowerShell, so nothing on Linux can run it.
#
# It runs two helpers, each with the clean-up this source tree gives a new
# version: the one in this tree, and the one in a released version, because an
# installed copy updates with the helper it shipped with.
#
# Build the stand-in first (./scripts/local-ci.sh --windows builds it too):
#   cmake --build build-msvc --target update_swap_stand_in
#
# Usage:
#   scripts/wintest_update_swap.sh                      # about eleven minutes
#   scripts/wintest_update_swap.sh --released v0.1.76   # which release's helper
#   scripts/wintest_update_swap.sh --bin DIR            # where the stand-in is
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
HOST="${VESTIGE_WINTEST_HOST:-wintest}"
RELEASED="v0.1.76"
BIN_DIR="$REPO_ROOT/build-msvc/bin"
REMOTE_DIR="vestige-update-swap"  # in the ssh user's home folder

while [[ $# -gt 0 ]]; do
    case "$1" in
        --released) RELEASED="$2"; shift 2 ;;
        --bin)      BIN_DIR="$2"; shift 2 ;;
        -h|--help)  sed -n '5,21p' "${BASH_SOURCE[0]}"; exit 0 ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done

die() { printf 'wintest_update_swap: %s\n' "$*" >&2; exit 1; }

# The helper's text is the raw string between R"PS( and )PS" in the source.
helper_text() { sed -n '/R"PS($/,/^)PS"/p' | sed '1d;$d'; }

[[ -f "$BIN_DIR/update_swap_stand_in.exe" ]] || die "no update_swap_stand_in.exe in $BIN_DIR; build it first"

stage="$(mktemp -d -p "$BIN_DIR")"
trap 'rm -rf "$stage"' EXIT
helper_text < "$REPO_ROOT/engine/update/update_installer.cpp" > "$stage/swap-new.ps1"
git -C "$REPO_ROOT" show "$RELEASED:engine/update/update_installer.cpp" | helper_text > "$stage/swap-released.ps1"
for script in swap-new.ps1 swap-released.ps1; do
    grep -q '^param(' "$stage/$script" || die "could not read the helper for $script"
done
cp "$REPO_ROOT/scripts/wintest_update_swap.ps1" "$stage/run.ps1"
cp "$BIN_DIR/update_swap_stand_in.exe" "$stage/stand-in.exe"
# The stand-in needs the C++ runtime beside it; the box may not have it.
cp "$BIN_DIR"/msvcp140*.dll "$BIN_DIR"/vcruntime140*.dll "$stage/"

ssh -o BatchMode=yes -o ConnectTimeout=10 "$HOST" ver >/dev/null 2>&1 \
    || die "cannot reach '$HOST' over ssh. Is the box switched on?"
# shellcheck disable=SC2029  # expanded here on purpose: the box runs cmd.exe
ssh -o BatchMode=yes "$HOST" "if exist $REMOTE_DIR rmdir /s /q $REMOTE_DIR & mkdir $REMOTE_DIR"
scp -q -o BatchMode=yes "$stage"/* "$HOST:$REMOTE_DIR/"
result=0
# shellcheck disable=SC2029
ssh -o BatchMode=yes "$HOST" "powershell -NoProfile -NonInteractive -ExecutionPolicy Bypass -File $REMOTE_DIR\\run.ps1" || result=$?
# shellcheck disable=SC2029
ssh -o BatchMode=yes "$HOST" "rmdir /s /q $REMOTE_DIR" || true
exit "$result"
