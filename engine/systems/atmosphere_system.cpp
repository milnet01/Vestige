// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file atmosphere_system.cpp
/// @brief AtmosphereSystem implementation.
#include "systems/atmosphere_system.h"
#include "core/engine.h"
#include "core/logger.h"
#include "core/system_events.h"

namespace Vestige
{

bool AtmosphereSystem::initialize(Engine& engine)
{
    // EnvironmentForces is fully initialized by its constructor (no GL resources)
    m_engine = &engine;
    m_announcedWeather = currentWeather();
    Logger::info("[AtmosphereSystem] Initialized");
    return true;
}

void AtmosphereSystem::shutdown()
{
    // No GL resources to release
    m_engine = nullptr;
    Logger::info("[AtmosphereSystem] Shut down");
}

void AtmosphereSystem::update(float deltaTime)
{
    m_environmentForces.update(deltaTime);
    announceWeather();
}

glm::vec4 AtmosphereSystem::currentWeather() const
{
    const WeatherState& weather = m_environmentForces.getWeather();
    return {weather.temperature, weather.humidity, weather.precipitation,
            m_environmentForces.getBaseWindStrength()};
}

void AtmosphereSystem::announceWeather()
{
    const glm::vec4 weather = currentWeather();
    if (!m_engine || weather == m_announcedWeather)
    {
        return;
    }
    m_announcedWeather = weather;
    m_engine->getEventBus().publish(
        WeatherChangedEvent(weather.x, weather.y, weather.z, weather.w));
}

} // namespace Vestige
