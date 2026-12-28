// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file drm_fdinfo.h
/// @brief This process's graphics clients, from the kernel's
///        `/proc/self/fdinfo` records (Linux, Documentation/gpu/drm-usage-stats.rst).
///
/// The one parser of those records: MemoryTracker takes the video memory from
/// them, MachineLoadSampler the engine time.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Vestige
{

/// @brief One DRM client: an open connection to one graphics card. A figure is
///        empty when the record does not give it.
struct DrmClient
{
    std::string pdev;                 ///< The card's PCI address, e.g. `0000:30:00.0`; may be empty.
    unsigned long long clientId = 0;  ///< Unique only on its own card.
    std::optional<unsigned long long> engineNs;  ///< Time on all the card's engines, summed.
    std::optional<unsigned long long> gfxNs;     ///< Time on the graphics engine alone.
    std::optional<std::uint64_t> vramBytes;  ///< drm-resident-vram, else drm-memory-vram (older kernels).
};

/// @brief Parses one fdinfo record. Empty when it names no DRM client.
std::optional<DrmClient> parseDrmFdinfo(const std::string& text);

/// @brief The clients in @p fdinfoTexts, each once. Descriptors can share a
///        client (a dup, a reopened node), and the kernel says to count it
///        once per card; the highest of each figure is kept.
std::vector<DrmClient> uniqueDrmClients(const std::vector<std::string>& fdinfoTexts);

/// @brief This process's own clients now. Empty where there is no
///        `/proc/self/fdinfo`.
std::vector<DrmClient> readOwnDrmClients();

/// @brief The whole of a small `/proc` or `/sys` file; empty if unreadable.
std::string readKernelTextFile(const std::string& path);

} // namespace Vestige
