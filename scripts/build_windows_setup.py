#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""Make the Windows setup .exe from a staged release (3D_E-S0803).

  build_windows_setup.py setup --iscc ISCC.exe --helper vestige-setup-helper.exe
                               --version 0.1.81 --stage <staged folder> --out <folder>
      writes <out>/vestige-<version>-windows-x86_64-setup.exe

  build_windows_setup.py tests --iscc ISCC.exe --helper vestige-setup-helper.exe
                               --stand-in update_swap_stand_in.exe --out <new folder>
      writes what scripts/test_windows_installers.ps1 needs: two small versions, each
      as a staged folder and as an installer, and the second also as one that fails and
      as one that leaves a file out.
      vestige.exe is the stand-in, with the DLLs that lie beside it.

On Linux the compiler runs under Wine; set WINEPREFIX to the one it was put in
(scripts/get_inno_setup.sh).
"""
import argparse
import os
import pathlib
import shutil
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
SCRIPT = ROOT / "packaging" / "windows" / "vestige.iss"
# INV-3: a file name outside the computer's own code page.
HEBREW = "\N{HEBREW LETTER DALET}\N{HEBREW LETTER GIMEL}\N{HEBREW LETTER FINAL MEM}"


def windows_path(path: pathlib.Path) -> str:
    """The path as the compiler reads it: Wine shows the whole disk as Z:."""
    path = path.resolve()
    return str(path) if os.name == "nt" else "Z:" + str(path).replace("/", "\\")


def compile_setup(options: argparse.Namespace, version: str, stage: pathlib.Path,
                  name: str, *defines: str) -> pathlib.Path:
    """Run the compiler; returns the installer."""
    command = [] if os.name == "nt" else ["wine"]
    command += [
        str(options.iscc), "--quiet-progress", f"-dAppVersion={version}",
        f"-dStageDir={windows_path(stage)}", f"-dHelperExe={windows_path(options.helper)}",
        *defines, f"--output-dir={windows_path(options.out)}", f"--output-filename={name}",
        windows_path(SCRIPT)]
    result = subprocess.run(command, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, check=False)
    errors = result.stderr.decode("utf-8", "replace").strip()
    made = options.out / f"{name}.exe"
    if result.returncode != 0 or not made.is_file():
        raise SystemExit(f"build_windows_setup: the compiler failed ({result.returncode})\n{errors}")
    if errors:
        print(errors, file=sys.stderr)
    print(f"{made}: {made.stat().st_size} bytes")
    return made


def make_test_stage(folder: pathlib.Path, stand_in: pathlib.Path, version: str) -> None:
    """A tiny release. The second version changes, adds and drops a file."""
    first = version == "0.0.1"
    files = {
        "LICENSE": "the licence",
        "assets/prefabs/shipped.json": f"prefab {version}",
        "assets/textures/shipped.png": f"texture {version}",
        "assets/textures/same.png": "the same in both",
        f"assets/models/{HEBREW} 1.glb": f"model {version}",
        ("assets/only-old.txt" if first else "assets/only-new.txt"): version,
    }
    for name, text in files.items():
        path = folder / name
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(text, encoding="utf-8")
    shutil.copy2(stand_in, folder / "vestige.exe")
    for library in stand_in.parent.glob("*140*.dll"):
        shutil.copy2(library, folder / library.name)
    subprocess.run([sys.executable, "-I", str(ROOT / "scripts" / "write_release_manifest.py"),
                    str(folder)], check=True, stdout=subprocess.DEVNULL)


def main() -> int:
    parser = argparse.ArgumentParser(description=(__doc__ or "").splitlines()[0])
    parser.add_argument("what", choices=["setup", "tests"])
    for name in ["--iscc", "--helper", "--out"]:
        parser.add_argument(name, required=True, type=pathlib.Path)
    for name in ["--stage", "--stand-in"]:
        parser.add_argument(name, type=pathlib.Path)
    parser.add_argument("--version")
    options = parser.parse_args()
    if options.what == "setup":
        if not options.version or not options.stage:
            parser.error("setup needs --version and --stage")
        if not (options.stage / "release-manifest.txt").is_file():
            parser.error("the staged folder has no release-manifest.txt")
        options.out.mkdir(parents=True, exist_ok=True)
        compile_setup(options, options.version, options.stage,
                      f"vestige-{options.version}-windows-x86_64-setup")
        return 0

    if not options.stand_in:
        parser.error("tests needs --stand-in")
    options.out.mkdir(parents=True)
    for version in ["0.0.1", "0.0.2"]:
        stage = options.out / f"stage-{version}"
        make_test_stage(stage, options.stand_in, version)
        compile_setup(options, version, stage, f"setup-{version}")
    compile_setup(options, "0.0.2", options.out / "stage-0.0.2", "setup-0.0.2-fails",
                  "-dFailAfterCopy")
    compile_setup(options, "0.0.2", options.out / "stage-0.0.2", "setup-0.0.2-incomplete",
                  "-dLeaveOut=same.png")
    return 0


if __name__ == "__main__":
    sys.exit(main())
