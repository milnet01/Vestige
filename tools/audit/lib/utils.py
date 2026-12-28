# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""Shared utilities: subprocess execution, file enumeration, token estimation.

Subprocess policy:
- ``run_cmd(cmd: list[str], ...)`` is the default — ``shell=False``, no
  shell metachar interpretation, no string concatenation → no shell
  injection surface.
- ``run_shell_cmd(cmd: str, ...)`` is an explicit opt-in for commands
  the *user* authors in their config (``build_cmd``, ``test_cmd``) which
  may legitimately need `cd`, `&&`, or redirection. All user-facing
  shell commands should flow through this function so the shell=True
  surface is grep-able and auditable. The Flask web UI validates
  user-reachable fields (``base_ref``, paths) at the HTTP boundary
  (see web/app.py `_is_safe_path`, `_GIT_REF_RE`) so the attacker can
  no longer steer config values into shell metachar territory.
"""

from __future__ import annotations

import glob
import logging
import os
import shlex
import signal
import subprocess
import tempfile
import time
from datetime import datetime, timedelta, timezone
from pathlib import Path

log = logging.getLogger("audit")

# Cap subprocess captured output. cppcheck on
# large codebases can emit 100+ MB of XML into stderr. Each stream goes to
# a temporary file and only its start and its end are read back, up to
# 64 MB, so the cap bounds memory as well as the returned text. Both ends
# are kept (3D_E-0864): build and test runs put their summary last (ctest's
# "tests passed" line), so a cut that kept only the start would lose the
# one line tier 1 reads.
MAX_CAPTURED_OUTPUT_BYTES = 64 * 1024 * 1024


def _read_capped(stream, stream_name: str, cmd_desc: str) -> str:
    """The text of a finished command's output file: all of it, or the
    first and last halves of the cap when it is longer. Reads no more than
    the cap, whatever the file's size."""
    size = stream.seek(0, 2)
    stream.seek(0)
    if size <= MAX_CAPTURED_OUTPUT_BYTES:
        return stream.read().decode("utf-8", errors="replace")
    log.warning(
        "%s output from %s exceeded %d bytes — the middle was cut "
        "(findings there may be missed)",
        stream_name, cmd_desc, MAX_CAPTURED_OUTPUT_BYTES,
    )
    half = MAX_CAPTURED_OUTPUT_BYTES // 2
    head = stream.read(half).decode("utf-8", errors="replace")
    stream.seek(size - half)
    tail = stream.read(half).decode("utf-8", errors="replace")
    return f"{head}\n[... {size - 2 * half} bytes cut ...]\n{tail}"


def _run_captured(cmd, shell: bool, cwd, timeout: int, cmd_desc) -> tuple[int, str, str]:
    """Run ``cmd`` with stdout and stderr sent to temporary files, and
    return (returncode, stdout, stderr) with each stream capped."""
    with tempfile.TemporaryFile() as out, tempfile.TemporaryFile() as err:
        # Its own process group, so a timeout stops the compilers and test
        # programs the command started, not only the command itself.
        # shell is True only for run_shell_cmd: the build and test commands
        # the project's own audit config writes as shell lines.
        with subprocess.Popen(cmd, cwd=cwd, shell=shell, stdout=out, stderr=err,  # nosec B602
                              start_new_session=True) as process:
            try:
                returncode = process.wait(timeout=timeout)
            except BaseException:
                _kill_tree(process)
                raise
        return (
            returncode,
            _read_capped(out, "stdout", cmd_desc),
            _read_capped(err, "stderr", cmd_desc),
        )


def _kill_tree(process: subprocess.Popen) -> None:
    """Kill ``process`` and everything in its process group."""
    if hasattr(os, "killpg"):
        try:
            os.killpg(process.pid, signal.SIGKILL)
        except (ProcessLookupError, PermissionError):
            pass
    process.kill()


def run_cmd(
    cmd: list[str],
    cwd: str | Path | None = None,
    timeout: int = 300,
) -> tuple[int, str, str]:
    """Run a command without a shell and return (returncode, stdout, stderr).

    ``cmd`` MUST be a list of strings. Passing a single string will raise
    ``TypeError`` — that's deliberate; use ``run_shell_cmd`` if you
    really need a shell.
    """
    if not isinstance(cmd, list):
        raise TypeError(
            f"run_cmd requires a list[str] (got {type(cmd).__name__}); "
            f"use run_shell_cmd for shell-interpreted commands"
        )
    log.debug("Running (no shell): %s", cmd)
    start = time.monotonic()
    try:
        desc = " ".join(cmd[:3]) if cmd else "<empty>"
        captured = _run_captured(cmd, False, cwd, timeout, desc)
        elapsed = time.monotonic() - start
        log.debug("  -> %d in %.1fs", captured[0], elapsed)
        return captured
    except subprocess.TimeoutExpired:
        elapsed = time.monotonic() - start
        log.warning("Command timed out after %.1fs: %s", elapsed, cmd)
        return -1, "", f"TIMEOUT after {timeout}s"
    except FileNotFoundError as e:
        log.warning("Command not found: %s", e)
        return -1, "", str(e)


def run_shell_cmd(
    cmd: str,
    cwd: str | Path | None = None,
    timeout: int = 300,
) -> tuple[int, str, str]:
    """Run a shell-interpreted command; intended for user-authored strings.

    Use ONLY when the caller explicitly needs shell metacharacter
    interpretation (e.g., user config like ``cd build && ctest``). All
    other callers must use ``run_cmd`` with a ``list[str]``.
    """
    if not isinstance(cmd, str):
        raise TypeError(
            f"run_shell_cmd requires a str (got {type(cmd).__name__}); "
            f"use run_cmd for list-form commands"
        )
    log.debug("Running (shell=True): %s", cmd)
    start = time.monotonic()
    try:
        captured = _run_captured(cmd, True, cwd, timeout, cmd)
        elapsed = time.monotonic() - start
        log.debug("  -> %d in %.1fs", captured[0], elapsed)
        return captured
    except subprocess.TimeoutExpired:
        elapsed = time.monotonic() - start
        log.warning("Command timed out after %.1fs: %s", elapsed, cmd)
        return -1, "", f"TIMEOUT after {timeout}s"
    except FileNotFoundError as e:
        log.warning("Command not found: %s", e)
        return -1, "", str(e)


def enumerate_files(
    root: Path,
    source_dirs: list[str],
    extensions: list[str],
    exclude_dirs: list[str],
) -> list[Path]:
    """Enumerate source files matching extensions, excluding directories.

    Task A3 — when ``root`` is a git checkout, defer to ``git ls-files``
    for the raw enumeration so .gitignored paths (``__pycache__/``,
    Claude-managed worktrees under ``.claude/``, build artefacts not
    on ``exclude_dirs``) are honoured automatically. Falls back to
    ``rglob`` when git isn't available or the root isn't a checkout.
    The Ants-side audit rules already took this approach; this
    brings the Python audit to parity.
    """
    exclude_set = {(root / d).resolve() for d in exclude_dirs}
    ext_set = {e.lower() for e in extensions}

    def _excluded(path: Path) -> bool:
        try:
            resolved = path.resolve()
        except OSError:
            return False
        return any(resolved.is_relative_to(ex) for ex in exclude_set)

    git_files = _git_ls_files(root)
    if git_files is not None:
        files: list[Path] = []
        src_prefixes = [Path(d).as_posix().rstrip("/") for d in source_dirs]
        for rel in git_files:
            p = Path(rel)
            if p.suffix.lower() not in ext_set:
                continue
            posix = p.as_posix()
            # Only files under at least one source dir (or at root when
            # source_dirs is ["."]). Matches the existing rglob shape.
            in_src = any(
                prefix == "" or prefix == "."
                or posix == prefix
                or posix.startswith(prefix + "/")
                for prefix in src_prefixes
            ) if src_prefixes else True
            if not in_src:
                continue
            full = root / p
            if _excluded(full):
                continue
            files.append(full)
        return sorted(set(files))

    # Non-git fallback — original rglob logic.
    files = []
    for src_dir in source_dirs:
        base = root / src_dir
        if not base.exists():
            log.warning("Source directory not found: %s", base)
            continue
        if base.is_file():  # a source file named by itself, as in the project root
            if base.suffix.lower() in ext_set and not _excluded(base):
                files.append(base)
            continue
        for ext in extensions:
            for path in base.rglob(f"*{ext}"):
                if _excluded(path):
                    continue
                files.append(path)
    return sorted(set(files))


def tool_path(path: str, root: Path, build_dir: str) -> Path:
    """The file a tool's diagnostic names.

    A relative path is taken from ``root``, or from the build folder when only
    that finds the file: a compiler that runs there prints it that way. A tool
    on Windows may write "\\" where git and Tier 2 write "/".
    """
    relative = path.replace("\\", "/")
    from_root = Path(os.path.normpath(root / relative))
    from_build = Path(os.path.normpath(root / build_dir / relative))
    if not from_root.exists() and from_build.exists():
        return from_build
    return from_root


def in_excluded_dir(path: str, root: Path, exclude_dirs: list[str], build_dir: str) -> bool:
    """Whether a tool's diagnostic about ``path`` is about an excluded folder.

    ``exclude_dirs`` are folders under ``root``, as in ``enumerate_files``: a
    folder of the same name above ``root``, or deeper inside the project, does
    not count.
    """
    # Both as written and with links followed: the tool may print either.
    written = tool_path(path, root, build_dir)
    resolved_root = root.resolve()
    return any(
        written.is_relative_to(os.path.normpath(root / d))
        or written.resolve().is_relative_to((resolved_root / d).resolve())
        for d in exclude_dirs)


def _git_ls_files(root: Path) -> list[str] | None:
    """Return ``git ls-files`` output for ``root``, or ``None`` if not a git repo.

    Uses ``--cached --others --exclude-standard`` so uncommitted-but-
    not-ignored files are included (matching developer expectations:
    an audit should see code that's been typed but not yet committed).
    Any subprocess error (git missing, bare checkout, permission
    issue) returns ``None`` so the caller falls back cleanly.
    """
    try:
        result = subprocess.run(
            ["git", "-C", str(root), "ls-files",
             "--cached", "--others", "--exclude-standard", "-z"],
            capture_output=True,
            text=True,
            # -z keeps names unquoted; a name that is not UTF-8 survives as is.
            encoding="utf-8",
            errors="surrogateescape",
            timeout=30,
        )
    except (FileNotFoundError, subprocess.TimeoutExpired, OSError):
        return None
    if result.returncode != 0:
        return None
    return [name for name in result.stdout.split("\0") if name]


def relative_path(path: Path, root: Path) -> str:
    """Return a path relative to root, or the absolute path if not relative."""
    try:
        return str(path.resolve().relative_to(root.resolve()))
    except ValueError:
        return str(path)


def utc_stamp() -> str:
    """The current time, with its zone, for a cache entry."""
    return datetime.now(timezone.utc).isoformat()


def cache_is_fresh(stamp: object, ttl: timedelta) -> bool:
    """True when a cache entry stamped ``stamp`` is younger than ``ttl``.

    A stamp without a zone, in the future or unreadable is stale: its age
    cannot be trusted.
    """
    try:
        age = datetime.now(timezone.utc) - datetime.fromisoformat(str(stamp))
    except (TypeError, ValueError):
        return False
    return timedelta(0) <= age < ttl


def split_args(text: str) -> list[str]:
    """``shlex.split`` for a configured argument string; an unbalanced quote
    falls back to splitting on spaces."""
    try:
        return shlex.split(text)
    except ValueError as e:
        log.warning("Cannot parse arguments %r (%s) — splitting on spaces", text, e)
        return text.split()


def atomic_write_text(path: Path, text: str) -> None:
    """Replace ``path`` with ``text`` so a failed write leaves the old file."""
    fd, tmp = tempfile.mkstemp(dir=path.parent, prefix=f".{path.name}.", suffix=".tmp")
    try:
        with os.fdopen(fd, "w", encoding="utf-8", newline="") as f:
            f.write(text)
        os.chmod(tmp, path.stat().st_mode & 0o777 if path.exists() else 0o644)
        os.replace(tmp, path)
    finally:
        if os.path.exists(tmp):
            os.unlink(tmp)


def backup_once(path: Path) -> None:
    """Copy ``path`` to ``<name>.bak`` unless that backup exists, so the
    first hand-written version survives any number of saves."""
    backup = path.with_name(path.name + ".bak")
    if path.is_file() and not backup.exists():
        backup.write_bytes(path.read_bytes())


def backup_replaced(path: Path) -> None:
    """Keep the version of ``path`` that a newly generated one will replace.

    The first goes to ``<name>.bak`` and each later, different one to
    ``<name>.<date and time>.bak``, so none is ever overwritten.
    """
    if not path.is_file():
        return
    content = path.read_bytes()
    first = path.with_name(path.name + ".bak")
    kept = [first, *path.parent.glob(f"{glob.escape(path.name)}.*.bak")]
    if any(k.is_file() and k.read_bytes() == content for k in kept):
        return
    backup, number = first, 1
    while backup.exists():
        stamp = datetime.now().strftime("%Y-%m-%d_%H%M%S")
        again = f"_{number}" if number > 1 else ""
        backup = path.with_name(f"{path.name}.{stamp}{again}.bak")
        number += 1
    backup.write_bytes(content)
    log.info("Kept the replaced %s as %s", path.name, backup.name)


def append_line(path: Path, line: str) -> None:
    """Add ``line`` at the end of ``path``, on a line of its own even when an
    editor left the last one without a line break."""
    with path.open("a+b") as f:
        if f.tell() > 0:
            f.seek(-1, os.SEEK_END)
            if f.read(1) != b"\n":
                f.write(b"\n")
        f.write(line.encode("utf-8") + b"\n")


_BUILD_ARTIFACT_PARTS = {
    "build", "out", "_deps", "__pycache__", ".git", ".cache", "node_modules",
}


def is_build_artifact(path: Path, root: Path) -> bool:
    """Whether a build file below ``root`` belongs to a build tree or a vendored
    library rather than to the project. Folders ``root`` sits in do not count."""
    parts = path.relative_to(root).parts
    for index, part in enumerate(parts):
        if part in _BUILD_ARTIFACT_PARTS or part.startswith(("build_", "cmake-build-")):
            return True
        # external/CMakeLists.txt is the project's; external/foo/... is not.
        if part == "external" and index < len(parts) - 2:
            return True
    return False


def estimate_tokens(text: str) -> int:
    """Approximate token count (1 token ~ 4 characters for English/code)."""
    return len(text) // 4


def count_nonblank_lines(path: Path) -> int:
    """Count non-empty lines in a file."""
    try:
        with open(path, "r", errors="replace") as f:
            return sum(1 for line in f if line.strip())
    except (OSError, UnicodeDecodeError):
        return 0


def format_duration(seconds: float) -> str:
    """Format seconds into a human-readable string."""
    if seconds < 60:
        return f"{seconds:.1f}s"
    minutes = int(seconds // 60)
    secs = seconds % 60
    return f"{minutes}m {secs:.0f}s"
