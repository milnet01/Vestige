// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file memory_tracker.h
/// @brief CPU heap and GPU VRAM usage tracking.
#pragma once

#include "profiler/drm_fdinfo.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Vestige
{

/// @brief Tracks CPU heap allocation stats and GPU VRAM usage.
///
/// CPU tracking uses atomic counters fed by `recordAlloc` / `recordFree`.
/// No global new/delete override in the engine calls them, so outside tests
/// the CPU figures stay at zero. The Performance panel therefore shows only
/// GPU VRAM (3D_E-0787).
/// GPU VRAM used is this process's own, read every GPU_UPDATE_INTERVAL frames.
/// On Linux it comes from the process's DRM clients on the card it renders on,
/// and that card's total from AMD sysfs. On Windows both come from DXGI: used
/// is summed over the adapters, and the total is that of the one used most.
/// Elsewhere, or on a kernel without DRM fdinfo memory keys, the used figure
/// is unknown (3D_E-0820).
class MemoryTracker
{
public:
    /// @brief Updates GPU VRAM stats (amortized). Call once per frame.
    void update();

    // --- CPU stats ---

    /// @brief Total bytes currently allocated on the CPU heap.
    static size_t getCpuAllocatedBytes();

    /// @brief Total number of live allocations.
    static size_t getCpuAllocationCount();

    /// @brief Peak CPU allocation since start.
    static size_t getCpuPeakBytes();

    /// @brief Records an allocation. Nothing in the engine calls this yet.
    static void recordAlloc(size_t bytes);

    /// @brief Records a free. Nothing in the engine calls this yet.
    static void recordFree(size_t bytes);

    // --- GPU stats ---

    /// @brief GPU VRAM this process uses (MB). Meaningful only when
    ///        hasGpuUsed() is true.
    size_t getGpuUsedMB() const { return m_gpuUsedMB; }

    /// @brief Whether the process's own VRAM use could be read.
    bool hasGpuUsed() const { return m_gpuUsedKnown; }

    /// @brief GPU VRAM total capacity (MB).
    size_t getGpuTotalMB() const { return m_gpuTotalMB; }

    /// @brief How much VRAM this process uses on one card.
    struct CardVram
    {
        std::string pdev;  ///< The card's PCI address; may be empty.
        uint64_t usedBytes = 0;
    };

    /// @brief This process's VRAM on the card it renders on: the one its
    ///        clients spent the most engine time on. Empty when no client
    ///        reports VRAM, which means unknown, not zero.
    static std::optional<CardVram> renderingCardVram(const std::vector<DrmClient>& clients);

private:
    void readGpuVram();

    size_t m_gpuUsedMB = 0;
    bool m_gpuUsedKnown = false;
    size_t m_gpuTotalMB = 0;
    std::string m_totalPdev;  ///< The card m_gpuTotalMB was read from (Linux).
    int m_updateCounter = 0;
    static constexpr int GPU_UPDATE_INTERVAL = 60;

    // Static atomic counters for thread-safe heap tracking
    static std::atomic<size_t> s_allocatedBytes;
    static std::atomic<size_t> s_allocationCount;
    static std::atomic<size_t> s_peakBytes;
};

} // namespace Vestige
