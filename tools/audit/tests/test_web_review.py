# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""Web UI findings of the 2026-12-03 code review."""

from __future__ import annotations

import json
import re
from pathlib import Path

import pytest

from tests.test_web_app import _ui_client

pytest.importorskip("flask")

from web import app as web_app  # noqa: E402
from web import audit_bridge  # noqa: E402

PAGE = (Path(web_app.__file__).parent / "templates" / "index.html").read_text(encoding="utf-8")


@pytest.fixture
def root(tmp_path: Path, monkeypatch) -> Path:
    monkeypatch.setattr(web_app, "DEFAULT_ROOT", str(tmp_path))
    monkeypatch.setattr(web_app, "session", audit_bridge.AuditSession())
    return tmp_path


@pytest.fixture
def client(root):
    return _ui_client(web_app)


class _Result:
    def to_dict(self):
        return {"ok": True}


class _Runner:
    stop_during_run = False
    session = None

    def __init__(self, config, verbose=False, progress_callback=None):
        self.progress = progress_callback

    def run(self, cancel_event=None):
        self.progress("tier_start", {"tier": 2})
        if self.stop_during_run:
            cancel_event.set()
        return _Result()

    def build_report(self, result):
        pass


def _finished_session(monkeypatch, tmp_path: Path, stop: bool = False):
    class _Config:
        report_path = tmp_path / "other" / "MINE.md"
        raw: dict = {}

    monkeypatch.setattr(audit_bridge, "load_config", lambda *a, **k: _Config())
    monkeypatch.setattr(audit_bridge, "AuditRunner", _Runner)
    monkeypatch.setattr(_Runner, "stop_during_run", stop)
    session = audit_bridge.AuditSession()
    session.start(config_path=None, project_root=None)
    session._thread.join(timeout=10)
    return session


def test_every_reader_gets_every_event(monkeypatch, tmp_path):
    session = _finished_session(monkeypatch, tmp_path)
    for reader in (session.subscribe(), session.subscribe()):
        kinds = []
        while not reader.empty():
            kinds.append(reader.get_nowait()["type"])
        assert kinds[0] == "tier_start" and kinds[-1] == "complete"


def test_stop_during_a_run_ends_as_cancelled(monkeypatch, tmp_path):
    session = _finished_session(monkeypatch, tmp_path, stop=True)
    last = None
    while not session.event_queue.empty():
        last = session.event_queue.get_nowait()
    assert last["type"] == "cancelled"
    assert session.get_status()["cancelled"] is True


def test_reports_come_from_the_last_run_config(monkeypatch, root):
    session = _finished_session(monkeypatch, root, stop=False)
    (root / "other").mkdir()
    (root / "other" / "MINE.md").write_text("mine")
    monkeypatch.setattr(web_app, "session", session)
    assert _ui_client(web_app).get("/api/report").get_data(as_text=True) == "mine"


@pytest.mark.parametrize("payload", [
    {"project_root": "missing-dir"}, {"config_path": "missing.yaml"}])
def test_run_refuses_paths_that_do_not_exist(client, root, monkeypatch, payload):
    started = []
    monkeypatch.setattr(web_app.session, "start", lambda **kw: started.append(kw))
    (root / "c.yaml").write_text("tiers: [2]\n")
    body = {"project_root": str(root), "config_path": str(root / "c.yaml")}
    body.update({k: str(root / v) for k, v in payload.items()})
    assert client.post("/api/run", json=body).status_code == 400
    assert started == []


@pytest.mark.parametrize("url, body", [
    ("/api/run", {"project_root": 5}), ("/api/init", {"output_path": ["a"]}),
    ("/api/detect", {"project_root": 1}), ("/api/run", ["not an object"])])
def test_wrong_json_types_give_a_json_error(client, url, body):
    response = client.post(url, json=body)
    assert response.status_code == 400 and "error" in response.get_json()


def test_config_that_is_not_utf8_is_still_served(client, root):
    (root / "c.yaml").write_bytes(b"name: caf\xe9\n")
    assert client.get(f"/api/config?path={root / 'c.yaml'}").status_code == 200


def test_second_save_keeps_the_original_backup(client, root):
    config = root / "c.yml"
    config.write_text("original: 1\n")
    for content in ("first: 1\n", "second: 1\n"):
        assert client.put("/api/config", json={"path": str(config), "content": content}
                          ).status_code == 200
    assert (root / "c.yml.bak").read_text() == "original: 1\n"


def test_init_that_cannot_write_leaves_the_old_config(client, root, monkeypatch):
    config = root / "audit_config.yaml"
    config.write_text("mine: 1\n")

    def half_write(project, output):
        output.write_text("ha")
        raise OSError("disk full")

    monkeypatch.setattr("lib.auto_config.generate_config", half_write)
    response = client.post("/api/init", json={"project_root": str(root),
                                              "output_path": str(config), "replace": True})
    assert response.status_code == 500
    assert config.read_text() == "mine: 1\n"
    assert sorted(p.name for p in root.iterdir()) == ["audit_config.yaml", "audit_config.yaml.bak"]


def test_init_from_the_ui_keeps_tier_6(client, root):
    """R-28-16: a generated config runs the tiers the defaults run."""
    from lib.auto_config import detect_project
    from lib.config import DEFAULTS
    assert detect_project(root)["tiers"] == DEFAULTS["tiers"]


def test_build_audit_skips_build_trees(tmp_path):
    """R-28-17: the build audit reads the CMake files dependency detection reads."""
    from lib.utils import is_build_artifact
    kept = ["CMakeLists.txt", "external/CMakeLists.txt", "engine/CMakeLists.txt"]
    skipped = ["cmake-build-debug/CMakeLists.txt", "build_release/CMakeLists.txt",
               "external/foo/CMakeLists.txt", "build/_deps/x/CMakeLists.txt"]
    assert [p for p in kept if is_build_artifact(tmp_path / p, tmp_path)] == []
    assert [p for p in skipped if not is_build_artifact(tmp_path / p, tmp_path)] == []


def test_else_if_body_nests_like_else_body():
    """R-28-11: an if inside an else-if body costs what it costs inside else."""
    from lib.tier4_cognitive import _analyze_brace_language

    def score(opener: str) -> int:
        code = ("void f(int a, int b, int c) {\n  if (a) {\n  }\n  " + opener +
                " {\n    if (c) {\n    }\n  }\n}\n")
        return _analyze_brace_language(code, "cpp", "f.cpp")[0]["score"]

    # "else if" and "else" each add 1, so both bodies must score alike.
    assert score("else if (b)") == score("else")


def test_page_binds_handlers_in_script():
    assert not re.search(r"\bon(click|change|input|submit)=", PAGE)


def test_page_shows_the_three_analyses_and_what_was_not_checked():
    for field in ("ad.uniform_sync", "ad.include_analysis", "ad.complexity", "r.not_checked"):
        assert field in PAGE
