// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file facial_animation_component.cpp
/// @brief FacialAnimationComponent implementation.
#include "animation/facial_animation_component.h"

namespace Vestige
{

std::unique_ptr<Component> FacialAnimationComponent::clone() const
{
    auto copy = std::make_unique<FacialAnimationComponent>();
    copy->expression = expression;
    copy->intensity = intensity;
    copy->transitionSeconds = transitionSeconds;
    copy->blink = blink;
    copy->blinkMinSeconds = blinkMinSeconds;
    copy->blinkMaxSeconds = blinkMaxSeconds;
    copy->eyeJitter = eyeJitter;
    copy->gaze = gaze;
    copy->gazeTarget = gazeTarget;
    copy->eyePosition = eyePosition;
    copy->headJoint = headJoint;
    copy->setEnabled(isEnabled());
    return copy;
}

} // namespace Vestige
