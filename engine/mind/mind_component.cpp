// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file mind_component.cpp
/// @brief MindComponent implementation.
#include "mind/mind_component.h"

namespace Vestige
{

static_assert(sizeof(MindComponent) <= 1024, "a person's mind must stay under 1 KiB");

std::atomic<int> MindComponent::s_liveCount{0};

MindComponent::MindComponent()
{
    s_liveCount.fetch_add(1, std::memory_order_relaxed);
}

MindComponent::~MindComponent()
{
    s_liveCount.fetch_sub(1, std::memory_order_relaxed);
}

std::unique_ptr<Component> MindComponent::clone() const
{
    auto copy = std::make_unique<MindComponent>();
    copy->personality = personality;
    copy->setEnabled(isEnabled());
    return copy;
}

} // namespace Vestige
