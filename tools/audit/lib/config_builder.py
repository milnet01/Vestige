# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""The settings the web UI's Config builder shows, and saving them.

A save edits the config file's own text at each changed value, so every
other setting, comment and blank line in a hand-written file stays as it is.
"""

from __future__ import annotations

from dataclasses import dataclass
from typing import Any

import yaml

from .config import DEFAULTS, ConfigError, _deep_merge


class ConfigEditError(ValueError):
    """The change cannot be made; the message says why, for the user."""


@dataclass(frozen=True)
class _Setting:
    """One builder control: where its value lives, and the value's type."""
    path: tuple[str, ...]
    kind: type
    # What the check assumes when neither the file nor DEFAULTS has the key.
    default: Any = None
    # An empty text box means "no command", which the config writes as null.
    empty_is_null: bool = False


SETTINGS: dict[str, _Setting] = {
    "name": _Setting(("project", "name"), str),
    "language": _Setting(("project", "language"), str),
    "build_cmd": _Setting(("build", "build_cmd"), str, empty_is_null=True),
    "test_cmd": _Setting(("build", "test_cmd"), str, empty_is_null=True),
    "cppcheck": _Setting(("static_analysis", "cppcheck", "enabled"), bool),
    "clang_tidy": _Setting(("static_analysis", "clang_tidy", "enabled"), bool),
    "uniform_analysis": _Setting(("tier4", "uniform_analysis", "enabled"), bool, True),
    "include_analysis": _Setting(("tier4", "include_analysis", "enabled"), bool, True),
    "complexity": _Setting(("tier4", "complexity", "enabled"), bool, True),
    "function_complexity": _Setting(("tier4", "complexity", "threshold"), int, 15),
    "large_file_lines": _Setting(("tier4", "complexity_threshold"), int),
    "research": _Setting(("research", "enabled"), bool),
    "nvd": _Setting(("research", "nvd", "enabled"), bool),
}


# ---------------------------------------------------------------------------
# Reading
# ---------------------------------------------------------------------------

def _lookup(config: Any, path: tuple[str, ...], default: Any = None) -> Any:
    node = config
    for key in path:
        if not isinstance(node, dict) or key not in node:
            return default
        node = node[key]
    return node


def _shown_value(config: dict, setting: _Setting) -> Any:
    value = _lookup(config, setting.path, setting.default)
    if setting.kind is str:
        return "" if value is None else str(value)
    if setting.kind is bool:
        return bool(value)
    return value


def builder_view(config: dict) -> dict:
    """What the builder shows for ``config``, with the tool's defaults under it."""
    try:
        merged = _deep_merge(DEFAULTS, config)
    except ConfigError as e:
        raise ConfigEditError(f"{e}. Change it with Edit Raw YAML.") from e

    def listed(*path: str) -> list:
        value = _lookup(merged, path)
        return value if isinstance(value, list) else []

    patterns = merged["patterns"] if isinstance(merged["patterns"], dict) else {}
    return {
        "settings": {name: _shown_value(merged, s) for name, s in SETTINGS.items()},
        "source_dirs": [str(d) for d in listed("project", "source_dirs")],
        "shader_dirs": [str(d) for d in listed("project", "shader_dirs")],
        "exclude_dirs": [str(d) for d in listed("project", "exclude_dirs")],
        "build_system": str(_lookup(merged, ("build", "system")) or "none"),
        "pattern_counts": {str(category): len(rules or [])
                           for category, rules in patterns.items()
                           if rules is None or isinstance(rules, list)},
        "research_queries": [str(topic["query"]) for topic in listed("research", "topics")
                             if isinstance(topic, dict) and topic.get("query")],
    }


def parse_config(text: str) -> dict:
    """The config in ``text``; an empty file is an empty config."""
    try:
        config = yaml.safe_load(text)
    except yaml.YAMLError as e:
        raise ConfigEditError(f"Invalid YAML: {e}") from e
    if config is None:
        return {}
    if not isinstance(config, dict):
        raise ConfigEditError("The config must be a set of keys and values, "
                              f"not a {type(config).__name__}")
    return config


# ---------------------------------------------------------------------------
# Saving
# ---------------------------------------------------------------------------

def _check_value(name: str, value: Any) -> None:
    setting = SETTINGS.get(name)
    if setting is None:
        raise ConfigEditError(f"Unknown setting: {name}")
    # bool is an int in Python, so the exact type is compared.
    if type(value) is not setting.kind:
        wanted = {str: "text", bool: "on or off", int: "a whole number"}[setting.kind]
        raise ConfigEditError(f"{name} must be {wanted}")
    if setting.kind is int and value < 1:
        raise ConfigEditError(f"{name} must be 1 or more")


def apply_settings(text: str, settings: dict[str, Any]) -> str:
    """``text`` with each builder setting that differs from it changed."""
    for name, value in settings.items():
        _check_value(name, value)
    shown = builder_view(parse_config(text))["settings"]
    for name, value in settings.items():
        if value != shown[name]:
            setting = SETTINGS[name]
            stored = None if setting.empty_is_null and not value.strip() else value
            text = _set_value(text, setting.path, stored)
    return text


def _scalar_text(value: Any) -> str:
    if value is None:
        return "null"
    if isinstance(value, bool):
        return "true" if value else "false"
    if isinstance(value, int):
        return str(value)
    return yaml.dump(value, default_style='"', allow_unicode=True, width=float("inf")).strip()


def _child(node: yaml.MappingNode, key: str) -> yaml.Node | None:
    """The value of ``key``; of a repeated key, the last, as the loader reads it."""
    found = None
    for key_node, value_node in node.value:
        if key_node.value == key:
            found = value_node
    return found


def _content_end(node: yaml.Node, text: str) -> int:
    """Where the node's last character is written. A block node's own end mark
    is where the next node starts, past any comments between the two."""
    if isinstance(node, yaml.ScalarNode):
        start, end = node.start_mark.index, node.end_mark.index
        return start + len(text[start:end].rstrip())
    if node.flow_style or not node.value:
        return node.end_mark.index
    last = node.value[-1]
    if isinstance(node, yaml.MappingNode):
        key_node, value_node = last
        # An alias's marks are at its anchor, before the key.
        return max(key_node.end_mark.index, _content_end(value_node, text))
    return _content_end(last, text)


def _replace_scalar(text: str, node: yaml.ScalarNode, value: str) -> str:
    start, end = node.start_mark.index, node.end_mark.index
    if start == end:                         # "key:" with nothing after it
        return f"{text[:start]} {value}{text[end:]}"
    end = _content_end(node, text)           # keep a block scalar's line break
    return text[:start] + value + text[end:]


def _insert_key(text: str, parent: yaml.MappingNode | None,
                path: tuple[str, ...], value: str) -> str:
    """Add ``path`` below ``parent`` (None: an empty file) as its last entry."""
    if parent is not None and parent.flow_style:
        entry = value
        for key in reversed(path):
            entry = f"{key}: {entry}"
            if key != path[0]:
                entry = "{" + entry + "}"
        start = parent.start_mark.index + 1
        return text[:start] + entry + (", " if parent.value else "") + text[start:]

    newline = "\r\n" if "\r\n" in text else "\n"
    column = parent.value[0][0].start_mark.column if parent is not None else 0
    lines = [" " * (column + 2 * depth) + f"{key}:" for depth, key in enumerate(path)]
    lines[-1] += f" {value}"
    # After the rest of the last entry's line, which may hold a comment.
    at = len(text) if parent is None else _content_end(parent, text)
    while at < len(text) and text[at] not in "\r\n":
        at += 1
    before = newline if at > 0 and text[at - 1] not in "\r\n" else ""
    return text[:at] + before + newline.join(lines) + (text[at:] or newline)


def _set_value(text: str, path: tuple[str, ...], value: Any) -> str:
    """``text`` with the value at ``path`` changed or added, and nothing else."""
    refused = ConfigEditError(
        f"{'.'.join(path)} is written in a way the builder cannot change. "
        "Nothing was saved. Change it with Edit Raw YAML.")

    expected = holder = parse_config(text)
    for key in path[:-1]:
        child = holder.get(key, {})
        if not isinstance(child, dict):
            raise refused
        # A copy: an alias elsewhere in the file may share this section.
        holder[key] = dict(child)
        holder = holder[key]
    holder[path[-1]] = value

    node = yaml.compose(text, Loader=yaml.SafeLoader)
    if node is not None and not isinstance(node, yaml.MappingNode):
        node = None                          # only comments, or a bare "null"
    changed = None
    for depth, key in enumerate(path):
        child = _child(node, key) if node is not None else None
        if child is None:
            changed = _insert_key(text, node, path[depth:], _scalar_text(value))
            break
        node = child
    if changed is None:
        if not isinstance(node, yaml.ScalarNode):
            raise refused
        changed = _replace_scalar(text, node, _scalar_text(value))

    # An anchor, a merge key or an odd layout can make the edit mean something
    # else, so the result is read back before anyone sees it.
    try:
        if parse_config(changed) == expected:
            return changed
    except ConfigEditError:
        pass
    raise refused
