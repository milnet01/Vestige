// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file audio_mix_monitor.cpp
/// @brief Phase 10 AX12 — per-bus producer-push analysis tap.
#include "audio/audio_mix_monitor.h"
#include "audio/audio_clip.h"

#include <algorithm>

namespace Vestige
{

namespace
{
/// @brief Sum `gain * s[i]` into @a acc, growing @a acc (zero-fill) to cover
///        @a n. The one primitive behind both `accumulateBusFrame` and the
///        monitor's per-frame accumulation, so their semantics can't drift.
void mixAddInto(std::vector<float>& acc, const float* s, std::size_t n, float gain)
{
    if (s == nullptr || n == 0)
    {
        return;
    }
    if (acc.size() < n)
    {
        acc.resize(n, 0.0f);
    }
    for (std::size_t i = 0; i < n; ++i)
    {
        acc[i] += gain * s[i];
    }
}
}  // namespace

void accumulateBusFrame(const std::vector<MixSubmission>& subs,
                        std::vector<float>& out)
{
    out.clear();
    for (const MixSubmission& sub : subs)
    {
        mixAddInto(out, sub.samples, sub.count, sub.gain);
    }
}

void AudioMixMonitor::setActive(bool active)
{
    m_active = active;
    if (!active)
    {
        // Clear pending (a frame's submissions never leak) and free the rings
        // (tab-closed zero-memory reclaim, §5).
        for (BusState& b : m_bus)
        {
            b.pending.clear();
            b.pending.shrink_to_fit();
            b.pendingUsed = false;
            b.store.clear();
            b.store.shrink_to_fit();
            b.capacity = 0;
            b.next = 0;
            b.count = 0;
            b.hadRecentSignal = false;
        }
    }
}

void AudioMixMonitor::submit(AudioBus bus, const float* mono, std::size_t n,
                             float gain, int sampleRate)
{
    if (!m_active)
    {
        return;  // no-op when inactive (INV-6)
    }
    if (!formatInRange(1, static_cast<std::uint32_t>(sampleRate)))
    {
        return;  // a rate no decoder accepts would size the ring wrongly
    }
    BusState& b = m_bus[index(bus)];
    mixAddInto(b.pending, mono, n, gain);
    b.pendingUsed = true;
    b.rate = sampleRate;  // most-recent submit's rate (§3.2)
}

void AudioMixMonitor::flushFrame()
{
    if (!m_active)
    {
        return;
    }
    for (BusState& b : m_bus)
    {
        b.hadRecentSignal = b.pendingUsed;
        if (b.pendingUsed)
        {
            // Keep the newest WINDOW + HISTORY_SECONDS·rate samples. rate > 0
            // here (a submit set it this frame).
            const std::size_t cap =
                kMixMonitorWindow +
                static_cast<std::size_t>(kMixMonitorHistorySeconds *
                                         static_cast<float>(b.rate));
            appendToStore(b, b.pending.data(), b.pending.size(), cap);
            b.pending.clear();
            b.pendingUsed = false;
        }
        // else: idle bus — nothing appended, ring holds its last trace (freeze).
    }
}

void AudioMixMonitor::appendToStore(BusState& b, const float* s, std::size_t n,
                                    std::size_t capacity)
{
    if (capacity != b.capacity)
    {
        // A rate change: lay the newest samples out again at the new size.
        const MixMonitorRing old = view(b);
        const std::size_t keep = std::min(old.size(), capacity);
        std::vector<float> store(2 * capacity, 0.0f);
        std::copy(old.end() - static_cast<std::ptrdiff_t>(keep), old.end(), store.begin());
        std::copy(store.begin(), store.begin() + static_cast<std::ptrdiff_t>(keep),
                  store.begin() + static_cast<std::ptrdiff_t>(capacity));
        b.store.swap(store);
        b.capacity = capacity;
        b.next = keep % capacity;
        b.count = keep;
    }
    if (n > capacity)
    {
        s += n - capacity;  // only the newest capacity samples survive
        n = capacity;
    }
    for (std::size_t i = 0; i < n; ++i)
    {
        b.store[b.next] = s[i];
        b.store[b.next + capacity] = s[i];
        b.next = (b.next + 1 == capacity) ? 0 : b.next + 1;
    }
    b.count = std::min(b.count + n, capacity);
}

MixMonitorRing AudioMixMonitor::view(const BusState& b)
{
    if (b.count == 0)
    {
        return {};
    }
    const std::size_t start = (b.next + b.capacity - b.count) % b.capacity;
    return {b.store.data() + start, b.count};
}

MixMonitorRing AudioMixMonitor::ring(AudioBus bus) const
{
    return view(m_bus[index(bus)]);
}

int AudioMixMonitor::rateHz(AudioBus bus) const
{
    return m_bus[index(bus)].rate;
}

bool AudioMixMonitor::hadRecentSignal(AudioBus bus) const
{
    return m_bus[index(bus)].hadRecentSignal;
}

} // namespace Vestige
