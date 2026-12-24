# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""The web page's esc() must be safe inside value="..." attributes."""

from __future__ import annotations

import json
import re
import shutil
import subprocess
from pathlib import Path

import pytest

TEMPLATE = Path(__file__).resolve().parent.parent / "web" / "templates" / "index.html"

# A stand-in for the browser: textContent then innerHTML escapes & < > only,
# which is what a real element does.
HARNESS = """
const document = { createElement: () => ({
  set textContent(v) { this._t = String(v); },
  get innerHTML() {
    return this._t.replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
  } }) };
%s
process.stdout.write(esc(process.argv[1]));
"""


def _esc_source() -> str:
    text = TEMPLATE.read_text(encoding="utf-8")
    m = re.search(r"function esc\(s\)\{.*?\n(?:\}|(?=function ))", text, re.S)
    if m is None:
        m = re.search(r"function esc\(s\)\{[^\n]*\}", text)
    assert m is not None
    return m.group(0)


@pytest.mark.skipif(shutil.which("node") is None, reason="node not installed")
def test_esc_escapes_quotes():
    payload = '" onfocus="alert(1)" x=\'y'
    out = subprocess.run(
        ["node", "-e", HARNESS % _esc_source(), "--", payload],
        capture_output=True, text=True, check=True,
    ).stdout
    assert '"' not in out
    assert "'" not in out
    assert "&quot;" in out and "&#39;" in out


def _js_function(name: str) -> str:
    """The source of one top-level function in the page, by brace matching."""
    text = TEMPLATE.read_text(encoding="utf-8")
    m = re.search(r"(?:async )?function " + name + r"\(", text)
    assert m is not None, name
    depth, i = 0, text.index("{", m.end())
    for j in range(i, len(text)):
        depth += {"{": 1, "}": -1}.get(text[j], 0)
        if depth == 0:
            return text[m.start():j + 1]
    raise AssertionError(name)


# A page with one element per selector; innerHTML is kept as written.
PAGE = """
const els = {};
const $ = s => (els[s] ||= { innerHTML: '', querySelectorAll: () => [] });
const window = { open: () => {} };
%s
%s
(async () => { await (%s); process.stdout.write(els[%s].innerHTML); })();
"""


def _render(call: str, tab: str, *functions: str) -> str:
    src = "\n".join(_js_function(f) for f in functions)
    return subprocess.run(
        ["node", "-e", PAGE % (HARNESS.split("%s")[0], src, call, repr(tab))],
        capture_output=True, text=True, check=True,
    ).stdout


EVIL = '<img src=x onerror=alert(1)>'


@pytest.mark.skipif(shutil.which("node") is None, reason="node not installed")
def test_stats_tab_escapes_names_from_the_scanned_tree():
    ad = {"gpu_resource_classes": [{"class": EVIL, "file": EVIL, "status": "BAD"}],
          "event_lifecycle": [{"file": EVIL, "status": "LEAK", "subscribes": 1, "unsubscribes": 0}],
          "deferred_markers_by_subsystem": {EVIL: 2},
          "uniform_sync": {"declared_not_set": [EVIL], "set_not_declared": [EVIL]},
          "include_analysis": {"heavy_headers": [EVIL], "circular_pairs": [[EVIL, EVIL]],
                               "order_violations": [{"file": EVIL, "line": 1, "include": EVIL}]},
          "complexity": {"hotspots": [{"name": EVIL, "file": EVIL, "line": 1, "complexity": 9}]}}
    out = _render("renderStats(%s)" % json.dumps(ad), "#tab-stats", "renderStats", "esc")
    assert "<img" not in out


@pytest.mark.skipif(shutil.which("node") is None, reason="node not installed")
def test_history_tab_puts_no_file_name_in_script():
    name = "AUTOMATED_AUDIT_REPORT_');alert(1);('.md"
    fetch = ("const fetch = async () => ({ json: async () => "
             "({ reports: [{ filename: %s, modified: 0, size: 1 }] }) });" % json.dumps(name))
    out = _render("(()=>{ %s; return loadHistory(); })()" % fetch.replace("const fetch", "globalThis.fetch"),
                  "#tab-history", "loadHistory", "esc")
    assert "onclick" not in out
    assert "alert" in out          # the name is still shown, as text


@pytest.mark.skipif(shutil.which("node") is None, reason="node not installed")
def test_research_tab_links_only_web_addresses():
    research = [{"query": "q", "results": [
        {"title": "bad", "url": "javascript:alert(1)", "snippet": ""},
        {"title": "good", "url": "https://example.com/a", "snippet": ""}]}]
    out = _render("renderResearch(%s)" % json.dumps(research), "#tab-research", "renderResearch", "esc")
    assert 'href="javascript' not in out
    assert 'href="https://example.com/a"' in out
