// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file settings_editor_panel.cpp
/// @brief Phase 10 slice 13.5b — ImGui editor panel implementation.
#include "editor/panels/settings_editor_panel.h"
#include "audio/audio_occlusion.h"
#include "localization/supported_languages.h"
#include "core/accessibility_wire_strings.h"

#include "core/logger.h"
#include "core/settings_apply.h"   // extractInputBindings
#include "editor/dialog_layout.h"
#include "core/settings_editor.h"
#include "input/input_bindings.h"
#include "input/input_bindings_wire.h"  // ActionBindingWire (complete type)

#include <imgui.h>

// GLFW key codes — matching the wire format used in
// `InputBinding::code`. Capture itself uses ImGui's backend-agnostic
// key state. GLFW is called directly in two places: `glfwGetKeyScancode`
// in the capture path, which converts the captured keycode to a
// layout-independent scancode (I1), and `glfwJoystickIsGamepad` /
// `glfwGetGamepadState` in `pollGamepadButtons`, which read the gamepad.
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

namespace Vestige
{

namespace
{

const char* kTabNames[] = {
    "Display",
    "Audio",
    "Controls",
    "Gameplay",
    "Accessibility",
    "Language",
    "Updates",
};

constexpr const char* REBIND_POPUP = "##rebind_modal";

constexpr std::size_t kNumTabs = sizeof(kTabNames) / sizeof(kTabNames[0]);

static_assert(kGamepadButtonCount == GLFW_GAMEPAD_BUTTON_LAST + 1,
              "kGamepadButtonCount must match GLFW's gamepad button count");

/// @brief A dimmed "(?)" after the previous widget, with @a text as its hover tooltip.
void helpMarker(const char* text)
{
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("%s", text);
    }
}

/// @brief Buttons held on any connected gamepad.
GamepadButtons pollGamepadButtons()
{
    GamepadButtons held{};
    for (int jid = GLFW_JOYSTICK_1; jid <= GLFW_JOYSTICK_LAST; ++jid)
    {
        GLFWgamepadstate state;
        if (glfwJoystickIsGamepad(jid) && glfwGetGamepadState(jid, &state))
        {
            for (std::size_t b = 0; b < kGamepadButtonCount; ++b)
            {
                held[b] = static_cast<unsigned char>(
                    held[b] | (state.buttons[b] == GLFW_PRESS ? 1 : 0));
            }
        }
    }
    return held;
}

/// @brief Each axis of the connected gamepads, the furthest pushed of them.
GamepadAxes pollGamepadAxes()
{
    GamepadAxes pushed{};
    for (int jid = GLFW_JOYSTICK_1; jid <= GLFW_JOYSTICK_LAST; ++jid)
    {
        GLFWgamepadstate state;
        if (!glfwJoystickIsGamepad(jid) || !glfwGetGamepadState(jid, &state))
        {
            continue;
        }
        for (std::size_t a = 0; a < pushed.size(); ++a)
        {
            const bool isTrigger = a == GLFW_GAMEPAD_AXIS_LEFT_TRIGGER
                || a == GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER;
            const float value = isTrigger ? (state.axes[a] + 1.0f) * 0.5f : state.axes[a];
            if (std::abs(value) > std::abs(pushed[a]))
            {
                pushed[a] = value;
            }
        }
    }
    return pushed;
}

/// @brief Minimal ImGuiKey → GLFW_KEY_* mapping for rebind capture.
///
/// Covers letters, digits, F-row, arrows, modifiers, and a few
/// specials. Returns -1 for keys we don't have a GLFW equivalent
/// for. Extending this table is safe — any new entry just makes
/// more keys re-bindable.
int imguiKeyToGlfwKey(ImGuiKey k)
{
    switch (k)
    {
        case ImGuiKey_A: return GLFW_KEY_A; case ImGuiKey_B: return GLFW_KEY_B;
        case ImGuiKey_C: return GLFW_KEY_C; case ImGuiKey_D: return GLFW_KEY_D;
        case ImGuiKey_E: return GLFW_KEY_E; case ImGuiKey_F: return GLFW_KEY_F;
        case ImGuiKey_G: return GLFW_KEY_G; case ImGuiKey_H: return GLFW_KEY_H;
        case ImGuiKey_I: return GLFW_KEY_I; case ImGuiKey_J: return GLFW_KEY_J;
        case ImGuiKey_K: return GLFW_KEY_K; case ImGuiKey_L: return GLFW_KEY_L;
        case ImGuiKey_M: return GLFW_KEY_M; case ImGuiKey_N: return GLFW_KEY_N;
        case ImGuiKey_O: return GLFW_KEY_O; case ImGuiKey_P: return GLFW_KEY_P;
        case ImGuiKey_Q: return GLFW_KEY_Q; case ImGuiKey_R: return GLFW_KEY_R;
        case ImGuiKey_S: return GLFW_KEY_S; case ImGuiKey_T: return GLFW_KEY_T;
        case ImGuiKey_U: return GLFW_KEY_U; case ImGuiKey_V: return GLFW_KEY_V;
        case ImGuiKey_W: return GLFW_KEY_W; case ImGuiKey_X: return GLFW_KEY_X;
        case ImGuiKey_Y: return GLFW_KEY_Y; case ImGuiKey_Z: return GLFW_KEY_Z;

        case ImGuiKey_0: return GLFW_KEY_0; case ImGuiKey_1: return GLFW_KEY_1;
        case ImGuiKey_2: return GLFW_KEY_2; case ImGuiKey_3: return GLFW_KEY_3;
        case ImGuiKey_4: return GLFW_KEY_4; case ImGuiKey_5: return GLFW_KEY_5;
        case ImGuiKey_6: return GLFW_KEY_6; case ImGuiKey_7: return GLFW_KEY_7;
        case ImGuiKey_8: return GLFW_KEY_8; case ImGuiKey_9: return GLFW_KEY_9;

        case ImGuiKey_F1:  return GLFW_KEY_F1;  case ImGuiKey_F2:  return GLFW_KEY_F2;
        case ImGuiKey_F3:  return GLFW_KEY_F3;  case ImGuiKey_F4:  return GLFW_KEY_F4;
        case ImGuiKey_F5:  return GLFW_KEY_F5;  case ImGuiKey_F6:  return GLFW_KEY_F6;
        case ImGuiKey_F7:  return GLFW_KEY_F7;  case ImGuiKey_F8:  return GLFW_KEY_F8;
        case ImGuiKey_F9:  return GLFW_KEY_F9;  case ImGuiKey_F10: return GLFW_KEY_F10;
        case ImGuiKey_F11: return GLFW_KEY_F11; case ImGuiKey_F12: return GLFW_KEY_F12;

        case ImGuiKey_Space:      return GLFW_KEY_SPACE;
        case ImGuiKey_Enter:      return GLFW_KEY_ENTER;
        case ImGuiKey_Tab:        return GLFW_KEY_TAB;
        case ImGuiKey_Backspace:  return GLFW_KEY_BACKSPACE;
        case ImGuiKey_Escape:     return GLFW_KEY_ESCAPE;
        case ImGuiKey_LeftArrow:  return GLFW_KEY_LEFT;
        case ImGuiKey_RightArrow: return GLFW_KEY_RIGHT;
        case ImGuiKey_UpArrow:    return GLFW_KEY_UP;
        case ImGuiKey_DownArrow:  return GLFW_KEY_DOWN;
        case ImGuiKey_LeftShift:  return GLFW_KEY_LEFT_SHIFT;
        case ImGuiKey_RightShift: return GLFW_KEY_RIGHT_SHIFT;
        case ImGuiKey_LeftCtrl:   return GLFW_KEY_LEFT_CONTROL;
        case ImGuiKey_RightCtrl:  return GLFW_KEY_RIGHT_CONTROL;
        case ImGuiKey_LeftAlt:    return GLFW_KEY_LEFT_ALT;
        case ImGuiKey_RightAlt:   return GLFW_KEY_RIGHT_ALT;

        default: return -1;
    }
}

/// @brief Iterate the subset of ImGuiKeys we support; return the
///        first one just-pressed this frame, or `ImGuiKey_None`.
ImGuiKey firstJustPressedKey()
{
    static const ImGuiKey kSupported[] = {
        ImGuiKey_A, ImGuiKey_B, ImGuiKey_C, ImGuiKey_D, ImGuiKey_E,
        ImGuiKey_F, ImGuiKey_G, ImGuiKey_H, ImGuiKey_I, ImGuiKey_J,
        ImGuiKey_K, ImGuiKey_L, ImGuiKey_M, ImGuiKey_N, ImGuiKey_O,
        ImGuiKey_P, ImGuiKey_Q, ImGuiKey_R, ImGuiKey_S, ImGuiKey_T,
        ImGuiKey_U, ImGuiKey_V, ImGuiKey_W, ImGuiKey_X, ImGuiKey_Y,
        ImGuiKey_Z,
        ImGuiKey_0, ImGuiKey_1, ImGuiKey_2, ImGuiKey_3, ImGuiKey_4,
        ImGuiKey_5, ImGuiKey_6, ImGuiKey_7, ImGuiKey_8, ImGuiKey_9,
        ImGuiKey_F1, ImGuiKey_F2, ImGuiKey_F3, ImGuiKey_F4,
        ImGuiKey_F5, ImGuiKey_F6, ImGuiKey_F7, ImGuiKey_F8,
        ImGuiKey_F9, ImGuiKey_F10, ImGuiKey_F11, ImGuiKey_F12,
        ImGuiKey_Space, ImGuiKey_Enter, ImGuiKey_Tab,
        ImGuiKey_Backspace, ImGuiKey_LeftArrow, ImGuiKey_RightArrow,
        ImGuiKey_UpArrow, ImGuiKey_DownArrow,
        ImGuiKey_LeftShift, ImGuiKey_RightShift,
        ImGuiKey_LeftCtrl, ImGuiKey_RightCtrl,
        ImGuiKey_LeftAlt, ImGuiKey_RightAlt,
    };
    for (ImGuiKey k : kSupported)
    {
        if (ImGui::IsKeyPressed(k, /*repeat=*/false))
        {
            return k;
        }
    }
    return ImGuiKey_None;
}

} // namespace

void SettingsEditorPanel::initialize(SettingsEditor* editor,
                                      InputActionMap* inputMap,
                                      std::filesystem::path settingsPath)
{
    m_editor       = editor;
    m_inputMap     = inputMap;
    m_settingsPath = std::move(settingsPath);
}

void SettingsEditorPanel::draw()
{
    if (!m_open || !m_editor)
    {
        return;
    }

    ImGui::SetNextWindowSize(dialogSize(720.0f, 560.0f), ImGuiCond_FirstUseEver);
    bool stayOpen = true;
    if (!ImGui::Begin("Settings", &stayOpen))
    {
        ImGui::End();
        m_open = stayOpen;
        return;
    }

    // Left sidebar — category list.
    const float footer = footerHeight();
    ImGui::BeginChild("##settings_sidebar", ImVec2(160.0f * dialogScale(), -footer), true);
    for (std::size_t i = 0; i < kNumTabs; ++i)
    {
        const bool selected = (m_activeTab == static_cast<int>(i));
        if (ImGui::Selectable(kTabNames[i], selected))
        {
            m_activeTab = static_cast<int>(i);
        }
    }
    ImGui::EndChild();

    ImGui::SameLine();

    // Right content area.
    ImGui::BeginChild("##settings_content", ImVec2(0.0f, -footer), true);
    ImGui::PushTextWrapPos(isTextEnlarged() ? 0.0f : -1.0f);
    // Enlarged, the fields leave room for their labels; 0 is ImGui's own width.
    ImGui::PushItemWidth(isTextEnlarged() ? std::max(scaledPx(90.0f), ImGui::GetContentRegionAvail().x
                                                                          - scaledPx(210.0f))
                                          : 0.0f);
    switch (m_activeTab)
    {
        case 0: drawDisplayTab();       break;
        case 1: drawAudioTab();         break;
        case 2: drawControlsTab();      break;
        case 3: drawGameplayTab();      break;
        case 4: drawAccessibilityTab(); break;
        case 5: drawLocalizationTab();  break;
        case 6: drawUpdatesTab();       break;
        default: break;
    }
    ImGui::PopItemWidth();
    ImGui::PopTextWrapPos();
    ImGui::EndChild();

    drawFooter();

    ImGui::End();
    m_open = stayOpen;
}

void SettingsEditorPanel::drawDisplayTab()
{
    const Settings& p = m_editor->pending();
    ImGui::TextDisabled("Display");
    ImGui::Separator();

    // Resolution — width and height as free integers, showing the size the
    // window has now. A change to one of them leaves the other as it is. A typed number arrives when the field is left (ImGui's default), or typing
    // 1920 would set the window to 1, 19 and 192 first (3D_E-1111).
    glm::ivec2 size = m_editor->shownWindowSize();
    if (ImGui::InputInt("Width", &size.x, 16, 64))
    {
        m_editor->setWindowSize(size.x, size.y);
    }
    if (ImGui::InputInt("Height", &size.y, 16, 64))
    {
        m_editor->setWindowSize(size.x, size.y);
    }

    bool fullscreen = p.display.fullscreen;
    if (ImGui::Checkbox("Fullscreen", &fullscreen))
    {
        m_editor->mutate(
            [fullscreen](Settings& s) { s.display.fullscreen = fullscreen; });
    }
    bool vsync = p.display.vsync;
    if (ImGui::Checkbox("VSync", &vsync))
    {
        m_editor->mutate([vsync](Settings& s) { s.display.vsync = vsync; });
    }

    // Quality preset combo.
    const std::vector<const char*> presets = qualityPresetComboLabels();
    int idx = static_cast<int>(p.display.qualityPreset);
    if (ImGui::Combo("Quality preset", &idx, presets.data(), static_cast<int>(presets.size())))
    {
        const QualityPreset chosen = static_cast<QualityPreset>(idx);
        m_editor->mutate([chosen](Settings& s)
        {
            // 3D_E-0035: a named preset rewrites every option from its row.
            selectQualityPreset(s.display, chosen);
        });
    }

    float scale = p.display.renderScale;
    if (ImGui::SliderFloat("Render scale", &scale, 0.25f, 2.0f, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp))
    {
        // Hand-editing render scale drops the tier to Custom, so the next load
        // keeps the manual value instead of re-deriving the named preset's
        // row (3D_E-0035).
        m_editor->mutate([scale](Settings& s)
        {
            s.display.renderScale  = scale;
            s.display.qualityPreset = QualityPreset::Custom;
        });
    }

    ImGui::Spacing();
    if (ImGui::Button("Restore display defaults"))
    {
        m_editor->restoreDisplayDefaults();
    }
}

void SettingsEditorPanel::drawAudioTab()
{
    const Settings& p = m_editor->pending();
    ImGui::TextDisabled("Audio");
    ImGui::Separator();

    const char* busLabels[] = {
        "Master", "Music", "Voice", "SFX", "Ambient", "UI",
    };
    for (std::size_t i = 0; i < AudioBusCount; ++i)
    {
        float v = p.audio.busGains[i];
        if (ImGui::SliderFloat(busLabels[i], &v, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
        {
            const std::size_t idx = i;
            const float       nv  = v;
            m_editor->mutate(
                [idx, nv](Settings& s) { s.audio.busGains[idx] = nv; });
        }
    }

    bool hrtf = p.audio.hrtfEnabled;
    if (ImGui::Checkbox("HRTF (headphone spatial audio)", &hrtf))
    {
        m_editor->mutate([hrtf](Settings& s) { s.audio.hrtfEnabled = hrtf; });
    }

    // AX8 — speaker layout. Disabled while HRTF is on: HRTF forces a
    // stereo headphone mix (the layout is ignored at apply time, see
    // resolveOutputMode). The item order matches the AudioOutputLayout
    // enum (Auto, Mono, Stereo, Surround51, Surround71) so the index
    // round-trips through the cast.
    ImGui::BeginDisabled(p.audio.hrtfEnabled);
    const char* layoutItems[] = {
        "Auto", "Mono", "Stereo", "5.1 Surround", "7.1 Surround",
    };
    int layoutIdx = static_cast<int>(p.audio.outputLayout);
    if (ImGui::Combo("Speaker layout", &layoutIdx, layoutItems, IM_ARRAYSIZE(layoutItems)))
    {
        const auto layout = static_cast<AudioOutputLayout>(layoutIdx);
        m_editor->mutate([layout](Settings& s) { s.audio.outputLayout = layout; });
    }
    ImGui::EndDisabled();
    if (p.audio.hrtfEnabled)
    {
        helpMarker(
            "HRTF forces stereo headphone output");
    }

    // AX6 — distance-driven atmospheric high-frequency rolloff.
    bool airAbsorb = p.audio.airAbsorptionEnabled;
    if (ImGui::Checkbox("Air absorption (distant sounds lose treble)", &airAbsorb))
    {
        m_editor->mutate([airAbsorb](Settings& s)
                         { s.audio.airAbsorptionEnabled = airAbsorb; });
    }

    // AX5 — audio level-of-detail ladder.
    bool lod = p.audio.lodEnabled;
    if (ImGui::Checkbox("Audio LOD (cheaper distant/crowded sound)", &lod))
    {
        m_editor->mutate([lod](Settings& s) { s.audio.lodEnabled = lod; });
    }

    // AX11 — device hot-swap policy. Index order matches the
    // DeviceHotSwapMode enum (Off, Notify, Auto) so the cast round-trips.
    const char* hotSwapItems[] = {
        "Off (ignore)", "Notify (ask before switching)", "Auto (switch silently)",
    };
    int hotSwapIdx = static_cast<int>(p.audio.deviceHotSwap);
    if (ImGui::Combo("Device change", &hotSwapIdx, hotSwapItems, IM_ARRAYSIZE(hotSwapItems)))
    {
        const auto mode = static_cast<DeviceHotSwapMode>(hotSwapIdx);
        m_editor->mutate([mode](Settings& s) { s.audio.deviceHotSwap = mode; });
    }
    helpMarker(
        "What to do when you plug in headphones or change the\n"
        "default output device while the engine is running.");

    // AX9 — loudness normalisation: even perceived volume across clips.
    bool loud = p.audio.loudnessEnabled;
    if (ImGui::Checkbox("Loudness normalisation (consistent volume)", &loud))
    {
        m_editor->mutate([loud](Settings& s) { s.audio.loudnessEnabled = loud; });
    }
    helpMarker(
        "Trims each sound to an even loudness so quiet clips aren't\n"
        "buried and loud ones don't blast you.");
    // Target preset. Two loudness norms: −16 LUFS (the modern game level)
    // and −23 LUFS (the quieter streamer / broadcast level). Index 0 → −16,
    // 1 → −23; the shown index snaps to whichever norm the stored target is
    // nearer (midpoint −19.5 LUFS) so a hand-edited value still displays.
    const char* loudItems[] = {
        "Game (loud, -16 LUFS)", "Streamer / broadcast (quiet, -23 LUFS)",
    };
    int loudIdx = (p.audio.loudnessTargetLufs <= -19.5f) ? 1 : 0;
    if (ImGui::Combo("Loudness level", &loudIdx, loudItems, IM_ARRAYSIZE(loudItems)))
    {
        const float lufs = (loudIdx == 1) ? -23.0f : -16.0f;
        m_editor->mutate([lufs](Settings& s) { s.audio.loudnessTargetLufs = lufs; });
    }

    // AX4 S9 — procedural (synthesised) footstep + impact audio.
    ImGui::Spacing();
    bool proc = p.audio.proceduralAudioEnabled;
    if (ImGui::Checkbox("Procedural footstep / impact sounds", &proc))
    {
        m_editor->mutate([proc](Settings& s) { s.audio.proceduralAudioEnabled = proc; });
    }
    helpMarker(
        "Synthesises footstep and collision sounds from each surface's\n"
        "material. Turn off to silence them without muting other effects.");

    // Untagged-collision gate — only meaningful while procedural audio is on.
    ImGui::BeginDisabled(!p.audio.proceduralAudioEnabled);
    bool untagged = p.audio.emitUntaggedCollisions;
    if (ImGui::Checkbox("Sound untagged collisions (debug)", &untagged))
    {
        m_editor->mutate([untagged](Settings& s) { s.audio.emitUntaggedCollisions = untagged; });
    }
    ImGui::EndDisabled();
    helpMarker(
        "Off by default: objects with no material assigned stay silent\n"
        "on impact so an unfinished scene doesn't thud on every touch.\n"
        "Turn on to hear every collision while testing.");

    // AX1 — geometric audio occlusion (walls muffle sound behind them).
    ImGui::Spacing();
    bool occl = p.audio.occlusionEnabled;
    if (ImGui::Checkbox("Sound occlusion (walls muffle sound)", &occl))
    {
        m_editor->mutate([occl](Settings& s) { s.audio.occlusionEnabled = occl; });
    }
    helpMarker(
        "Sound coming from behind a wall is quieter and muffled, based on\n"
        "the real scene geometry. Turn off if heavy muffling is disorienting.");

    // Tunables only matter while occlusion is on.
    ImGui::BeginDisabled(!p.audio.occlusionEnabled);
    int rays = p.audio.occlusionRayCount;
    if (ImGui::SliderInt("Occlusion detail (rays)", &rays, 1, kMaxOcclusionRayCount, "%d",
                         ImGuiSliderFlags_AlwaysClamp))
    {
        m_editor->mutate([rays](Settings& s) { s.audio.occlusionRayCount = rays; });
    }
    float occlDist = p.audio.occlusionMaxDistance;
    if (ImGui::SliderFloat("Occlusion range (m)", &occlDist, 1.0f, 100.0f, "%.0f",
                           ImGuiSliderFlags_AlwaysClamp))
    {
        m_editor->mutate([occlDist](Settings& s)
                         { s.audio.occlusionMaxDistance = occlDist; });
    }
    ImGui::EndDisabled();

    // AX2 R4 — reverb: rooms echo based on placed reverb zones.
    ImGui::Spacing();
    bool reverb = p.audio.reverbEnabled;
    if (ImGui::Checkbox("Reverb (rooms echo)", &reverb))
    {
        m_editor->mutate([reverb](Settings& s) { s.audio.reverbEnabled = reverb; });
    }
    helpMarker(
        "Caves, halls, and rooms add a natural echo tail as you walk\n"
        "through them, from reverb zones placed in the scene. Turn off\n"
        "to keep every space dry.");

    ImGui::BeginDisabled(!p.audio.reverbEnabled);
    float wetCap = p.audio.reverbWetCap;
    if (ImGui::SliderFloat("Reverb strength cap", &wetCap, 0.0f, 1.0f, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp))
    {
        m_editor->mutate([wetCap](Settings& s) { s.audio.reverbWetCap = wetCap; });
    }
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip(
            "Ceiling on how loud the echo can get. Lower it if reverb is\n"
            "overwhelming; 0 mutes the tail while keeping zones active.");
    }
    bool conv = p.audio.reverbConvolutionEnabled;
    if (ImGui::Checkbox("High-quality convolution reverb", &conv))
    {
        m_editor->mutate([conv](Settings& s)
                         { s.audio.reverbConvolutionEnabled = conv; });
    }
    helpMarker(
        "Uses recorded room impulse responses for realistic echo when\n"
        "your audio driver supports it. Off falls back to a lighter\n"
        "synthetic reverb. Takes effect after a restart.");
    ImGui::EndDisabled();

    ImGui::Spacing();
    if (ImGui::Button("Restore audio defaults"))
    {
        m_editor->restoreAudioDefaults();
    }
}

void SettingsEditorPanel::drawControlsTab()
{
    const Settings& p = m_editor->pending();
    ImGui::TextDisabled("Controls");
    ImGui::Separator();

    float sens = p.controls.mouseSensitivity;
    if (ImGui::SliderFloat("Mouse sensitivity", &sens, kMinMouseSensitivity,
                           kMaxMouseSensitivity, "%.2f", ImGuiSliderFlags_AlwaysClamp))
    {
        m_editor->mutate([sens](Settings& s) { s.controls.mouseSensitivity = sens; });
    }

    bool invertY = p.controls.invertY;
    if (ImGui::Checkbox("Invert Y (mouse)", &invertY))
    {
        m_editor->mutate([invertY](Settings& s) { s.controls.invertY = invertY; });
    }

    bool gamepadInvertY = p.controls.gamepadInvertY;
    if (ImGui::Checkbox("Invert Y (gamepad)", &gamepadInvertY))
    {
        m_editor->mutate([gamepadInvertY](Settings& s) { s.controls.gamepadInvertY = gamepadInvertY; });
    }

    float dzL = p.controls.gamepadDeadzoneLeft;
    if (ImGui::SliderFloat("Gamepad left stick deadzone", &dzL, 0.0f,
                           kMaxGamepadDeadzone, "%.2f", ImGuiSliderFlags_AlwaysClamp))
    {
        m_editor->mutate([dzL](Settings& s) { s.controls.gamepadDeadzoneLeft = dzL; });
    }

    float dzR = p.controls.gamepadDeadzoneRight;
    if (ImGui::SliderFloat("Gamepad right stick deadzone", &dzR, 0.0f,
                           kMaxGamepadDeadzone, "%.2f", ImGuiSliderFlags_AlwaysClamp))
    {
        m_editor->mutate([dzR](Settings& s) { s.controls.gamepadDeadzoneRight = dzR; });
    }

    ImGui::Spacing();
    ImGui::TextDisabled("Keybindings");
    ImGui::Separator();

    if (!m_inputMap || m_inputMap->actions().empty())
    {
        ImGui::TextUnformatted("No input actions registered.");
    }
    else
    {
        // Three-column layout (Primary / Secondary / Gamepad) per
        // action. Click-to-rebind: each cell renders a button whose
        // label is the current binding; clicking enters capture mode.
        bool openCapture = false;
        std::string resetId;  // The row whose Reset was clicked, if any.
        if (ImGui::BeginTable("##keybinds", 5,
                               ImGuiTableFlags_BordersInnerV |
                               ImGuiTableFlags_RowBg))
        {
            ImGui::TableSetupColumn("Action");
            ImGui::TableSetupColumn("Primary");
            ImGui::TableSetupColumn("Secondary");
            ImGui::TableSetupColumn("Gamepad");
            ImGui::TableSetupColumn("##reset", ImGuiTableColumnFlags_WidthFixed);
            ImGui::TableHeadersRow();

            // The table has its own ID scope, and the modal is drawn outside
            // it, so the popup is opened after EndTable: opened here it would
            // go by another ID and never show.
            const auto slotButton = [&](const InputAction& a,
                                         const InputBinding& b,
                                         SlotIndex slot,
                                         const char* uniqueTag)
            {
                std::string lbl = bindingDisplayLabel(b);
                if (lbl.empty()) lbl = "-";
                // ImGui needs a unique button id per cell — synthesise
                // one from action id + slot tag.
                const std::string id = "##rebind_" + a.id + "_" + uniqueTag;
                if (ImGui::Button((lbl + id).c_str(),
                                  ImVec2(ImGui::GetContentRegionAvail().x, 0.0f)))
                {
                    m_captureActionId = a.id;
                    m_captureSlot     = slot;
                    m_gamepadSeen     = false;
                    m_keyboardSeen    = false;
                    m_rebindNote.clear();
                    openCapture = true;
                }
            };

            for (const InputAction& a : m_inputMap->actions())
            {
                ImGui::TableNextRow();
                ImGui::TableSetColumnIndex(0);
                ImGui::TextUnformatted(a.label.empty() ? a.id.c_str()
                                                       : a.label.c_str());
                ImGui::TableSetColumnIndex(1);
                slotButton(a, a.primary,   SlotIndex::Primary,   "p");
                ImGui::TableSetColumnIndex(2);
                slotButton(a, a.secondary, SlotIndex::Secondary, "s");
                ImGui::TableSetColumnIndex(3);
                slotButton(a, a.gamepad,   SlotIndex::Gamepad,   "g");
                ImGui::TableSetColumnIndex(4);
                if (ImGui::Button(("Reset##reset_" + a.id).c_str()))
                {
                    resetId = a.id;
                }
            }
            ImGui::EndTable();
        }
        if (!resetId.empty())
        {
            m_inputMap->resetActionToDefaults(resetId);
            m_rebindNote.clear();
            persistBindings();
        }
        if (openCapture)
        {
            ImGui::OpenPopup(REBIND_POPUP);
        }
        ImGui::TextDisabled(
            "Click a binding cell to rebind it. Esc cancels; Delete clears. "
            "Reset puts one row back to its default. "
            "Keyboard and mouse slots take a key or button; the Gamepad "
            "slot takes a gamepad button, stick direction or trigger.");
        if (!m_rebindNote.empty())
        {
            ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.0f, 1.0f), "%s",
                               m_rebindNote.c_str());
        }

        // Modal renders outside the table so ImGui's popup stack is
        // happy. The modal runs every frame while capturing; a
        // successful capture clears m_captureActionId and the modal
        // closes itself.
        drawRebindModal();
    }

    ImGui::Spacing();
    if (ImGui::Button("Restore controls defaults"))
    {
        m_editor->restoreControlsDefaults();
    }
}

void SettingsEditorPanel::drawGameplayTab()
{
    ImGui::TextDisabled("Gameplay");
    ImGui::Separator();
    ImGui::TextWrapped(
        "Gameplay settings are stored as free-form JSON and consumed "
        "by individual game projects. A generic editor here would be "
        "noise — ship your game-specific gameplay settings UI that "
        "mutates `SettingsEditor::pending().gameplay` directly.");

    ImGui::Spacing();
    if (ImGui::Button("Restore gameplay defaults"))
    {
        m_editor->restoreGameplayDefaults();
    }
}

void SettingsEditorPanel::drawAccessibilityTab()
{
    const Settings& p = m_editor->pending();
    ImGui::TextDisabled("Accessibility");
    ImGui::Separator();

    // The entries are the stored strings (core/accessibility_wire_strings.h, as
    // are the three combos below), but "auto" says what it stands for here.
    char automatic[48];
    std::snprintf(automatic, sizeof(automatic), "Automatic (%.4gx)",
                  static_cast<double>(m_screenUiScale));
    auto scales = kUiScaleSettingWireStrings;
    scales[0] = automatic;
    int scaleIdx = std::max(0, wireStringIndex(kUiScaleSettingWireStrings, p.accessibility.uiScalePreset));
    if (ImGui::Combo("UI scale", &scaleIdx, scales.data(), static_cast<int>(scales.size())))
    {
        const std::string s = kUiScaleSettingWireStrings[static_cast<std::size_t>(scaleIdx)];
        m_editor->mutate([s](Settings& set) { set.accessibility.uiScalePreset = s; });
    }
    ImGui::SetItemTooltip("The size of the editor's text and buttons, and of the game's menus.\n"
                          "Automatic takes the editor's size from the screen; menus stay at 1.0x.");

    bool hc = p.accessibility.highContrast;
    if (ImGui::Checkbox("High contrast", &hc))
    {
        m_editor->mutate([hc](Settings& s) { s.accessibility.highContrast = hc; });
    }
    bool rm = p.accessibility.reducedMotion;
    if (ImGui::Checkbox("Reduced motion", &rm))
    {
        m_editor->mutate([rm](Settings& s) { s.accessibility.reducedMotion = rm; });
    }
    bool subs = p.accessibility.subtitlesEnabled;
    if (ImGui::Checkbox("Subtitles enabled", &subs))
    {
        m_editor->mutate([subs](Settings& s) { s.accessibility.subtitlesEnabled = subs; });
    }

    // Subtitle size combo; a string not in the list shows "medium".
    const int subFound = wireStringIndex(kSubtitleSizeWireStrings, p.accessibility.subtitleSize);
    int subIdx = subFound < 0 ? 1 : subFound;
    if (ImGui::Combo("Subtitle size", &subIdx, kSubtitleSizeWireStrings.data(),
                     static_cast<int>(kSubtitleSizeWireStrings.size())))
    {
        const std::string s = kSubtitleSizeWireStrings[static_cast<std::size_t>(subIdx)];
        m_editor->mutate([s](Settings& set) { set.accessibility.subtitleSize = s; });
    }

    // Narrator caption style combo; a string not in the list shows "colour".
    const int narratorFound =
        wireStringIndex(kNarratorStyleWireStrings, p.accessibility.subtitleNarratorStyle);
    int narratorIdx = narratorFound < 0 ? 1 : narratorFound;
    if (ImGui::Combo("Narrator captions", &narratorIdx, kNarratorStyleWireStrings.data(),
                     static_cast<int>(kNarratorStyleWireStrings.size())))
    {
        const std::string s = kNarratorStyleWireStrings[static_cast<std::size_t>(narratorIdx)];
        m_editor->mutate([s](Settings& set) { set.accessibility.subtitleNarratorStyle = s; });
    }

    // Color-vision filter combo.
    int cvIdx = std::max(0, wireStringIndex(kColorVisionWireStrings, p.accessibility.colorVisionFilter));
    if (ImGui::Combo("Color vision filter", &cvIdx, kColorVisionWireStrings.data(),
                     static_cast<int>(kColorVisionWireStrings.size())))
    {
        const std::string s = kColorVisionWireStrings[static_cast<std::size_t>(cvIdx)];
        m_editor->mutate(
            [s](Settings& set) { set.accessibility.colorVisionFilter = s; });
    }

    ImGui::Spacing();
    ImGui::TextDisabled("Post-process accessibility");
    ImGui::Separator();

    bool dof = p.accessibility.postProcess.depthOfFieldEnabled;
    if (ImGui::Checkbox("Depth of field", &dof))
    {
        m_editor->mutate([dof](Settings& s) { s.accessibility.postProcess.depthOfFieldEnabled = dof; });
    }
    // AUDIT W3 — surface the "awaiting consumer" status so users don't
    // expect the toggle to do something today.
    ImGui::TextDisabled("    (effect not yet shipped — preference is saved)");
    bool mb = p.accessibility.postProcess.motionBlurEnabled;
    if (ImGui::Checkbox("Motion blur", &mb))
    {
        m_editor->mutate([mb](Settings& s) { s.accessibility.postProcess.motionBlurEnabled = mb; });
    }
    ImGui::TextDisabled("    (effect not yet shipped — preference is saved)");
    bool fog = p.accessibility.postProcess.fogEnabled;
    if (ImGui::Checkbox("Fog", &fog))
    {
        m_editor->mutate([fog](Settings& s) { s.accessibility.postProcess.fogEnabled = fog; });
    }
    float fogScale = p.accessibility.postProcess.fogIntensityScale;
    if (ImGui::SliderFloat("Fog intensity", &fogScale, 0.0f, 1.0f, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp))
    {
        m_editor->mutate([fogScale](Settings& s) { s.accessibility.postProcess.fogIntensityScale = fogScale; });
    }

    // 3D_E-0767. The two light-shaft sources are separate switches
    // (isGodRaysActive, volumetric_fog.h): "God rays" is only the screen-space
    // fallback; with graphics.volumetrics on (High, Ultra) the shafts come from
    // volumetric fog instead.
    bool volFog = p.accessibility.postProcess.volumetricFogEnabled;
    if (ImGui::Checkbox("Volumetric fog", &volFog))
    {
        m_editor->mutate([volFog](Settings& s) { s.accessibility.postProcess.volumetricFogEnabled = volFog; });
    }
    ImGui::TextDisabled("    (moving haze and light shafts, at the High and Ultra presets)");
    bool godRays = p.accessibility.postProcess.godRaysEnabled;
    if (ImGui::Checkbox("God rays", &godRays))
    {
        m_editor->mutate([godRays](Settings& s) { s.accessibility.postProcess.godRaysEnabled = godRays; });
    }
    ImGui::TextDisabled("    (light shafts at Low and Medium; at High and Ultra, untick Volumetric fog)");

    // Dynamic GI (Slice R4). A shipping effect — toggling it has an immediate
    // visible result (unlike the DoF/motion-blur scaffolding above). Active only
    // in TAA/SMAA modes. Reduce-motion freezes its froxel cache.
    bool gi = p.accessibility.postProcess.dynamicGiEnabled;
    if (ImGui::Checkbox("Dynamic global illumination", &gi))
    {
        m_editor->mutate([gi](Settings& s) { s.accessibility.postProcess.dynamicGiEnabled = gi; });
    }
    if (gi)
    {
        bool rmGi = p.accessibility.postProcess.reduceMotionGi;
        if (ImGui::Checkbox("    Freeze GI cache (reduced motion)", &rmGi))
        {
            m_editor->mutate([rmGi](Settings& s) { s.accessibility.postProcess.reduceMotionGi = rmGi; });
        }
    }

    ImGui::Spacing();
    ImGui::TextDisabled("Photosensitive safety");
    ImGui::Separator();

    bool pe = p.accessibility.photosensitiveSafety.enabled;
    if (ImGui::Checkbox("Enable photosensitive safe mode", &pe))
    {
        m_editor->mutate([pe](Settings& s) { s.accessibility.photosensitiveSafety.enabled = pe; });
    }
    if (pe)
    {
        // No effect reads these two caps yet (3D_E-S0645, 3D_E-S0651), so
        // the panel says so rather than offer a slider that does nothing.
        ImGui::TextDisabled("Flash and shake caps: no effect uses them yet.");
        float flash = p.accessibility.photosensitiveSafety.maxFlashAlpha;
        if (ImGui::SliderFloat("Max flash alpha", &flash, 0.0f, 1.0f, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp))
        {
            m_editor->mutate([flash](Settings& s) { s.accessibility.photosensitiveSafety.maxFlashAlpha = flash; });
        }
        float shake = p.accessibility.photosensitiveSafety.shakeAmplitudeScale;
        if (ImGui::SliderFloat("Shake amplitude scale", &shake, 0.0f, 1.0f, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp))
        {
            m_editor->mutate([shake](Settings& s) { s.accessibility.photosensitiveSafety.shakeAmplitudeScale = shake; });
        }
        float strobe = p.accessibility.photosensitiveSafety.maxStrobeHz;
        if (ImGui::SliderFloat("Max strobe Hz", &strobe, 0.0f,
                               SAFE_MODE_STROBE_HZ_SLIDER_MAX, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp))
        {
            m_editor->mutate([strobe](Settings& s) { s.accessibility.photosensitiveSafety.maxStrobeHz = strobe; });
        }
    }

    ImGui::Spacing();
    if (ImGui::Button("Apply safe visual preset"))
    {
        m_editor->applySafeVisualPreset();
    }
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("No depth of field or motion blur, half fog with frozen drift,\n"
                          "no volumetric fog or god rays, frozen lighting updates.");
    }
    ImGui::SameLine();
    if (ImGui::Button("Restore accessibility defaults"))
    {
        m_editor->restoreAccessibilityDefaults();
    }
}

void SettingsEditorPanel::drawLocalizationTab()
{
    const Settings& p = m_editor->pending();
    ImGui::TextDisabled("Language");
    ImGui::Separator();

    // The bundled languages (assets/localization/<code>.json), from the one
    // list in supported_languages.h (3D_E-0024), labelled with their English
    // name + native name.
    std::vector<std::string> labelText;
    std::vector<const char*> labels;
    for (const SupportedLanguage& lang : kSupportedLanguages)
    {
        const std::string english = lang.englishName;
        const std::string native  = lang.nativeName;
        labelText.push_back(english == native ? english : english + "  " + native);
    }
    for (const std::string& t : labelText)
    {
        labels.push_back(t.c_str());
    }
    const int kNumLangs = static_cast<int>(kSupportedLanguages.size());

    int idx = 0;
    for (int i = 0; i < kNumLangs; ++i)
    {
        if (p.localization.language == kSupportedLanguages[static_cast<std::size_t>(i)].code)
        {
            idx = i;
            break;
        }
    }
    if (ImGui::Combo("UI language", &idx, labels.data(), kNumLangs))
    {
        const std::string chosen = kSupportedLanguages[static_cast<std::size_t>(idx)].code;
        m_editor->mutate([chosen](Settings& s)
        {
            s.localization.language = chosen;
        });
    }

    ImGui::TextDisabled(
        "Switches the runtime UI language immediately. Untranslated "
        "strings fall back to English.");

    ImGui::Spacing();
    if (ImGui::Button("Restore language default"))
    {
        m_editor->restoreLocalizationDefaults();
    }
}

void SettingsEditorPanel::drawUpdatesTab()
{
    // 3D_E-0729. Ticking stores "on", unticking "off" (including from the
    // never-answered "ask"); the Apply button persists it like any setting.
    const Settings& p = m_editor->pending();
    ImGui::TextDisabled("Updates");
    ImGui::Separator();
    bool automatic = p.updates.mode == UpdateCheckMode::On;
    if (ImGui::Checkbox("Check for updates on startup", &automatic))
    {
        m_editor->mutate([automatic](Settings& s)
        {
            s.updates.mode = automatic ? UpdateCheckMode::On : UpdateCheckMode::Off;
        });
    }
    ImGui::TextDisabled(
        "Contacts GitHub once per editor start. Help > Check for Updates "
        "works either way.");
    if (!p.updates.skippedVersion.empty())
    {
        ImGui::Spacing();
        ImGui::Text("Skipped version: %s", p.updates.skippedVersion.c_str());
        ImGui::SameLine();
        if (ImGui::Button("Offer it again"))
        {
            m_editor->mutate([](Settings& s) { s.updates.skippedVersion.clear(); });
        }
    }
}

void SettingsEditorPanel::persistBindings()
{
    // 3D_E-0628(c). Extract the whole map rather than patching the one
    // changed action: the wire list is the persisted projection of the
    // map, and rebuilding it wholesale keeps the two from drifting if a
    // future path mutates the map by some other route.
    std::vector<ActionBindingWire> wires = extractInputBindings(*m_inputMap);
    m_editor->mutate([&wires](Settings& s) { s.controls.bindings = wires; });
}

void SettingsEditorPanel::setSlotBinding(const std::string& id, SlotIndex slot,
                                         const InputBinding& binding)
{
    switch (slot)
    {
        case SlotIndex::Primary:
            m_inputMap->setPrimary(id, binding);   break;
        case SlotIndex::Secondary:
            m_inputMap->setSecondary(id, binding); break;
        case SlotIndex::Gamepad:
            m_inputMap->setGamepad(id, binding);   break;
    }
}

void SettingsEditorPanel::drawRebindModal()
{
    if (!ImGui::BeginPopupModal(REBIND_POPUP, nullptr,
                                 ImGuiWindowFlags_AlwaysAutoResize |
                                 ImGuiWindowFlags_NoTitleBar))
    {
        return;
    }

    ImGui::Text("Rebinding: %s", m_captureActionId.c_str());
    const char* slotName =
        (m_captureSlot == SlotIndex::Primary)   ? "Primary"
      : (m_captureSlot == SlotIndex::Secondary) ? "Secondary"
                                                : "Gamepad";
    ImGui::Text("Slot: %s", slotName);
    ImGui::Separator();
    ImGui::TextWrapped("%s",
        m_captureSlot == SlotIndex::Gamepad
            ? "Press a gamepad button, or push a stick or trigger, to bind. Esc to cancel. "
              "Delete to clear the slot."
            : "Press any key or mouse button to bind. Esc to cancel. "
              "Delete to clear the slot.");

    bool finished = false;

    // Esc → cancel (leave binding unchanged).
    if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    {
        finished = true;
    }
    // Delete → explicit unbind.
    else if (ImGui::IsKeyPressed(ImGuiKey_Delete, false))
    {
        if (m_editor && m_inputMap)
        {
            setSlotBinding(m_captureActionId, m_captureSlot, InputBinding::none());
            // 3D_E-0628(c): persist AFTER the map edit, never before —
            // the wire list is extracted from the map, so extracting
            // first would capture the pre-unbind state.
            persistBindings();
        }
        finished = true;
    }
    else
    {
        InputBinding captured = InputBinding::none();
        if (m_captureSlot == SlotIndex::Gamepad)
        {
            // Gamepad slot: a gamepad button pressed, or a stick or trigger
            // pushed, after the modal opened. The first frame only records
            // what is held.
            const GamepadButtons now = pollGamepadButtons();
            const GamepadAxes axesNow = pollGamepadAxes();
            if (m_gamepadSeen)
            {
                const int button = firstNewlyPressedGamepadButton(
                    m_gamepadButtonsBefore, now);
                if (button >= 0)
                {
                    captured = InputBinding::gamepad(button);
                }
                else
                {
                    captured = firstNewlyPushedGamepadAxis(m_gamepadAxesBefore, axesNow);
                }
            }
            m_gamepadButtonsBefore = now;
            m_gamepadAxesBefore = axesNow;
            m_gamepadSeen = true;
        }
        else
        {
            // Keys down on the opening frame (the Space or Enter that opened
            // this dialog by keyboard navigation) are not a binding.
            const bool firstFrame = isFirstCaptureFrame(m_keyboardSeen);

            // Mouse capture — left / right / middle.
            if (!firstFrame)
            {
                if      (ImGui::IsMouseClicked(0)) captured = InputBinding::mouse(GLFW_MOUSE_BUTTON_LEFT);
                else if (ImGui::IsMouseClicked(1)) captured = InputBinding::mouse(GLFW_MOUSE_BUTTON_RIGHT);
                else if (ImGui::IsMouseClicked(2)) captured = InputBinding::mouse(GLFW_MOUSE_BUTTON_MIDDLE);
            }

            if (!firstFrame && !captured.isBound())
            {
                // Keyboard capture — first supported key just pressed.
                // I1: convert the ImGui-derived keycode to a platform scancode
                // so the saved binding is layout-independent. If GLFW has no
                // scancode for this keycode (rare; e.g. device-disconnected
                // edge case), drop the capture rather than persisting an
                // unbound entry.
                const ImGuiKey k = firstJustPressedKey();
                if (k != ImGuiKey_None)
                {
                    const int glfwCode = imguiKeyToGlfwKey(k);
                    if (glfwCode >= 0)
                    {
                        const int sc = glfwGetKeyScancode(glfwCode);
                        if (sc >= 0)
                        {
                            captured = InputBinding::scancode(sc);
                        }
                    }
                }
            }
        }

        if (captured.isBound() && m_editor && m_inputMap)
        {
            const std::string id   = m_captureActionId;
            const SlotIndex   slot = m_captureSlot;
            // Conflict display — show names of actions already using
            // this binding. We don't block assignment; the user can
            // intentionally double-bind a control (rare but valid).
            // The modal closes this frame, so the note is kept and drawn
            // under the bindings table (3D_E-0867).
            const auto conflicts = m_inputMap->findConflicts(captured, id);
            if (!conflicts.empty())
            {
                std::string others;
                for (const std::string& other : conflicts)
                {
                    others += (others.empty() ? "" : ", ") + other;
                }
                m_rebindNote = "Note: " + id + " now shares this binding with "
                             + others + ".";
            }
            setSlotBinding(id, slot, captured);
            persistBindings();
            finished = true;
        }
    }

    if (finished)
    {
        m_captureActionId.clear();
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

namespace
{
struct FooterButton
{
    const char* label;
    float minWidth;
    float width() const { return fittedButtonWidth(label, minWidth); }
};
constexpr FooterButton RESTORE_BUTTON = {"Restore All Defaults", 150.0f};
constexpr FooterButton REVERT_BUTTON = {"Revert", 90.0f};
constexpr FooterButton APPLY_BUTTON = {"Apply", 90.0f};
}

float SettingsEditorPanel::footerHeight() const
{
    const float room = ImGui::GetContentRegionAvail().x;
    const ImVec2 gap = ImGui::GetStyle().ItemSpacing;

    // The rows the buttons take, as sameLineIfFits() breaks them.
    float rows = 1.0f;
    float used = RESTORE_BUTTON.width();
    for (const FooterButton& button : {REVERT_BUTTON, APPLY_BUTTON})
    {
        used += gap.x + button.width();
        if (used > room)
        {
            rows += 1.0f;
            used = button.width();
        }
    }

    float height = gap.y * 2.0f + 1.0f                       // the separator
        + ImGui::GetTextLineHeight() + gap.y                 // the status line
        + rows * ImGui::GetFrameHeightWithSpacing();
    if (!m_saveError.empty())
    {
        height += ImGui::CalcTextSize(m_saveError.c_str(), nullptr, false, room).y + gap.y;
    }
    return height;
}

void SettingsEditorPanel::drawFooter()
{
    ImGui::Separator();

    const bool dirty = m_editor->isDirty();
    if (dirty)
    {
        ImGui::TextColored(ImVec4(1.0f, 0.8f, 0.2f, 1.0f),
                           "Unsaved changes.");
    }
    else
    {
        ImGui::TextDisabled("All changes saved.");
    }

    if (!m_saveError.empty())
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.35f, 0.35f, 1.0f));
        ImGui::TextWrapped("%s", m_saveError.c_str());
        ImGui::PopStyleColor();
    }

    // A row of their own, against the right edge while there is room.
    const float rowWidth = RESTORE_BUTTON.width() + REVERT_BUTTON.width() + APPLY_BUTTON.width()
        + ImGui::GetStyle().ItemSpacing.x * 2.0f;
    ImGui::SetCursorPosX(ImGui::GetCursorPosX()
                         + std::max(0.0f, ImGui::GetContentRegionAvail().x - rowWidth));
    if (fittedButton(RESTORE_BUTTON.label, RESTORE_BUTTON.minWidth))
    {
        m_editor->restoreAllDefaults();
    }
    sameLineIfFits(REVERT_BUTTON.width());
    ImGui::BeginDisabled(!dirty);
    if (fittedButton(REVERT_BUTTON.label, REVERT_BUTTON.minWidth))
    {
        m_saveError.clear();
        m_editor->revert();
    }
    sameLineIfFits(APPLY_BUTTON.width());
    if (fittedButton(APPLY_BUTTON.label, APPLY_BUTTON.minWidth))
    {
        const SaveStatus s = m_editor->apply(m_settingsPath);
        m_saveError = saveStatusMessage(s);
        if (s != SaveStatus::Ok)
        {
            Logger::error(std::string("SettingsEditorPanel: Apply failed to save: ") + m_saveError);
        }
    }
    ImGui::EndDisabled();
}

bool isFirstCaptureFrame(bool& seen)
{
    const bool first = !seen;
    seen = true;
    return first;
}

const char* saveStatusMessage(SaveStatus status)
{
    switch (status)
    {
        case SaveStatus::Ok:
            return "";
        case SaveStatus::SerializationError:
            return "Save failed: the settings could not be converted to JSON. Nothing was written.";
        case SaveStatus::WriteError:
            return "Save failed: the settings file could not be written. The old file is unchanged.";
    }
    return "Save failed.";
}

std::vector<const char*> qualityPresetComboLabels()
{
    // QualityPreset runs Low..Custom with no gaps; Custom is the last value.
    std::vector<const char*> labels;
    for (int i = 0; i <= static_cast<int>(QualityPreset::Custom); ++i)
    {
        labels.push_back(qualityPresetLabel(static_cast<QualityPreset>(i)));
    }
    return labels;
}

int firstNewlyPressedGamepadButton(const GamepadButtons& before,
                                   const GamepadButtons& now)
{
    for (std::size_t b = 0; b < kGamepadButtonCount; ++b)
    {
        if (now[b] && !before[b])
        {
            return static_cast<int>(b);
        }
    }
    return -1;
}

InputBinding firstNewlyPushedGamepadAxis(const GamepadAxes& before, const GamepadAxes& now)
{
    InputBinding pushed = InputBinding::none();
    float furthest = 0.0f;
    for (std::size_t a = 0; a < now.size(); ++a)
    {
        const float distance = std::abs(now[a]);
        if (distance >= AXIS_DIGITAL_THRESHOLD && std::abs(before[a]) < AXIS_DIGITAL_THRESHOLD
            && distance > furthest)
        {
            pushed = InputBinding::gamepadAxis(static_cast<int>(a), now[a] < 0.0f ? -1 : 1);
            furthest = distance;
        }
    }
    return pushed;
}

} // namespace Vestige
