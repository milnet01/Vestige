#!/usr/bin/env python3
# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""Flask web interface for the audit tool."""

from __future__ import annotations

import hmac
import json
import logging
import os
import queue
import re
import secrets
import sys
from pathlib import Path

from flask import (
    Flask,
    Response,
    abort,
    jsonify,
    redirect,
    render_template,
    request,
)


# Accept typical git refs: `HEAD`, `HEAD~5`, `v1.2.3`, `origin/main`, hashes.
# Rejects anything that could break out of a shell context (semicolons,
# backticks, $-expansion, etc.). Length cap is generous enough for ref
# names + suffix, tight enough to refuse long injection payloads.
_GIT_REF_RE = re.compile(r"^[A-Za-z0-9._/~^-]{1,128}$")

# Ensure lib is importable
AUDIT_ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(AUDIT_ROOT))

from lib.config import ConfigError
from lib.utils import atomic_write_text, backup_once, backup_replaced
from web.audit_bridge import AuditSession

VERSION = "2.8.1"

app = Flask(__name__, template_folder="templates", static_folder="static")
session = AuditSession()


# The UI's own addresses (3D_E-1023). A page that rebinds its host name to
# 127.0.0.1 sends that name as Host, and a cross-site request carries its
# own Origin, so both are checked before any route runs.
_UI_PORT = 5800
_ALLOWED_HOSTS = {f"127.0.0.1:{_UI_PORT}", f"localhost:{_UI_PORT}"}
_ALLOWED_ORIGINS = {f"http://{host}" for host in _ALLOWED_HOSTS}

# Host and Origin are only text a caller sends: any program on this computer
# can write them. The token, new at each start, is printed to whoever started
# the UI. Opening the printed address once turns it into a cookie.
_UI_TOKEN = secrets.token_urlsafe(32)
_TOKEN_COOKIE = f"audit_ui_token_{_UI_PORT}"
# The routes that answer without the cookie: the page takes the token itself.
_OPEN_ENDPOINTS = ("index", "static")
_REFUSED_MESSAGE = ("Not authorised. Open the address the audit tool printed "
                    "when it started; it is new at each start.")


def _is_ui_token(value: str | None) -> bool:
    return hmac.compare_digest((value or "").encode(), _UI_TOKEN.encode())


@app.before_request
def refuse_foreign_requests():
    if request.host not in _ALLOWED_HOSTS:
        abort(403)
    if request.method not in ("GET", "HEAD", "OPTIONS") \
            and request.headers.get("Origin") not in _ALLOWED_ORIGINS:
        abort(403)
    if request.endpoint not in _OPEN_ENDPOINTS \
            and not _is_ui_token(request.cookies.get(_TOKEN_COOKIE)):
        return jsonify({"error": _REFUSED_MESSAGE}), 403
    return None


@app.after_request
def add_security_headers(response):
    response.headers["X-Frame-Options"] = "DENY"
    response.headers["X-Content-Type-Options"] = "nosniff"
    response.headers["Referrer-Policy"] = "strict-origin-when-cross-origin"
    return response

# Default project root (can be overridden via the UI).
# Resolves to the repo root (two directories up from tools/audit/web/).
DEFAULT_ROOT = str(AUDIT_ROOT.parent.parent)
DEFAULT_CONFIG = str(AUDIT_ROOT / "audit_config.yaml")
CHANGELOG_PATH = AUDIT_ROOT / "CHANGELOG.md"


class BadRequestBody(ValueError):
    """The request's JSON is not the shape the route expects."""


@app.errorhandler(BadRequestBody)
@app.errorhandler(ConfigError)
def bad_request_body(error: Exception):
    return jsonify({"error": str(error)}), 400


@app.errorhandler(OSError)
def file_error(error: OSError):
    return jsonify({"error": str(error)}), 500


class PathRefused(ValueError):
    """The path is not one the UI may read or write."""

    def __init__(self, message: str, status: int):
        super().__init__(message)
        self.status = status


@app.errorhandler(PathRefused)
def path_refused(error: PathRefused):
    return jsonify({"error": str(error)}), error.status


def _json_body(*string_fields: str) -> dict:
    """The request's JSON object; each of ``string_fields`` in it is a string."""
    data = request.get_json(silent=True)
    if data is None:
        data = {}
    if not isinstance(data, dict):
        raise BadRequestBody("the request body must be a JSON object")
    for name in string_fields:
        value = data.get(name)
        if value is not None and not isinstance(value, str):
            raise BadRequestBody(f"{name} must be a string")
    return data


def _read(path: Path) -> str:
    return path.read_text(encoding="utf-8", errors="replace")


def _allowed_roots() -> list[Path]:
    """Paths the web UI is allowed to read/write under."""
    return [Path(DEFAULT_ROOT).resolve(), AUDIT_ROOT.resolve()]


def _is_safe_path(path: Path) -> bool:
    """Return True if path resolves to a location inside an allowed root.

    Used to block path-traversal in GET/POST endpoints that accept a
    user-supplied ``path`` / ``output_path``.
    """
    try:
        resolved = path.resolve()
        return any(
            resolved.is_relative_to(root) for root in _allowed_roots()
        )
    except (TypeError, ValueError, OSError):
        return False


def _config_file(raw_path: str | None) -> Path:
    """The YAML file ``raw_path`` names (the default config when empty).

    Every route that reads or writes a config goes through these checks.
    """
    path = Path(raw_path or DEFAULT_CONFIG)
    if not _is_safe_path(path):
        raise PathRefused("Config path outside allowed roots", 403)
    # Check the suffix of, and use, what a link points at.
    path = path.resolve()
    # YAML only: the caller controls the path, and source files under the
    # root must be neither served nor overwritten.
    if path.suffix not in (".yaml", ".yml"):
        raise PathRefused("Only YAML files can be read or saved", 400)
    return path


def _report_file(path: Path) -> Path:
    """The markdown report ``path`` names.

    Every route that reads a report goes through these checks.
    """
    if not _is_safe_path(path):
        raise PathRefused("Report path outside allowed roots", 403)
    # Check the suffix of, and use, what a link points at.
    path = path.resolve()
    # Reports are markdown; without this any file under the allowed roots
    # could be read through the report viewer.
    if path.suffix != ".md":
        raise PathRefused("Only .md reports can be read", 400)
    return path


def _config_text(path: Path) -> str:
    """The config's exact text. A file that is not UTF-8 is refused, because
    a save would write replacement characters over its own bytes."""
    try:
        return path.read_bytes().decode("utf-8")
    except UnicodeDecodeError as error:
        raise BadRequestBody(f"{path} is not UTF-8 text: {error}") from error


def _project_dir(raw_path: str | None) -> Path:
    """The project folder ``raw_path`` names (the default root when empty)."""
    root = Path(raw_path or DEFAULT_ROOT)
    # Without this a local (or forged) caller could list directories anywhere.
    if not _is_safe_path(root):
        raise PathRefused("Path outside allowed roots", 403)
    if not root.is_dir():
        raise PathRefused(f"Not a directory: {root}", 400)
    return root


def _available_tools() -> dict[str, bool]:
    """Which of the programs the audit can use are installed."""
    import importlib.util
    import shutil
    return {
        "cppcheck": shutil.which("cppcheck") is not None,
        "clang_tidy": shutil.which("clang-tidy") is not None,
        "git": shutil.which("git") is not None,
        "cmake": shutil.which("cmake") is not None,
        # lizard is a Python module rather than a binary, so it is probed
        # by import spec instead of PATH -- same one-line shape as above.
        "lizard": importlib.util.find_spec("lizard") is not None,
    }


@app.route("/")
def index():
    """Serve the single-page app to a browser that has the start-up token."""
    if _is_ui_token(request.args.get("token")):
        # Redirect, so the token does not stay in the address or the history.
        response = redirect("/")
        # Not "secure": the page is plain http on this computer, and a browser
        # may drop a secure cookie there.
        # nosemgrep: python.flask.security.audit.secure-set-cookie.secure-set-cookie
        response.set_cookie(_TOKEN_COOKIE, _UI_TOKEN, httponly=True, samesite="Strict")
        return response
    if not _is_ui_token(request.cookies.get(_TOKEN_COOKIE)):
        return Response(_REFUSED_MESSAGE, status=403, mimetype="text/plain")
    return render_template(
        "index.html",
        default_root=DEFAULT_ROOT,
        default_config=DEFAULT_CONFIG,
        version=VERSION,
    )


@app.route("/api/run", methods=["POST"])
def api_run():
    """Start an audit run."""
    if session.running:
        return jsonify({"error": "Audit already running"}), 409

    data = _json_body("project_root", "config_path")
    project_root = data.get("project_root") or DEFAULT_ROOT
    config_path = data.get("config_path") or DEFAULT_CONFIG
    tiers = data.get("tiers", [1, 2, 3, 4, 5])
    base_ref = data.get("base_ref", "HEAD~1")
    verbose = data.get("verbose", False)

    # Security: a ref is validated before it reaches git.
    if not isinstance(base_ref, str) or not _GIT_REF_RE.fullmatch(base_ref):
        return jsonify({"error": "invalid base_ref"}), 400

    # Paths must stay inside the allowed roots. project_root may be the
    # engine root (default) or anywhere under it.
    if not _is_safe_path(Path(project_root)):
        return jsonify({"error": "project_root outside allowed roots"}), 403
    if not _is_safe_path(Path(config_path)):
        return jsonify({"error": "config_path outside allowed roots"}), 403

    if not Path(project_root).is_dir():
        return jsonify({"error": f"project_root is not a directory: {project_root}"}), 400
    if not Path(config_path).is_file():
        return jsonify({"error": f"Config not found: {config_path}"}), 400

    # tiers must be a list of small ints (1-5). Reject anything exotic.
    if not isinstance(tiers, list) or not all(
        isinstance(t, int) and 1 <= t <= 5 for t in tiers
    ):
        return jsonify({"error": "tiers must be a list of ints in [1,5]"}), 400

    try:
        session.start(
            config_path=config_path,
            project_root=project_root,
            tiers=tiers,
            base_ref=base_ref,
            verbose=verbose,
        )
        return jsonify({"status": "started"})
    except Exception as e:
        return jsonify({"error": str(e)}), 500


@app.route("/api/stop", methods=["POST"])
def api_stop():
    """Cancel a running audit."""
    if not session.running:
        return jsonify({"error": "No audit running"}), 400
    session.stop()
    return jsonify({"status": "stopping"})


@app.route("/api/events")
def api_events():
    """SSE endpoint — streams audit progress events."""
    reader = session.subscribe()

    def generate():
        try:
            while True:
                try:
                    event = reader.get(timeout=30)
                    yield f"data: {json.dumps(event, default=str)}\n\n"
                    if event.get("type") in ("complete", "error", "cancelled"):
                        break
                except queue.Empty:
                    # Keepalive to prevent browser/proxy timeout
                    yield ": keepalive\n\n"
        finally:
            session.unsubscribe(reader)

    return Response(
        generate(),
        mimetype="text/event-stream",
        headers={
            "Cache-Control": "no-cache",
            "X-Accel-Buffering": "no",
            "Connection": "keep-alive",
        },
    )


@app.route("/api/status")
def api_status():
    """Return current session state (for page reload recovery)."""
    return jsonify(session.get_status())


@app.route("/api/init", methods=["POST"])
def api_init():
    """Auto-generate config for a project."""
    data = _json_body("project_root", "output_path")
    project_root = data.get("project_root") or DEFAULT_ROOT
    output_path = data.get("output_path")

    if not output_path:
        output_path = str(Path(project_root) / "audit_config.yaml")

    # Security: reject writes outside allowed roots, and
    # refuse anything that isn't a .yaml/.yml file.
    out_p = Path(output_path)
    if not _is_safe_path(out_p):
        return jsonify({"error": "output_path outside allowed roots"}), 403
    # Check the suffix of, and write to, what a link points at.
    out_p = out_p.resolve()
    output_path = str(out_p)
    if out_p.suffix not in (".yaml", ".yml"):
        return jsonify({"error": "output_path must be .yaml or .yml"}), 400

    root_p = Path(project_root)
    if not _is_safe_path(root_p):
        return jsonify({"error": "project_root outside allowed roots"}), 403

    # As `audit.py --init` without --force: the page asks before it replaces.
    if out_p.exists() and data.get("replace") is not True:
        return jsonify({"error": f"{output_path} already exists",
                        "exists": True}), 409

    try:
        from lib.auto_config import generate_config
        # Generate beside it, keep what it replaces, then swap it in.
        draft = out_p.with_name(f".{out_p.stem}.new{out_p.suffix}")
        try:
            generate_config(root_p, draft)
            if out_p.is_file() and out_p.read_bytes() != draft.read_bytes():
                backup_replaced(out_p)
            os.replace(draft, out_p)
        except Exception:
            backup_once(out_p)
            raise
        finally:
            draft.unlink(missing_ok=True)
        return jsonify({"status": "ok", "config_path": output_path})
    except Exception as e:
        return jsonify({"error": str(e)}), 500


@app.route("/api/detect", methods=["POST"])
def api_detect():
    """Detect project settings without writing a config file.

    Returns structured data for the visual config builder.
    """
    data = _json_body("project_root")
    root = _project_dir(data.get("project_root"))

    try:
        from lib.auto_config import detect_project
        from lib.config_builder import builder_view
        detected = detect_project(root)
        detected["builder"] = builder_view(detected)
        detected["available_tools"] = _available_tools()

        # Check if a config file already exists
        config_path = root / "audit_config.yaml"
        detected["existing_config"] = str(config_path) if config_path.exists() else None

        # Check for audit tool config in tools/audit/
        tools_config = root / "tools" / "audit" / "audit_config.yaml"
        if tools_config.exists():
            detected["existing_config"] = str(tools_config)

        return jsonify(detected)
    except Exception as e:
        return jsonify({"error": str(e)}), 500


def _configured_report_path() -> Path:
    """The latest-report path of the last run, else the default config's.

    The config is a file the UI can save, so its path is checked too.
    """
    path = session.report_path
    if path is None:
        from lib.config import load_config
        path = load_config(DEFAULT_CONFIG, DEFAULT_ROOT).report_path
    _report_file(path)
    return path


@app.route("/api/report")
def api_report():
    """Return the generated markdown report."""
    # The caller may name another report.
    custom = request.args.get("path")
    report_path = _report_file(Path(custom) if custom else _configured_report_path())

    if not report_path.exists():
        return jsonify({"error": "Report not generated yet"}), 404

    return Response(_read(report_path), mimetype="text/plain")


@app.route("/api/config")
def api_config():
    """Return the current YAML config."""
    path = _config_file(request.args.get("path"))
    if not path.exists():
        return jsonify({"error": f"Config not found: {path}"}), 404

    return Response(_read(path), mimetype="text/plain")


@app.route("/api/config", methods=["PUT"])
def api_config_save():
    """Save updated YAML config."""
    from lib.config_builder import ConfigEditError, parse_config

    data = _json_body("path", "content")
    config_path = _config_file(data.get("path"))
    content = data.get("content")
    if content is None:
        return jsonify({"error": "content is missing"}), 400

    try:
        parse_config(content)
    except ConfigEditError as e:
        return jsonify({"error": str(e)}), 400

    backup_once(config_path)
    atomic_write_text(config_path, content)
    return jsonify({"status": "saved"})


@app.route("/api/config/settings")
def api_config_settings():
    """What the Config builder shows for a config file."""
    from lib.config_builder import ConfigEditError, builder_view, parse_config

    path = _config_file(request.args.get("path"))
    if not path.exists():
        return jsonify({"exists": False})
    try:
        view = builder_view(parse_config(_config_text(path)))
    except ConfigEditError as e:
        return jsonify({"error": str(e)}), 400
    return jsonify({"exists": True, "builder": view,
                    "available_tools": _available_tools()})


@app.route("/api/config/settings", methods=["PUT"])
def api_config_settings_save():
    """Save the Config builder's settings into the config file.

    A file that exists keeps everything the builder does not show. A new one
    starts from what detection finds in the project.
    """
    from lib.auto_config import detected_config_text
    from lib.config_builder import ConfigEditError, apply_settings

    data = _json_body("path", "project_root")
    path = _config_file(data.get("path"))
    settings = data.get("settings")
    if not isinstance(settings, dict):
        return jsonify({"error": "settings must be a JSON object"}), 400

    if path.exists():
        text = _config_text(path)
    else:
        text = detected_config_text(_project_dir(data.get("project_root")), path)
    try:
        changed = apply_settings(text, settings)
    except ConfigEditError as e:
        return jsonify({"error": str(e)}), 400

    if changed != text or not path.exists():
        backup_once(path)
        atomic_write_text(path, changed)
    return jsonify({"status": "saved", "config_path": str(path)})


@app.route("/api/reports")
def api_reports():
    """List all timestamped audit reports."""
    report_dir = _configured_report_path().parent
    reports = []
    for f in sorted(report_dir.glob("AUTOMATED_AUDIT_REPORT_*.md"), reverse=True):
        stat = f.stat()
        reports.append({
            "filename": f.name,
            "path": str(f),
            "size": stat.st_size,
            "modified": stat.st_mtime,
        })
    return jsonify({
        "reports": reports[:50],
        "directory": str(report_dir),
        "report_path": str(_configured_report_path()),
    })


@app.route("/api/reports/<path:filename>")
def api_report_file(filename: str):
    """Return a specific timestamped report."""
    report_dir = _configured_report_path().parent
    path = (report_dir / filename).resolve()
    try:
        path.relative_to(report_dir.resolve())
    except ValueError:
        return jsonify({"error": "Access denied"}), 403
    path = _report_file(path)
    if not path.exists():
        return jsonify({"error": "Not found"}), 404
    return Response(_read(path), mimetype="text/plain")


@app.route("/api/version")
def api_version():
    """Return version and changelog."""
    changelog = ""
    if CHANGELOG_PATH.exists():
        changelog = _read(CHANGELOG_PATH)
    return jsonify({"version": VERSION, "changelog": changelog})


if __name__ == "__main__":
    # Suppress verbose library logs
    logging.getLogger("werkzeug").setLevel(logging.WARNING)

    # Setup audit logger
    logging.basicConfig(
        level=logging.INFO,
        format="%(asctime)s [%(levelname)s] %(message)s",
        datefmt="%H:%M:%S",
        stream=sys.stderr,
    )

    # Flushed: with output going to a file the address must still show at once.
    print(f"Audit Tool Web UI: http://127.0.0.1:{_UI_PORT}/?token={_UI_TOKEN}", flush=True)
    app.run(host="127.0.0.1", port=_UI_PORT, debug=False, threaded=True)
