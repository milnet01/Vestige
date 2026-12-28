// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file audio_device_question.h
/// @brief Asks the user whether sound should move to another output device,
///        and moves it.
#pragma once

#include "audio/audio_device_hotswap.h"

#include <functional>
#include <optional>

namespace Vestige
{

class AudioEngine;

/// @brief What AudioDeviceQuestion has to say.
enum class AudioDeviceNotice
{
    AskNewDefault,   ///< Question: the system's default output is another now.
    AskLost,         ///< Question: the open device is gone, and sound with it.
    Switching,       ///< Sound is about to move, which may stop the picture.
    Switched,        ///< It moved.
    AlreadyCurrent,  ///< Sound plays on the default device; nothing was done.
    NoDevice,        ///< The system has no sound device to move to.
};

/// @brief The question behind the `Notify` device policy: "the sound output
///        changed, switch to it?". Holds what is being asked until it is
///        answered; the editor's dialog and the in-game toast show it, and
///        both answer it here. Main thread only.
class AudioDeviceQuestion
{
public:
    /// @brief Shows a notice. Called each time there is something new to say,
    ///        and with the question again when a yes did not work.
    using ShowFn = std::function<void(AudioDeviceNotice notice)>;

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

    /// @brief No drops the question; yes does what switchToDefault() does.
    ///        Does nothing unless asking.
    void answer(bool yes);

    /// @brief Moves sound to the system's default device, asked or not: the
    ///        way back for a user whose sound went without a word. Settles an
    ///        open question. Does nothing but say so when sound plays there
    ///        already. Otherwise it says what is coming and leaves the move to
    ///        update(), so that the notice is on the screen by then.
    void switchToDefault();

    /// @brief True from switchToDefault() until the move is done.
    bool isSwitching() const { return m_secondsToSwitch.has_value(); }

    /// @brief Makes the move once its notice has been up for a moment, and
    ///        shows how it went; asks again when it failed. That call blocks for
    ///        as long as the driver takes to open the device, which can be
    ///        seconds. While the engine is trying the device on a worker the move
    ///        waits for that, and is done if it brought sound back. Call once per
    ///        frame.
    void update(float deltaSeconds);

private:
    void show(AudioDeviceNotice notice) const;

    AudioEngine* m_audio = nullptr;
    ShowFn m_show;
    AudioDeviceChange m_change = AudioDeviceChange::NewDefault;
    std::optional<float> m_secondsToSwitch;
    bool m_asking = false;
    bool m_lastTryFailed = false;
    bool m_waitedForProbe = false;  ///< The move was held up by the engine's own try.
};

} // namespace Vestige
