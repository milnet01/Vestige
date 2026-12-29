// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file demo_flythrough.cpp
/// @brief Hands-free camera fly-through for recording demo videos.
#include "testing/demo_flythrough.h"
#include "renderer/camera.h"

#include <glm/gtc/constants.hpp>

#include <algorithm>
#include <cmath>

namespace Vestige
{

namespace
{
/// Smootherstep: zero velocity AND zero acceleration at both ends, so the
/// camera eases off the start pose and settles onto the last one.
float easeInOut(float x)
{
    x = std::clamp(x, 0.0f, 1.0f);
    return x * x * x * ((x * ((x * 6.0f) - 15.0f)) + 10.0f);
}
} // namespace

void DemoFlythrough::MeasuredPath::addWaypoint(const glm::vec3& position)
{
    m_path.addWaypoint(position);
    m_distance.assign(1, 0.0f);
    glm::vec3 previous = m_path.evaluate(0.0f);
    for (int i = 1; i <= STEPS; ++i)
    {
        const glm::vec3 point = m_path.evaluate(static_cast<float>(i) / static_cast<float>(STEPS));
        m_distance.push_back(m_distance.back() + glm::distance(previous, point));
        previous = point;
    }
}

glm::vec3 DemoFlythrough::MeasuredPath::pointAt(float metres) const
{
    const auto after = std::lower_bound(m_distance.begin(), m_distance.end(), metres);
    if (after == m_distance.begin())
    {
        return m_path.evaluate(0.0f);
    }
    if (after == m_distance.end())
    {
        return m_path.evaluate(1.0f);
    }
    const float before = *(after - 1);
    const float step = static_cast<float>(after - 1 - m_distance.begin())
                       + ((metres - before) / (*after - before));
    return m_path.evaluate(step / static_cast<float>(STEPS));
}

void DemoFlythrough::addKey(const glm::vec3& eye, const glm::vec3& lookAt)
{
    m_eyePath.addWaypoint(eye);
    m_lookPath.addWaypoint(lookAt);
}

void DemoFlythrough::addLoop(const glm::vec2& centre, float radius, const HeightFn& ground)
{
    constexpr int KEYS = 12;
    constexpr float EYE_HEIGHT = 3.5f;
    const glm::vec3 target(centre.x, ground(centre.x, centre.y) + 1.0f, centre.y);
    for (int i = 0; i <= KEYS; ++i)
    {
        const float angle = glm::two_pi<float>() * static_cast<float>(i) / static_cast<float>(KEYS);
        const float x = centre.x + radius * std::sin(angle);
        const float z = centre.y + radius * std::cos(angle);
        addKey(glm::vec3(x, ground(x, z) + EYE_HEIGHT, z), target);
    }
    setGroundClearance(ground, 0.5f * EYE_HEIGHT);
}

void DemoFlythrough::setGroundClearance(const HeightFn& height, float clearance)
{
    m_height = height;
    m_clearance = clearance;
}

float DemoFlythrough::travelSeconds() const
{
    if (m_speed <= 0.0f)
    {
        return 0.0f;
    }
    // Smootherstep's mean speed equals the linear one, so length / speed is
    // the true travel time; only the peak speed is higher (1.875x).
    return m_eyePath.length() / m_speed;
}

FlythroughPose DemoFlythrough::poseAt(float seconds) const
{
    FlythroughPose pose;
    if (keyCount() == 0)
    {
        pose.done = true;
        return pose;
    }

    const float travel = travelSeconds();
    const float moving = seconds - m_startHold;
    const float fraction = travel > 0.0f ? easeInOut(moving / travel) : 1.0f;

    pose.eye = m_eyePath.pointAt(fraction * m_eyePath.length());
    const glm::vec3 look = m_lookPath.pointAt(fraction * m_lookPath.length());

    if (m_height)
    {
        pose.eye.y = std::max(pose.eye.y, m_height(pose.eye.x, pose.eye.z) + m_clearance);
    }

    const glm::vec3 d = look - pose.eye;
    const float len = glm::length(d);
    if (len > 1e-4f)
    {
        const glm::vec3 dir = d / len;
        pose.yaw = glm::degrees(std::atan2(dir.z, dir.x));
        pose.pitch = glm::degrees(std::asin(std::clamp(dir.y, -1.0f, 1.0f)));
    }

    pose.done = seconds >= totalSeconds();
    return pose;
}

bool DemoFlythrough::update(Camera& camera, float deltaTime)
{
    // A hitch (shader compile, asset stream-in) would otherwise jump the
    // camera forward in the video; capping the step slows the path briefly
    // instead, which reads as smooth.
    m_elapsed += std::min(deltaTime, 1.0f / 20.0f);
    const FlythroughPose pose = poseAt(m_elapsed);
    camera.setPosition(pose.eye);
    camera.setYaw(pose.yaw);
    camera.setPitch(pose.pitch);
    return pose.done;
}

} // namespace Vestige
