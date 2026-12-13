// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file audio_doppler.cpp
/// @brief Pure-function Doppler-shift pitch computation.
#include "audio/audio_doppler.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>

namespace Vestige
{

float computeDopplerPitchRatio(const DopplerParams& params,
                               const glm::vec3& sourcePosition,
                               const glm::vec3& sourceVelocity,
                               const glm::vec3& listenerPosition,
                               const glm::vec3& listenerVelocity)
{
    // Disabled: dopplerFactor == 0 collapses the formula to f'/f = 1.
    if (params.dopplerFactor <= 0.0f)
    {
        return 1.0f;
    }

    // Speed of sound must be positive for the formula to make
    // physical sense; fall back to unity if the caller passed junk.
    if (!(params.speedOfSound > 0.0f))
    {
        return 1.0f;
    }

    // A non-finite input has no meaningful shift.
    const auto finite = [](const glm::vec3& v)
    {
        return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z);
    };
    if (!finite(sourcePosition) || !finite(sourceVelocity) ||
        !finite(listenerPosition) || !finite(listenerVelocity))
    {
        return 1.0f;
    }

    // Unit vector from source to listener. If the two endpoints are
    // co-located there is no well-defined projection axis, so the
    // effect is undefined — return unity.
    const glm::vec3 toListener = listenerPosition - sourcePosition;
    const float axisLength     = glm::length(toListener);
    if (axisLength < 1e-6f)
    {
        return 1.0f;
    }
    const glm::vec3 axis = toListener / axisLength;

    // Velocity projections along the source→listener axis. Sign
    // convention (matches OpenAL 1.1 §3.5.2):
    //   vLs > 0 → listener moving AWAY from source (with the axis)
    //   vSs > 0 → source moving TOWARD listener    (with the axis)
    // Worked in double: DF · v can pass the float range for a huge finite
    // velocity, and the ratio is saturated to the float range at the end, so
    // it grows (or shrinks) steadily instead of jumping back to unity.
    const glm::dvec3 axisD(axis);
    double vLs = glm::dot(glm::dvec3(listenerVelocity), axisD);
    double vSs = glm::dot(glm::dvec3(sourceVelocity),   axisD);

    // Clamp from above only, as OpenAL 1.1 §3.5.2 does (vLs = min(vLs, SS/DF),
    // likewise vSs): below the limit both terms only grow, so the formula
    // stays positive. The limit itself would make the numerator or
    // denominator zero, where OpenAL Soft plays pitch 0 or infinity; a small
    // epsilon off it gives a tiny or large but finite ratio instead.
    const double speed  = static_cast<double>(params.speedOfSound);
    const double factor = static_cast<double>(params.dopplerFactor);
    const double safeLimit = speed / factor * (1.0 - 1e-4);
    vLs = std::min(safeLimit, vLs);
    vSs = std::min(safeLimit, vSs);

    const double numerator   = speed - factor * vLs;
    const double denominator = speed - factor * vSs;
    const double ratio = numerator / denominator;  // both > 0 after the clamp
    if (!(ratio > 0.0) || !std::isfinite(ratio))
    {
        return 1.0f;
    }
    return static_cast<float>(std::clamp(ratio,
        static_cast<double>(std::numeric_limits<float>::min()),
        static_cast<double>(std::numeric_limits<float>::max())));
}

glm::vec3 deriveVelocity(const glm::vec3& previous, const glm::vec3& current,
                         float deltaTime, const VelocityDerivationLimits& limits)
{
    if (!(deltaTime > 1e-6f))
    {
        return glm::vec3(0.0f);
    }
    const glm::vec3 delta = current - previous;
    const float distance = glm::length(delta);
    if (!std::isfinite(distance) || distance > limits.teleportDistance)
    {
        return glm::vec3(0.0f);  // a jump, not motion
    }
    glm::vec3 velocity = delta / deltaTime;
    const float speed = glm::length(velocity);
    if (speed > limits.maxSpeed)
    {
        velocity *= limits.maxSpeed / speed;
    }
    return velocity;
}

glm::vec3 MotionVelocityTracker::update(std::uint32_t key, const glm::vec3& position,
                                        float deltaTime,
                                        const VelocityDerivationLimits& limits)
{
    glm::vec3 velocity(0.0f);
    auto it = m_last.find(key);
    if (it != m_last.end())
    {
        velocity = deriveVelocity(it->second, position, deltaTime, limits);
        it->second = position;
    }
    else
    {
        m_last.emplace(key, position);
    }
    return velocity;
}

void MotionVelocityTracker::forgetGone(const std::function<bool(std::uint32_t)>& isGone)
{
    for (auto it = m_last.begin(); it != m_last.end();)
    {
        it = isGone(it->first) ? m_last.erase(it) : std::next(it);
    }
}

} // namespace Vestige
