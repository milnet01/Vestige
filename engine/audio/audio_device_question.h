// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file audio_device_question.h
/// @brief Asks the user whether sound should move to another output device.
#pragma once

#include "audio/audio_device_hotswap.h"

#include <functional>

namespace Vestige
{

class AudioEngine;

/// @brief The question behind the `Notify` device policy: "the sound output
///        changed, switch to it?". Holds what is being asked until it is
///        answered; the editor's dialog and the in-game toast show it, and
///        both answer it here. Main thread only.
class AudioDeviceQuestion
{
public:
    /// @brief Shows the question. Called each time there is something new to
    ///        ask, and again when a yes did not work.
    using ShowFn = std::function<void(AudioDeviceChange change)>;

    /// @brief Asks from now on when @a audio reports a device change. @a audio
    ///        must outlive this object, or have its listener replaced first.
    /// @param show May be empty.
    void attach(AudioEngine& audio, ShowFn show);

    /// @brief Asks, or updates the question already up. A lost device stays
    ///        the subject when a new default follows it: sound is still off.
    void ask(AudioDeviceChange change);

    /// @brief True from ask() until an answer settles it.
    bool isAsking() const { return m_asking; }

    /// @brief What happened. Meaningful while isAsking().
    AudioDeviceChange change() const { return m_change; }

    /// @brief True when the last yes did not work and the question is still up.
    bool lastTryFailed() const { return m_lastTryFailed; }

    /// @brief No drops the question. Yes moves sound to the system's default
    ///        device, and asks again when that fails. Blocks for as long as
    ///        the driver takes to open the device. Does nothing unless asking.
    /// @return True when sound moved.
    bool answer(bool yes);

    /// @brief Moves sound to the system's default device now, asked or not:
    ///        the way back for a user whose sound went without a word. Settles
    ///        an open question; asks when it fails. Blocks as answer() does.
    /// @return True when sound moved.
    bool switchToDefault();

private:
    AudioEngine* m_audio = nullptr;
    ShowFn m_show;
    AudioDeviceChange m_change = AudioDeviceChange::NewDefault;
    bool m_asking = false;
    bool m_lastTryFailed = false;
};

} // namespace Vestige
