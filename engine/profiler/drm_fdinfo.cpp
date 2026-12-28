// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file drm_fdinfo.cpp
/// @brief The parser of DRM fdinfo records.
#include "profiler/drm_fdinfo.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <map>
#include <sstream>
#include <system_error>
#include <utility>

namespace Vestige
{

namespace
{

/// Bytes in one @p unit of a drm-usage-stats memory key; 0 for an unknown unit.
std::uint64_t bytesPerUnit(const std::string& unit)
{
    if (unit.empty())
    {
        return 1;
    }
    if (unit == "KiB")
    {
        return 1024ULL;
    }
    return unit == "MiB" ? 1024ULL * 1024ULL : 0ULL;
}

/// Whether @p region is memory on the card itself. i915 calls it local, and
/// i915 and xe number the regions.
bool isCardMemory(const std::string& region)
{
    const std::string name = region.substr(0, region.find_last_not_of("0123456789") + 1);
    return name == "vram" || name == "local";
}

/// Whether the kernel keeps a record of the work done by @p glDriver, OpenGL's
/// vendor and renderer.
bool hasDrmRecord(const std::string& glDriver)
{
    for (const char* silent : {"NVIDIA", "NVK", "nouveau", "llvmpipe", "softpipe"})
    {
        if (glDriver.find(silent) != std::string::npos)
        {
            return false;
        }
    }
    // nouveau names the chip only: "Mesa NV137", "Mesa NVE4".
    const std::size_t chip = glDriver.find(" NV");
    return chip == std::string::npos || chip + 3 >= glDriver.size()
           || std::isxdigit(static_cast<unsigned char>(glDriver[chip + 3])) == 0;
}

} // namespace

std::optional<DrmClient> parseDrmFdinfo(const std::string& text)
{
    static const std::string DRM_PREFIX = "drm-";
    static const std::string ENGINE_PREFIX = "drm-engine-";
    static const std::string CYCLES_PREFIX = "drm-cycles-";
    static const std::string RESIDENT_PREFIX = "drm-resident-";
    DrmClient client;
    bool hasId = false;
    std::optional<std::uint64_t> residentVram;
    std::optional<std::uint64_t> oldKeyVram;  // drm-memory-vram, before drm-resident-vram
    std::istringstream lines(text);
    for (std::string line; std::getline(lines, line);)
    {
        const std::size_t colon = line.find(':');
        if (colon == std::string::npos || line.compare(0, DRM_PREFIX.size(), DRM_PREFIX) != 0)
        {
            continue;
        }
        const std::string key = line.substr(0, colon);
        std::istringstream value(line.substr(colon + 1));
        if (key == "drm-pdev")
        {
            value >> client.pdev;
            continue;
        }
        // Every other key read here is "<number>[ <unit>]".
        unsigned long long amount = 0;
        if (!(value >> amount))
        {
            continue;
        }
        std::string unit;
        value >> unit;
        if (key == "drm-client-id")
        {
            client.clientId = amount;
            hasId = true;
        }
        else if (key.compare(0, ENGINE_PREFIX.size(), ENGINE_PREFIX) == 0)
        {
            // "drm-engine-gfx: 123 ns". "drm-engine-capacity-gfx: 1" has no
            // unit and is not a time.
            if (unit == "ns")
            {
                client.engineNs = client.engineNs.value_or(0) + amount;
                if (key == "drm-engine-gfx")
                {
                    client.gfxNs = amount;
                }
            }
        }
        else if (key.compare(0, CYCLES_PREFIX.size(), CYCLES_PREFIX) == 0)
        {
            client.engineCycles = client.engineCycles.value_or(0) + amount;
        }
        else if (const std::uint64_t scale = bytesPerUnit(unit); scale != 0)
        {
            if (key.compare(0, RESIDENT_PREFIX.size(), RESIDENT_PREFIX) == 0
                && isCardMemory(key.substr(RESIDENT_PREFIX.size())))
            {
                residentVram = residentVram.value_or(0) + amount * scale;
            }
            else if (key == "drm-memory-vram")
            {
                oldKeyVram = amount * scale;
            }
        }
    }
    client.vramBytes = residentVram ? residentVram : oldKeyVram;
    if (!hasId)
    {
        return std::nullopt;
    }
    return client;
}

std::vector<DrmClient> uniqueDrmClients(const std::vector<std::string>& fdinfoTexts)
{
    std::map<std::pair<std::string, unsigned long long>, DrmClient> byId;
    for (const std::string& text : fdinfoTexts)
    {
        const std::optional<DrmClient> client = parseDrmFdinfo(text);
        if (!client)
        {
            continue;
        }
        const auto [known, isNew] = byId.try_emplace({client->pdev, client->clientId}, *client);
        if (!isNew)
        {
            // An empty optional orders below every value.
            DrmClient& merged = known->second;
            merged.engineNs = std::max(merged.engineNs, client->engineNs);
            merged.gfxNs = std::max(merged.gfxNs, client->gfxNs);
            merged.engineCycles = std::max(merged.engineCycles, client->engineCycles);
            merged.vramBytes = std::max(merged.vramBytes, client->vramBytes);
        }
    }
    std::vector<DrmClient> clients;
    clients.reserve(byId.size());
    for (const auto& [id, client] : byId)
    {
        clients.push_back(client);
    }
    return clients;
}

std::string renderingCard(const std::vector<DrmClient>& clients, const std::string& glDriver)
{
    if (!hasDrmRecord(glDriver))
    {
        return {};
    }
    // One cycle of an Intel card at its fastest clock, 38.4 MHz (xe_gt_clock.c).
    // Near enough: a probed card is thousands of times less busy than the one
    // that draws.
    constexpr unsigned long long NS_PER_CYCLE = 26;
    std::map<std::string, unsigned long long> busyNs;
    for (const DrmClient& client : clients)
    {
        busyNs[client.pdev] +=
            client.engineNs.value_or(client.engineCycles.value_or(0) * NS_PER_CYCLE);
    }
    std::string busiest;
    unsigned long long most = 0;
    for (const auto& [pdev, ns] : busyNs)
    {
        if (ns > most)
        {
            busiest = pdev;
            most = ns;
        }
        else if (ns == most)
        {
            busiest.clear();
        }
    }
    return busiest;
}

std::vector<DrmClient> readOwnDrmClients()
{
    std::vector<std::string> texts;
    std::error_code error;
    std::filesystem::directory_iterator files("/proc/self/fdinfo", error);
    if (error)
    {
        return {};
    }
    for (const auto& entry : files)
    {
        texts.push_back(readKernelTextFile(entry.path().string()));
    }
    return uniqueDrmClients(texts);
}

std::string readKernelTextFile(const std::string& path)
{
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

} // namespace Vestige
