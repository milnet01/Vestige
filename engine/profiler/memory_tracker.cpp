// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file memory_tracker.cpp
/// @brief MemoryTracker implementation — CPU heap counters and this
///        process's VRAM: on Linux from DRM fdinfo, with the card's total
///        from AMD sysfs; on Windows both from DXGI.
#include "profiler/memory_tracker.h"

#ifdef VESTIGE_PLATFORM_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX  // windows.h must not define min and max over std's
#endif
#include <dxgi1_4.h>
#endif

#include <algorithm>
#include <cstdlib>
#include <map>
#include <tuple>

namespace Vestige
{

// Static atomic counters
std::atomic<size_t> MemoryTracker::s_allocatedBytes{0};
std::atomic<size_t> MemoryTracker::s_allocationCount{0};
std::atomic<size_t> MemoryTracker::s_peakBytes{0};

void MemoryTracker::update()
{
    ++m_updateCounter;
    if (m_updateCounter >= GPU_UPDATE_INTERVAL)
    {
        m_updateCounter = 0;
        readGpuVram();
    }
}

size_t MemoryTracker::getCpuAllocatedBytes()
{
    return s_allocatedBytes.load(std::memory_order_relaxed);
}

size_t MemoryTracker::getCpuAllocationCount()
{
    return s_allocationCount.load(std::memory_order_relaxed);
}

size_t MemoryTracker::getCpuPeakBytes()
{
    return s_peakBytes.load(std::memory_order_relaxed);
}

void MemoryTracker::recordAlloc(size_t bytes)
{
    size_t current = s_allocatedBytes.fetch_add(bytes, std::memory_order_relaxed) + bytes;
    s_allocationCount.fetch_add(1, std::memory_order_relaxed);

    // Update peak (lock-free CAS loop)
    size_t peak = s_peakBytes.load(std::memory_order_relaxed);
    while (current > peak)
    {
        if (s_peakBytes.compare_exchange_weak(peak, current, std::memory_order_relaxed))
        {
            break;
        }
    }
}

void MemoryTracker::recordFree(size_t bytes)
{
    // Clamp at zero on double-free / free-without-alloc. Plain fetch_sub would
    // wrap these atomics to SIZE_MAX and render every downstream display
    // nonsensical.
    size_t current = s_allocatedBytes.load(std::memory_order_relaxed);
    size_t desired = 0;
    do
    {
        desired = (bytes > current) ? 0 : (current - bytes);
    } while (!s_allocatedBytes.compare_exchange_weak(
        current, desired, std::memory_order_relaxed));

    size_t count = s_allocationCount.load(std::memory_order_relaxed);
    while (count > 0
           && !s_allocationCount.compare_exchange_weak(
                   count, count - 1, std::memory_order_relaxed))
    {
    }
}

std::optional<MemoryTracker::CardVram> MemoryTracker::renderingCardVram(
    const std::vector<DrmClient>& clients)
{
    // Mesa may open every card to probe it, so the card that did the work is
    // the one with the most engine time. Before any work, the most memory decides.
    struct CardUse
    {
        unsigned long long engineNs = 0;
        uint64_t vramBytes = 0;
    };
    std::map<std::string, CardUse> byCard;
    for (const DrmClient& client : clients)
    {
        if (client.vramBytes)
        {
            CardUse& use = byCard[client.pdev];
            use.engineNs += client.engineNs.value_or(0);
            use.vramBytes += *client.vramBytes;
        }
    }
    const auto busiest = std::max_element(
        byCard.begin(), byCard.end(),
        [](const auto& a, const auto& b)
        {
            return std::tie(a.second.engineNs, a.second.vramBytes)
                   < std::tie(b.second.engineNs, b.second.vramBytes);
        });
    if (busiest == byCard.end())
    {
        return std::nullopt;
    }
    return CardVram{busiest->first, busiest->second.vramBytes};
}

void MemoryTracker::readGpuVram()
{
#ifdef VESTIGE_PLATFORM_LINUX
    // Used: this process's own VRAM, from its DRM clients' fdinfo records.
    // amdgpu's mem_info_vram_used is card-wide, so a browser tab counted as
    // engine memory (3D_E-0820).
    const std::optional<CardVram> vram = renderingCardVram(readOwnDrmClients());
    m_gpuUsedKnown = vram.has_value();
    m_gpuUsedMB = vram ? static_cast<size_t>(vram->usedBytes / (1024ULL * 1024ULL)) : 0;

    // Total: the same card's capacity, the panel's denominator, from amdgpu's
    // sysfs file. It never changes, so it is read once per card.
    if (vram && vram->pdev != m_totalPdev)
    {
        m_totalPdev = vram->pdev;
        const std::string total =
            readKernelTextFile("/sys/bus/pci/devices/" + vram->pdev + "/mem_info_vram_total");
        m_gpuTotalMB = static_cast<size_t>(std::strtoull(total.c_str(), nullptr, 10)
                                           / (1024ULL * 1024ULL));
    }
#elif defined(VESTIGE_PLATFORM_WINDOWS)
    // Used: this process's own video memory. Windows' video memory manager
    // keeps the figure per process and per adapter, whichever graphics API
    // made the allocations, so OpenGL's are counted. Summed over every
    // adapter: on a laptop the driver, not the engine, picks which one draws.
    // The adapters are found once; making a factory costs too much to repeat
    // on every reading. They are held until the process exits.
    static const std::vector<IDXGIAdapter3*> adapters = []()
    {
        std::vector<IDXGIAdapter3*> found;
        IDXGIFactory1* factory = nullptr;
        if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
        {
            return found;
        }
        IDXGIAdapter1* adapter = nullptr;
        for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i)
        {
            IDXGIAdapter3* adapter3 = nullptr;
            if (SUCCEEDED(adapter->QueryInterface(IID_PPV_ARGS(&adapter3))))
            {
                found.push_back(adapter3);
            }
            adapter->Release();
        }
        factory->Release();
        return found;
    }();

    uint64_t usedBytes = 0;
    uint64_t busiestBytes = 0;
    bool known = false;
    bool haveTotal = false;
    for (IDXGIAdapter3* adapter : adapters)
    {
        DXGI_QUERY_VIDEO_MEMORY_INFO info{};
        if (FAILED(adapter->QueryVideoMemoryInfo(0, DXGI_MEMORY_SEGMENT_GROUP_LOCAL, &info)))
        {
            continue;
        }
        known = true;
        usedBytes += info.CurrentUsage;

        // Total: the capacity of the adapter this process uses most, the
        // panel's denominator. The first adapter stands in until one is used.
        DXGI_ADAPTER_DESC desc{};
        if ((!haveTotal || info.CurrentUsage > busiestBytes)
            && SUCCEEDED(adapter->GetDesc(&desc)))
        {
            haveTotal = true;
            busiestBytes = info.CurrentUsage;
            m_gpuTotalMB = static_cast<size_t>(desc.DedicatedVideoMemory / (1024ULL * 1024ULL));
        }
    }
    m_gpuUsedKnown = known;
    m_gpuUsedMB = static_cast<size_t>(usedBytes / (1024ULL * 1024ULL));
#endif
}

} // namespace Vestige
