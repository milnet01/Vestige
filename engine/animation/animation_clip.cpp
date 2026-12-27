// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file animation_clip.cpp
/// @brief AnimationClip implementation.
#include "animation/animation_clip.h"

#include <algorithm>
#include <cmath>

namespace Vestige
{

bool AnimationChannel::hasUsableKeys() const
{
    static constexpr float LARGEST = 1.0e6f;
    const auto isUsable = [](float value) { return std::abs(value) <= LARGEST; };  // NaN is not
    return std::all_of(timestamps.begin(), timestamps.end(), isUsable)
        && std::all_of(values.begin(), values.end(), isUsable);
}

float AnimationClip::getDuration() const
{
    return m_duration;
}

const std::string& AnimationClip::getName() const
{
    return m_name;
}

void AnimationClip::computeDuration()
{
    m_duration = 0.0f;
    for (const auto& channel : m_channels)
    {
        // A non-finite last timestamp says nothing about the length.
        if (!channel.timestamps.empty() && std::isfinite(channel.timestamps.back()))
        {
            m_duration = std::max(m_duration, channel.timestamps.back());
        }
    }

    // A clip shorter than this wraps millions of times per second; treat it
    // as a still pose (zero duration, which playback already ignores).
    constexpr float MIN_CLIP_DURATION = 1.0e-4f;
    if (m_duration < MIN_CLIP_DURATION)
    {
        m_duration = 0.0f;
    }
}

} // namespace Vestige
