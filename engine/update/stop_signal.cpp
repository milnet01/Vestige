// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file stop_signal.cpp
/// @brief StopSignal: a stop flag with a wait that it can end.
#include "update/stop_signal.h"

#include <algorithm>

namespace Vestige::Update
{

void StopSignal::request()
{
    {
        // Under the lock, so a worker about to wait cannot miss the wake-up.
        const std::lock_guard<std::mutex> lock(m_mutex);
        m_requested.store(true, std::memory_order_release);
    }
    m_wake.notify_all();
}

bool StopSignal::waitFor(std::chrono::milliseconds duration)
{
    // Counted in steps of a second: a step that spans a sleep of the computer
    // still counts as one second.
    constexpr std::chrono::milliseconds STEP{1000};
    std::unique_lock<std::mutex> lock(m_mutex);
    while (duration.count() > 0)
    {
        const std::chrono::milliseconds step = std::min(duration, STEP);
        if (m_wake.wait_for(lock, step, [this] { return requested(); }))
        {
            return false;
        }
        duration -= step;
    }
    return !requested();
}

}  // namespace Vestige::Update
