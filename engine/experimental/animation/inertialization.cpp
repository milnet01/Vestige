// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file inertialization.cpp
/// @brief Inertialization blending implementation.

#include "experimental/animation/inertialization.h"

#include <algorithm>
#include <cmath>

namespace Vestige
{

// ---------------------------------------------------------------------------
// Spring math
// ---------------------------------------------------------------------------

float Inertialization::halflifeToDamping(float halflife)
{
    return (4.0f * 0.69314718056f) / (halflife + 1e-8f);
}

float Inertialization::fastNegexp(float x)
{
    return 1.0f / (1.0f + x + 0.48f * x * x + 0.235f * x * x * x);
}

glm::vec3 Inertialization::springDecay(const glm::vec3& offset,
                                       const glm::vec3& velocity,
                                       float halflife, float t)
{
    float y = halflifeToDamping(halflife) / 2.0f;
    float eydt = fastNegexp(y * t);

    // Critically damped spring: x(t) = e^(-yt) * (j0 + j1*t)
    // where j0 = initial offset, j1 = initial velocity + j0 * y
    glm::vec3 j0 = offset;
    glm::vec3 j1 = velocity + offset * y;

    return eydt * (j0 + j1 * t);
}

glm::vec3 Inertialization::springDecayVelocity(const glm::vec3& offset,
                                               const glm::vec3& velocity,
                                               float halflife, float t)
{
    const float y = halflifeToDamping(halflife) / 2.0f;
    const float x = y * t;

    // springDecay() is f(yt) * (j0 + j1*t) with f = fastNegexp = 1 / p(x).
    // Differentiating that, not the exact e^(-yt) it stands in for, keeps
    // this the true rate of the offset apply() adds (the two part by over
    // half the rate a couple of halflives in).
    const float p = 1.0f + x + 0.48f * x * x + 0.235f * x * x * x;
    const float dp = 1.0f + 0.96f * x + 0.705f * x * x;
    const float f = 1.0f / p;
    const float df = -dp / (p * p);  // d f / d x

    const glm::vec3 j0 = offset;
    const glm::vec3 j1 = velocity + offset * y;
    return y * df * (j0 + j1 * t) + f * j1;
}

// ---------------------------------------------------------------------------
// Inertialization
// ---------------------------------------------------------------------------

void Inertialization::start(const std::vector<glm::vec3>& srcPositions,
                            const std::vector<glm::quat>& srcRotations,
                            const std::vector<glm::vec3>& srcVelocities,
                            const std::vector<glm::vec3>& dstPositions,
                            const std::vector<glm::quat>& dstRotations,
                            const std::vector<glm::vec3>& dstVelocities,
                            float halflife)
{
    // Only bones present in both poses can be blended.
    size_t boneCount = std::min(srcPositions.size(), dstPositions.size());
    m_states.resize(boneCount);
    m_halflife = halflife;
    m_elapsed = 0.0f;
    m_active = true;

    for (size_t i = 0; i < boneCount; ++i)
    {
        auto& state = m_states[i];

        // Position offset: difference between source and destination
        state.positionOffset = srcPositions[i] - dstPositions[i];

        // Velocity offset
        if (i < srcVelocities.size() && i < dstVelocities.size())
            state.positionVelocity = srcVelocities[i] - dstVelocities[i];
        else
            state.positionVelocity = glm::vec3(0.0f);

        // Rotation offset: axis-angle representation of rotation difference
        if (i < srcRotations.size() && i < dstRotations.size())
        {
            state.rotationOffset = toRotationVector(srcRotations[i] * glm::inverse(dstRotations[i]));
        }
        else
        {
            state.rotationOffset = glm::vec3(0.0f);
        }

        state.rotationVelocity = glm::vec3(0.0f);
    }
}

void Inertialization::start(const SkeletonPose& src, const SkeletonPose& dst, float halflife)
{
    start(src.positions, src.rotations, src.velocities,
          dst.positions, dst.rotations, dst.velocities, halflife);

    // The rotation offset starts changing at the difference in angular velocity.
    const size_t count = std::min({m_states.size(), src.angularVelocities.size(),
                                   dst.angularVelocities.size()});
    for (size_t i = 0; i < count; ++i)
    {
        m_states[i].rotationVelocity = src.angularVelocities[i] - dst.angularVelocities[i];
    }
}

void Inertialization::update(float dt)
{
    if (!m_active)
        return;

    m_elapsed += dt;

    // Check if offsets have decayed to negligible
    // After ~5 halflives, offsets are < 3% of initial value
    if (m_elapsed > m_halflife * 5.0f)
    {
        m_active = false;
    }
}

void Inertialization::apply(std::vector<glm::vec3>& positions,
                            std::vector<glm::quat>& rotations) const
{
    if (!m_active)
        return;

    size_t count = std::min(m_states.size(), positions.size());
    for (size_t i = 0; i < count; ++i)
    {
        const auto& state = m_states[i];

        // Decay position offset
        glm::vec3 posOffset = springDecay(state.positionOffset,
                                          state.positionVelocity,
                                          m_halflife, m_elapsed);
        positions[i] += posOffset;

        // Decay rotation offset
        if (i < rotations.size())
        {
            glm::vec3 rotOffset = springDecay(state.rotationOffset,
                                              state.rotationVelocity,
                                              m_halflife, m_elapsed);
            float angle = glm::length(rotOffset);
            if (angle > 1e-6f)
            {
                glm::vec3 axis = rotOffset / angle;
                glm::quat correction = glm::angleAxis(angle, axis);
                rotations[i] = correction * rotations[i];
            }
        }
    }
}

void Inertialization::apply(SkeletonPose& pose) const
{
    if (!m_active)
        return;

    apply(pose.positions, pose.rotations);

    for (size_t i = 0; i < m_states.size(); ++i)
    {
        const auto& state = m_states[i];
        if (i < pose.velocities.size())
        {
            pose.velocities[i] += springDecayVelocity(state.positionOffset, state.positionVelocity,
                                                      m_halflife, m_elapsed);
        }
        if (i < pose.angularVelocities.size())
        {
            pose.angularVelocities[i] += springDecayVelocity(state.rotationOffset, state.rotationVelocity,
                                                             m_halflife, m_elapsed);
        }
    }
}

bool Inertialization::isActive() const
{
    return m_active;
}

float Inertialization::getElapsedTime() const
{
    return m_elapsed;
}

float Inertialization::getHalflife() const
{
    return m_halflife;
}

glm::vec3 Inertialization::toRotationVector(const glm::quat& rotation)
{
    glm::quat q = rotation;
    if (q.w < 0.0f)
    {
        q = -q;  // the shorter way round
    }

    // sin(angle/2) is the length of the vector part (3D_E-S0188): acos(w) loses
    // precision near w = ±1, and atan2 is well-defined across the domain.
    const glm::vec3 axisPart(q.x, q.y, q.z);
    const float sinHalf = glm::length(axisPart);
    if (sinHalf <= 1e-9f)
    {
        return glm::vec3(0.0f);
    }
    return axisPart * (2.0f * std::atan2(sinHalf, q.w) / sinHalf);
}

void Inertialization::reset()
{
    m_states.clear();
    m_elapsed = 0.0f;
    m_active = false;
}

} // namespace Vestige
