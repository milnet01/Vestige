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

import re
import subprocess
import sys
from pathlib import Path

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
    # Known, so that the headers below can carry it as the page does.
    monkeypatch.setattr(web_app, "_UI_TOKEN", UI_TOKEN)
    # No cookie jar: it would replace the Cookie header a test sends.
    return web_app.app.test_client(use_cookies=False)


UI_TOKEN = "known-to-this-test"  # noqa: S105 - made up, and replaced per start
UI_HEADER = {"X-Audit-Token": UI_TOKEN}
GOOD_HOST = {"Host": "127.0.0.1:5800", **UI_HEADER}


def test_a_request_for_another_host_is_refused(client):
    assert client.get("/api/status", headers={**UI_HEADER, "Host": "attacker.example:5800"}).status_code == 403
    assert client.get("/api/status", headers={**UI_HEADER, "Host": "localhost:5801"}).status_code == 403


def test_a_request_for_the_ui_itself_is_answered(client):
    assert client.get("/api/status", headers=GOOD_HOST).status_code == 200
    assert client.get("/api/status", headers={**UI_HEADER, "Host": "localhost:5800"}).status_code == 200


def test_a_state_change_from_another_origin_is_refused(client):
    headers = {**GOOD_HOST, "Origin": "http://attacker.example:5800"}
    assert client.put("/api/config", headers=headers, json={}).status_code == 403
    assert client.post("/api/stop", headers=headers).status_code == 403


def test_a_state_change_with_no_origin_is_refused(client):
    assert client.post("/api/stop", headers=GOOD_HOST).status_code == 403


def test_a_state_change_from_the_ui_is_answered(client):
    headers = {**GOOD_HOST, "Origin": "http://127.0.0.1:5800"}
    assert client.post("/api/stop", headers=headers).status_code != 403


@pytest.mark.parametrize("sent", [
    {}, {"X-Audit-Token": "wrong"},
    # A browser sends a cookie to every port of this computer, so another
    # user's server could collect one and send it here.
    {"Cookie": f"audit_ui_token_5800={UI_TOKEN}"}])
def test_a_request_without_the_token_is_refused(client, tmp_path, sent):
    """3D_E-1681: right Host and Origin, as any local program can send."""
    from web import app as web_app
    headers = {"Host": "127.0.0.1:5800", "Origin": "http://127.0.0.1:5800", **sent}
    routes = [(rule.rule.replace("<path:filename>", "R.md"), method)
              for rule in web_app.app.url_map.iter_rules() if rule.rule.startswith("/api/")
              for method in rule.methods & {"GET", "POST", "PUT"}]
    assert ("/api/run", "POST") in routes and ("/api/events", "GET") in routes
    for url, method in routes:
        response = client.open(url, method=method, headers=headers, json={})
        assert response.status_code == 401, f"{method} {url}"
        assert "error" in response.get_json()
    assert list(tmp_path.iterdir()) == []


def test_the_page_sets_no_cookie_and_shows_nothing_of_the_computer(client, tmp_path):
    """A browser cannot send the token when it opens an address, so anyone on
    this computer can read the page."""
    page = client.get(f"/?token={UI_TOKEN}", headers={"Host": "127.0.0.1:5800"})
    text = page.get_data(as_text=True)
    assert page.status_code == 200 and "Set-Cookie" not in page.headers
    assert UI_TOKEN not in text and str(tmp_path) not in text
    # The page asks for the paths its form starts with.
    status = client.get("/api/status", headers=GOOD_HOST)
    assert status.get_json()["default_root"] == str(tmp_path)
    assert "Set-Cookie" not in status.headers


def test_the_page_sends_every_request_with_the_token():
    """A bare fetch, an EventSource or an opened /api address sends no token."""
    template = Path(__file__).resolve().parent.parent / "web" / "templates" / "index.html"
    script = template.read_text(encoding="utf-8")
    assert script.count("fetch(") == 1 and "'X-Audit-Token'" in script
    assert "new EventSource" not in script
    assert "'/api/" not in "".join(re.findall(r"(?:window\.open|location(?:\.href)?\s*=)[^\n]*", script))


def test_the_version_shown_is_the_newest_in_the_changelog():
    """AUDIT_TOOL_STANDARDS.md 10.4: they are raised together."""
    from web import app as web_app
    changelog = web_app.CHANGELOG_PATH.read_text(encoding="utf-8")
    assert re.search(r"^## \[(\d[^\]]*)\]", changelog, re.M).group(1) == web_app.VERSION


def test_each_start_makes_a_new_token():
    def token() -> str:
        run = subprocess.run(
            [sys.executable, "-c", "from web import app; print(app._UI_TOKEN)"],
            cwd=Path(__file__).resolve().parent.parent, capture_output=True, text=True,
            timeout=60, check=True)
        return run.stdout.strip()

    first = token()
    assert len(first) >= 43 and first != token()
