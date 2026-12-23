// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file trajectory_predictor.cpp
/// @brief Spring-damper trajectory prediction implementation.

#include "animation/trajectory_predictor.h"
#include "animation/feature_vector.h"

#include <glm/gtc/constants.hpp>

#include <cmath>

namespace Vestige
{

namespace
{

/// The turn from one angle to another, the shorter way round.
float shortestTurn(float from, float to)
{
    return std::remainder(to - from, 2.0f * glm::pi<float>());
}

} // namespace

// ---------------------------------------------------------------------------
// Spring math (Holden's formulation)
// ---------------------------------------------------------------------------

float TrajectoryPredictor::halflifeToDamping(float halflife)
{
    return (4.0f * 0.69314718056f) / (halflife + 1e-8f);
}

float TrajectoryPredictor::fastNegexp(float x)
{
    return 1.0f / (1.0f + x + 0.48f * x * x + 0.235f * x * x * x);
}

void TrajectoryPredictor::springUpdate(float& position, float& velocity,
                                       float& acceleration, float goalVelocity,
                                       float halflife, float dt)
{
    float y = halflifeToDamping(halflife) / 2.0f;
    float j0 = velocity - goalVelocity;
    float j1 = acceleration + j0 * y;
    float eydt = fastNegexp(y * dt);

    position = eydt * ((-j1 / (y * y)) + ((-j0 - j1 * dt) / y))
             + (j1 / (y * y)) + j0 / y + goalVelocity * dt + position;
    velocity = eydt * (j0 + j1 * dt) + goalVelocity;
    acceleration = eydt * (acceleration - j1 * y * dt);
}

void TrajectoryPredictor::springPredict(float position, float velocity,
                                        float acceleration, float goalVelocity,
                                        float halflife, float futureTime,
                                        float& outPosition, float& outVelocity)
{
    float y = halflifeToDamping(halflife) / 2.0f;
    float j0 = velocity - goalVelocity;
    float j1 = acceleration + j0 * y;
    float eydt = fastNegexp(y * futureTime);

    outPosition = eydt * ((-j1 / (y * y)) + ((-j0 - j1 * futureTime) / y))
                + (j1 / (y * y)) + j0 / y + goalVelocity * futureTime + position;
    outVelocity = eydt * (j0 + j1 * futureTime) + goalVelocity;
}

void TrajectoryPredictor::springTurn(float angle, float angularVelocity, float goalAngle,
                                     float halflife, float time,
                                     float& outAngle, float& outAngularVelocity)
{
    // Critically damped towards the goal: it arrives without swinging past.
    const float y = halflifeToDamping(halflife) / 2.0f;
    const float j0 = -shortestTurn(angle, goalAngle);
    const float j1 = angularVelocity + j0 * y;
    const float eydt = fastNegexp(y * time);

    outAngle = angle - j0 + eydt * (j0 + j1 * time);
    outAngularVelocity = eydt * (angularVelocity - j1 * y * time);
}

// ---------------------------------------------------------------------------
// TrajectoryPredictor
// ---------------------------------------------------------------------------

void TrajectoryPredictor::update(const glm::vec2& inputDir, float inputSpeed,
                                 float cameraYaw, float dt)
{
    // Convert camera-relative input to world-space goal velocity
    float cosYaw = std::cos(cameraYaw);
    float sinYaw = std::sin(cameraYaw);

    glm::vec2 worldDir(
        cosYaw * inputDir.x + sinYaw * inputDir.y,
        -sinYaw * inputDir.x + cosYaw * inputDir.y
    );

    float dirLength = glm::length(worldDir);
    if (dirLength > 0.001f)
    {
        worldDir /= dirLength;
        m_goalVelocity = worldDir * inputSpeed;
        m_goalFacingAngle = FeatureExtractor::headingYaw(worldDir);
    }
    else
    {
        m_goalVelocity = glm::vec2(0.0f);
        // Keep current facing when stopped
    }

    // Update position spring (X and Z independently)
    springUpdate(m_position.x, m_velocity.x, m_acceleration.x,
                 m_goalVelocity.x, m_velocityHalflife, dt);
    springUpdate(m_position.y, m_velocity.y, m_acceleration.y,
                 m_goalVelocity.y, m_velocityHalflife, dt);

    springTurn(m_facingAngle, m_facingVelocity, m_goalFacingAngle, m_facingHalflife, dt,
               m_facingAngle, m_facingVelocity);
    // Many turns one way would cost precision.
    m_facingAngle = shortestTurn(0.0f, m_facingAngle);
}

void TrajectoryPredictor::predictTrajectory(glm::vec2* outPositions,
                                            glm::vec2* outDirections,
                                            const float* sampleTimes,
                                            int count) const
{
    for (int i = 0; i < count; ++i)
    {
        float t = sampleTimes[i];

        // Predict future position
        float px, py, vx, vy;
        springPredict(m_position.x, m_velocity.x, m_acceleration.x,
                      m_goalVelocity.x, m_velocityHalflife, t, px, vx);
        springPredict(m_position.y, m_velocity.y, m_acceleration.y,
                      m_goalVelocity.y, m_velocityHalflife, t, py, vy);

        // Output position relative to current position
        outPositions[i] = glm::vec2(px - m_position.x, py - m_position.y);

        float futureAngle = 0.0f;
        float futureVelocity = 0.0f;
        springTurn(m_facingAngle, m_facingVelocity, m_goalFacingAngle, m_facingHalflife, t,
                   futureAngle, futureVelocity);
        outDirections[i] = FeatureExtractor::headingDirection(futureAngle);
    }
}

glm::vec2 TrajectoryPredictor::getCurrentVelocity() const
{
    return m_velocity;
}

glm::vec2 TrajectoryPredictor::getCurrentPosition() const
{
    return m_position;
}

glm::vec2 TrajectoryPredictor::getStoppingTravel() const
{
    // springPredict() towards rest, after an endless time.
    const float y = halflifeToDamping(m_velocityHalflife) / 2.0f;
    return m_acceleration / (y * y) + m_velocity * (2.0f / y);
}

void TrajectoryPredictor::turn(float yaw)
{
    const float c = std::cos(yaw);
    const float s = std::sin(yaw);
    const auto turned = [c, s](const glm::vec2& v)
    {
        return glm::vec2(c * v.x + s * v.y, -s * v.x + c * v.y);
    };
    m_velocity = turned(m_velocity);
    m_acceleration = turned(m_acceleration);
    m_goalVelocity = turned(m_goalVelocity);
    m_facingAngle = shortestTurn(0.0f, m_facingAngle + yaw);
    m_goalFacingAngle = shortestTurn(0.0f, m_goalFacingAngle + yaw);
}

float TrajectoryPredictor::getFacingYaw() const
{
    return m_facingAngle;
}

glm::vec2 TrajectoryPredictor::getCurrentDirection() const
{
    return FeatureExtractor::headingDirection(m_facingAngle);
}

void TrajectoryPredictor::setVelocityHalflife(float halflife)
{
    m_velocityHalflife = halflife;
}

void TrajectoryPredictor::setFacingHalflife(float halflife)
{
    m_facingHalflife = halflife;
}

void TrajectoryPredictor::reset(const glm::vec2& position, float facingYaw)
{
    m_position = position;
    m_velocity = glm::vec2(0.0f);
    m_acceleration = glm::vec2(0.0f);
    m_facingAngle = facingYaw;
    m_facingVelocity = 0.0f;
    m_goalVelocity = glm::vec2(0.0f);
    m_goalFacingAngle = facingYaw;
}

} // namespace Vestige
