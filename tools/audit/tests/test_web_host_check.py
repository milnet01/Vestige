# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""3D_E-1023, 3D_E-1681: the web UI answers only its own page.

A hostile page can rebind its own host name to 127.0.0.1 and then send
same-origin requests carrying that name as Host. Checking Host refuses
them; a state-changing request must also come from the UI's own origin.
Another program on this computer can send any header, so each API request
must also carry the token that was printed when the UI started.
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
    # Known, so that the headers below can carry it as the page's cookie does.
    monkeypatch.setattr(web_app, "_UI_TOKEN", UI_TOKEN)
    # No cookie jar: it would replace the Cookie header a test sends.
    return web_app.app.test_client(use_cookies=False)


UI_TOKEN = "known-to-this-test"  # noqa: S105 - made up, and replaced per start
UI_COOKIE = {"Cookie": f"audit_ui_token_5800={UI_TOKEN}"}
GOOD_HOST = {"Host": "127.0.0.1:5800", **UI_COOKIE}


def test_a_request_for_another_host_is_refused(client):
    assert client.get("/api/status", headers={**UI_COOKIE, "Host": "attacker.example:5800"}).status_code == 403
    assert client.get("/api/status", headers={**UI_COOKIE, "Host": "localhost:5801"}).status_code == 403


def test_a_request_for_the_ui_itself_is_answered(client):
    assert client.get("/api/status", headers=GOOD_HOST).status_code == 200
    assert client.get("/api/status", headers={**UI_COOKIE, "Host": "localhost:5800"}).status_code == 200


def test_a_state_change_from_another_origin_is_refused(client):
    headers = {**GOOD_HOST, "Origin": "http://attacker.example:5800"}
    assert client.put("/api/config", headers=headers, json={}).status_code == 403
    assert client.post("/api/stop", headers=headers).status_code == 403


def test_a_state_change_with_no_origin_is_refused(client):
    assert client.post("/api/stop", headers=GOOD_HOST).status_code == 403


def test_a_state_change_from_the_ui_is_answered(client):
    headers = {**GOOD_HOST, "Origin": "http://127.0.0.1:5800"}
    assert client.post("/api/stop", headers=headers).status_code != 403


@pytest.mark.parametrize("cookie", [{}, {"Cookie": "audit_ui_token_5800=wrong"}])
def test_a_request_without_the_token_is_refused(client, tmp_path, cookie):
    """3D_E-1681: right Host and Origin, as any local program can send."""
    from web import app as web_app
    headers = {"Host": "127.0.0.1:5800", "Origin": "http://127.0.0.1:5800", **cookie}
    routes = [(rule.rule.replace("<path:filename>", "R.md"), method)
              for rule in web_app.app.url_map.iter_rules() if rule.rule.startswith("/api/")
              for method in rule.methods & {"GET", "POST", "PUT"}]
    assert ("/api/run", "POST") in routes and ("/api/events", "GET") in routes
    for url, method in routes:
        response = client.open(url, method=method, headers=headers, json={})
        assert response.status_code == 403, f"{method} {url}"
        assert "error" in response.get_json()
    page = client.get("/", headers=headers)
    assert page.status_code == 403 and "<html" not in page.get_data(as_text=True)
    assert list(tmp_path.iterdir()) == []


def test_the_printed_address_opens_the_page_and_leaves_no_token_in_it(client):
    host = {"Host": "127.0.0.1:5800"}
    opened = client.get(f"/?token={UI_TOKEN}", headers=host)
    assert opened.status_code == 302 and opened.headers["Location"] == "/"
    cookie = opened.headers["Set-Cookie"]
    assert "HttpOnly" in cookie and "SameSite=Strict" in cookie

    page = client.get("/", headers={**host, "Cookie": cookie.split(";")[0]})
    assert page.status_code == 200 and UI_TOKEN not in page.get_data(as_text=True)
