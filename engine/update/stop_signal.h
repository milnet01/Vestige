// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file stop_signal.h
/// @brief Asks a worker thread to finish early, and wakes it if it waits.
#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>

namespace Vestige::Update
{

/// @brief One thread calls request(); the worker checks requested() between
///        pieces of work and waits only through waitFor().
class StopSignal
{
public:
    void request();
    bool requested() const { return m_requested.load(std::memory_order_acquire); }

    /// @brief Waits for @a duration. Returns false as soon as a stop is
    ///        requested. Time the computer spends asleep adds at most one
    ///        second, so a wait that outlasts another program's still does.
    bool waitFor(std::chrono::milliseconds duration);

private:
    std::atomic<bool> m_requested{false};
    std::mutex m_mutex;
    std::condition_variable m_wake;
};

}  // namespace Vestige::Update
