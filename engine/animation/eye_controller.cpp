// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file eye_controller.cpp
/// @brief Procedural eye animation implementation.

#include "animation/eye_controller.h"
#include "animation/facial_presets.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace Vestige
{

namespace
{
// Output slots, in the order of kShapeNames.
enum Slot : size_t
{
    BLINK_LEFT,
    BLINK_RIGHT,
    LOOK_IN_LEFT,
    LOOK_OUT_LEFT,
    LOOK_UP_LEFT,
    LOOK_DOWN_LEFT,
    LOOK_IN_RIGHT,
    LOOK_OUT_RIGHT,
    LOOK_UP_RIGHT,
    LOOK_DOWN_RIGHT
};

constexpr const char* kShapeNames[] = {
    BlendShape::EYE_BLINK_LEFT,
    BlendShape::EYE_BLINK_RIGHT,
    BlendShape::EYE_LOOK_IN_LEFT,
    BlendShape::EYE_LOOK_OUT_LEFT,
    BlendShape::EYE_LOOK_UP_LEFT,
    BlendShape::EYE_LOOK_DOWN_LEFT,
    BlendShape::EYE_LOOK_IN_RIGHT,
    BlendShape::EYE_LOOK_OUT_RIGHT,
    BlendShape::EYE_LOOK_UP_RIGHT,
    BlendShape::EYE_LOOK_DOWN_RIGHT,
};
static_assert(std::size(kShapeNames) == EyeController::SHAPE_COUNT,
              "one ARKit name per output slot");
}  // namespace

EyeController::EyeController()
    : m_rng(std::random_device{}())
{
    m_blinkTimer = randomFloat(m_blinkMinInterval, m_blinkMaxInterval);
    m_saccadeTimer = randomFloat(0.1f, 0.3f);
}

void EyeController::update(float deltaTime)
{
    // A NaN or infinite step would poison the blink, gaze and saccade state.
    if (!std::isfinite(deltaTime))
    {
        deltaTime = 0.0f;
    }
    updateBlink(deltaTime);
    updateGaze(deltaTime);
    updateSaccade(deltaTime);
    computeWeights();
}

// --- Look-at ---

void EyeController::setGazeTarget(const glm::vec3& directionInHeadSpace)
{
    m_gazeEnabled = true;
    float len = glm::length(directionInHeadSpace);
    if (len > 0.0001f)
    {
        m_gazeDirection = directionInHeadSpace / len;
    }
}

void EyeController::clearGazeTarget()
{
    m_gazeEnabled = false;
}

void EyeController::setGazeSpeed(float degreesPerSecond)
{
    // An infinite speed times a zero step is NaN: keep the previous speed.
    if (!std::isfinite(degreesPerSecond))
    {
        return;
    }
    m_gazeSpeed = std::max(0.0f, degreesPerSecond);
}

// std::max(MIN, x) also maps a NaN argument to MIN.
void EyeController::setHorizontalLimit(float degrees)
{
    m_horizontalLimit = std::max(MIN_GAZE_LIMIT_DEGREES, degrees);
}

void EyeController::setVerticalLimit(float degrees)
{
    m_verticalLimit = std::max(MIN_GAZE_LIMIT_DEGREES, degrees);
}

// --- Blink ---

void EyeController::setBlinkEnabled(bool enabled)
{
    m_blinkEnabled = enabled;
    if (!enabled)
    {
        m_blinkProgress = -1.0f;
        m_blinkWeight = 0.0f;
        m_pendingDoubleBlink = false;
    }
}

void EyeController::setBlinkInterval(float minSeconds, float maxSeconds)
{
    m_blinkMinInterval = std::max(0.1f, minSeconds);
    m_blinkMaxInterval = std::max(m_blinkMinInterval, maxSeconds);
    // The wait already under way must not outlast the new longest one.
    m_blinkTimer = std::min(m_blinkTimer, m_blinkMaxInterval);
}

void EyeController::triggerBlink()
{
    if (m_blinkProgress < 0.0f && !m_pendingDoubleBlink)
    {
        m_blinkProgress = 0.0f;
    }
}

bool EyeController::isBlinking() const
{
    return m_blinkProgress >= 0.0f;
}

// --- Saccade ---

void EyeController::setSaccadeEnabled(bool enabled)
{
    m_saccadeEnabled = enabled;
    if (!enabled)
    {
        m_saccadeH = 0.0f;
        m_saccadeV = 0.0f;
    }
}

// --- Output ---

const char* EyeController::getShapeName(size_t slot)
{
    return (slot < SHAPE_COUNT) ? kShapeNames[slot] : "";
}

int EyeController::findShapeSlot(const std::string& shapeName)
{
    for (size_t slot = 0; slot < SHAPE_COUNT; ++slot)
    {
        if (shapeName == kShapeNames[slot])
        {
            return static_cast<int>(slot);
        }
    }
    return -1;
}

float EyeController::getWeight(const std::string& shapeName) const
{
    const int slot = findShapeSlot(shapeName);
    return (slot >= 0) ? m_weights[static_cast<size_t>(slot)] : 0.0f;
}

const EyeController::Weights& EyeController::getWeights() const
{
    return m_weights;
}

// --- Private ---

void EyeController::updateBlink(float deltaTime)
{
    if (!m_blinkEnabled)
    {
        m_blinkWeight = 0.0f;
        return;
    }

    // Currently mid-blink
    if (m_blinkProgress >= 0.0f)
    {
        m_blinkProgress += deltaTime / BLINK_DURATION;
        if (m_blinkProgress >= 1.0f)
        {
            // Blink complete
            m_blinkProgress = -1.0f;
            m_blinkWeight = 0.0f;

            // Roll for double-blink
            if (!m_pendingDoubleBlink && randomFloat(0.0f, 1.0f) < DOUBLE_BLINK_CHANCE)
            {
                m_pendingDoubleBlink = true;
                m_doubleBlinkDelay = DOUBLE_BLINK_GAP;
            }
        }
        else
        {
            // Asymmetric blink curve: fast close, slower open
            float t = m_blinkProgress;
            if (t < BLINK_CLOSE_POINT)
            {
                m_blinkWeight = glm::smoothstep(0.0f, BLINK_CLOSE_POINT, t);
            }
            else
            {
                m_blinkWeight = 1.0f - glm::smoothstep(BLINK_CLOSE_POINT, 1.0f, t);
            }
        }
        return;
    }

    // Waiting for double-blink
    if (m_pendingDoubleBlink)
    {
        m_doubleBlinkDelay -= deltaTime;
        if (m_doubleBlinkDelay <= 0.0f)
        {
            m_pendingDoubleBlink = false;
            m_blinkProgress = 0.0f;
        }
        return;
    }

    // Normal blink timer countdown
    m_blinkTimer -= deltaTime;
    if (m_blinkTimer <= 0.0f)
    {
        m_blinkProgress = 0.0f;
        m_blinkTimer = randomFloat(m_blinkMinInterval, m_blinkMaxInterval);
    }
}

void EyeController::updateGaze(float deltaTime)
{
    if (!m_gazeEnabled)
    {
        m_targetGazeH = 0.0f;
        m_targetGazeV = 0.0f;
    }
    else
    {
        // Convert head-local direction to horizontal/vertical angles.
        // Head-local space: -Z = forward, +X = right, +Y = up.
        float horizontal = glm::degrees(glm::atan(m_gazeDirection.x, -m_gazeDirection.z));
        float vertical = glm::degrees(glm::asin(glm::clamp(m_gazeDirection.y, -1.0f, 1.0f)));

        m_targetGazeH = glm::clamp(horizontal, -m_horizontalLimit, m_horizontalLimit);
        m_targetGazeV = glm::clamp(vertical, -m_verticalLimit, m_verticalLimit);
    }

    // Turn toward the target along a straight line in (H, V) degrees, at no
    // more than m_gazeSpeed degrees per second: the same rate at any frame rate.
    const float deltaH = m_targetGazeH - m_currentGazeH;
    const float deltaV = m_targetGazeV - m_currentGazeV;
    const float distance = std::sqrt(deltaH * deltaH + deltaV * deltaV);
    const float maxStep = m_gazeSpeed * std::max(deltaTime, 0.0f);
    if (distance <= maxStep)
    {
        m_currentGazeH = m_targetGazeH;
        m_currentGazeV = m_targetGazeV;
    }
    else
    {
        const float share = maxStep / distance;
        m_currentGazeH += deltaH * share;
        m_currentGazeV += deltaV * share;
    }
}

void EyeController::updateSaccade(float deltaTime)
{
    if (!m_saccadeEnabled)
    {
        m_saccadeH = 0.0f;
        m_saccadeV = 0.0f;
        return;
    }

    m_saccadeTimer -= deltaTime;
    if (m_saccadeTimer <= 0.0f)
    {
        m_saccadeH = randomFloat(-0.05f, 0.05f);
        m_saccadeV = randomFloat(-0.03f, 0.03f);
        m_saccadeTimer = randomFloat(0.1f, 0.3f);
    }
}

void EyeController::computeWeights()
{
    m_weights.fill(0.0f);

    // Blink
    if (m_blinkWeight > 0.0f)
    {
        m_weights[BLINK_LEFT] = m_blinkWeight;
        m_weights[BLINK_RIGHT] = m_blinkWeight;
    }

    // Gaze normalized to [-1, 1] by the limits (never below
    // MIN_GAZE_LIMIT_DEGREES, so no division by zero), plus saccade offset.
    float gazeH = glm::clamp(m_currentGazeH / m_horizontalLimit + m_saccadeH, -1.0f, 1.0f);
    float gazeV = glm::clamp(m_currentGazeV / m_verticalLimit + m_saccadeV, -1.0f, 1.0f);

    // Horizontal: positive = looking right from character's perspective
    // "In" = toward nose, "Out" = away from nose
    if (gazeH > 0.001f)
    {
        // Looking right: left eye turns in (toward nose), right eye turns out
        m_weights[LOOK_IN_LEFT] = gazeH;
        m_weights[LOOK_OUT_RIGHT] = gazeH;
    }
    else if (gazeH < -0.001f)
    {
        // Looking left: left eye turns out, right eye turns in (toward nose)
        m_weights[LOOK_OUT_LEFT] = -gazeH;
        m_weights[LOOK_IN_RIGHT] = -gazeH;
    }

    // Vertical: positive = looking up
    if (gazeV > 0.001f)
    {
        m_weights[LOOK_UP_LEFT] = gazeV;
        m_weights[LOOK_UP_RIGHT] = gazeV;
    }
    else if (gazeV < -0.001f)
    {
        m_weights[LOOK_DOWN_LEFT] = -gazeV;
        m_weights[LOOK_DOWN_RIGHT] = -gazeV;
    }
}

float EyeController::randomFloat(float minVal, float maxVal)
{
    std::uniform_real_distribution<float> dist(minVal, maxVal);
    return dist(m_rng);
}

} // namespace Vestige
