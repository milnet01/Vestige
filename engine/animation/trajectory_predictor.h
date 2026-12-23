// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file trajectory_predictor.h
/// @brief Spring-damper trajectory prediction from player input.
#pragma once

#include <glm/glm.hpp>

namespace Vestige
{

/// @brief Predicts future character trajectory using a critically damped spring.
///
/// Converts raw player input (gamepad stick / keyboard) into a smooth desired
/// future path. The spring-damper system smooths velocity changes and provides
/// analytical future position prediction at arbitrary times.
///
/// Based on Daniel Holden's spring-damper formulation (theorangeduck.com).
class TrajectoryPredictor
{
public:
    /// @brief Updates the trajectory with new player input.
    /// @param inputDir Desired movement direction (XZ, camera-relative, normalized or zero).
    /// @param inputSpeed Desired speed (0 = stop, 1 = walk, higher = run).
    /// @param cameraYaw Camera Y rotation in radians.
    /// @param dt Delta time in seconds.
    void update(const glm::vec2& inputDir, float inputSpeed,
                float cameraYaw, float dt);

    /// @brief Predicts future trajectory positions and directions.
    /// @param outPositions Output XZ positions relative to current character position.
    /// @param outDirections Output XZ facing directions (normalized).
    /// @param sampleTimes Time offsets in seconds (positive = future).
    /// @param count Number of sample points.
    void predictTrajectory(glm::vec2* outPositions,
                           glm::vec2* outDirections,
                           const float* sampleTimes, int count) const;

    /// @brief Gets the current smoothed velocity (XZ).
    glm::vec2 getCurrentVelocity() const;

    /// @brief Gets the current smoothed position (XZ).
    glm::vec2 getCurrentPosition() const;

    /// @brief Gets the current facing direction (XZ, normalized).
    glm::vec2 getCurrentDirection() const;

    /// @brief Sets the velocity simulation halflife (default 0.27s).
    void setVelocityHalflife(float halflife);

    /// @brief The velocity it is heading for (XZ): that of the last wish.
    glm::vec2 getGoalVelocity() const { return m_goalVelocity; }

    /// @brief The way it would still go if it were told to stop now (XZ). Where
    ///        that ends moves at the goal velocity, however fast it goes itself.
    glm::vec2 getStoppingTravel() const;

    /// @brief Turns everything it holds, as something that carries the character
    ///        turns it: the facing and where it is going, not the position.
    /// @param yaw Radians about +Y.
    void turn(float yaw);

    /// @brief Gets the current facing as a yaw from CHARACTER_FORWARD (radians).
    float getFacingYaw() const;

    /// @brief Sets the facing direction simulation halflife (default 0.18s).
    void setFacingHalflife(float halflife);

    /// @brief Resets state to zero velocity at the given position, facing
    ///        @a facingYaw (from CHARACTER_FORWARD, radians).
    void reset(const glm::vec2& position = glm::vec2(0.0f), float facingYaw = 0.0f);

private:
    /// @brief Critically damped spring update for a single axis.
    static void springUpdate(float& position, float& velocity,
                             float& acceleration, float goalVelocity,
                             float halflife, float dt);

    /// @brief Predicts spring state at a future time analytically.
    static void springPredict(float position, float velocity,
                              float acceleration, float goalVelocity,
                              float halflife, float futureTime,
                              float& outPosition, float& outVelocity);

    /// @brief A critically damped turn towards a goal angle, the shorter way
    ///        round: angle and angular velocity after @a time.
    static void springTurn(float angle, float angularVelocity, float goalAngle,
                           float halflife, float time,
                           float& outAngle, float& outAngularVelocity);

    /// @brief Converts halflife to damping coefficient.
    static float halflifeToDamping(float halflife);

    /// @brief Fast negative exponential approximation.
    static float fastNegexp(float x);

    // Position state (XZ)
    glm::vec2 m_position = glm::vec2(0.0f);
    glm::vec2 m_velocity = glm::vec2(0.0f);
    glm::vec2 m_acceleration = glm::vec2(0.0f);

    // Facing direction state: yaw from CHARACTER_FORWARD (radians), so a
    // reset predictor faces it
    float m_facingAngle = 0.0f;
    float m_facingVelocity = 0.0f;

    // Goal (from input)
    glm::vec2 m_goalVelocity = glm::vec2(0.0f);
    float m_goalFacingAngle = 0.0f;

    // Parameters
    float m_velocityHalflife = 0.27f;
    /// Settles a quarter turn to within 0.01 rad in a second.
    /// TODO: revisit via Formula Workbench
    float m_facingHalflife = 0.18f;
};

} // namespace Vestige
