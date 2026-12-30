#!/usr/bin/env bash
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
#
# wintest_installers.sh — run scripts/test_windows_installers.ps1 on the real `wintest`
# box, as an ordinary user (3D_E-S0803). Wine is not Windows, so nothing on Linux can.
#
# It runs in the logged-on user's session through a scheduled task, as
# scripts/wintest.sh does: a plain ssh session has administrator rights there, so it
# could not show that the installer needs none. Someone must be logged on.
#
# Make the installers first (scripts/build_windows_setup.py; on Linux under Wine).
#
# Usage:
#   scripts/wintest_installers.sh --tests DIR          # what "build_windows_setup.py tests" wrote
#   scripts/wintest_installers.sh --real SETUP.EXE --stage DIR
#                                    # a release: install, open the editor, uninstall
#
# Every ssh command below fills in local variables on purpose: the box runs cmd.exe.
# shellcheck disable=SC2029
set -euo pipefail

REPO_ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
HOST="${VESTIGE_WINTEST_HOST:-wintest}"
REMOTE_NAME="vestige-installer-test"  # in the user's home folder
TASK_NAME="VestigeInstallerTest"
TIMEOUT_S=1500
TESTS="" REAL="" STAGE=""

die() { printf 'wintest_installers: %s\n' "$*" >&2; exit 1; }
while [[ $# -gt 0 ]]; do
    case "$1" in
        --tests) TESTS="$2"; shift 2 ;;
        --real)  REAL="$2"; shift 2 ;;
        --stage) STAGE="$2"; shift 2 ;;
        -h|--help) sed -n '5,21p' "${BASH_SOURCE[0]}"; exit 0 ;;
        *) echo "unknown argument: $1" >&2; exit 2 ;;
    esac
done
[[ -n "$TESTS$REAL" ]] || die "give --tests or --real"
[[ -z "$TESTS" || -f "$TESTS/setup-0.0.2-incomplete.exe" ]] || die "no test installers in $TESTS"
[[ -z "$REAL" || ( -f "$REAL" && -f "$STAGE/release-manifest.txt" ) ]] \
    || die "--real needs the installer and, with --stage, its staged folder"

remote() { ssh -o BatchMode=yes -o ConnectTimeout=10 "$HOST" "$@"; }
remote ver >/dev/null 2>&1 || die "cannot reach '$HOST' over ssh. Is the box switched on?"
if grep -qi '^vestige' <<< "$(remote tasklist)"; then
    die "Vestige or its tests run there now; try again later"
fi
home="$(remote 'echo %USERPROFILE%' | tr -d '\r')"
user="$(remote 'echo %USERNAME%' | tr -d '\r')"
folder="$home\\$REMOTE_NAME"

cleanup() {
    remote "schtasks /delete /tn $TASK_NAME /f" >/dev/null 2>&1 || true
    remote "rmdir /s /q \"$folder\"" >/dev/null 2>&1 || true
}
trap cleanup EXIT
remote "(if exist \"$folder\" rmdir /s /q \"$folder\") & mkdir \"$folder\""
arguments="-Ordinary"
scp -q "$REPO_ROOT/scripts/test_windows_installers.ps1" "$HOST:$REMOTE_NAME/"
if [[ -n "$TESTS" ]]; then
    scp -q -r "$TESTS" "$HOST:$REMOTE_NAME/tests"
    arguments+=" -Tests \"$folder\\tests\""
fi
if [[ -n "$REAL" ]]; then
    scp -q "$REAL" "$HOST:$REMOTE_NAME/real-setup.exe"
    scp -q -r "$STAGE" "$HOST:$REMOTE_NAME/stage"
    arguments+=" -Real \"$folder\\real-setup.exe\" -Stage \"$folder\\stage\" -OpenEditor"
fi
runner="$(mktemp)"
printf '%s\r\n' '@echo off' \
    "powershell -NoProfile -NonInteractive -ExecutionPolicy Bypass -File \"$folder\\test_windows_installers.ps1\" $arguments > \"$folder\\results.txt\" 2>&1" \
    "> \"$folder\\done.txt\" echo EXIT=%ERRORLEVEL%" > "$runner"
scp -q "$runner" "$HOST:$REMOTE_NAME/run.cmd"
rm -f "$runner"

# /it: in that user's session, without administrator rights. The start time is never
# reached: the next line starts it.
remote "schtasks /create /tn $TASK_NAME /tr \"\\\"$folder\\run.cmd\\\"\" /sc once /st 00:00 /it /ru \"$user\" /f" >/dev/null 2>&1 \
    || die "could not create the scheduled task"
remote "schtasks /run /tn $TASK_NAME" >/dev/null 2>&1 || die "could not start the scheduled task"
result=""
for ((waited = 0; waited < TIMEOUT_S; waited += 10)); do
    sleep 10
    result="$(remote "type \"$folder\\done.txt\" 2>nul" 2>/dev/null | tr -d '\r ' || true)"
    [[ -n "$result" ]] && break
done
remote "type \"$folder\\results.txt\"" | tr -d '\r' || true
[[ -n "$result" ]] || die "not finished after ${TIMEOUT_S} s"
[[ "$result" == "EXIT=0" ]] || die "the test ended with ${result#EXIT=}"
