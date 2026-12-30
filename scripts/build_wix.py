#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT
"""Build WiX, which makes the Windows .msi, from its own source (3D_E-S0803, spec §4.8).

  build_wix.py <new folder>

WiX's makers ask a fee for the programs they built. Nobody here has accepted that
agreement, so nothing they built may be used: this fetches only their source and
Microsoft's .NET SDK, takes the question for the agreement out of our copy
(packaging/windows/wix/no-fee-agreement.patch, as WiX's licence MS-RL allows), and
compiles it. It stops when anything ready-made could have come in.

The folder then has
  wix/      wix.dll and the files it needs; scripts/build_windows_msi.py runs it
  dotnet/   the .NET SDK, which runs wix.dll
  source/   WiX's source, changed; its wizard pages go into the .msi

Works on Windows with Visual Studio and CMake, and on Linux with Wine, xvfb-run and
Microsoft's compiler from msvc-wine (MSVC_WINE_BIN, default ~/tools/msvc-wine/msvc/bin/x64).
Nothing is installed.
"""
import hashlib
import http.client
import os
import pathlib
import shutil
import subprocess
import sys
import tarfile
import time
import urllib.request
import zipfile

from build_windows_setup import windows_path

ROOT = pathlib.Path(__file__).resolve().parents[1]
OURS = ROOT / "packaging" / "windows" / "wix"

# Both are the latest releases on 2026-12-30. A new WiX needs its wizard pages looked at
# (write_msi_files.py stops when they are not as it knows them) and the patch made again.
WIX_URL = "https://github.com/wixtoolset/wix/archive/refs/tags/v7.0.1.tar.gz"
WIX_SHA256 = "81665322a516cd72cd796aa84cae119abd0c425d147e3f5b120ac91cb785e16b"
DOTNET_URL = ("https://builds.dotnet.microsoft.com/dotnet/Sdk/11.0.101/"
              "dotnet-sdk-11.0.101-win-x64.zip")
DOTNET_SHA256 = "de706aea182b1552e652f6e8827ccf0b8d6ee3e6ab52f924df6b2aebc34286e2"

# Programs and packages. WiX's source has a few, one of them WiX 3's own wix.dll.
READY_MADE = {".dll", ".exe", ".lib", ".msi", ".msm", ".nupkg", ".wixlib", ".wixext"}


def fail(why: str) -> SystemExit:
    return SystemExit(f"build_wix: {why}")


def fetch(url: str, sha256: str, to: pathlib.Path) -> None:
    """Download it. A fault of the network is tried again; other bytes than those asked for
    stop the build at once, as they would come again."""
    for wait in (5, 20, 60, None):
        print(f"fetching {url}", flush=True)
        try:
            # The time limit is for each wait on the network, not for the whole download.
            with (urllib.request.urlopen(url, timeout=60) as answer,  # noqa: S310 (both https URLs are above)
                  open(to, "wb") as out):
                shutil.copyfileobj(answer, out)
            break
        except (OSError, http.client.HTTPException) as error:
            if wait is None:
                raise fail(f"{url} could not be fetched: {error}") from error
            print(f"  {error}; again in {wait} seconds", flush=True)
            time.sleep(wait)
    with open(to, "rb") as data:
        found = hashlib.file_digest(data, "sha256").hexdigest()
    if found != sha256:
        raise fail(f"{url} has sha256 {found}, not {sha256}")


def unpack_source(archive: pathlib.Path, source: pathlib.Path) -> None:
    """The source without its top folder, and without any program in it."""
    with tarfile.open(archive) as tar:
        tar.extractall(source.parent / "unpacked", filter="data")
    top = list((source.parent / "unpacked").iterdir())
    if len(top) != 1:
        raise fail("WiX's source does not have one folder at its top")
    top[0].rename(source)
    (source.parent / "unpacked").rmdir()
    for path in list(source.rglob("*")):
        if path.suffix.lower() in READY_MADE and path.is_file():
            path.unlink()


def take_out_the_agreement(source: pathlib.Path) -> None:
    # Without a repository above it, git takes the folder as it is.
    env = dict(os.environ, GIT_CEILING_DIRECTORIES=str(source.parent))
    # WiX's source has the line ends of its archive. The patch may have got others from a
    # checkout on Windows, and git would then not find the lines it is to change.
    patch = (OURS / "no-fee-agreement.patch").read_bytes().replace(b"\r\n", b"\n")
    subprocess.run(["git", "-c", "core.autocrlf=false", "apply", "-p1", "-"],
                   input=patch, cwd=source, env=env, check=True)
    (source / "src/wix/WixToolset.Core/CommandLine/EulaCommand.cs").unlink()


def dotnet_command(folder: pathlib.Path) -> list[str]:
    """How to start the .NET SDK in <folder>/dotnet."""
    program = folder / "dotnet" / "dotnet.exe"
    return [str(program)] if os.name == "nt" else ["xvfb-run", "-a", "wine", windows_path(program)]


def build_program(folder: pathlib.Path, source: pathlib.Path) -> None:
    """wix.dll, by a project file that names no NuGet package and no place to get one."""
    project = folder / "project"
    project.mkdir()
    for name in ("wix.csproj", "nuget.config", "SomeVerInfo.cs"):
        shutil.copy2(OURS / name, project / name)
    packages = folder / "packages"
    env = dict(os.environ, NUGET_PACKAGES=windows_path(packages),
               DOTNET_CLI_HOME=windows_path(project), DOTNET_CLI_TELEMETRY_OPTOUT="1",
               DOTNET_NOLOGO="1", DOTNET_GENERATE_ASPNET_CERTIFICATE="false")
    subprocess.run([*dotnet_command(folder), "build", windows_path(project / "wix.csproj"),
                    "-c", "Release", "-o", windows_path(folder / "wix"), "-nologo", "-v:q", "-clp:ErrorsOnly",
                    f"-p:WixSource={windows_path(source)}", "-p:UseSharedCompilation=false",
                    "-nodeReuse:false"], env=env, check=True)
    if packages.is_dir() and any(packages.iterdir()):
        raise fail("the build used a NuGet package: "
                   + ", ".join(p.name for p in packages.iterdir()))
    made = {p.name for p in (folder / "wix").iterdir() if p.suffix.lower() in READY_MADE}
    if made != {"wix.dll"}:
        raise fail(f"the build made or copied more than wix.dll: {sorted(made)}")


def build_native(folder: pathlib.Path, source: pathlib.Path) -> None:
    """wixnative.exe, which packs the cabinets."""
    build = folder / "native"
    env = dict(os.environ)
    configure = ["cmake", "-S", str(OURS), "-B", str(build), f"-DWIX_SOURCE={source.as_posix()}"]
    if os.name == "nt":
        configure += ["-A", "x64"]
    else:
        compiler = pathlib.Path(env.get("MSVC_WINE_BIN")
                                or pathlib.Path.home() / "tools/msvc-wine/msvc/bin/x64")
        env.update(PATH=f"{compiler}:{env['PATH']}", CC="cl", CXX="cl")
        # As scripts/local-ci.sh builds the engine with this compiler.
        configure += ["-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release", "-DCMAKE_SYSTEM_NAME=Windows",
                      "-DCMAKE_POLICY_DEFAULT_CMP0141=NEW",
                      "-DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded"]
    subprocess.run(configure, env=env, check=True)
    subprocess.run(["cmake", "--build", str(build), "--config", "Release", "--parallel", "4"],
                   env=env, check=True)
    made = [p for p in build.rglob("wixnative.exe")]
    if len(made) != 1:
        raise fail(f"{len(made)} files wixnative.exe were built, not 1")
    shutil.copy2(made[0], folder / "wix" / "wixnative.exe")


def check_it_asks_for_nothing(folder: pathlib.Path) -> None:
    """The finished program knows no agreement: neither the question nor a way to accept."""
    program = (folder / "wix" / "wix.dll").read_bytes().lower()
    for word in ("osmf", "eula", "maintenance fee"):
        if word.encode("utf-8") in program or word.encode("utf-16-le") in program:
            raise fail(f"wix.dll still has the word {word!r}")


def main() -> int:
    if len(sys.argv) != 2 or os.path.lexists(sys.argv[1]):
        print(__doc__, file=sys.stderr)
        return 2
    folder = pathlib.Path(sys.argv[1]).resolve()
    folder.mkdir(parents=True)
    downloads = folder / "downloads"
    downloads.mkdir()
    source = folder / "source"
    fetch(WIX_URL, WIX_SHA256, downloads / "wix.tar.gz")
    fetch(DOTNET_URL, DOTNET_SHA256, downloads / "dotnet.zip")
    unpack_source(downloads / "wix.tar.gz", source)
    with zipfile.ZipFile(downloads / "dotnet.zip") as archive:
        archive.extractall(folder / "dotnet")  # noqa: S202 (its hash was checked)
    take_out_the_agreement(source)
    build_program(folder, source)
    build_native(folder, source)
    # Microsoft's rules for a package, for "wix msi validate".
    (folder / "wix" / "cubes").mkdir()
    shutil.copy2(source / "src/wix/WixToolset.Core.Native/cubes/darice.cub",
                 folder / "wix" / "cubes")
    check_it_asks_for_nothing(folder)
    for leftover in (downloads, folder / "native", folder / "project"):
        shutil.rmtree(leftover)
    print(f"WiX is in {folder}. Built here from source: wix.dll, wixnative.exe. "
          "No NuGet package and no ready-made WiX program was used.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
