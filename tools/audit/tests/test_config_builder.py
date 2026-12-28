# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""The web UI's Config builder saves what it shows and keeps the rest (3D_E-1677)."""

from __future__ import annotations

import json
import re
import shutil
import subprocess
from pathlib import Path

import pytest
import yaml

from lib.config import DEFAULTS, _deep_merge
from lib.config_builder import SETTINGS, ConfigEditError, apply_settings, builder_view

AUDIT_ROOT = Path(__file__).resolve().parent.parent
PAGE = (AUDIT_ROOT / "web" / "templates" / "index.html").read_text(encoding="utf-8")
PROJECT_CONFIG = (AUDIT_ROOT / "audit_config.yaml").read_text(encoding="utf-8")


BUILD_CMD_LINE = next(line for line in PROJECT_CONFIG.splitlines()
                      if line.startswith("  build_cmd:"))
BUILD_CMD = yaml.safe_load(PROJECT_CONFIG)["build"]["build_cmd"]


# ---------------------------------------------------------------------------
# Editing the file's text
# ---------------------------------------------------------------------------

def test_changing_one_setting_changes_only_its_line():
    changed = apply_settings(PROJECT_CONFIG, {"build_cmd": 'make "all" # fast'})
    before, after = PROJECT_CONFIG.splitlines(), changed.splitlines()
    assert len(before) == len(after)
    different = [(b, a) for b, a in zip(before, after, strict=True) if a != b]
    assert different == [(BUILD_CMD_LINE, r'  build_cmd: "make \"all\" # fast"')]


def test_saving_what_the_file_already_says_changes_nothing():
    shown = builder_view(yaml.safe_load(PROJECT_CONFIG))["settings"]
    assert apply_settings(PROJECT_CONFIG, shown) == PROJECT_CONFIG


LAYOUTS = {
    "empty": "",
    "only a comment": "# notes",
    "no last newline": "project:\n  name: A  # kept",
    "section with comments after it": (
        "# top\nbuild:\n  # about the command\n  build_cmd: make  # kept\n\n"
        "# -- next section --\ntiers: [1, 2]\n"),
    "value left out": "build:\n  build_cmd:  # none yet\n  test_cmd:\ntiers: [1]\n",
    "command of several lines": (
        "build:\n  build_cmd: |\n    a\n    b\n\n  # about tests\n  test_cmd: >-\n    c\n    d\n# end\n"),
    "flow style": "build: {build_cmd: make, system: x}  # kept\ntier4: {}\nresearch: {nvd: {}}\n",
    "list last in its section": "project:\n  source_dirs:\n    - a/\n    # why b\n    - b/\n# end\ntiers: [1]\n",
    "sections indented by four": "tier4:\n    complexity:\n        threshold: 9 # kept\n",
    "Windows line ends": "project:\r\n  name: A # kept\r\nbuild:\r\n  system: x\r\n",
    "repeated key": "build: {system: a}\nbuild:\n  build_cmd: one\n",
}
NEW_VALUES = {
    "name": "Café: \"x\"", "language": "rust", "build_cmd": "a && b # c", "test_cmd": "t",
    "cppcheck": False, "clang_tidy": True, "uniform_analysis": False,
    "include_analysis": False, "complexity": False, "function_complexity": 31,
    "large_file_lines": 777, "research": False, "nvd": True,
}


@pytest.mark.parametrize("text", LAYOUTS.values(), ids=LAYOUTS.keys())
def test_every_setting_can_be_saved_in_every_layout(text):
    assert set(NEW_VALUES) == set(SETTINGS)
    expected = yaml.safe_load(text) or {}
    for name, value in NEW_VALUES.items():
        path = SETTINGS[name].path
        nested = value
        for key in reversed(path):
            nested = {key: nested}
        expected = _deep_merge(expected, nested)

    changed = apply_settings(text, NEW_VALUES)
    assert yaml.safe_load(changed) == expected
    comments = [line[line.index("#"):] for line in text.splitlines() if "#" in line]
    position = 0
    for comment in comments:                 # all there, in their order
        position = changed.index(comment, position) + len(comment)
    if "\r\n" in text:
        assert changed.count("\n") == changed.count("\r\n")


def test_an_emptied_command_is_saved_as_none():
    changed = apply_settings("build:\n  test_cmd: make test\n", {"test_cmd": " "})
    assert yaml.safe_load(changed) == {"build": {"test_cmd": None}}


@pytest.mark.parametrize("text", [
    "build: &b\n  build_cmd: make\nother: *b\n",       # would change "other" too
    "build: make\n",                                    # not a section
    "build:\n  build_cmd: &cmd make\n  test_cmd: *cmd\n",
])
def test_a_file_the_builder_cannot_edit_safely_is_refused(text):
    with pytest.raises(ConfigEditError, match="Edit Raw YAML"):
        apply_settings(text, {"build_cmd": "ninja"})


@pytest.mark.parametrize("settings", [
    {"nonsense": 1}, {"name": 5}, {"cppcheck": "yes"}, {"function_complexity": None},
    {"function_complexity": True}, {"large_file_lines": 0}, {"large_file_lines": 1.5}])
def test_values_of_the_wrong_kind_are_refused(settings):
    with pytest.raises(ConfigEditError):
        apply_settings("tiers: [1]\n", settings)


def test_the_view_shows_the_defaults_a_run_would_use():
    settings = builder_view({"build": {"build_cmd": "mine"}})["settings"]
    assert settings["build_cmd"] == "mine"
    assert settings["large_file_lines"] == DEFAULTS["tier4"]["complexity_threshold"]
    assert settings["nvd"] is DEFAULTS["research"]["nvd"]["enabled"]


# ---------------------------------------------------------------------------
# The endpoints
# ---------------------------------------------------------------------------

@pytest.fixture
def root(tmp_path, monkeypatch):
    pytest.importorskip("flask")
    from web import app as web_app
    monkeypatch.setattr(web_app, "DEFAULT_ROOT", str(tmp_path))
    return tmp_path


@pytest.fixture
def client(root):
    from tests.test_web_app import _ui_client
    from web import app as web_app
    return _ui_client(web_app)


def test_builder_shows_the_file_and_saves_into_it(client, root):
    config = root / "audit_config.yaml"
    config.write_bytes(PROJECT_CONFIG.encode())
    shown = client.get(f"/api/config/settings?path={config}").get_json()
    assert shown["exists"] is True
    assert shown["builder"]["settings"]["build_cmd"] == BUILD_CMD

    response = client.put("/api/config/settings", json={
        "path": str(config), "project_root": str(root), "settings": {"build_cmd": "ninja"}})
    assert response.status_code == 200, response.get_data(as_text=True)
    assert config.read_bytes().decode() == PROJECT_CONFIG.replace(
        BUILD_CMD_LINE, '  build_cmd: "ninja"')
    assert (root / "audit_config.yaml.bak").read_bytes().decode() == PROJECT_CONFIG


def test_a_new_config_holds_detection_and_the_edited_settings(client, root):
    (root / "setup.py").write_text("")
    config = root / "audit_config.yaml"
    assert client.get(f"/api/config/settings?path={config}").get_json() == {"exists": False}
    response = client.put("/api/config/settings", json={
        "path": str(config), "project_root": str(root), "settings": {"test_cmd": "tox"}})
    assert response.status_code == 200, response.get_data(as_text=True)
    saved = yaml.safe_load(config.read_text(encoding="utf-8"))
    assert saved["build"]["test_cmd"] == "tox"
    assert saved["project"]["language"] == "python"


def test_a_new_config_in_a_subfolder_points_at_the_project(client, root):
    (root / "tools").mkdir()
    config = root / "tools" / "audit_config.yaml"
    assert client.put("/api/config/settings", json={
        "path": str(config), "project_root": str(root), "settings": {}}).status_code == 200
    assert yaml.safe_load(config.read_text(encoding="utf-8"))["project"]["root"] == ".."


def test_a_mistyped_default_config_gives_the_page_a_message(client, root, monkeypatch):
    (root / "audit_config.yaml").write_text("report: here\n")
    monkeypatch.setattr("web.app.DEFAULT_CONFIG", str(root / "audit_config.yaml"))
    response = client.get("/api/reports")
    assert response.status_code == 400 and "report must be" in response.get_json()["error"]


@pytest.mark.parametrize("path, status", [
    ("/etc/passwd", 403), ("/etc/x.yaml", 403), ("../../../x.yaml", 403), ("a.py", 400)])
def test_settings_routes_check_the_path(client, root, path, status):
    full = str(root / path)
    assert client.get(f"/api/config/settings?path={full}").status_code == status
    assert client.put("/api/config/settings", json={"path": full, "settings": {}}
                      ).status_code == status


def test_a_config_the_builder_cannot_read_is_left_alone(client, root):
    for name, content in (("latin.yaml", b"project: {name: caf\xe9}\n"),
                          ("broken.yaml", b"a: [\n"), ("list.yaml", b"- a\n")):
        config = root / name
        config.write_bytes(content)
        assert client.get(f"/api/config/settings?path={config}").status_code == 400
        assert client.put("/api/config/settings", json={
            "path": str(config), "settings": {"name": "x"}}).status_code == 400
        assert config.read_bytes() == content


@pytest.mark.parametrize("body", [{}, {"content": "just some text"}, {"content": "- a"}])
def test_raw_save_refuses_what_is_not_a_config(client, root, body):
    config = root / "c.yaml"
    config.write_text("mine: 1\n")
    assert client.put("/api/config", json={"path": str(config), **body}).status_code == 400
    assert config.read_text() == "mine: 1\n"


def test_init_asks_before_it_replaces_a_config(client, root):
    config = root / "audit_config.yaml"
    config.write_text("mine: 1\n")
    response = client.post("/api/init", json={"project_root": str(root)})
    assert response.status_code == 409 and response.get_json()["exists"] is True
    assert config.read_text() == "mine: 1\n"


# ---------------------------------------------------------------------------
# The page: its whole script, run against a stand-in for the browser
# ---------------------------------------------------------------------------

BROWSER = r"""
const unescaped = s => s.replace(/&lt;/g,'<').replace(/&gt;/g,'>').replace(/&quot;/g,'"')
  .replace(/&#39;/g,"'").replace(/&amp;/g,'&');
const makeElement = () => ({ value:'', textContent:'', style:{}, dataset:{}, html:'', controls:[],
  classes: new Set(), listeners:{},
  get classList(){ const c=this.classes; return {add:n=>c.add(n), remove:n=>c.delete(n), contains:n=>c.has(n)}; },
  addEventListener(type, handler){ (this.listeners[type] ||= []).push(handler); },
  querySelectorAll: () => [],
  get innerHTML(){ return this.html || String(this.textContent).replace(/&/g,'&amp;').replace(/</g,'&lt;').replace(/>/g,'&gt;'); },
  set innerHTML(html){
    this.html = html;
    const editor = html.match(/<textarea id="config-editor"[^>]*>([^]*?)<\/textarea>/);
    if(editor) elements['#config-editor'] = Object.assign(makeElement(), {value: unescaped(editor[1]).replace(/^\n/, '')});
    this.controls = [...html.matchAll(/<(input|select)([^>]*) data-setting="(\w+)"([^>]*)>/g)].map(m => ({
      dataset: {setting: m[3]}, type: (m[2].match(/type="(\w+)"/)||[])[1] || m[1],
      checked: / checked/.test(m[4]), value: unescaped((m[4].match(/value="([^"]*)"/)||[,''])[1]) }));
  } });
const elements = {}, requests = [], dialogs = [];
const element = s => (elements[s] ||= makeElement());
globalThis.document = { createElement: makeElement, querySelector: element, addEventListener(){},
  querySelectorAll: s => s === '#tab-config [data-setting]' ? element('#tab-config').controls : [] };
globalThis.window = globalThis;
globalThis.location = { hash: '#token=from-the-address', pathname: '/', reload(){ dialogs.push('reload'); } };
globalThis.history = { replaceState: (state, title, address) => { location.hash = ''; location.address = address; } };
const tabStore = {}, windowListeners = {}, tabs = [];
globalThis.sessionStorage = { getItem: k => tabStore[k] ?? null, setItem: (k, v) => { tabStore[k] = v; } };
globalThis.addEventListener = (type, handler) => { windowListeners[type] = handler; };
globalThis.open = address => { const tab = {opened: address, close(){ this.closed = true; }}; tabs.push(tab); return tab; };
globalThis.localStorage = { getItem: () => null, setItem(){} };
globalThis.alert = m => dialogs.push(m);
let confirmAnswer = false;
globalThis.confirm = m => { dialogs.push(m); return confirmAnswer; };
globalThis.setTimeout = f => { queueMicrotask(f); return 1; };
globalThis.clearTimeout = () => {};
const answers = { '/api/status': {body: {default_root: '', default_config: ''}} };
const realFetch = globalThis.fetch;
globalThis.fetch = async (url, options={}) => {
  const body = options.body && JSON.parse(options.body);
  requests.push({url, method: options.method || 'GET', body, token: options.headers?.['X-Audit-Token']});
  const answer = answers[(options.method || 'GET')+' '+url.split('?')[0]] || answers[url.split('?')[0]] || {body: {}};
  const status = answer.status || 200;
  return { ok: status < 400, status, json: async () => answer.body, clone(){ return this; },
           body: new Blob([answer.stream || '']).stream(),
           text: async () => typeof answer.body === 'string' ? answer.body : JSON.stringify(answer.body) };
};
const settle = async () => { for(let i=0;i<50;i++) await null; };
const fire = async (s, type) => { for(const f of element(s).listeners[type] || []) await f({preventDefault(){}}); await settle(); };
const type = async (s, text) => { element(s).value = text; await fire(s, 'input'); };
const control = name => element('#tab-config').controls.find(c => c.dataset.setting === name);
"""

BUILDER = {"settings": {**{n: "" for n in SETTINGS}, "name": "Mine", "language": "zig",
                        "build_cmd": "make", "cppcheck": True, "clang_tidy": False,
                        "function_complexity": 15, "large_file_lines": 500},
           "source_dirs": ["src/"], "shader_dirs": [], "exclude_dirs": [], "build_system": "make",
           "pattern_counts": {"memory": 2}, "research_queries": []}


def run_page(scenario: str):
    """Run the page's script, then ``scenario``; return what it passes to done()."""
    if shutil.which("node") is None:
        pytest.skip("node not installed")
    script = PAGE[PAGE.index("<script>") + len("<script>"):PAGE.rindex("</script>")]
    source = (BROWSER + f"const BUILDER = {json.dumps(BUILDER)};\n"
              "const done = value => process.stdout.write(JSON.stringify(value));\n"
              "(async () => {\n" + script + "\nawait settle();\n" + scenario + "\n})();")
    result = subprocess.run(["node", "-"], input=source, capture_output=True, text=True,
                            encoding="utf-8", timeout=60, check=False)
    assert result.returncode == 0 and result.stdout, result.stderr
    return json.loads(result.stdout)


def test_the_tabs_are_there_before_a_run():
    """3D_E-1785: the Config and History tabs need no results; the others say there are none."""
    assert re.search(r"#results-section\{[^}]*display:none", PAGE) is None
    section = PAGE[PAGE.index('<section id="results-section">'):]
    section = section[:section.index("</section>")]
    without_results = re.findall(
        r'<div id="tab-(\w+)" class="tab-content[^"]*"><p[^>]*>No results yet\.', section)
    assert without_results == ["summary", "findings", "changes", "stats", "research"]


DETECT = ("answers['/api/detect'] = {body: {builder: BUILDER, "
          "existing_config: '/p/tools/audit/audit_config.yaml'}};"
          "element('#project-root').value = '/p';")


def test_detection_keeps_a_typed_config_path():
    assert run_page(DETECT + """
        await type('#config-path', '/p/mine.yaml');
        await fire('#project-root', 'change');
        done(element('#config-path').value);""") == "/p/mine.yaml"


def test_detection_fills_a_path_nobody_typed():
    assert run_page(DETECT + """
        await fire('#project-root', 'change');
        done(element('#config-path').value);""") == "/p/tools/audit/audit_config.yaml"


def test_leaving_the_project_box_unchanged_detects_nothing():
    assert run_page(DETECT + """
        await fire('#project-root', 'blur');
        done(requests.filter(r => r.url === '/api/detect').length);""") == 0


def test_raw_editor_shows_an_error_instead_of_an_editor():
    html = run_page("""
        answers['/api/config'] = {status: 404, body: {error: 'Config not found: /p/x.yaml'}};
        await showRawYaml(); await settle();
        done(element('#tab-config').innerHTML);""")
    assert "<textarea" not in html
    assert "Config not found" in html


OPEN_BUILDER = """
    element('#config-path').value = '/p/a.yaml';
    answers['GET /api/config/settings'] = {body: {exists: true, builder: BUILDER, available_tools: {}}};
    await openConfigBuilder(); await settle();
"""


def test_builder_sends_the_edited_command_and_nothing_else():
    put = run_page(OPEN_BUILDER + """
        control('build_cmd').value = 'ninja "x"';
        await saveConfigFromBuilder(); await settle();
        done(requests.filter(r => r.method !== 'GET'));""")
    assert [(r["url"], r["method"]) for r in put] == [("/api/config/settings", "PUT")]
    assert put[0]["body"]["path"] == "/p/a.yaml"
    assert put[0]["body"]["settings"] == {"build_cmd": 'ninja "x"'}


def test_builder_keeps_a_language_its_list_does_not_know():
    html = run_page(OPEN_BUILDER + "done(element('#tab-config').innerHTML);")
    assert "<option selected>zig</option>" in html


def test_unsaved_builder_edits_survive_the_tab_and_a_refused_question():
    shown = run_page(OPEN_BUILDER + """
        control('build_cmd').value = 'typed';
        await reloadConfigView(); await settle();         // the Config tab, clicked again
        const afterTab = [control('build_cmd').value, dialogs.length];
        await type('#config-path', '/p/b.yaml');
        await fire('#config-path', 'change');             // asks; the answer is no
        await saveConfigFromBuilder(); await settle();
        done([afterTab, dialogs.length, control('build_cmd').value, requests.at(-1).body.path]);""")
    assert shown == [["typed", 0], 1, "typed", "/p/a.yaml"]


def test_raw_editor_saves_to_the_file_it_opened():
    body = run_page("""
        element('#config-path').value = '/p/a.yaml';
        answers['GET /api/config'] = {body: 'a: 1'};
        await showRawYaml(); await settle();
        element('#config-editor').value = 'a: 2';
        element('#config-path').value = '/p/b.yaml';
        await saveRawYaml(); await settle();
        done(requests.at(-1).body);""")
    assert body == {"path": "/p/a.yaml", "content": "a: 2"}


def test_init_replaces_a_config_only_after_a_yes():
    init = """
        answers['/api/init'] = {status: 409, body: {error: '/p/audit_config.yaml already exists', exists: true}};
        confirmAnswer = %s;
        await fire('#btn-init', 'click');
        done(requests.filter(r => r.url === '/api/init').map(r => r.body.replace));"""
    assert run_page(init % "false") == [False]
    assert run_page(init % "true") == [False, True]


def test_the_page_takes_the_token_from_the_address_and_sends_it_everywhere():
    """3D_E-1681: a cookie would reach every port of this computer."""
    finished = json.dumps("data: " + json.dumps({"type": "complete", "results": {"findings": []}})
                          + "\n\n")
    shown = run_page("""
        const checked = [{value: 2}], all = document.querySelectorAll;
        document.querySelectorAll = s => s === 'input[name=tier]:checked' ? checked : all(s);
        answers['/api/events'] = {stream: ': keepalive\\n\\n' + %s};
        answers['/api/report'] = {body: '<b>report</b>'};
        await fire('#config-form', 'submit');
        while(state.running) await new Promise(setImmediate);
        await fire('#btn-report', 'click');
        const blob = await realFetch(tabs[0].location);
        done({requests, address: location.address, hash: location.hash,
              tab: tabs[0].opened, type: blob.headers.get('content-type'), report: await blob.text()});
        """ % finished)
    assert (shown["address"], shown["hash"]) == ("/", "")
    urls = {r["url"] for r in shown["requests"]}
    assert {"/api/status", "/api/run", "/api/events", "/api/report"} <= urls
    assert {r["token"] for r in shown["requests"]} == {"from-the-address"}
    # The new tab asks the server for nothing; the report in it stays text.
    assert shown["tab"] == "" and shown["report"] == "<b>report</b>"
    assert shown["type"].startswith("text/plain")


def test_a_refused_token_is_shown_and_a_new_address_is_taken():
    shown = run_page("""
        answers['/api/report'] = {status: 401, body: {error: 'Not authorised.'}};
        await fire('#btn-report', 'click');
        const notice = element('#not-authorised');
        const before = [notice.style.display, notice.textContent, tabs[0].closed];
        location.hash = '#token=second';
        windowListeners.hashchange();
        done([before, sessionStorage.getItem('audit_ui_token'), location.hash, dialogs.at(-1)]);""")
    assert shown == [["block", "Not authorised.", True], "second", "", "reload"]
