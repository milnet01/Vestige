// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file nav_agent_component.cpp
/// @brief NavAgentComponent implementation.
#include "navigation/nav_agent_component.h"

namespace Vestige
{

std::atomic<int> NavAgentComponent::s_liveCount{0};
std::atomic<std::uint32_t> NavAgentComponent::s_lastRevision{0};

NavAgentComponent::NavAgentComponent()
{
    s_liveCount.fetch_add(1, std::memory_order_relaxed);
}

NavAgentComponent::~NavAgentComponent()
{
    s_liveCount.fetch_sub(1, std::memory_order_relaxed);
}

void NavAgentComponent::walkTo(const glm::vec3& goal)
{
    m_goal = goal;
    m_goalRevision = ++s_lastRevision;
}

void NavAgentComponent::stop()
{
    m_goal.reset();
    m_goalRevision = ++s_lastRevision;
}

std::unique_ptr<Component> NavAgentComponent::clone() const
{
    auto copy = std::make_unique<NavAgentComponent>();
    copy->radius = radius;
    copy->height = height;
    copy->maxSpeed = maxSpeed;
    copy->maxAcceleration = maxAcceleration;
    copy->rounds = rounds;
    copy->restSeconds = restSeconds;
    copy->setEnabled(isEnabled());
    return copy;
}

} // namespace Vestige
