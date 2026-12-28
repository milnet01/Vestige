# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""Tests for the Flask web UI path-safety helper (AUDIT.md §H1-H3)."""

from __future__ import annotations

from pathlib import Path

import pytest


@pytest.fixture
def web_app():
    """Import the web app module; skip tests if Flask isn't installed."""
    pytest.importorskip("flask")
    from web import app
    return app


def test_is_safe_path_blocks_etc_passwd(web_app):
    """A well-known outside-tree path must be rejected."""
    assert not web_app._is_safe_path(Path("/etc/passwd"))


def test_is_safe_path_blocks_ssh_keys(web_app):
    """SSH private key paths must be rejected."""
    assert not web_app._is_safe_path(Path("/root/.ssh/id_rsa"))
    assert not web_app._is_safe_path(Path("/home/somebody/.ssh/id_rsa"))


def test_is_safe_path_blocks_traversal_via_resolve(web_app):
    """`..` components must resolve to an allowed-root-relative path."""
    attack = Path(web_app.DEFAULT_ROOT) / ".." / ".." / ".." / "etc" / "passwd"
    assert not web_app._is_safe_path(attack)


def test_is_safe_path_allows_project_root_files(web_app):
    """Files inside the project root are allowed."""
    project = Path(web_app.DEFAULT_ROOT) / "docs" / "example.md"
    assert web_app._is_safe_path(project)


def test_is_safe_path_allows_audit_tool_files(web_app):
    """Files inside tools/audit/ are allowed."""
    audit = web_app.AUDIT_ROOT / "audit_config.yaml"
    assert web_app._is_safe_path(audit)


def test_is_safe_path_rejects_an_unresolvable_path(web_app):
    """A path that cannot be resolved (embedded NUL) is unsafe, not an error."""
    assert web_app._is_safe_path(Path(web_app.DEFAULT_ROOT) / "a\0b") is False


def test_allowed_roots_covers_both_trees(web_app):
    """Helper must report both the engine root and the audit-tool root."""
    roots = web_app._allowed_roots()
    assert Path(web_app.DEFAULT_ROOT).resolve() in roots
    assert web_app.AUDIT_ROOT.resolve() in roots


# --- Flask test client: verify the 403 responses at the HTTP boundary ---


def _ui_client(web_app):
    """A test client that opened the printed address, as the UI's own page has
    (3D_E-1023, 3D_E-1681)."""
    from flask.testing import FlaskClient

    class UiClient(FlaskClient):
        def open(self, *args, **kwargs):
            kwargs.setdefault("base_url", "http://127.0.0.1:5800")
            headers = dict(kwargs.pop("headers", None) or {})
            headers.setdefault("Origin", "http://127.0.0.1:5800")
            return super().open(*args, headers=headers, **kwargs)

    ui = UiClient(web_app.app, web_app.app.response_class, use_cookies=True)
    assert ui.get("/", query_string={"token": web_app._UI_TOKEN}).status_code == 302
    return ui


@pytest.fixture
def client(web_app):
    web_app.app.config["TESTING"] = True  # nosemgrep: python.flask.security.audit.hardcoded-config.avoid_hardcoded_config_TESTING
    with _ui_client(web_app) as c:
        yield c


def test_api_report_rejects_etc_passwd(client):
    """GET /api/report?path=/etc/passwd must return 403."""
    response = client.get("/api/report?path=/etc/passwd")
    assert response.status_code == 403


def test_api_config_rejects_etc_shadow(client):
    """GET /api/config?path=/etc/shadow must return 403."""
    response = client.get("/api/config?path=/etc/shadow")
    assert response.status_code == 403


def test_api_init_rejects_ssh_overwrite(client, web_app):
    """POST /api/init with output_path outside the tree must return 403."""
    response = client.post(
        "/api/init",
        json={
            "project_root": web_app.DEFAULT_ROOT,
            "output_path": "/home/somebody/.ssh/authorized_keys",
        },
    )
    assert response.status_code == 403


def test_api_init_rejects_non_yaml_suffix(client, web_app):
    """output_path that isn't .yaml/.yml must return 400."""
    # Land inside allowed root so we hit the suffix check, not the path check.
    tmp_out = str(Path(web_app.DEFAULT_ROOT) / "docs" / "attacker.txt")
    response = client.post(
        "/api/init",
        json={
            "project_root": web_app.DEFAULT_ROOT,
            "output_path": tmp_out,
        },
    )
    assert response.status_code == 400


# --- Input validation guards (FIXPLAN C1a) ---


@pytest.fixture
def no_run(web_app, monkeypatch):
    """Records runs instead of starting them: a validator regression must not
    launch an audit with a hostile ref."""
    started: list = []
    from web import audit_bridge
    monkeypatch.setattr(audit_bridge.AuditSession, "start",
                        lambda self, **kw: started.append(kw))
    yield started
    assert started == []


def test_api_run_rejects_injection_in_base_ref(client, web_app, no_run):
    """`base_ref: HEAD; touch /tmp/pwn` must be rejected with 400."""
    response = client.post(
        "/api/run",
        json={
            "project_root": web_app.DEFAULT_ROOT,
            "config_path": web_app.DEFAULT_CONFIG,
            "base_ref": "HEAD; touch /tmp/pwn_c1a",
            "tiers": [1],
        },
    )
    assert response.status_code == 400


def test_api_run_rejects_backtick_in_base_ref(client, web_app, no_run):
    """Backtick and $() command substitution must be rejected."""
    for bad in ("`whoami`", "$(whoami)", "HEAD && rm -rf /"):
        response = client.post(
            "/api/run",
            json={
                "project_root": web_app.DEFAULT_ROOT,
                "config_path": web_app.DEFAULT_CONFIG,
                "base_ref": bad,
                "tiers": [1],
            },
        )
        assert response.status_code == 400, f"expected 400 for {bad!r}"


def test_api_run_accepts_normal_git_refs(client, web_app, monkeypatch):
    """Normal refs like `HEAD~1`, `origin/main`, `v1.2.3`, hashes must pass validation."""
    # Stub AuditSession.start so we don't actually kick off a subprocess.
    from web import audit_bridge
    monkeypatch.setattr(
        audit_bridge.AuditSession, "start",
        lambda self, **kw: None,
    )
    for good in ("HEAD", "HEAD~5", "v1.2.3", "origin/main", "abc123def456"):
        response = client.post(
            "/api/run",
            json={
                "project_root": web_app.DEFAULT_ROOT,
                "config_path": web_app.DEFAULT_CONFIG,
                "base_ref": good,
                "tiers": [1],
            },
        )
        assert response.status_code == 200, (
            f"unexpected {response.status_code} for {good!r}: {response.data!r}"
        )


def test_api_run_rejects_bad_tiers(client, web_app):
    """tiers must be a list of ints in [1,5]; reject strings, floats, huge ints."""
    for bad in ("[1,2,3]", [99], [0], [1.5], "not a list"):
        response = client.post(
            "/api/run",
            json={
                "project_root": web_app.DEFAULT_ROOT,
                "config_path": web_app.DEFAULT_CONFIG,
                "base_ref": "HEAD",
                "tiers": bad,
            },
        )
        assert response.status_code == 400, f"expected 400 for tiers={bad!r}"


# NVD API key shape-validation tests live in test_tier5_nvd.py (same
# _resolve_api_key function); keeping them close to the unit under test.


def test_report_endpoints_follow_configured_report_path(web_app, tmp_path, monkeypatch):
    """3D_E-0846: reports are read from the config's report_path directory."""
    monkeypatch.setattr(web_app, "DEFAULT_ROOT", str(tmp_path))
    out = tmp_path / "docs" / "archive" / "audits"
    out.mkdir(parents=True)
    (out / "AUTOMATED_AUDIT_REPORT.md").write_text("latest copy")
    (out / "AUTOMATED_AUDIT_REPORT_2026-01-01_000000.md").write_text("stamped")

    client = _ui_client(web_app)

    assert client.get("/api/report").get_data(as_text=True) == "latest copy"

    listing = client.get("/api/reports").get_json()
    assert [r["filename"] for r in listing["reports"]] == [
        "AUTOMATED_AUDIT_REPORT_2026-01-01_000000.md"
    ]
    assert Path(listing["directory"]) == out
    assert Path(listing["report_path"]) == out / "AUTOMATED_AUDIT_REPORT.md"

    got = client.get("/api/reports/AUTOMATED_AUDIT_REPORT_2026-01-01_000000.md")
    assert got.get_data(as_text=True) == "stamped"


# --- Readability review lane-24 (3D_E-0874) ---


def test_api_report_rejects_a_non_report_file(web_app, tmp_path, monkeypatch):
    """GET /api/report?path= serves markdown reports, not any file under the roots."""
    monkeypatch.setattr(web_app, "DEFAULT_ROOT", str(tmp_path))
    (tmp_path / "secret.cpp").write_text("int key = 42;")
    (tmp_path / "old_report.md").write_text("an older report")

    client = _ui_client(web_app)

    refused = client.get(f"/api/report?path={tmp_path / 'secret.cpp'}")
    assert refused.status_code == 400
    assert "int key" not in refused.get_data(as_text=True)

    served = client.get(f"/api/report?path={tmp_path / 'old_report.md'}")
    assert served.status_code == 200
    assert served.get_data(as_text=True) == "an older report"


@pytest.mark.parametrize("name, status", [
    ("notes.txt", 400), ("link.md", 403), ("real.md", 200)])
def test_both_report_routes_refuse_the_same_files(
        web_app, tmp_path, monkeypatch, name, status):
    """3D_E-1681: the History route serves what /api/report?path= serves."""
    root = tmp_path / "project"
    reports = root / "docs" / "archive" / "audits"
    reports.mkdir(parents=True)
    monkeypatch.setattr(web_app, "DEFAULT_ROOT", str(root))
    (tmp_path / "outside.md").write_text("private")
    (reports / "notes.txt").write_text("private")
    (reports / "real.md").write_text("a report")
    (reports / "link.md").symlink_to(tmp_path / "outside.md")

    client = _ui_client(web_app)
    by_path = client.get("/api/report", query_string={"path": str(reports / name)})
    by_name = client.get(f"/api/reports/{name}")

    assert (by_path.status_code, by_name.status_code) == (status, status)
    assert "private" not in by_path.get_data(as_text=True) + by_name.get_data(as_text=True)


@pytest.mark.parametrize("outside", ["../elsewhere/R.md", "docs/R.yaml"])
def test_a_config_cannot_point_the_report_routes_elsewhere(
        web_app, tmp_path, monkeypatch, outside):
    """3D_E-1681: report.output_path is a setting the UI can save."""
    root = tmp_path / "project"
    (root / "docs").mkdir(parents=True)
    (tmp_path / "elsewhere").mkdir()
    (root / outside).write_text("private")
    monkeypatch.setattr(web_app, "DEFAULT_ROOT", str(root))
    monkeypatch.setattr(web_app.session, "report_path", root / outside)

    client = _ui_client(web_app)
    for url in ("/api/report", "/api/reports", "/api/reports/R.md"):
        response = client.get(url)
        assert response.status_code in (400, 403), url
        assert "private" not in response.get_data(as_text=True)


def test_api_init_keeps_the_config_it_replaces(web_app, tmp_path, monkeypatch):
    """Init Config, once told to replace an edited config, keeps a .bak of it."""
    monkeypatch.setattr(web_app, "DEFAULT_ROOT", str(tmp_path))
    config = tmp_path / "audit_config.yaml"
    config.write_text("# my hand edits\ntiers: [1]\n")

    client = _ui_client(web_app)
    response = client.post(
        "/api/init",
        json={"project_root": str(tmp_path), "output_path": str(config), "replace": True},
    )

    assert response.status_code == 200, response.get_data(as_text=True)
    assert "my hand edits" not in config.read_text()  # it was regenerated
    backup = tmp_path / "audit_config.yaml.bak"
    assert backup.exists()
    assert backup.read_text() == "# my hand edits\ntiers: [1]\n"

    # Saving again with nothing changed must not replace the backup with
    # the generated text: the hand edits stay recoverable.
    client.post(
        "/api/init",
        json={"project_root": str(tmp_path), "output_path": str(config), "replace": True},
    )
    assert backup.read_text() == "# my hand edits\ntiers: [1]\n"

    # A second round of hand edits is kept beside the first (3D_E-1682).
    config.write_text("# more edits\n")
    client.post(
        "/api/init",
        json={"project_root": str(tmp_path), "output_path": str(config), "replace": True},
    )
    assert backup.read_text() == "# my hand edits\ntiers: [1]\n"
    assert [p.read_text() for p in tmp_path.glob("audit_config.yaml.*.bak")] == [
        "# more edits\n"]


def test_audit_session_finishes_with_no_event_reader(web_app, monkeypatch):
    """A run that logs more than the event queue holds, with no browser
    reading /api/events, must still finish and clear `running`."""
    import logging

    from web import audit_bridge

    class _Result:
        def to_dict(self):
            return {"ok": True}

    class _ChattyRunner:
        def __init__(self, config, verbose=False, progress_callback=None):
            pass

        def run(self, cancel_event=None):
            log = logging.getLogger("audit")
            for i in range(1500):
                log.warning("line %d", i)
            return _Result()

        def build_report(self, result):
            pass

    monkeypatch.setattr(audit_bridge, "load_config", lambda *a, **k: object())
    monkeypatch.setattr(audit_bridge, "AuditRunner", _ChattyRunner)

    session = audit_bridge.AuditSession()
    session.start(config_path=None, project_root=None)
    session._thread.join(timeout=10)

    assert not session._thread.is_alive(), "audit thread is stuck on a full queue"
    assert session.running is False
    assert session.results == {"ok": True}

    events = []
    while not session.event_queue.empty():
        events.append(session.event_queue.get_nowait())
    assert events[-1]["type"] == "complete"
