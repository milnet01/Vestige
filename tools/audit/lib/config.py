# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""Configuration loading, validation, and defaults."""

from __future__ import annotations

import copy
import logging
import shutil
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any

import yaml

from .findings import Gap

log = logging.getLogger("audit")


# Lists that may also be written as one line of text (see tier1_cppcheck).
_LIST_OR_TEXT = {"static_analysis.cppcheck.targets"}


def _deep_merge(base: dict, overlay: dict, section: str = "") -> dict:
    """Recursively merge overlay into base, returning a new dict.

    A section or list with nothing under it (every line commented out) reads
    as None in YAML and keeps the default. One of the wrong type raises
    ``ConfigError`` naming it; ``section`` is the dotted name of ``base``.

    ``base`` is deep-copied, not shallow-copied. ``dict(base)`` left every
    nested dict shared with the caller's ``base``, so a key the overlay did
    not mention still pointed at the original object -- and ``_detect_tools``
    then mutated module-level ``DEFAULTS`` in place, permanently, for the
    rest of the process. A second ``load_config()`` call started from those
    corrupted defaults.
    """
    result = copy.deepcopy(base)
    for key, val in overlay.items():
        default = result.get(key)
        name = f"{section}.{key}" if section else str(key)
        if not isinstance(default, (dict, list)):
            result[key] = val
        elif val is None or (val == [] and isinstance(default, dict)):
            continue
        elif isinstance(val, dict) and isinstance(default, dict):
            result[key] = _deep_merge(default, val, name)
        elif isinstance(val, type(default)) or name in _LIST_OR_TEXT:
            result[key] = val
        else:
            wanted = "a set of keys and values" if isinstance(default, dict) else "a list"
            raise ConfigError(f"{name} must be {wanted}, not {type(val).__name__}")
    return result


# ---------------------------------------------------------------------------
# Defaults — every field has a sensible fallback.
#
# Defaults are split into per-section module-level dicts and assembled
# into the public ``DEFAULTS`` symbol at the bottom of this block. This
# keeps each section's edit surface small (adding a new tier-4 detector
# is one localised change to ``_DEFAULTS_TIER4``, not a scroll-and-find
# in a 140-line dict).
# ---------------------------------------------------------------------------

_DEFAULTS_PROJECT: dict[str, Any] = {
    "name": "Project",
    "root": ".",
    "language": "cpp",
    "source_dirs": ["src/"],
    "shader_dirs": [],
    "shader_glob": "*.glsl",
    "source_extensions": [".cpp", ".h"],
    "exclude_dirs": ["external/", "build/", ".git/", ".claude/"],
    "exclude_file_patterns": [],
}

_DEFAULTS_BUILD: dict[str, Any] = {
    "system": "cmake",
    "build_dir": "build",
    "configure_cmd": None,
    "build_cmd": None,
    "warning_regex": r"warning:|error:",
    "test_cmd": None,
    # Subprocess timeout for the test step (seconds). 1800 s headroom
    # over the typical ~10-15 min ASan-parallel run on GH free runners;
    # bounded above by the 45-min job-level timeout-minutes in
    # `.github/workflows/ci.yml`. Override via audit_config.yaml's
    # `build.test_timeout`.
    "test_timeout": 1800,
    "build_timeout": 300,
}

_DEFAULTS_STATIC_ANALYSIS: dict[str, Any] = {
    "cppcheck": {
        "enabled": True,
        "binary": None,
        "args": "--enable=all --std=c++17 --suppress=missingIncludeSystem --suppress=unusedFunction",
        "output_format": "xml",
        "targets": [],
        "timeout": 600,
    },
    "clang_tidy": {
        "enabled": False,
        "binary": None,
        "compile_commands": None,
        # Five clang-tidy checks are deliberately excluded — see
        # CODING_STANDARDS.md §2 / §3 for the project convention each
        # one maps to:
        #   - modernize-use-trailing-return-type : project uses classical
        #     return types except where trailing-return genuinely helps
        #     (templates / lambdas / nested-type scoping). The blanket
        #     rule would flag ~664 locations for zero benefit.
        #   - modernize-return-braced-init-list : stylistic preference
        #     for `return {x, y, z}` over `return Type(x, y, z)`. Mixed
        #     community consensus; the project keeps explicit types.
        #   - readability-uppercase-literal-suffix : wants `1.0F` over
        #     `1.0f`. Pure noise — lowercase `f` is universal in C++
        #     code.
        #   - bugprone-easily-swappable-parameters : flags any two
        #     adjacent same-type parameters as a caller-swap risk.
        #     Extremely high false-positive rate; signal hides in the
        #     noise. Re-evaluate if the LLVM upstream improves the
        #     heuristic.
        #   - readability-braces-around-statements : the *policy* is
        #     braces-around-everything (CODING_STANDARDS.md §3), but
        #     the rule follows the same hybrid-adoption model as
        #     trailing-return-type above — suppress the blanket check,
        #     apply the pattern in new code and during natural edits,
        #     never force a codebase-wide rewrite. clang-tidy --fix
        #     produces ugly `if (x) { stmt;\n}` single-line braces,
        #     and clang-format to repair it triggers the ~20k-line
        #     sweep that .clang-format deliberately defers. Re-enable
        #     the check once unbraced sites are cleaned up by the
        #     hybrid path — not blocking on a big-bang sweep.
        #   - readability-identifier-length : wants every variable
        #     name >=3 chars. Flags universal idioms like `i` / `j`
        #     loop counters, `x` / `y` / `z` / `s` / `t` math vars,
        #     and standard abbreviations (`Hz`, `ts`, `it`). No major
        #     C++ style guide enforces this — permanent suppression.
        #   - cppcoreguidelines-avoid-magic-numbers,
        #     readability-magic-numbers : hybrid adoption (same
        #     model as braces). Named constants are preferred for
        #     business-logic values (safe-preset multipliers, game-
        #     tuning scalars) but acceptable for obvious-context math
        #     / graphics values (matrix strides, common ratios,
        #     dimension counts). Apply in new code and during natural
        #     edits; don't force a codebase-wide rewrite.
        # Every other modernize-*, bugprone-* and performance-* check stays
        # active. No readability-* check is enabled here, so the
        # readability exclusions only matter if a project adds readability-*.
        "checks": (
            "bugprone-*,performance-*,modernize-*,"
            "-modernize-use-trailing-return-type,"
            "-modernize-return-braced-init-list,"
            "-readability-uppercase-literal-suffix,"
            "-bugprone-easily-swappable-parameters,"
            "-readability-braces-around-statements,"
            "-readability-identifier-length,"
            "-cppcoreguidelines-avoid-magic-numbers,"
            "-readability-magic-numbers"
        ),
        "fallback_flags": "-std=c++17",
        "max_files": 50,
        "timeout": 600,
    },
}

_DEFAULTS_CHANGES: dict[str, Any] = {
    "base_ref": "HEAD~1",
}

_DEFAULTS_TIER4: dict[str, Any] = {
    "gpu_resource_pattern": r"GLuint\s+m_",
    "event_subscribe_pattern": r"subscribe<",
    "event_unsubscribe_pattern": r"unsubscribe",
    "complexity_threshold": 500,
    "duplication": {
        "enabled": True,
        "min_lines": 5,
        "min_tokens": 50,
        "normalize_ids": True,
        "max_findings": 50,
    },
    "refactoring": {
        "enabled": True,
        "max_params": 5,
        "max_functions_per_file": 15,
        "max_case_labels": 7,
        "max_elif_chain": 5,
        "max_nesting_depth": 4,
        "max_findings": 50,
    },
    "cognitive": {
        "enabled": True,
        "threshold": 15,
        "max_findings": 50,
    },
    # audit 2.13.0 — three new detectors (ideas #10, #26, #27)
    "copyright": {
        "enabled": True,
        "year_range_min": 2020,
        "max_findings": 50,
    },
    "dead_shaders": {
        "enabled": True,
        "max_findings": 30,
    },
    "file_read_gcount": {
        "enabled": True,
        "window_lines": 20,
        "max_findings": 30,
    },
    # audit 2.14.0 — three new detectors (ideas #18, #25, #28)
    "per_frame_alloc": {
        "enabled": True,
        "function_patterns": [
            "render", "draw", "update",
            "onframe", "onupdate", "tick",
        ],
        "max_findings": 50,
    },
    "dead_public_api": {
        "enabled": True,
        "name_blocklist": [],
        "max_findings": 50,
    },
    "token_shingle": {
        "enabled": True,
        "shingle_size": 7,
        "similarity_threshold": 0.6,
        "min_tokens": 80,
        "max_findings": 30,
    },
}

_DEFAULTS_RESEARCH: dict[str, Any] = {
    "enabled": True,
    "cache_dir": ".audit_cache",
    "cache_ttl_days": 7,
    "max_results_per_query": 3,
    "topics": [],
    "custom_queries": [],
    "nvd": {
        "enabled": False,
        "api_key": None,
        "api_key_env": "NVD_API_KEY",
        "dependencies": [],
    },
}

# Phase 2 of the audit self-learning loop (tool 2.10.0). Reads
# .audit_stats.json written by Phase 1 and lowers the severity of
# findings whose historical noise_ratio exceeds `noise_threshold`
# over at least `min_hits` observations. Safety default
# `require_zero_verified: true` means any verified hit blocks
# demotion — a rule with one real find per 50 noisy hits is still
# producing real signal, and silencing it would lose that signal.
# See lib/stats.py `compute_demotions` + `DEFAULT_DEMOTION_POLICY`.
_DEFAULTS_AUTO_DEMOTE: dict[str, Any] = {
    "enabled": True,
    "min_hits": 10,
    "noise_threshold": 0.9,
    "demote_steps": 1,
    "require_zero_verified": True,
    "exempt": [],
}

# Phase 3 of the audit self-learning loop (tool 2.19.0). After at least
# `min_runs` runs, mines the false-positive set of each noisy tier-2 pattern
# rule for a common textual signature and writes `.audit_propose_fixes.md`
# suggesting an `exclude_pattern` addition that would drop the FP class while
# keeping the rule's real findings. Advisory only — never edits config. Sits
# below Phase 2's 0.9 demotion threshold (`noise_threshold: 0.5`) because the
# useful band for a *tightening* suggestion is the partially-noisy rule that
# still produces real signal. See lib/stats.py `compute_proposals` +
# `DEFAULT_PROPOSE_POLICY`.
_DEFAULTS_PROPOSE_FIXES: dict[str, Any] = {
    "enabled": True,
    "min_runs": 3,
    "min_hits": 10,
    "noise_threshold": 0.5,
    "min_fp": 3,
    "min_support": 0.6,
    "min_support_count": 2,
    "max_signatures_per_rule": 3,
    "max_rules": 20,
    "min_token_len": 4,
    "output_file": ".audit_propose_fixes.md",
}

# D4 (2.6.0): Tier 6 — feature coverage sweep. Heuristic check that
# every engine/<subsystem>/ directory has at least one test file
# referencing it via #include or filename prefix.
_DEFAULTS_TIER6: dict[str, Any] = {
    "enabled": True,
    "engine_dir": "engine",
    "tests_dir": "tests",
    "excluded_subsystems": [],
    "thin_threshold": 3,
}

_DEFAULTS_REPORT: dict[str, Any] = {
    "output_path": "docs/archive/audits/AUTOMATED_AUDIT_REPORT.md",
    "max_findings_per_category": 100,
    "include_token_estimate": True,
}

DEFAULTS: dict[str, Any] = {
    "project": _DEFAULTS_PROJECT,
    "build": _DEFAULTS_BUILD,
    "static_analysis": _DEFAULTS_STATIC_ANALYSIS,
    "patterns": {},
    "changes": _DEFAULTS_CHANGES,
    "tier4": _DEFAULTS_TIER4,
    "research": _DEFAULTS_RESEARCH,
    "severity_overrides": [],
    "auto_demote": _DEFAULTS_AUTO_DEMOTE,
    "propose_fixes": _DEFAULTS_PROPOSE_FIXES,
    "tier6": _DEFAULTS_TIER6,
    "report": _DEFAULTS_REPORT,
    "tiers": [1, 2, 3, 4, 5, 6],
}


@dataclass
class Config:
    """Resolved audit configuration."""
    raw: dict[str, Any] = field(default_factory=dict)
    root: Path = field(default_factory=lambda: Path("."))
    gaps: list[Gap] = field(default_factory=list)

    def add_gap(self, tier: int, check: str, reason: str, failed: bool = True) -> None:
        """Record something this run did not check (see ``Gap``)."""
        gap = Gap(tier, check, reason, failed)
        if gap not in self.gaps:
            self.gaps.append(gap)

    # Convenience accessors
    def get(self, *keys: str, default: Any = None) -> Any:
        """Dot-path access: config.get('project', 'name')"""
        node = self.raw
        for k in keys:
            if isinstance(node, dict) and k in node:
                node = node[k]
            else:
                return default
        return node

    @property
    def project_name(self) -> str:
        return self.get("project", "name", default="Project")

    @property
    def language(self) -> str:
        return self.get("project", "language", default="cpp")

    @property
    def source_dirs(self) -> list[str]:
        return self.get("project", "source_dirs", default=["src/"])

    @property
    def shader_dirs(self) -> list[str]:
        return self.get("project", "shader_dirs", default=[])

    @property
    def source_extensions(self) -> list[str]:
        return self.get("project", "source_extensions", default=[".cpp", ".h"])

    @property
    def exclude_dirs(self) -> list[str]:
        return self.get("project", "exclude_dirs", default=[])

    @property
    def build_dir(self) -> str:
        return self.get("build", "build_dir", default="build")

    @property
    def enabled_tiers(self) -> list[int]:
        return self.get("tiers", default=[1, 2, 3, 4, 5, 6])

    @property
    def patterns(self) -> dict[str, list[dict]]:
        return self.get("patterns", default={})

    @property
    def report_path(self) -> Path:
        return self.root / self.get("report", "output_path",
                                     default="docs/archive/audits/AUTOMATED_AUDIT_REPORT.md")


class ConfigError(Exception):
    """The config file cannot be used; the reason is in the message."""


def load_config(path: str | Path | None, project_root: str | Path | None = None) -> Config:
    """Load YAML config, merge with defaults, resolve paths."""
    # A deep copy: tool detection below writes into the nested tables.
    raw = copy.deepcopy(DEFAULTS)

    if path is not None:
        config_path = Path(path)
        if not config_path.exists():
            log.error("Config file not found: %s", config_path)
            raise ConfigError(f"Config file not found: {config_path}")
        try:
            with open(config_path, "r", encoding="utf-8") as f:
                user_raw = yaml.safe_load(f)
        except (OSError, UnicodeDecodeError, yaml.YAMLError) as e:
            log.error("Cannot read config %s: %s", config_path, e)
            raise ConfigError(f"Cannot read config {config_path}: {e}") from e
        if user_raw is None:
            user_raw = {}
        if not isinstance(user_raw, dict):
            message = (f"Config {config_path} must be a set of keys and values, "
                       f"not a {type(user_raw).__name__}")
            log.error(message)
            raise ConfigError(message)
        try:
            raw = _deep_merge(raw, user_raw)
        except ConfigError as e:
            log.error("Config %s: %s", config_path, e)
            raise ConfigError(f"Config {config_path}: {e}") from e

    # Resolve project root
    if project_root:
        root = Path(project_root).resolve()
    else:
        # Resolve root relative to the config file's directory, not CWD,
        # so the tool works regardless of where it's invoked from.
        config_dir = Path(path).resolve().parent if path else Path.cwd()
        root = (config_dir / raw.get("project", {}).get("root", ".")).resolve()

    # Auto-detect tools
    _detect_tools(raw)

    config = Config(raw=raw, root=root)
    log.info("Config loaded: project=%s, root=%s", config.project_name, config.root)
    return config


def _detect_tools(raw: dict) -> None:
    """Auto-detect binary paths for analysis tools."""
    sa = raw.get("static_analysis", {})

    # cppcheck
    cpp = sa.get("cppcheck", {})
    if cpp.get("enabled") and not cpp.get("binary"):
        found = shutil.which("cppcheck")
        if found:
            cpp["binary"] = found
        else:
            log.warning("cppcheck not found — Tier 1 cppcheck will be skipped")
            cpp["enabled"] = False
            cpp["missing"] = True

    # clang-tidy
    ct = sa.get("clang_tidy", {})
    if ct.get("enabled") and not ct.get("binary"):
        found = shutil.which("clang-tidy")
        if found:
            ct["binary"] = found
        else:
            log.warning("clang-tidy not found — Tier 1 clang-tidy will be skipped")
            ct["enabled"] = False
            ct["missing"] = True


def apply_pattern_preset(raw: dict, preset: str, language: str) -> None:
    """Override the patterns section based on a named preset.

    Presets: strict (all), relaxed (HIGH+ only), security, performance.
    """
    from .findings import SECRETS_CATEGORY, Severity
    from .auto_config import _get_language_defaults

    lang_defaults = _get_language_defaults(language)
    all_patterns = lang_defaults.get("patterns", {})
    # No preset takes away what the config's own rules hide (see secret_lines.py).
    raw.setdefault("runtime", {})["config_secret_rules"] = (
        raw.get("patterns") or {}).get(SECRETS_CATEGORY)

    if preset == "strict":
        raw["patterns"] = all_patterns
    elif preset == "relaxed":
        filtered: dict = {}
        for cat, pats in all_patterns.items():
            high_pats = [p for p in pats
                         if Severity.from_string(p.get("severity", "info")) <= Severity.HIGH]
            if high_pats:
                filtered[cat] = high_pats
        raw["patterns"] = filtered
    elif preset == "security":
        raw["patterns"] = {k: v for k, v in all_patterns.items()
                           if k in ("memory_safety", "security", SECRETS_CATEGORY)}
    elif preset == "performance":
        raw["patterns"] = {k: v for k, v in all_patterns.items()
                           if k in ("performance",)}
