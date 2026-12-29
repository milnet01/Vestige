# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""CVE verdicts and CVE lookups: unknown and failed are never reported as clean."""

from __future__ import annotations

import io
import json
import urllib.error
from datetime import datetime, timedelta, timezone
from pathlib import Path
from unittest.mock import patch

import pytest

from lib import tier5_nvd, tier5_research
from lib.config import Config
from lib.tier5_nvd import (CVEResult, cve_affects_version, parse_semver,
                           run_nvd_queries, version_in_range)


def _cve(criteria_version: str, **bounds: str) -> dict:
    match = {"vulnerable": True,
             "criteria": f"cpe:2.3:a:v:p:{criteria_version}:*:*:*:*:*:*:*", **bounds}
    return {"configurations": [{"nodes": [{"cpeMatch": [match]}]}]}


class _Body(io.BytesIO):
    def __enter__(self):
        return self

    def __exit__(self, *exc):
        return False


def _body(data: dict) -> _Body:
    return _Body(json.dumps(data).encode())


def _http(code: int) -> urllib.error.HTTPError:
    return urllib.error.HTTPError("u", code, "no", {}, None)


NVD = {"nvd": {"enabled": True, "dependencies": [{"name": "glfw", "version": "3.4"}]}}
TTL = timedelta(days=7)


@pytest.fixture(autouse=True)
def _no_network(monkeypatch):
    monkeypatch.delenv("NVD_API_KEY", raising=False)
    monkeypatch.setattr(tier5_nvd.time, "sleep", lambda s: None)

    def refuse(*a, **k):
        raise AssertionError("a test reached the network")

    monkeypatch.setattr(tier5_nvd.urllib.request, "urlopen", refuse)


class TestVerdicts:
    def test_all_versions_wildcard_is_affected(self):
        assert cve_affects_version(_cve("*"), "3.4") is True

    @pytest.mark.parametrize("version", ["-", "docking", ""])
    def test_undecidable_cpe_version_is_unknown(self, version):
        assert cve_affects_version(_cve(version), "3.4") is None

    def test_unparseable_bound_that_nothing_excludes_is_unknown(self):
        assert version_in_range((3, 4), end_excluding="next") is None

    def test_one_unknown_range_outranks_an_unaffected_one(self):
        cve = _cve("*", versionEndExcluding="2.0")
        cve["configurations"] += _cve("-")["configurations"]
        assert cve_affects_version(cve, "3.4") is None

    def test_range_starting_at_a_short_pin_includes_it(self):
        assert cve_affects_version(_cve("*", versionStartIncluding="3.4.0"), "3.4") is True

    def test_short_pin_equals_long_exact_version(self):
        assert cve_affects_version(_cve("3.4.0"), "3.4") is True

    @pytest.mark.parametrize("text, expected", [
        ("1.0.0-rc1", (1, 0, 0)), ("2.3.4+build5", (2, 3, 4)),
        ("VER-2-13-3", (2, 13, 3)), ("2_13_3", (2, 13, 3)),
        ("v1.91.5-docking", (1, 91, 5)),
    ])
    def test_suffixes_are_dropped(self, text, expected):
        assert parse_semver(text) == expected

    def test_unknown_is_labelled_as_needing_a_look(self):
        title = CVEResult(cve_id="CVE-1", affects_pinned=None,
                          pinned_version="3.4").to_dict()["title"]
        assert title.startswith("[CHECK: unknown for 3.4]")


class TestFailedLookup:
    @pytest.mark.parametrize("error", [
        _http(500), urllib.error.URLError("down"), TimeoutError("slow")])
    def test_failure_is_an_error_and_is_not_cached(self, tmp_path: Path, monkeypatch, error):
        def fail(*a, **k):
            raise error

        monkeypatch.setattr(tier5_nvd.urllib.request, "urlopen", fail)
        results = run_nvd_queries(NVD, tmp_path, TTL)
        assert results[0].error
        assert list(tmp_path.glob("nvd_*.json")) == []

    def test_rate_limit_is_retried(self, tmp_path: Path, monkeypatch):
        replies = [_http(429), _body({"vulnerabilities": []})]

        def reply(*a, **k):
            r = replies.pop(0)
            if isinstance(r, Exception):
                raise r
            return r

        monkeypatch.setattr(tier5_nvd.urllib.request, "urlopen", reply)
        results = run_nvd_queries(NVD, tmp_path, TTL)
        assert not results[0].error and replies == []

    def test_reply_without_a_vulnerability_list_is_an_error(self, tmp_path: Path, monkeypatch):
        monkeypatch.setattr(tier5_nvd.urllib.request, "urlopen",
                            lambda *a, **k: _body({"message": "busy"}))
        assert run_nvd_queries(NVD, tmp_path, TTL)[0].error

    def test_a_cut_off_answer_is_reported_as_a_gap(self, tmp_path: Path, monkeypatch):
        monkeypatch.setattr(tier5_nvd.urllib.request, "urlopen",
                            lambda *a, **k: _body({"totalResults": 40, "vulnerabilities": []}))
        for _ in range(2):  # the second run is served from the cache
            config = Config(raw={}, root=tmp_path)
            run_nvd_queries(NVD, tmp_path, TTL, config.add_gap)
            assert [(g.failed, "40" in g.reason) for g in config.gaps] == [(False, True)]

    def test_a_failed_lookup_is_reported_as_a_failed_gap(self, tmp_path: Path, monkeypatch):
        def refuse(*a, **k):
            raise _http(404)

        monkeypatch.setattr(tier5_nvd.urllib.request, "urlopen", refuse)
        config = Config(raw={}, root=tmp_path)
        run_nvd_queries(NVD, tmp_path, TTL, config.add_gap)
        assert [(g.check, g.failed, "glfw" in g.reason) for g in config.gaps] == [
            ("CVE lookup", True, True)]

    @pytest.mark.parametrize("stamp", [
        (datetime.now(timezone.utc) + timedelta(days=30)).isoformat(),
        datetime.now().isoformat(),  # written by an older version: no zone
    ])
    def test_future_or_zoneless_cache_is_stale(self, tmp_path: Path, monkeypatch, stamp):
        monkeypatch.setattr(tier5_nvd.urllib.request, "urlopen",
                            lambda *a, **k: _body({"vulnerabilities": []}))
        run_nvd_queries(NVD, tmp_path, TTL)
        cache = next(tmp_path.glob("nvd_*.json"))
        data = json.loads(cache.read_text())
        data["timestamp"] = stamp
        cache.write_text(json.dumps(data))
        assert not run_nvd_queries(NVD, tmp_path, TTL)[0].cached


class TestNvdWithoutWebSearch:
    def _config(self, tmp_path: Path) -> Config:
        return Config(raw={"research": {"enabled": True, "cache_dir": "c", **NVD}},
                      root=tmp_path)

    def test_nvd_runs_without_the_search_library(self, tmp_path: Path, monkeypatch):
        monkeypatch.setattr(tier5_research, "HAS_DDGS", False)
        monkeypatch.setattr(tier5_nvd.urllib.request, "urlopen",
                            lambda *a, **k: _body({"vulnerabilities": []}))
        config = self._config(tmp_path)
        results = tier5_research.run(config)
        assert "NVD: glfw@3.4" in [r.query for r in results]
        assert any(g.check == "web search" and not g.failed for g in config.gaps)

    def test_nvd_runs_with_no_web_queries(self, tmp_path: Path, monkeypatch):
        monkeypatch.setattr(tier5_research, "HAS_DDGS", True)
        monkeypatch.setattr("lib.tier5_improvements.get_improvement_queries", lambda c: [])
        monkeypatch.setattr("lib.tier5_improvements.get_security_queries", lambda c: [])
        monkeypatch.setattr(tier5_nvd.urllib.request, "urlopen",
                            lambda *a, **k: _body({"vulnerabilities": []}))
        assert [r.query for r in tier5_research.run(self._config(tmp_path))] == ["NVD: glfw@3.4"]

    def test_an_empty_web_answer_is_not_cached(self, tmp_path: Path):
        with patch("lib.tier5_research.DDGS", create=True) as ddgs:
            ddgs.return_value.text.return_value = []
            tier5_research._search_with_cache("q", tmp_path, TTL, 3)
        assert list(tmp_path.glob("*.json")) == []
