# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""Keeps passwords and keys out of everything an audit writes.

The report, the JSON and the web page are shared more widely than the code, so
they say where a secret is and never quote its line. One step does this, after
every tier has run and before anything is written.
"""

from __future__ import annotations

import fnmatch
import re
from pathlib import Path
from typing import TYPE_CHECKING

from .findings import HIDDEN_TEXT, SECRETS_CATEGORY, AuditData, Finding, Gap
from .tier2_patterns import _scan_file
from .utils import tool_path

if TYPE_CHECKING:
    from .config import Config


class SecretLines:
    """Which lines of the project hold a secret, by the ``secrets`` rules.

    Reads the files again instead of using Tier 2's findings: Tier 2 may not
    have run, stops at a cap, and reads the source folders only.
    """

    def __init__(self, config: Config) -> None:
        self._config = config
        self._rules: list[tuple[dict, re.Pattern, re.Pattern | None]] = []
        self._lines_by_file: dict[Path, set[int]] = {}
        rules = config.patterns.get(SECRETS_CATEGORY)
        for rule in rules if isinstance(rules, list) else []:
            try:
                pattern = re.compile(rule.get("pattern", ""))
                exclude = rule.get("exclude_pattern")
                self._rules.append((rule, pattern, re.compile(exclude) if exclude else None))
            except re.error:
                continue  # Tier 2 reports a rule it cannot use.

    def holds(self, file: str, line: int | None) -> bool:
        """Whether this line, as any tool names it, holds a secret."""
        if not file or line is None:
            return False
        path = tool_path(file, self._config.root, self._config.build_dir)
        if path not in self._lines_by_file:
            self._lines_by_file[path] = self._scan(path)
        return line in self._lines_by_file[path]

    def quoted_in(self, text: str) -> bool:
        """Whether the text itself shows a secret, such as one a tool quotes
        from another line."""
        return any(pattern.search(text) for _rule, pattern, _exclude in self._rules)

    def _scan(self, path: Path) -> set[int]:
        lines: set[int] = set()
        for rule, pattern, exclude in self._rules:
            globs = (g.strip() for g in rule.get("file_glob", "*").split(","))
            if path.is_file() and any(fnmatch.fnmatch(path.name, g) for g in globs):
                hits = _scan_file(path, pattern, exclude, rule.get("skip_comments", False),
                                  rule.get("multiline", False), rule.get("search_strings", False))
                lines.update(number for number, _text in hits)
        return lines


def hide_secrets(config: Config, findings: list[Finding], audit_data: AuditData | None,
                 gaps: list[Gap]) -> None:
    """Replace the text that quotes a secret: a finding's title and detail,
    Tier 4's quoted source, and a tool's error text."""
    secrets = SecretLines(config)
    for f in findings:
        # A Tier 2 title is the rule's own description. It quotes no source, but
        # may name what the rule looks for.
        title_quotes = f.source_tier != 2 and secrets.quoted_in(f.title)
        if not (f.category == SECRETS_CATEGORY or secrets.holds(f.file, f.line)
                or secrets.quoted_in(f.detail) or title_quotes):
            continue
        if f.detail:
            f.detail = HIDDEN_TEXT
        # A Tier 1 title is the tool's message, which can quote any part of the line.
        if f.source_tier == 1 or title_quotes:
            f.title = f"{f.pattern_name}: {HIDDEN_TEXT}"
    if audit_data is not None:
        for result in (audit_data.per_frame_alloc, audit_data.file_read_gcount):
            for item in (result or {}).get("findings", []):
                if secrets.holds(item["file"], item["line"]) or secrets.quoted_in(item["text"]):
                    item["text"] = HIDDEN_TEXT
    for gap in gaps:
        if secrets.quoted_in(gap.reason):
            gap.reason = HIDDEN_TEXT
