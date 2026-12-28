# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""Tier 5: NVD (National Vulnerability Database) API integration for CVE queries."""

from __future__ import annotations

import hashlib
import json
import logging
import os
import re
import time
import urllib.error
import urllib.parse
import urllib.request
from dataclasses import dataclass
from datetime import timedelta
from pathlib import Path
from typing import Any, Callable

from .findings import ResearchResult
from .utils import cache_is_fresh, utc_stamp

log = logging.getLogger("audit")

NVD_API_URL = "https://services.nvd.nist.gov/rest/json/cves/2.0"


# Versions as they appear in FetchContent GIT_TAGs and NVD CPE strings:
# "3.4", "v2.9.4", "VER-2-13-3" (FreeType), "2_13_3".
_VERSION_RE = re.compile(r"\d+(?:[._]\d+)*")


def parse_semver(s: str | None) -> tuple[int, ...] | None:
    """Normalise a version string to a tuple of ints for comparison.

    Returns None when there is no number in it (branch names such as
    "master" or "docking", and "-"). The parse takes the first run of
    numbers joined by "." or "_", so a pre-release or build suffix
    ("1.0.0-rc1", "2.3.4+build5") is dropped. The "VER-2-13-3" tag form
    uses dashes as separators.
    """
    if not s:
        return None
    text = s.strip().lstrip("vV")
    if text.startswith("ER-"):
        text = text[3:].replace("-", ".")
    match = _VERSION_RE.search(text)
    if not match:
        return None
    return tuple(int(t) for t in re.split(r"[._]", match.group()))


def _compare(a: tuple[int, ...], b: tuple[int, ...]) -> int:
    """-1, 0 or 1; a missing trailing part counts as zero (3.4 == 3.4.0)."""
    width = max(len(a), len(b))
    a += (0,) * (width - len(a))
    b += (0,) * (width - len(b))
    return (a > b) - (a < b)


def version_in_range(
    pinned: tuple[int, ...],
    start_including: str | None = None,
    start_excluding: str | None = None,
    end_including: str | None = None,
    end_excluding: str | None = None,
    exact: str | None = None,
) -> bool | None:
    """Say whether *pinned* falls inside the NVD-shaped version range.

    True = affected, False = not affected, None = cannot tell.

    NVD cpeMatch nodes use four optional bounds (versionStart/End
    Including/Excluding), plus the version field of the CPE string itself,
    passed as ``exact``. ``exact`` is read only when no bound is set: "*"
    then means every version, and "-" or anything unreadable is unknown.
    With bounds, a readable bound that excludes *pinned* decides; otherwise
    an unreadable bound makes the answer unknown.
    """
    bounds = [
        (start_including, lambda c: c >= 0),
        (start_excluding, lambda c: c > 0),
        (end_including, lambda c: c <= 0),
        (end_excluding, lambda c: c < 0),
    ]
    present = [(parse_semver(text), inside) for text, inside in bounds if text]
    if present:
        undecided = False
        for bound, inside in present:
            if bound is None:
                undecided = True
            elif not inside(_compare(pinned, bound)):
                return False
        return None if undecided else True

    if exact == "*":
        return True
    exact_parsed = parse_semver(exact)
    if exact_parsed is None:
        return None
    return _compare(pinned, exact_parsed) == 0


def _extract_cpe_version(criteria: str) -> str:
    """Pull field 5 (version) out of a CPE 2.3 URI string.

    CPE 2.3 URIs have a fixed 13-field colon-separated structure:
    ``cpe:2.3:{part}:{vendor}:{product}:{version}:...``. We tolerate
    malformed strings by returning an empty string — the caller treats
    that the same as "no exact version supplied".
    """
    try:
        parts = criteria.split(":")
        # Field 5 is the version field (0-indexed in Python).
        return parts[5] if len(parts) > 5 else ""
    except (AttributeError, IndexError):
        return ""


def cve_affects_version(
    cve_dict: dict,
    pinned_version: str | None,
) -> bool | None:
    """Decide whether *pinned_version* is affected by this CVE.

    Returns:
        - ``True``  — at least one ``vulnerable`` cpeMatch range covers
          the pinned version.
        - ``False`` — every vulnerable range was read and none covers it.
        - ``None``  — cannot determine (no pinned version, no vulnerable
          cpeMatch, or a range that cannot be read).

    This three-state return is deliberate. Surfacing "False" for a
    keyword-matched CVE that doesn't actually affect the pinned version
    is the whole point of D6; but conflating False with None (the
    "couldn't tell" case) would mask missing-data situations and let a
    potentially-relevant CVE slip past review unflagged.
    """
    pinned = parse_semver(pinned_version)
    if pinned is None:
        return None

    configs = cve_dict.get("configurations", [])
    if not configs:
        return None

    verdicts: list[bool | None] = []
    for cfg in configs:
        for node in cfg.get("nodes", []):
            for m in node.get("cpeMatch", []):
                if not m.get("vulnerable", False):
                    continue
                verdicts.append(version_in_range(
                    pinned,
                    start_including=m.get("versionStartIncluding"),
                    start_excluding=m.get("versionStartExcluding"),
                    end_including=m.get("versionEndIncluding"),
                    end_excluding=m.get("versionEndExcluding"),
                    exact=_extract_cpe_version(m.get("criteria", "")),
                ))

    if True in verdicts:
        return True
    if not verdicts or None in verdicts:
        return None
    return False


@dataclass
class CVEResult:
    """A single CVE from the NVD.

    D6 (2.3.0): ``affects_pinned`` tags whether a project-specific
    pinned version falls into the CVE's affected-version range.
    ``None`` is the "unknown" state (no pinned version supplied, no
    parseable CPE config); ``True``/``False`` are confident verdicts.
    ``pinned_version`` is the version string we compared against, kept
    for rendering in the title prefix so a reviewer sees *what* was
    matched, not just that a match happened.
    """
    cve_id: str = ""
    description: str = ""
    published: str = ""
    base_score: float | None = None
    severity: str = ""
    affects_pinned: bool | None = None
    pinned_version: str = ""

    def to_dict(self) -> dict[str, Any]:
        # The verdict leads the title, so it shows up in every report
        # without renderer changes. Unknown is labelled too: it needs a
        # look, not to be read as clean.
        if self.affects_pinned is False and self.pinned_version:
            tag = f"[unaffected@{self.pinned_version}] "
        elif self.affects_pinned is True and self.pinned_version:
            tag = f"[AFFECTS PINNED {self.pinned_version}] "
        elif self.pinned_version:
            tag = f"[CHECK: unknown for {self.pinned_version}] "
        else:
            tag = "[CHECK: no pinned version] "
        return {
            "title": f"{tag}{self.cve_id} (CVSS: {self.base_score or 'N/A'}, {self.severity})",
            "url": f"https://nvd.nist.gov/vuln/detail/{self.cve_id}",
            "snippet": self.description[:200],
            "affects_pinned": self.affects_pinned,
            "pinned_version": self.pinned_version,
        }


class NvdError(Exception):
    """An NVD query got no usable answer, so nothing is known."""


# NVD allows a rolling 30-second window and answers 429, 403 or 503 when it
# is full.
_RETRY_CODES = (403, 429, 503)
_RETRY_DELAY_S = 31.0
_MAX_ATTEMPTS = 3

# Bounds memory against a compromised upstream; a reply is normally <1 MB.
_MAX_NVD_BODY_BYTES = 16 * 1024 * 1024


def _fetch(req: urllib.request.Request, keyword: str) -> dict:
    """The parsed reply to ``req``, or NvdError."""
    for attempt in range(1, _MAX_ATTEMPTS + 1):
        try:
            # The only URL is NVD_API_URL, a fixed https address.
            # nosemgrep: python.lang.security.audit.dynamic-urllib-use-detected.dynamic-urllib-use-detected
            with urllib.request.urlopen(req, timeout=30) as response:  # noqa: S310  # nosec B310
                body = response.read(_MAX_NVD_BODY_BYTES + 1)
            if len(body) > _MAX_NVD_BODY_BYTES:
                raise NvdError(f"reply larger than {_MAX_NVD_BODY_BYTES} bytes")
            data = json.loads(body)
        except urllib.error.HTTPError as e:
            if e.code in _RETRY_CODES and attempt < _MAX_ATTEMPTS:
                log.warning("NVD HTTP %d for '%s' — retrying in %.0fs",
                            e.code, keyword, _RETRY_DELAY_S)
                time.sleep(_RETRY_DELAY_S)
                continue
            raise NvdError(f"HTTP {e.code}") from e
        except (OSError, ValueError) as e:
            raise NvdError(str(e)) from e
        if not isinstance(data, dict) or not isinstance(data.get("vulnerabilities"), list):
            raise NvdError("reply carries no vulnerability list")
        return data
    raise NvdError("no reply")  # not reached: the last attempt returns or raises


class CVEList(list):
    """The CVEs a query returned, and how many NVD says match it."""
    total: int = 0


def query_nvd(
    keyword: str,
    max_results: int = 5,
    api_key: str | None = None,
    pinned_version: str | None = None,
) -> CVEList:
    """Query NVD API 2.0 for CVEs matching keyword.

    Raises NvdError when NVD gives no usable answer: an empty list means NVD
    answered and nothing matched.

    Each returned CVE is checked with :func:`cve_affects_version` against
    ``pinned_version``; the result is ``CVEResult.affects_pinned``.
    """
    params = {
        "keywordSearch": keyword,
        "resultsPerPage": str(max_results),
    }
    url = f"{NVD_API_URL}?{urllib.parse.urlencode(params)}"

    req = urllib.request.Request(url)  # noqa: S310 (fixed https URL)
    req.add_header("User-Agent", "AuditTool/1.0")
    if api_key:
        req.add_header("apiKey", api_key)

    try:
        data = _fetch(req, keyword)
    except NvdError as e:
        log.warning("NVD API query failed for '%s': %s", keyword, e)
        raise

    results = CVEList()
    total = data.get("totalResults")
    results.total = total if isinstance(total, int) else len(data["vulnerabilities"])
    for vuln in data["vulnerabilities"]:
        cve = vuln.get("cve", {})

        # Description (English)
        desc = ""
        for d in cve.get("descriptions", []):
            if d.get("lang") == "en":
                desc = d.get("value", "")
                break

        # CVSS score (try v3.1, v3.0, then v2)
        score = None
        severity = ""
        metrics = cve.get("metrics", {})
        for cvss_key in ("cvssMetricV31", "cvssMetricV30", "cvssMetricV2"):
            cvss_list = metrics.get(cvss_key, [])
            if cvss_list:
                cvss_data = cvss_list[0].get("cvssData", {})
                score = cvss_data.get("baseScore")
                severity = cvss_data.get("baseSeverity", "")
                break

        # D6: compute affects_pinned from the CVE's configurations.
        # cve_affects_version handles the None (unknown) case when no
        # pinned_version was supplied.
        affects = cve_affects_version(cve, pinned_version)

        results.append(CVEResult(
            cve_id=cve.get("id", ""),
            description=desc[:300],
            published=cve.get("published", "")[:10],
            base_score=score,
            severity=severity,
            affects_pinned=affects,
            pinned_version=pinned_version or "",
        ))

    # Sort affects_pinned=True first, then unknown (None), then False.
    # Secondary sort by CVSS score descending so the most severe
    # affects-pinned CVE leads the list. None < number comparisons
    # would raise in Python 3, so coerce missing scores to 0.
    def _sort_key(c: CVEResult) -> tuple[int, float]:
        rank = {True: 0, None: 1, False: 2}[c.affects_pinned]
        return (rank, -(c.base_score or 0.0))

    results.sort(key=_sort_key)
    return results


def _resolve_api_key(nvd_config: dict) -> str | None:
    """Resolve the NVD API key from config or environment variable.

    Checks config ``api_key`` first, then falls back to the environment
    variable named by ``api_key_env`` (default ``NVD_API_KEY``).

    Emits a warning if ``api_key`` is a literal in the YAML — committing a
    key to the repo is a credential-leak vector (a committed key is a leaked key).

    Shape-validates the resolved key: refuses keys with
    characters that could CRLF-inject the request header.
    """
    key = nvd_config.get("api_key")
    if key:
        log.warning(
            "NVD api_key is set as a literal in audit_config.yaml — this is a "
            "credential-leak risk. Set it to null and use the NVD_API_KEY env "
            "var instead."
        )
    else:
        env_var = nvd_config.get("api_key_env", "NVD_API_KEY")
        key = os.environ.get(env_var)

    if key and not _API_KEY_SHAPE.fullmatch(key):
        log.warning(
            "NVD api_key has unexpected shape (CRLF / non-alphanumeric?) — "
            "ignoring and falling back to unauthenticated requests."
        )
        return None
    return key


# NVD issues UUID-style keys: 36 chars, hex with dashes. Be slightly
# permissive in case the format evolves, but reject anything that could
# inject into an HTTP header (\r\n, spaces, control chars).
_API_KEY_SHAPE = re.compile(r"^[A-Za-z0-9-]{16,64}$")


def _validate_api_key(api_key: str) -> bool:
    """Make a single lightweight test query to verify authenticated access.

    Returns ``True`` if the key is accepted (HTTP 200), ``False`` otherwise.
    """
    params = {"keywordSearch": "test", "resultsPerPage": "1"}
    url = f"{NVD_API_URL}?{urllib.parse.urlencode(params)}"
    req = urllib.request.Request(url)  # noqa: S310 (fixed https URL)
    req.add_header("User-Agent", "AuditTool/1.0")
    req.add_header("apiKey", api_key)
    try:
        # Context-managed: the response was previously bound and never closed,
        # leaking the socket until GC.
        # nosemgrep: python.lang.security.audit.dynamic-urllib-use-detected.dynamic-urllib-use-detected
        with urllib.request.urlopen(req, timeout=15):  # noqa: S310  # nosec B310
            log.info("NVD API key validated — authenticated access confirmed")
        return True
    except urllib.error.HTTPError as e:
        log.warning("NVD API key validation failed (HTTP %d) — falling back to unauthenticated", e.code)
        return False
    except (urllib.error.URLError, OSError) as e:
        # The error names the failed connection, never the key.
        # nosemgrep: python.lang.security.audit.logging.logger-credential-leak.python-logger-credential-disclosure
        log.warning("NVD API key validation failed (%s) — falling back to unauthenticated", e)
        return False


def run_nvd_queries(
    config_research: dict,
    cache_dir: Path,
    cache_ttl: timedelta,
    add_gap: Callable[..., None] | None = None,
) -> list[ResearchResult]:
    """Run NVD queries for configured dependencies. Returns ResearchResult list.

    A failed query returns a result with ``error`` set and is not cached.
    ``add_gap`` (``Config.add_gap``) records failures and cut-off answers.
    """
    def gap(reason: str, failed: bool = True) -> None:
        if add_gap is not None:
            add_gap(5, "CVE lookup", reason, failed)

    nvd_config = config_research.get("nvd", {})
    if not nvd_config.get("enabled", False):
        return []

    # Resolve API key: config value, then environment variable
    api_key = _resolve_api_key(nvd_config)

    # Validate the key if present
    if api_key:
        if not _validate_api_key(api_key):
            api_key = None  # Fall back to unauthenticated
    else:
        log.info("NVD: no API key configured — using unauthenticated rate limits")

    # Rate limit delay: 0.6s with key (safely under 50 req/30s), 7.0s without
    rate_delay = 0.6 if api_key else 7.0

    dependencies = nvd_config.get("dependencies", [])
    max_results = config_research.get("max_results_per_query", 5)

    if not dependencies:
        return []

    log.info("NVD: querying %d dependencies (authenticated=%s, delay=%.1fs)",
             len(dependencies), bool(api_key), rate_delay)
    cache_dir.mkdir(parents=True, exist_ok=True)

    results: list[ResearchResult] = []

    for dep in dependencies:
        # D6 (2.3.0): a dep can be either a bare string (legacy,
        # name-only) or a dict {name, version} that narrows CVE results
        # to those actually affecting the pinned version. Reject
        # malformed entries without crashing the whole tier.
        if isinstance(dep, str):
            dep_name = dep
            pinned_version: str | None = None
        elif isinstance(dep, dict):
            dep_name = str(dep.get("name", "")).strip()
            pinned_version_raw = dep.get("version")
            pinned_version = str(pinned_version_raw) if pinned_version_raw else None
        else:
            log.warning("NVD: skipping malformed dependency entry: %r", dep)
            gap(f"malformed dependency entry not looked up: {dep!r}")
            continue

        if not dep_name:
            log.warning("NVD: skipping dependency with empty name: %r", dep)
            gap(f"dependency with no name not looked up: {dep!r}")
            continue

        # Cache key includes the version so the same dep at different
        # pinned versions caches separately (otherwise a version bump
        # would return a stale affects_pinned verdict).
        cache_ident = f"{dep_name}@{pinned_version}" if pinned_version else dep_name
        query = f"NVD: {cache_ident}"
        cache_file = cache_dir / f"nvd_{hashlib.sha256(cache_ident.encode()).hexdigest()[:16]}.json"

        def record(found: list, total: int, cached: bool) -> None:
            results.append(ResearchResult(query=query, results=found, cached=cached))
            if total > len(found):
                gap(f"{cache_ident}: read {len(found)} of {total} matching CVEs "
                    "(raise research.max_results_per_query to read more)", False)

        # Check cache. An entry without "total" predates failures being
        # kept out of the cache, so its empty answer proves nothing.
        if cache_file.exists():
            try:
                cached = json.loads(cache_file.read_text())
                if "total" in cached and cache_is_fresh(cached.get("timestamp"), cache_ttl):
                    log.debug("NVD cache hit: %s", cache_ident)
                    record(cached.get("results", []), int(cached["total"]), True)
                    continue
            except (OSError, AttributeError, TypeError, ValueError):
                pass

        # Live query
        try:
            cves = query_nvd(
                dep_name,
                max_results=max_results,
                api_key=api_key,
                pinned_version=pinned_version,
            )
        except NvdError as e:
            gap(f"{cache_ident}: {e}")
            results.append(ResearchResult(query=query, error=str(e)))
            time.sleep(rate_delay)
            continue

        formatted = [c.to_dict() for c in cves]
        total = getattr(cves, "total", len(formatted))

        # Cache
        cache_data = {
            "query": cache_ident,
            "timestamp": utc_stamp(),
            "total": total,
            "results": formatted,
        }
        try:
            cache_file.write_text(json.dumps(cache_data, indent=2))
        except OSError:
            pass

        record(formatted, total, False)
        time.sleep(rate_delay)

    cached_count = sum(1 for r in results if r.cached)
    log.info("NVD: %d results (%d cached, %d fresh)",
             len(results), cached_count, len(results) - cached_count)

    return results
