// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file audio_device_question.cpp
/// @brief AudioDeviceQuestion implementation.
#include "audio/audio_device_question.h"

#include "audio/audio_engine.h"

#include <utility>

namespace Vestige
{

void AudioDeviceQuestion::attach(AudioEngine& audio, ShowFn show)
{
    m_audio = &audio;
    m_show  = std::move(show);
    audio.setDeviceChangeListener([this](AudioDeviceChange change) { ask(change); });
}

void AudioDeviceQuestion::ask(AudioDeviceChange change)
{
    if (!m_asking || m_change != AudioDeviceChange::Lost)
    {
        m_change = change;
    }
    m_asking        = true;
    m_lastTryFailed = false;
    if (m_show)
    {
        m_show(m_change);
    }
}

bool AudioDeviceQuestion::answer(bool yes)
{
    if (!m_asking)
    {
        return false;
    }
    m_asking = false;
    return yes && switchToDefault();
}

bool AudioDeviceQuestion::switchToDefault()
{
    if (m_audio == nullptr)
    {
        return false;
    }
    m_asking = false;
    if (m_audio->reopenToDefaultDevice())
    {
        return true;
    }
    ask(m_change);
    m_lastTryFailed = true;
    return false;
}

} // namespace Vestige
