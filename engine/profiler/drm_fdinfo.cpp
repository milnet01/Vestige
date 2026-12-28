// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file drm_fdinfo.cpp
/// @brief The parser of DRM fdinfo records.
#include "profiler/drm_fdinfo.h"

#include <algorithm>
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

} // namespace

std::optional<DrmClient> parseDrmFdinfo(const std::string& text)
{
    static const std::string DRM_PREFIX = "drm-";
    static const std::string ENGINE_PREFIX = "drm-engine-";
    DrmClient client;
    bool hasId = false;
    bool hasResident = false;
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
        else if (key == "drm-resident-vram" || (key == "drm-memory-vram" && !hasResident))
        {
            const std::uint64_t scale = bytesPerUnit(unit);
            if (scale != 0)
            {
                client.vramBytes = amount * scale;
                hasResident = hasResident || key == "drm-resident-vram";
            }
        }
    }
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
