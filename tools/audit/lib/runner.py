# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""AuditRunner — orchestrates all audit tiers and produces the final report."""

from __future__ import annotations

import logging
import threading
import time
from concurrent.futures import ThreadPoolExecutor, Future
from dataclasses import dataclass, field
from typing import Any, Callable

from .config import Config
from .findings import AuditData, ChangeSummary, Finding, Gap, ResearchResult
from .report import ReportBuilder
from .utils import enumerate_files

log = logging.getLogger("audit")

# Type alias for progress callbacks
ProgressCallback = Callable[[str, dict[str, Any]], None]


@dataclass
class AuditResults:
    """Container for all audit results."""
    findings: list[Finding] = field(default_factory=list)
    tier1_summary: dict = field(default_factory=dict)
    change_summary: ChangeSummary | None = None
    audit_data: AuditData | None = None
    research_results: list[ResearchResult] = field(default_factory=list)
    tiers_run: list[int] = field(default_factory=list)
    duration: float = 0.0
    gaps: list[Gap] = field(default_factory=list)

    @property
    def incomplete(self) -> bool:
        """True when a check that was meant to run did not."""
        return any(g.failed for g in self.gaps)

    def to_dict(self) -> dict[str, Any]:
        return {
            "findings": [f.to_dict() for f in self.findings],
            "tier1_summary": self.tier1_summary,
            "change_summary": self.change_summary.to_dict() if self.change_summary else None,
            "audit_data": self.audit_data.to_dict() if self.audit_data else None,
            "research": [r.to_dict() for r in self.research_results],
            "tiers_run": self.tiers_run,
            "duration": round(self.duration, 1),
            "complete": not self.incomplete,
            "not_checked": [g.to_dict() for g in self.gaps],
        }

    @property
    def has_critical(self) -> bool:
        from .findings import Severity
        return any(f.severity == Severity.CRITICAL for f in self.findings)


class AuditRunner:
    """Orchestrates audit tiers and assembles results."""

    def __init__(
        self,
        config: Config,
        verbose: bool = False,
        progress_callback: ProgressCallback | None = None,
        keep_snapshots: int | None = None,
    ):
        self.config = config
        self.verbose = verbose
        self._progress_cb = progress_callback
        # None = unlimited; a positive
        # integer = rolling retention of trend snapshot files.
        self.keep_snapshots = keep_snapshots

    def _emit(self, event: str, **data: Any) -> None:
        """Send a progress event if a callback is registered."""
        if self._progress_cb:
            self._progress_cb(event, data)

    def _check_source_folders(self) -> None:
        """Record a gap for a configured folder or file that is not there, and
        for a project with no source files: either reads as a clean result."""
        config = self.config
        folders = list(config.source_dirs) + list(config.shader_dirs)
        for folder in folders:
            if not (config.root / folder).exists():
                log.warning("Source directory not found: %s", config.root / folder)
                config.add_gap(0, "source folder", f"{folder} is not under {config.root}")
        if not enumerate_files(config.root, folders, config.source_extensions + [".glsl"],
                               config.exclude_dirs):
            config.add_gap(0, "source files", f"no source files found in {config.root}")

    def run(self, cancel_event: threading.Event | None = None) -> AuditResults:
        """Run all enabled audit tiers."""
        results = AuditResults()
        tiers = self.config.enabled_tiers
        start = time.monotonic()
        # Gaps found while loading the config (a missing tool) are recorded by
        # the tier that wanted it, so a re-used config starts empty.
        self.config.gaps.clear()
        if {1, 2, 4} & set(tiers):  # the tiers that read the source folders
            self._check_source_folders()

        def cancelled() -> bool:
            return bool(cancel_event and cancel_event.is_set())

        log.info("Starting audit: %s (tiers: %s)", self.config.project_name, tiers)
        self._emit("audit_start", project=self.config.project_name, tiers=tiers)

        # Phase 1: Tier 1 must run first (build must succeed before analysis)
        if 1 in tiers:
            if cancel_event and cancel_event.is_set():
                self._emit("cancelled")
                log.info("Audit cancelled by user")
            else:
                results.tiers_run.append(1)
                self._emit("tier_start", tier=1, name="Build & Static Analysis")
                self._run_tier1(results)
                self._emit("tier_end", tier=1, findings_count=len(results.findings))

        # Phase 2: Tiers 2, 3, 4, 6 can run in parallel (independent of each other).
        # D4 (2.6.0): Tier 6 (feature coverage) is filesystem-only, no cross
        # dependencies on other tiers, so it joins the parallel group.
        parallel_tiers = [t for t in [2, 3, 4, 6] if t in tiers]
        if parallel_tiers and not cancelled():
            self._run_parallel_tiers(results, parallel_tiers, cancel_event)

        # Phase 3: Tier 5 needs findings from earlier tiers for research context
        if 5 in tiers and not cancelled():
            results.tiers_run.append(5)
            self._emit("tier_start", tier=5, name="Online Research")
            self._run_tier5(results)
            self._emit("tier_end", tier=5, findings_count=len(results.findings))

        for tier in tiers:
            if tier not in results.tiers_run:
                reason = "cancelled before it ran" if cancelled() else "not a known tier"
                self.config.add_gap(tier, "tier", reason)

        # Pipeline ordering:
        #   1. deduplicate    — collapse same-dedup_key entries
        #      (then the text of any line that holds a secret is hidden)
        #   2. corroborate    — tag/promote/demote based on multi-source signal (D2, 2.4.0)
        #   3. overrides      — user's explicit severity choices
        #   4. auto-demotion  — lowers severity of noisy rules; runs after the
        #                       overrides and does not skip overridden findings
        #   5. verified tags  — apply human-review signal (D3, 2.5.0), tag only (no filter)
        #   6. suppressions   — last-mile filter
        # Dedup is idempotent; ReportBuilder.build() calling it again is
        # harmless but avoids regressions if future callers bypass the
        # runner pipeline.
        from .findings import apply_severity_overrides, deduplicate
        from .secret_lines import hide_secrets
        from .corroboration import corroborate
        results.findings = deduplicate(results.findings)
        # Before the statistics, the proposals and every output below.
        hide_secrets(self.config, results.findings, results.audit_data, self.config.gaps)
        corr_cfg = self.config.get("corroboration", default={}) or {}
        results.findings = corroborate(results.findings, corr_cfg)

        severity_overrides = self.config.get("severity_overrides", default=[])
        if severity_overrides:
            results.findings = apply_severity_overrides(results.findings, severity_overrides)
            log.info("Applied %d severity override rules", len(severity_overrides))

        # Phase 2 of the self-learning loop — auto-demote rules whose
        # historical noise_ratio exceeds the configured threshold.
        # Reads the (previous runs') .audit_stats.json; the CURRENT
        # run's results don't influence this pass (they'll be written
        # to stats at the end of this pipeline, affecting the NEXT
        # run). User severity_overrides above run first, but
        # apply_auto_demotions does not skip overridden findings, so it can
        # still lower a severity the user set.
        try:
            from .findings import apply_auto_demotions
            from .stats import compute_demotions, load_stats
            auto_cfg = self.config.get("auto_demote", default={}) or {}
            prior_stats = load_stats(self.config.root)
            demotions = compute_demotions(prior_stats, auto_cfg)
            if demotions:
                applied = apply_auto_demotions(results.findings, demotions)
                if applied:
                    for rid, count in sorted(applied.items()):
                        r = prior_stats.rules.get(rid)
                        noise = f"{r.noise_ratio * 100:.0f}%" if r else "?"
                        log.info(
                            "Auto-demoted %d findings under rule '%s' "
                            "(historical noise %s across %s hits)",
                            count, rid, noise,
                            r.hits if r else "?",
                        )
        except Exception as e:
            # Self-learning is diagnostic; a bug here must not break
            # the audit run.
            log.warning("Auto-demotion step failed: %s", e)

        # D3 (2.5.0): tag verified findings so reviewers can distinguish
        # reviewed-real-still-needs-fixing from not-yet-looked-at. This
        # runs before suppressions because suppression is a last-mile
        # filter — if a finding is both verified and suppressed, the
        # suppression takes effect (reviewer chose to hide it).
        from .verified import load_verified, apply_verified_tags
        verified_keys = load_verified(self.config.root)
        if verified_keys:
            verified_count = apply_verified_tags(results.findings, verified_keys)
            log.info("Tagged %d findings as [VERIFIED] from %d keys",
                     verified_count, len(verified_keys))

        # Apply finding suppressions before reporting
        from .suppress import load_suppressions, filter_suppressed
        suppressed = load_suppressions(self.config.root)

        # Update per-rule statistics BEFORE the suppress filter removes
        # entries — the whole point of the stats layer is to notice when
        # a rule fires 30 times and gets suppressed 30 times, which
        # requires seeing the suppressed findings too. See
        # ``lib/stats.py`` module docstring.
        try:
            from .stats import load_stats, save_stats, unreadable_backup, update_stats
            if unreadable_backup(self.config.root) is not None:
                self.config.add_gap(
                    0, "rule history",
                    ".audit_stats.json could not be read; a copy was kept and "
                    "counting restarted", failed=False)
            stats = load_stats(self.config.root)
            pre_filter_duration = time.monotonic() - start
            update_stats(
                stats=stats,
                findings=results.findings,
                suppressed_keys=suppressed,
                tiers_run=results.tiers_run,
                duration_s=pre_filter_duration,
            )
            save_stats(stats, self.config.root)
            log.info("Updated .audit_stats.json — %d rules tracked",
                     len(stats.rules))

            # Phase 3 (propose-fix): with the per-rule history just updated
            # and the full pre-filter findings still in hand, mine the
            # false-positive set of noisy tier-2 rules for a common signature
            # and write an advisory exclude_pattern suggestion file. Runs here
            # (before filter_suppressed) because it needs the suppressed
            # findings' matched text, which the filter is about to drop.
            from .stats import compute_proposals, render_proposals_markdown
            propose_cfg = self.config.get("propose_fixes", default={}) or {}
            proposals = compute_proposals(
                stats=stats,
                findings=results.findings,
                suppressed_keys=suppressed,
                patterns=self.config.patterns,
                policy=propose_cfg,
            )
            out_name = propose_cfg.get("output_file", ".audit_propose_fixes.md")
            out_path = self.config.root / out_name
            if proposals:
                out_path.write_text(render_proposals_markdown(proposals) + "\n")
                log.info(
                    "Phase 3: wrote %d exclude_pattern proposal(s) to %s",
                    len(proposals), out_path,
                )
            else:
                # The file is this run's proposals; an older run's would
                # be printed by --propose-fixes-show as if current.
                out_path.unlink(missing_ok=True)
        except Exception as e:
            # Stats are a diagnostic sidecar; never break the run on
            # stats-layer failure.
            log.warning("Failed to update audit stats: %s", e)

        if suppressed:
            results.findings, suppressed_count = filter_suppressed(results.findings, suppressed)
            log.info("Suppressed %d findings (%d active)", suppressed_count, len(results.findings))

        if cancelled():
            self.config.add_gap(0, "run", "cancelled by the user")
        results.gaps = list(self.config.gaps)
        results.duration = time.monotonic() - start
        log.info("Audit complete in %.1fs — %d findings", results.duration, len(results.findings))
        self._emit("audit_end", duration=round(results.duration, 1),
                   total_findings=len(results.findings))

        # Save trend snapshot after each run. D5 (2.2.0): also pass
        # tier1_summary, audit_data, and duration so the snapshot carries
        # baseline metadata for the next run's Baseline Comparison
        # section. tier1_summary may be empty when Tier 1 wasn't run;
        # save_snapshot handles that gracefully.
        try:
            from .trends import save_snapshot
            report_dir = self.config.report_path.parent
            report_dir.mkdir(parents=True, exist_ok=True)
            save_snapshot(
                report_dir,
                results.findings,
                keep=self.keep_snapshots,
                tier1_summary=results.tier1_summary,
                audit_data=results.audit_data,
                duration=results.duration,
                complete=not results.incomplete,
            )
        except Exception as e:
            log.warning("Failed to save trend snapshot: %s", e)

        return results

    def _run_tier1(self, results: AuditResults) -> None:
        """Run Tier 1: Build, cppcheck, clang-tidy in parallel."""
        log.info("=== Tier 1: Build & Static Analysis ===")

        def run_build() -> tuple[list[Finding], dict]:
            """Execute build step and return (findings, summary)."""
            self._emit("step_start", tier=1, step="build")
            from . import tier1_build
            findings, summary = tier1_build.run(self.config)
            self._emit("step_end", tier=1, step="build", findings=len(findings))
            return findings, summary

        def run_cppcheck() -> list[Finding]:
            """Execute cppcheck step and return findings."""
            self._emit("step_start", tier=1, step="cppcheck")
            from . import tier1_cppcheck
            findings = tier1_cppcheck.run(self.config)
            self._emit("step_end", tier=1, step="cppcheck", findings=len(findings))
            return findings

        def run_clangtidy() -> list[Finding]:
            """Execute clang-tidy step and return findings."""
            self._emit("step_start", tier=1, step="clang-tidy")
            from . import tier1_clangtidy
            findings = tier1_clangtidy.run(self.config)
            self._emit("step_end", tier=1, step="clang-tidy", findings=len(findings))
            return findings

        with ThreadPoolExecutor(max_workers=3, thread_name_prefix="tier1") as executor:
            build_future = executor.submit(run_build)
            cppcheck_future = executor.submit(run_cppcheck)
            clangtidy_future = executor.submit(run_clangtidy)

            # Collect build results
            try:
                build_findings, build_summary = build_future.result()
                results.findings.extend(build_findings)
                results.tier1_summary = build_summary
            except Exception as e:
                log.error("Build step failed: %s", e)
                self.config.add_gap(1, "build", f"crashed: {e!r}")

            # Collect cppcheck results
            try:
                cppcheck_findings = cppcheck_future.result()
                results.findings.extend(cppcheck_findings)
            except Exception as e:
                log.error("cppcheck step failed: %s", e)
                self.config.add_gap(1, "cppcheck", f"crashed: {e!r}")

            # Collect clang-tidy results
            try:
                clangtidy_findings = clangtidy_future.result()
                results.findings.extend(clangtidy_findings)
            except Exception as e:
                log.error("clang-tidy step failed: %s", e)
                self.config.add_gap(1, "clang-tidy", f"crashed: {e!r}")

    def _run_parallel_tiers(
        self,
        results: AuditResults,
        tier_nums: list[int],
        cancel_event: threading.Event | None,
    ) -> None:
        """Run tiers 2-4, 6 in parallel using threads. Each returns its data independently."""
        tier_names = {
            2: "Pattern Scanning",
            3: "Changed Files",
            4: "Statistics",
            6: "Feature Coverage",
        }

        def run_tier(tier_num: int) -> dict:
            """Execute a single tier and return its results."""
            if cancel_event and cancel_event.is_set():
                return {"tier": tier_num, "findings": [], "data": None}

            self._emit("tier_start", tier=tier_num, name=tier_names[tier_num])

            if tier_num == 2:
                from . import tier2_patterns
                findings = tier2_patterns.run(self.config)
                return {"tier": 2, "findings": findings}
            elif tier_num == 3:
                from . import tier3_changes
                change_summary, diff_findings = tier3_changes.run(self.config)
                return {"tier": 3, "findings": diff_findings, "change_summary": change_summary}
            elif tier_num == 4:
                from . import tier4_stats
                audit_data, complexity_findings = tier4_stats.run(self.config)
                return {"tier": 4, "findings": complexity_findings, "audit_data": audit_data}
            elif tier_num == 6:
                # D4 (2.6.0): Tier 6 feature coverage — subsystems without tests
                from . import tier6_coverage
                findings = tier6_coverage.run(self.config)
                return {"tier": 6, "findings": findings}
            return {"tier": tier_num, "findings": []}

        with ThreadPoolExecutor(max_workers=3, thread_name_prefix="tier") as executor:
            futures: dict[int, Future] = {}
            for t in tier_nums:
                results.tiers_run.append(t)
                futures[t] = executor.submit(run_tier, t)

            for tier_num, future in futures.items():
                try:
                    tier_result = future.result()
                    results.findings.extend(tier_result.get("findings", []))
                    if "change_summary" in tier_result:
                        results.change_summary = tier_result["change_summary"]
                    if "audit_data" in tier_result:
                        results.audit_data = tier_result["audit_data"]
                except Exception as e:
                    log.error("Tier %d failed: %s", tier_num, e)
                    self.config.add_gap(tier_num, "tier", f"crashed: {e!r}")
                finally:
                    self._emit("tier_end", tier=tier_num, findings_count=len(results.findings))

    def _run_tier5(self, results: AuditResults) -> None:
        """Run Tier 5: Online research."""
        log.info("=== Tier 5: Research ===")
        from . import tier5_research
        try:
            results.research_results = tier5_research.run(self.config, results.findings)
        except Exception as e:
            log.error("Tier 5 failed: %s", e)
            self.config.add_gap(5, "tier", f"crashed: {e!r}")

    def build_report(self, results: AuditResults, diff=None) -> str:
        """Generate the markdown report from results."""
        # Load trend data if available. The just-saved snapshot is
        # included in the load (snapshots[0]); snapshots[1] is the
        # immediately preceding run that the Baseline Comparison
        # contrasts against.
        trend_report = None
        baseline_comparison = None
        try:
            from .trends import (
                compute_baseline_comparison,
                compute_trends,
                load_snapshots,
            )
            report_dir = self.config.report_path.parent
            snapshots = load_snapshots(report_dir)
            if len(snapshots) >= 2:
                trend_report = compute_trends(snapshots)
                baseline_comparison = compute_baseline_comparison(snapshots)
        except Exception as e:
            log.warning("Failed to load trend data: %s", e)

        builder = ReportBuilder(self.config)
        return builder.build(
            findings=results.findings,
            tier1_summary=results.tier1_summary,
            change_summary=results.change_summary,
            audit_data=results.audit_data,
            research_results=results.research_results,
            tiers_run=results.tiers_run,
            duration=results.duration,
            diff=diff,
            trend_report=trend_report,
            baseline_comparison=baseline_comparison,
            gaps=results.gaps,
        )
