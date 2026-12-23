// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file eye_controller.h
/// @brief Procedural eye animation: blink, look-at gaze, and saccade noise.
#pragma once

#include <glm/glm.hpp>

#include <array>
#include <cstddef>
#include <random>
#include <string>

namespace Vestige
{

/// @brief Procedural eye animation utility.
///
/// Generates blend shape weights for blink, gaze direction, and microsaccade
/// noise. Used internally by FacialAnimator to populate the eye layer.
///
/// Blink uses an asymmetric smoothstep curve (~80ms close, ~70ms open) with
/// random intervals (2-6s) and a 15% chance of double-blink.
///
/// Gaze maps a head-local direction to the 8 ARKit eyeLook blend shapes
/// with anatomical limits (35 deg horizontal, 25 deg vertical), and turns
/// toward it at a fixed rate in degrees per second.
///
/// Output is a fixed array with one weight per driven shape (getWeights()),
/// so update() allocates nothing.
class EyeController
{
public:
    EyeController();
    EyeController(const EyeController&) = default;
    EyeController& operator=(const EyeController&) = default;

    /// @brief Per-frame update. Call before reading weights. A NaN or
    ///        infinite @a deltaTime is taken as 0.
    void update(float deltaTime);

    // --- Look-at ---

    /// @brief Sets a gaze target direction in head-local space (-Z = forward).
    void setGazeTarget(const glm::vec3& directionInHeadSpace);

    /// @brief Clears the gaze target (eyes return to center).
    void clearGazeTarget();

    /// @brief Sets how fast the eyes turn toward the gaze target, in degrees
    ///        per second (default 300). The rate is the same at any frame
    ///        rate; a negative value is taken as 0 (the eyes hold still), and
    ///        a NaN or infinite one is ignored.
    void setGazeSpeed(float degreesPerSecond);

    /// @brief Sets horizontal gaze limit in degrees (default 35). Values below
    ///        MIN_GAZE_LIMIT_DEGREES are raised to it.
    void setHorizontalLimit(float degrees);

    /// @brief Sets vertical gaze limit in degrees (default 25). Values below
    ///        MIN_GAZE_LIMIT_DEGREES are raised to it.
    void setVerticalLimit(float degrees);

    /// @brief Smallest gaze limit; the weights divide the gaze angle by it.
    static constexpr float MIN_GAZE_LIMIT_DEGREES = 1.0f;

    // --- Blink ---

    /// @brief Enables or disables procedural blink.
    void setBlinkEnabled(bool enabled);

    /// @brief Sets the random blink interval range in seconds.
    void setBlinkInterval(float minSeconds, float maxSeconds);

    /// @brief Forces an immediate blink.
    void triggerBlink();

    /// @brief Returns true if currently mid-blink.
    bool isBlinking() const;

    // --- Saccade ---

    /// @brief Enables or disables microsaccade noise.
    void setSaccadeEnabled(bool enabled);

    // --- Output ---

    /// @brief Number of ARKit shapes the controller drives (2 blink + 8 look).
    static constexpr size_t SHAPE_COUNT = 10;

    /// @brief One weight per driven shape, in output-slot order.
    using Weights = std::array<float, SHAPE_COUNT>;

    /// @brief Returns the ARKit name of output slot @a slot ("" if out of range).
    static const char* getShapeName(size_t slot);

    /// @brief Returns the output slot of an ARKit shape name, or -1 when the
    ///        controller does not drive that shape.
    static int findShapeSlot(const std::string& shapeName);

    /// @brief Gets the weight for a specific blend shape (0 if not driven).
    float getWeight(const std::string& shapeName) const;

    /// @brief Gets every driven shape's weight, indexed by output slot.
    const Weights& getWeights() const;

private:
    void updateBlink(float deltaTime);
    void updateGaze(float deltaTime);
    void updateSaccade(float deltaTime);
    void computeWeights();
    float randomFloat(float minVal, float maxVal);

    // Blink
    bool m_blinkEnabled = true;
    float m_blinkTimer;
    float m_blinkProgress = -1.0f;          ///< Negative = not blinking.
    float m_blinkMinInterval = 2.0f;
    float m_blinkMaxInterval = 6.0f;
    float m_blinkWeight = 0.0f;
    bool m_pendingDoubleBlink = false;
    float m_doubleBlinkDelay = 0.0f;

    static constexpr float BLINK_DURATION = 0.15f;
    static constexpr float BLINK_CLOSE_POINT = 0.53f;  ///< Fraction of duration at which eyelid is fully closed.
    static constexpr float DOUBLE_BLINK_CHANCE = 0.15f;
    static constexpr float DOUBLE_BLINK_GAP = 0.2f;    ///< Seconds between double-blink pairs.

    // Gaze (angles in degrees; +H = right, +V = up)
    bool m_gazeEnabled = false;
    glm::vec3 m_gazeDirection = glm::vec3(0.0f, 0.0f, -1.0f);
    float m_gazeSpeed = 300.0f;                ///< Degrees per second.
    float m_horizontalLimit = 35.0f;
    float m_verticalLimit = 25.0f;
    float m_currentGazeH = 0.0f;
    float m_currentGazeV = 0.0f;
    float m_targetGazeH = 0.0f;
    float m_targetGazeV = 0.0f;

    // Saccade (offsets in normalized gaze units, added after the limits)
    bool m_saccadeEnabled = true;
    float m_saccadeTimer = 0.0f;
    float m_saccadeH = 0.0f;
    float m_saccadeV = 0.0f;

    // Output
    Weights m_weights{};

    // RNG
    std::mt19937 m_rng;
};

} // namespace Vestige
