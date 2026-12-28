// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file atmosphere_system.h
/// @brief Domain system for weather, wind, and atmospheric effects.
#pragma once

#include "core/i_system.h"
#include "environment/environment_forces.h"

#include <string>

namespace Vestige
{

/// @brief Manages weather state, wind field, and atmospheric effects.
///
/// Owns the EnvironmentForces subsystem that provides position-dependent
/// wind queries for cloth, foliage, water, and particles. Wind state
/// advances every frame, and a frame that finds the weather or the wind
/// strength changed publishes WeatherChangedEvent.
class AtmosphereSystem : public ISystem
{
public:
    AtmosphereSystem() = default;

    // -- ISystem interface --
    const std::string& getSystemName() const override { return m_name; }
    bool initialize(Engine& engine) override;
    void shutdown() override;
    void update(float deltaTime) override;

    // -- Accessors --
    EnvironmentForces& getEnvironmentForces() { return m_environmentForces; }
    const EnvironmentForces& getEnvironmentForces() const { return m_environmentForces; }

private:
    /// @brief Publishes WeatherChangedEvent when what it carries has changed
    ///        since the last one.
    void announceWeather();

    /// @brief Temperature, humidity, precipitation and wind strength now.
    glm::vec4 currentWeather() const;

    static inline const std::string m_name = "Atmosphere";
    EnvironmentForces m_environmentForces;
    Engine* m_engine = nullptr;
    glm::vec4 m_announcedWeather{0.0f};  ///< currentWeather() at the last event.
};

} // namespace Vestige
