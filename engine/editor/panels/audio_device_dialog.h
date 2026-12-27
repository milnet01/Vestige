// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file audio_device_dialog.h
/// @brief The editor's dialog for AudioDeviceQuestion.
#pragma once

namespace Vestige
{

class AudioDeviceQuestion;

/// @brief Asks in a modal whether to move sound to the new output device.
///        Waits until no other dialog is open. Draw once per frame.
class AudioDeviceDialog
{
public:
    /// @brief Sets the question to show; null shows nothing. Not owned.
    void setQuestion(AudioDeviceQuestion* question) { m_question = question; }

    /// @brief Draws the dialog while the question is up. Call outside any
    ///        ImGui window.
    void draw();

    static constexpr const char* TITLE = "Sound Output";
    static constexpr const char* YES   = "Yes, switch";
    static constexpr const char* NO    = "No";

private:
    AudioDeviceQuestion* m_question = nullptr;
};

} // namespace Vestige
