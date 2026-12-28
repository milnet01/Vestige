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
    if (isSwitching())
    {
        return;  // on its way to the default device already
    }
    m_asking        = true;
    m_lastTryFailed = false;
    show(m_change == AudioDeviceChange::Lost ? AudioDeviceNotice::AskLost
                                             : AudioDeviceNotice::AskNewDefault);
}

void AudioDeviceQuestion::answer(bool yes)
{
    if (!m_asking)
    {
        return;
    }
    m_asking = false;
    if (yes)
    {
        switchToDefault();
    }
}

void AudioDeviceQuestion::switchToDefault()
{
    if (m_audio == nullptr || isSwitching())
    {
        return;
    }
    m_asking = false;
    if (m_audio->playsOnDefaultDevice())
    {
        show(AudioDeviceNotice::AlreadyCurrent);
        return;
    }
    // Time for the notice to fade in and reach the screen.
    constexpr float NOTICE_SECONDS = 0.5f;
    m_secondsToSwitch = NOTICE_SECONDS;
    show(AudioDeviceNotice::Switching);
}

void AudioDeviceQuestion::update(float deltaSeconds)
{
    if (!isSwitching())
    {
        return;
    }
    *m_secondsToSwitch -= deltaSeconds;
    if (*m_secondsToSwitch > 0.0f)
    {
        return;
    }
    if (m_audio->isDeviceProbeRunning())
    {
        m_waitedForProbe = true;
        return;
    }
    const bool isBack = std::exchange(m_waitedForProbe, false) && m_audio->isAvailable();
    m_secondsToSwitch.reset();
    if (isBack || m_audio->reopenToDefaultDevice())
    {
        show(AudioDeviceNotice::Switched);
        return;
    }
    if (m_audio->noDeviceFound())
    {
        // With a device open the editor's dialog can try again.
        m_asking = m_audio->isDeviceOpen();
        show(AudioDeviceNotice::NoDevice);
    }
    else
    {
        ask(m_change);
    }
    m_lastTryFailed = true;
}

void AudioDeviceQuestion::show(AudioDeviceNotice notice) const
{
    if (m_show)
    {
        m_show(notice);
    }
}

} // namespace Vestige
