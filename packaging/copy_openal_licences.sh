#!/usr/bin/env bash
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
#
# Copies the licences of OpenAL Soft into a package that ships its library:
# the LGPL, and those of the code it is built from. Stops when one is missing,
# so that no package goes out without them.
#
# Usage: copy_openal_licences.sh <OpenAL Soft source folder> <folder to fill>
set -euo pipefail

source_dir="$1"
target="$2"
mkdir -p "$target"

copy_licence()
{
    if [ ! -s "$1" ]; then
        echo "copy_openal_licences.sh: no licence at $1" >&2
        exit 1
    fi
    cp "$1" "$target/$2"
}

copy_licence "$source_dir/COPYING" LGPL.txt
copy_licence "$source_dir/BSD-3Clause" BSD-3-Clause.txt
copy_licence "$source_dir/LICENSE-pffft" PFFFT.txt
for library in fmt gsl; do
    # The folder may carry a version: fmt-11.2.0.
    licences=("$source_dir/$library"*/LICENSE)
    copy_licence "${licences[0]}" "$library.txt"
done
