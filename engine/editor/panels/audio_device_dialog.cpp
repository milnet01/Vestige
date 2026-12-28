// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file audio_device_dialog.cpp
/// @brief AudioDeviceDialog implementation.
#include "editor/panels/audio_device_dialog.h"

#include "audio/audio_device_question.h"
#include "editor/dialog_layout.h"
#include "editor/root_popup.h"

#include <imgui.h>

namespace Vestige
{

void AudioDeviceDialog::draw()
{
    if (m_question == nullptr)
    {
        return;
    }
    const bool wanted = m_question->isAsking() || m_question->isSwitching();
    // Also reopens a dialog that ImGui closed while the question was not drawn
    // (in Play mode, say).
    bool closed = !ImGui::IsPopupOpen(TITLE);
    if (!wanted && closed)
    {
        return;
    }
    openRootPopupWhenFree(TITLE, closed);

    ImGui::SetNextWindowPos(ImGui::GetMainViewport()->GetCenter(), ImGuiCond_Appearing,
                            ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(dialogSize(420.0f, 0.0f), ImGuiCond_Appearing);
    if (!ImGui::BeginPopupModal(TITLE, nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        return;
    }
    if (!wanted)
    {
        ImGui::CloseCurrentPopup();
        ImGui::EndPopup();
        return;
    }
    if (m_question->isSwitching())
    {
        ImGui::TextWrapped("Switching the sound output. Please wait.");
        ImGui::EndPopup();
        return;
    }
    ImGui::TextWrapped("%s", m_question->change() == AudioDeviceChange::Lost
        ? "The sound device was disconnected, so there is no sound. "
          "Switch to the computer's current sound output?"
        : "The computer's sound output changed. Switch Vestige to the new one?");
    if (m_question->lastTryFailed())
    {
        ImGui::TextWrapped("That did not work. Check that the device is connected, then try again.");
    }
    ImGui::Spacing();
    const bool yes = ImGui::Button(YES);
    sameLineInBox(fittedButtonWidth(NO));
    const bool no = cancelButton(NO);
    if (yes || no)
    {
        m_question->answer(yes);
        if (!m_question->isSwitching())
        {
            ImGui::CloseCurrentPopup();
        }
    }
    ImGui::EndPopup();
}

} // namespace Vestige
