// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file audio_ducking.cpp
/// @brief AX13 — side-chain ducking router + mix_graph.json parsing.
#include "audio/audio_ducking.h"
#include "utils/json_number.h"

#include "core/logger.h"
#include "utils/json_size_cap.h"

#include <nlohmann/json.hpp>

#include <string>

namespace Vestige
{

void DuckingRouter::setRoutes(std::vector<DuckingRoute> routes)
{
    m_routes = std::move(routes);
    // One DuckingState per route, all reset to "released" (no duck).
    m_stateByRoute.assign(m_routes.size(), DuckingState{});
}

std::array<float, AudioBusCount> DuckingRouter::advance(
    const std::array<bool, AudioBusCount>& busActive, float dt)
{
    std::array<float, AudioBusCount> duck;
    duck.fill(1.0f);

    for (std::size_t i = 0; i < m_routes.size(); ++i)
    {
        const DuckingRoute& route = m_routes[i];
        m_stateByRoute[i].triggered =
            busActive[static_cast<std::size_t>(route.source)];
        updateDucking(m_stateByRoute[i], route.params, dt);
        // A target hit by multiple routes ducks by the product of the dips.
        duck[static_cast<std::size_t>(route.target)] *=
            m_stateByRoute[i].currentGain;
    }

    return duck;
}

std::optional<std::vector<DuckingRoute>> loadDuckingRoutesFile(const std::string& path)
{
    constexpr std::uintmax_t MAX_MIX_GRAPH_BYTES = 1024ULL * 1024ULL;
    const std::optional<nlohmann::json> j =
        JsonSizeCap::loadJsonWithSizeCap(path, "[AudioDucking]", MAX_MIX_GRAPH_BYTES);
    if (!j)
    {
        return std::nullopt;
    }
    return parseDuckingRoutes(*j);
}

std::vector<DuckingRoute> parseDuckingRoutes(const nlohmann::json& j)
{
    std::vector<DuckingRoute> routes;
    if (!j.contains("routes") || !j["routes"].is_array())
    {
        return routes;
    }

    for (const auto& entry : j["routes"])
    {
        if (!entry.is_object())
        {
            Logger::warning("[Ducking] mix_graph.json: skipping non-object route");
            continue;
        }

        std::string sourceName;
        std::string targetName;
        DuckingParams params;
        try
        {
            sourceName = entry.value("source", std::string{});
            targetName = entry.value("target", std::string{});
            params.attackSeconds = JsonNumber::valueOr(entry, "attack", params.attackSeconds);
            params.releaseSeconds = JsonNumber::valueOr(entry, "release", params.releaseSeconds);
            params.duckFactor = JsonNumber::valueOr(entry, "duckFactor", params.duckFactor);
        }
        catch (const nlohmann::json::exception& e)
        {
            Logger::warning(std::string("[Ducking] mix_graph.json: a value has the wrong type (")
                            + e.what() + ") — route dropped");
            continue;
        }

        AudioBus source{};
        AudioBus target{};
        if (!audioBusFromString(sourceName, source))
        {
            Logger::warning("[Ducking] mix_graph.json: unknown source bus '"
                            + sourceName + "' — route dropped");
            continue;
        }
        if (!audioBusFromString(targetName, target))
        {
            Logger::warning("[Ducking] mix_graph.json: unknown target bus '"
                            + targetName + "' — route dropped");
            continue;
        }
        // Ui carries accessibility cues; Master is the global bus — ducking
        // either is forbidden (see header). Reject at parse time.
        if (target == AudioBus::Ui || target == AudioBus::Master)
        {
            Logger::warning("[Ducking] mix_graph.json: '" + targetName
                            + "' is not a legal duck target — route dropped");
            continue;
        }

        DuckingRoute route;
        route.source = source;
        route.target = target;
        route.params = params;
        routes.push_back(route);
    }

    return routes;
}

} // namespace Vestige
