// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file freezable_component.cpp
/// @brief FreezableComponent implementation.

#include "scene/freezable_component.h"

namespace Vestige
{

std::unique_ptr<Component> FreezableComponent::clone() const
{
    auto copy = std::make_unique<FreezableComponent>();
    copy->duration = duration;
    copy->timeScale = timeScale;
    copy->setEnabled(isEnabled());
    return copy;
}

} // namespace Vestige
