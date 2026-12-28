// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file async_driver.h
/// @brief W1 / W2 — run a Python driver on a worker thread and poll
///        from the render loop without blocking the GUI.
///
/// Shape:
///   1. Caller builds the same ``script + argv + stdinContents`` triple
///      it would pass to ``runDriverCaptured``.
///   2. ``AsyncDriverJob::start(...)`` spawns a worker; the call
///      returns immediately.
///   3. Each frame the caller invokes ``poll()``, which reports Idle /
///      Running / Done without blocking.
///   4. For long-running drivers (W2 PySR), the caller can call
///      ``drainStdoutChunk()`` each frame to pull new output as the
///      child prints it, and ``cancel()`` to send SIGTERM to the
///      child process (auto-escalates to SIGKILL after a grace
///      period if the child ignores the polite signal).
///   5. Once ``Done``, the caller invokes ``takeResult()`` once to
///      retrieve the captured output (the full stream, including
///      chunks already drained), which also resets the job to ``Idle`` so a fresh
///      ``start()`` can be issued.
///
/// Scope boundaries:
///   - One job per instance. ``start()`` rejects overlapping runs.
#pragma once

#include "benchmark.h"  // CapturedDriverOutput, DriverProcess

#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace Vestige
{

/// @brief Wraps a single async invocation of a Python driver.
///
/// One job at a time. ``start()`` rejects new work while a previous
/// run is still in-flight, which matches the UI (the button is
/// disabled while running) and avoids having to reason about
/// concurrent ownership of the result strings.
class AsyncDriverJob
{
public:
    enum class State
    {
        Idle,      ///< No run in flight; ``start()`` accepted.
        Running,   ///< Worker thread active; ``poll()`` reports Running.
        Done       ///< Worker finished; ``takeResult()`` ready.
    };

    AsyncDriverJob() = default;
    ~AsyncDriverJob();

    AsyncDriverJob(const AsyncDriverJob&) = delete;
    AsyncDriverJob& operator=(const AsyncDriverJob&) = delete;

    /// @brief Launch the driver on a worker thread.
    ///
    /// @param script Absolute or relative path to the Python script.
    ///               Must already be resolved by the caller —
    ///               ``AsyncDriverJob`` does not locate scripts.
    /// @param argv   Arguments appended after ``script`` on the
    ///               python3 command line.
    /// @param stdinContents Optional stdin payload piped into the
    ///                      child process.
    /// @return ``true`` if the worker was launched; ``false`` if a
    ///         previous run is still ``Running`` (caller should poll
    ///         first) or in the ``Done`` state pending ``takeResult``.
    bool start(const std::string& script,
               const std::vector<std::string>& argv,
               std::string stdinContents = {});

    /// @brief As start(), for any program: its name, looked up on PATH, and
    ///        its arguments. A program that is missing ends the job with exit
    ///        code 127.
    bool startCommand(const std::vector<std::string>& command,
                      std::string stdinContents = {});

    /// @brief Non-blocking state check. Call every frame.
    ///
    /// Transitions the internal state from ``Running`` → ``Done``
    /// the first time the worker signals completion. Safe to call
    /// when ``Idle`` — returns ``Idle``.
    ///
    /// Also drives the cancellation escalator: if ``cancel()`` was
    /// called more than ``cancelSigkillGraceSeconds()`` ago and the
    /// worker is still Running, sends SIGKILL once. PySR's embedded
    /// Julia runtime has been observed to ignore SIGTERM mid-sweep,
    /// so the escalation is load-bearing for the "Cancel" button UX.
    State poll();

    /// @brief Pull any stdout bytes that have arrived since the last
    ///        call, without waiting for the child to finish. Safe to
    ///        call from the main thread every frame.
    ///
    /// Returns an empty string when the worker hasn't produced new
    /// output yet (common for short idle frames during a PySR run).
    /// Bytes drained by this call ARE still included in the stdout_text
    /// of ``takeResult()``, which holds the full stream. Do not
    /// concatenate the two, or the output is doubled.
    std::string drainStdoutChunk();

    /// @brief Send SIGTERM to the child process and what it started.
    ///        Non-blocking.
    ///
    /// Returns ``false`` if the job isn't Running or the PID is no
    /// longer valid; ``true`` if the signal was delivered. ``poll()``
    /// will auto-escalate to SIGKILL if the child hasn't exited
    /// within the documented grace window.
    ///
    /// After cancel(), the job still transitions through Done (the
    /// worker thread needs to reap the child) and ``takeResult()``
    /// must still be called to recycle the instance. The result's
    /// ``error`` field is populated with a "cancelled by user"
    /// marker for UI display. A child killed without cancel() reads
    /// "terminated by signal N" instead.
    bool cancel();

    /// @brief Retrieve the captured output. Only valid once ``poll()``
    ///        has returned ``Done``; calling outside that window
    ///        returns an empty result with ``exit_code = -1`` and an
    ///        ``error`` of "no result pending".
    ///
    /// Resets the job to ``Idle`` on success, so a fresh ``start()``
    /// can follow immediately.
    CapturedDriverOutput takeResult();

    /// @brief Convenience check equivalent to ``poll() == Running``
    ///        but without the transition side-effect. Useful for
    ///        disabling a UI button without churning state.
    bool isRunning() const noexcept
    {
        return m_state.load(std::memory_order_acquire) == State::Running;
    }

    /// @brief Seconds since ``start()`` was called for the currently
    ///        in-flight or just-finished run. Returns 0.0f when idle.
    ///        Used by the UI for a "running 2.3s…" label.
    float elapsedSeconds() const noexcept;

    /// @brief Default grace window (seconds) between SIGTERM and SIGKILL.
    ///        The wall-clock value reads from `cancelSigkillGraceSeconds()`
    ///        — overridable per-instance via `setCancelSigkillGraceSeconds`
    ///        so tests don't have to wait the full production grace.
    static constexpr float CANCEL_SIGKILL_GRACE_SECONDS_DEFAULT = 3.0f;

    /// @brief Returns the current grace window in seconds.
    float cancelSigkillGraceSeconds() const noexcept
    {
        return m_cancelSigkillGraceSeconds;
    }

    /// @brief Overrides the grace window. Tests set this to 0.1f to
    ///        cut the SIGKILL-escalation wall-clock from 3 s to ~0.1 s.
    ///        Production callers leave the default unchanged.
    void setCancelSigkillGraceSeconds(float seconds) noexcept
    {
        m_cancelSigkillGraceSeconds = seconds;
    }

private:
    std::atomic<State> m_state{State::Idle};

    // PID of the running child process, or -1. The worker clears it under
    // the mutex before it reaps the child, and signalChild() sends under the
    // same mutex, so a signal cannot reach a process that was given the
    // number afterwards.
    std::mutex m_childMutex;
    int        m_childPid = -1;

    // Guarded by m_streamMutex — chunks read by the worker thread
    // but not yet drained by the main thread. drainStdoutChunk
    // swaps this out under the lock to keep the critical section
    // bounded to a pointer swap.
    std::mutex  m_streamMutex;
    std::string m_pendingStdout;

    // Result captured once the worker finishes (stdout_text is the
    // full concatenation; the main thread may have already drained
    // part of it via drainStdoutChunk). Only valid after Done.
    CapturedDriverOutput m_result;

    // Worker thread. Joined in takeResult() (success) or dtor
    // (safety net when the caller drops the job mid-run).
    std::thread m_worker;

    // Cancellation bookkeeping. m_cancelRequestedAt is written only
    // by the main thread (cancel / poll); the worker thread doesn't
    // touch it. m_sigkillSent guards against repeated SIGKILLs on
    // successive poll() frames.
    std::chrono::steady_clock::time_point m_cancelRequestedAt{};
    bool m_cancelRequested = false;
    bool m_sigkillSent     = false;

    // True once cancel() has signalled the child of the current run.
    // The worker thread reads it to tell a cancel from a kill that
    // came from somewhere else, so it is atomic.
    std::atomic<bool> m_cancelSignalled{false};

    // Grace window between SIGTERM and SIGKILL. Mutable via the
    // public setter so tests can shorten it; production leaves the
    // default 3.0f untouched.
    float m_cancelSigkillGraceSeconds = CANCEL_SIGKILL_GRACE_SECONDS_DEFAULT;

    std::chrono::steady_clock::time_point m_startedAt{};

    // Sets the state for a new run and starts the worker on @a proc.
    bool launch(DriverProcess proc, std::string stdinContents);

    // Sends a signal to the child and everything it started: one of those can
    // hold the child's stdout open, which the worker reads to its end. False
    // when there is no child to signal.
    bool signalChild(int signalNumber);

    void setChildPid(int pid);

    // Worker body. Pumps stdin into the child, reads stdout into
    // m_pendingStdout + m_result.stdout_text, waitpids, and stores
    // m_result + flips m_state to Done.
    void workerMain(DriverProcess proc, std::string stdinContents);

    // Join the worker thread if joinable. Safe to call multiple times.
    void joinWorker();
};

} // namespace Vestige
