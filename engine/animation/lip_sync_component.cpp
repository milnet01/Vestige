// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file lip_sync_component.cpp
/// @brief LipSyncComponent implementation.
#include "animation/lip_sync_component.h"

namespace Vestige
{

std::unique_ptr<Component> LipSyncComponent::clone() const
{
    auto copy = std::make_unique<LipSyncComponent>();
    copy->source = source;
    copy->trackPath = trackPath;
    copy->loop = loop;
    copy->strength = strength;
    copy->smoothing = smoothing;
    copy->setEnabled(isEnabled());
    return copy;
}

} // namespace Vestige
