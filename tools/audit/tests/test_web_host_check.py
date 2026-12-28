# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""3D_E-1023: the web UI answers only requests addressed to itself.

A hostile page can rebind its own host name to 127.0.0.1 and then send
same-origin requests carrying that name as Host. Checking Host refuses
them; a state-changing request must also come from the UI's own origin.
"""

from __future__ import annotations

import pytest


@pytest.fixture
def client(tmp_path, monkeypatch):
    pytest.importorskip("flask")
    from web import app as web_app
    # Point the default config into tmp_path: if the check ever lets a
    # request through, the PUT below writes there, not over the real one
    # (its red run once emptied tools/audit/audit_config.yaml).
    monkeypatch.setattr(web_app, "DEFAULT_ROOT", str(tmp_path))
    monkeypatch.setattr(web_app, "DEFAULT_CONFIG", str(tmp_path / "audit_config.yaml"))
    web_app.app.config["TESTING"] = True  # nosemgrep: python.flask.security.audit.hardcoded-config.avoid_hardcoded_config_TESTING
    return web_app.app.test_client()


GOOD_HOST = {"Host": "127.0.0.1:5800"}


def test_a_request_for_another_host_is_refused(client):
    assert client.get("/api/status", headers={"Host": "attacker.example:5800"}).status_code == 403
    assert client.get("/api/status", headers={"Host": "localhost:5801"}).status_code == 403


def test_a_request_for_the_ui_itself_is_answered(client):
    assert client.get("/api/status", headers=GOOD_HOST).status_code == 200
    assert client.get("/api/status", headers={"Host": "localhost:5800"}).status_code == 200


def test_a_state_change_from_another_origin_is_refused(client):
    headers = {**GOOD_HOST, "Origin": "http://attacker.example:5800"}
    assert client.put("/api/config", headers=headers, json={}).status_code == 403
    assert client.post("/api/stop", headers=headers).status_code == 403


def test_a_state_change_with_no_origin_is_refused(client):
    assert client.post("/api/stop", headers=GOOD_HOST).status_code == 403


def test_a_state_change_from_the_ui_is_answered(client):
    headers = {**GOOD_HOST, "Origin": "http://127.0.0.1:5800"}
    assert client.post("/api/stop", headers=headers).status_code != 403
