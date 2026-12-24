# Copyright (c) 2026 Anthony Schemel
# SPDX-License-Identifier: MIT

"""Bridge between AuditRunner and the web UI — threading, events, log capture."""

from __future__ import annotations

import logging
import queue
import threading
import time
from collections import deque
from typing import Any, Callable

import sys
from pathlib import Path

# Ensure lib is importable
AUDIT_ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(AUDIT_ROOT))

from lib.config import load_config
from lib.runner import AuditRunner


def _offer(event_queue: queue.Queue, event: dict[str, Any]) -> None:
    """Queue a progress or log event; drop it when the queue is full.

    Nothing may be reading (no browser on /api/events), and a blocking put
    would then stop the audit thread for ever.
    """
    try:
        event_queue.put_nowait(event)
    except queue.Full:
        pass


def _deliver(event_queue: queue.Queue, event: dict[str, Any]) -> None:
    """Queue a final event (complete, error), discarding the oldest queued
    events to make room: a reader that connects late must still see the end."""
    while True:
        try:
            event_queue.put_nowait(event)
            return
        except queue.Full:
            try:
                event_queue.get_nowait()
            except queue.Empty:
                pass


class QueueLogHandler(logging.Handler):
    """Captures log records and publishes them as events."""

    def __init__(self, publish: Callable[[dict[str, Any]], None]):
        super().__init__()
        self._publish = publish

    def emit(self, record: logging.LogRecord) -> None:
        try:
            self._publish({
                "type": "log",
                "level": record.levelname.lower(),
                "message": self.format(record),
                "timestamp": time.time(),
            })
        except Exception:
            # A log handler must never raise into the code being logged, but
            # swallowing silently loses the failure entirely. handleError is
            # the stdlib route: it honours logging.raiseExceptions so the
            # problem is visible in development and quiet in production.
            self.handleError(record)


class AuditSession:
    """Manages a single audit run with event streaming."""

    def __init__(self) -> None:
        self.event_queue: queue.Queue = queue.Queue(maxsize=1000)
        self._thread: threading.Thread | None = None
        self._cancel_flag = threading.Event()
        self._log_handler: QueueLogHandler | None = None
        self.results: dict | None = None
        self.running = False
        self.error: str | None = None
        self.cancelled = False
        # Where the last started run writes its report.
        self.report_path: Path | None = None
        self._lock = threading.Lock()
        # Each /api/events reader has its own queue, and ``_history`` lets
        # one that connects late see the run so far.
        self._history: deque[dict[str, Any]] = deque(maxlen=1000)
        self._readers: list[queue.Queue] = []

    def subscribe(self) -> queue.Queue:
        """A queue of this run's events, past and future."""
        reader: queue.Queue = queue.Queue(maxsize=1100)
        with self._lock:
            for event in self._history:
                reader.put_nowait(event)
            self._readers.append(reader)
        return reader

    def unsubscribe(self, reader: queue.Queue) -> None:
        with self._lock:
            if reader in self._readers:
                self._readers.remove(reader)

    def _publish(self, event: dict[str, Any], final: bool = False) -> None:
        send = _deliver if final else _offer
        with self._lock:
            self._history.append(event)
            for target in [self.event_queue, *self._readers]:
                send(target, event)

    def start(
        self,
        config_path: str | None,
        project_root: str | None,
        tiers: list[int] | None = None,
        base_ref: str | None = None,
        verbose: bool = False,
    ) -> None:
        """Start an audit in a background thread."""
        with self._lock:
            if self.running:
                raise RuntimeError("Audit already running")
            self.running = True

        self._cancel_flag.clear()
        self.results = None
        self.error = None
        self.cancelled = False
        with self._lock:
            self._history.clear()

        # Drain any old events
        while not self.event_queue.empty():
            try:
                self.event_queue.get_nowait()
            except queue.Empty:
                break

        def _run() -> None:
            # Setup log capture
            self._log_handler = QueueLogHandler(self._publish)
            self._log_handler.setFormatter(
                logging.Formatter("%(asctime)s [%(levelname)s] %(message)s", "%H:%M:%S")
            )
            audit_logger = logging.getLogger("audit")
            audit_logger.addHandler(self._log_handler)

            try:
                config = load_config(config_path, project_root=project_root)

                if tiers:
                    config.raw["tiers"] = tiers
                if base_ref:
                    config.raw["changes"]["base_ref"] = base_ref

                self.report_path = getattr(config, "report_path", None)

                runner = AuditRunner(
                    config,
                    verbose=verbose,
                    progress_callback=self._on_progress,
                )
                result_obj = runner.run(cancel_event=self._cancel_flag)

                # Build the markdown report
                runner.build_report(result_obj)

                self.results = result_obj.to_dict()
                self.cancelled = self._cancel_flag.is_set()
                self._publish({
                    "type": "cancelled" if self.cancelled else "complete",
                    "results": self.results,
                    "timestamp": time.time(),
                }, final=True)

            except Exception as e:
                self.error = str(e)
                self._publish({
                    "type": "error",
                    "message": str(e),
                    "timestamp": time.time(),
                }, final=True)
            finally:
                with self._lock:
                    self.running = False
                audit_logger.removeHandler(self._log_handler)

        self._thread = threading.Thread(target=_run, daemon=True)
        self._thread.start()

    def stop(self) -> None:
        """Cancel a running audit (cooperative — stops between tiers)."""
        self._cancel_flag.set()

    def _on_progress(self, event_type: str, data: dict[str, Any]) -> None:
        """Called by AuditRunner on each progress event."""
        # The final event is sent by the run thread, with the results.
        if event_type == "cancelled":
            return
        data["type"] = event_type
        data["timestamp"] = time.time()
        self._publish(data)

    def get_status(self) -> dict[str, Any]:
        """Return current session state."""
        return {
            "running": self.running,
            "results": self.results,
            "error": self.error,
            "cancelled": self.cancelled,
        }
