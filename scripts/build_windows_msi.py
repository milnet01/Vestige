#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""Make the Windows .msi from a staged release (3D_E-S0803).

  build_windows_msi.py msi --wix <folder> --actions vestige-setup-actions.dll
                           --version 0.1.81 --stage <staged folder> --out <folder>
      writes <out>/vestige-<version>-windows-x86_64.msi

  build_windows_msi.py tests --wix <folder> --actions vestige-setup-actions.dll --out <folder>
      adds to what "build_windows_setup.py tests" wrote there the same two versions as
      .msi, the first one twice, and the second also as one that fails.

--wix is the folder that scripts/build_wix.py made. On Linux WiX runs under Wine; set
WINEPREFIX.
"""
import argparse
import os
import pathlib
import subprocess
import sys
import tempfile

from build_windows_setup import windows_path
from build_wix import dotnet_command
from write_msi_files import MANIFEST, file_list, rtf, wizard_pages

ROOT = pathlib.Path(__file__).resolve().parents[1]
WINDOWS = ROOT / "packaging" / "windows"
MARKER = "Vestige's Windows Installer package put the folder app here.\r\n"


def run_wix(wix: pathlib.Path, *arguments: str) -> None:
    result = subprocess.run([*dotnet_command(wix), windows_path(wix / "wix" / "wix.dll"), *arguments],
                            check=False)
    if result.returncode != 0:
        raise SystemExit(f"build_windows_msi: WiX failed ({result.returncode})")


def compile_msi(options: argparse.Namespace, version: str, stage: pathlib.Path, name: str,
                *defines: str) -> pathlib.Path:
    """Write what is made anew for each package, and run the compiler; returns the .msi."""
    source = options.wix / "source"
    pictures = source / "src/ext/UI/wixlib/Bitmaps"
    made = options.out / name
    with tempfile.TemporaryDirectory(dir=options.out) as folder:
        work = pathlib.Path(folder)
        file_list(stage).write(work / "files.wxs", encoding="utf-8", xml_declaration=True)
        for page, tree in wizard_pages(source, WINDOWS / "msi_texts.wxl").items():
            tree.write(work / f"{page}.wxs", encoding="utf-8", xml_declaration=True)
        (work / "licence.rtf").write_text(rtf((ROOT / "LICENSE").read_text(encoding="utf-8")),
                                          encoding="ascii")
        (work / "installed-by-msi.txt").write_bytes(MARKER.encode("ascii"))
        values = {
            # Windows Installer compares three numbers and knows no "-rc.1".
            "AppVersion": version.split("-")[0],
            "StageDir": windows_path(stage),
            "ActionsDll": windows_path(options.actions),
            "IconFile": windows_path(WINDOWS / "vestige.ico"),
            "MarkerFile": windows_path(work / "installed-by-msi.txt"),
            # The names that WiX's pages use.
            "licenseRtf": windows_path(work / "licence.rtf"),
            "exclamationIco": windows_path(pictures / "exclamic.ico"),
            "infoIco": windows_path(pictures / "info.ico"),
            "newIco": windows_path(pictures / "New.ico"),
            "upIco": windows_path(pictures / "Up.ico"),
        }
        given = [f"{key}={value}" for key, value in values.items()] + list(defines)
        run_wix(options.wix, "build", "-nologo", "-arch", "x64", "-pdbtype", "none",
                "-culture", "en-us", "-loc", windows_path(WINDOWS / "msi_texts.wxl"),
                "-loc", windows_path(source / "src/ext/UI/wixlib/WixUI_en-us.wxl"),
                *[part for one in given for part in ("-d", one)],
                "-intermediateFolder", windows_path(work / "obj"), "-o", windows_path(made),
                windows_path(WINDOWS / "vestige.wxs"),
                *[windows_path(p) for p in sorted(work.glob("*.wxs"))])
    if not made.is_file():
        raise SystemExit(f"build_windows_msi: WiX made no {made}")
    print(f"{made}: {made.stat().st_size} bytes")
    return made


def rules_left_out(stage: pathlib.Path) -> list[str]:
    """Those of Microsoft's rules for a package ("ICE") that say nothing true about ours."""
    # ICE61 asks that a package replaces only older versions; ours also replaces its own.
    # ICE91 warns, once for each file, that the package installs for one user; it is meant to.
    left_out = ["ICE61", "ICE91"]
    if not all(path.name.isascii() for path in stage.rglob("*")):
        # ICE30, two parts that hold one file, fails itself on such a name: "ICE Internal
        # Error 23". file_list() names each file once.
        left_out.append("ICE30")
    return left_out


def validate(options: argparse.Namespace, made: pathlib.Path, stage: pathlib.Path) -> None:
    left_out = [part for rule in rules_left_out(stage) for part in ("-sice", rule)]
    run_wix(options.wix, "msi", "validate", "-nologo", *left_out, windows_path(made))
    print(f"{made}: passed Microsoft's rules")


def main() -> int:
    parser = argparse.ArgumentParser(description=(__doc__ or "").splitlines()[0])
    parser.add_argument("what", choices=["msi", "tests"])
    for name in ["--wix", "--actions", "--out"]:
        parser.add_argument(name, required=True, type=pathlib.Path)
    parser.add_argument("--stage", type=pathlib.Path)
    parser.add_argument("--version")
    options = parser.parse_args()
    options.wix = options.wix.resolve()
    if options.what == "msi":
        if not options.version or not options.stage:
            parser.error("msi needs --version and --stage")
        if not (options.stage / MANIFEST).is_file():
            parser.error("the staged folder has no release-manifest.txt")
        options.out.mkdir(parents=True, exist_ok=True)
        made = compile_msi(options, options.version, options.stage,
                           f"vestige-{options.version}-windows-x86_64.msi")
    else:
        first, second = options.out / "stage-0.0.1", options.out / "stage-0.0.2"
        if not (first / MANIFEST).is_file() or not (second / MANIFEST).is_file():
            parser.error('first run "build_windows_setup.py tests" with this --out')
        compile_msi(options, "0.0.1", first, "msi-0.0.1.msi")
        # Another package of the same version, as when a release is built again.
        compile_msi(options, "0.0.1", first, "msi-0.0.1-again.msi")
        compile_msi(options, "0.0.2", second, "msi-0.0.2-fails.msi", "FailAfterCopy=1")
        made = compile_msi(options, "0.0.2", second, "msi-0.0.2.msi")
        options.stage = second
    if os.name == "nt":  # Microsoft's rules run in Windows Installer itself
        validate(options, made, options.stage)
    return 0


if __name__ == "__main__":
    sys.exit(main())
