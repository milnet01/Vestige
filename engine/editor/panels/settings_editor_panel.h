// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file settings_editor_panel.h
/// @brief Phase 10 slice 13.5b — ImGui editor panel wrapping
///        `SettingsEditor`.
///
/// Seven category tabs (Display / Audio / Controls / Gameplay /
/// Accessibility / Language / Updates) + a footer with per-category restore
/// buttons, Restore All, Revert, Apply, and a dirty indicator.
///
/// Live-apply: every widget mutation goes through
/// `SettingsEditor::mutate()` so subsystems update immediately.
/// Apply persists to disk. Revert rolls back the live preview.
///
/// Keybinding rebind capture is live: each slot's button in the Controls
/// tab opens a modal that takes the next key, mouse button or gamepad
/// button as the new binding (Esc cancels, Delete clears).
#pragma once

#include "accessibility/photosensitive_safety.h"
#include "core/settings.h"

#include <array>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace Vestige
{

class SettingsEditor;
class InputActionMap;
struct InputBinding;

/// Buttons GLFW reports per gamepad (GLFW_GAMEPAD_BUTTON_LAST + 1).
constexpr std::size_t kGamepadButtonCount = 15;
using GamepadButtons = std::array<unsigned char, kGamepadButtonCount>;

/// @brief The lowest-numbered gamepad button down in @a now that was up
///        in @a before, or -1. A button already held when capture began
///        is never taken (3D_E-0867).
int firstNewlyPressedGamepadButton(const GamepadButtons& before,
                                   const GamepadButtons& now);

/// @brief True on the first frame of a rebind capture, then false. Input seen
///        on that frame (the Space or Enter that opened the dialog through
///        keyboard navigation) belongs to the dialog's opener, never to the
///        new binding.
/// @param seen Per-capture flag; reset it to false when capture starts.
bool isFirstCaptureFrame(bool& seen);

/// @brief Footer text for a failed Apply, or "" for SaveStatus::Ok.
const char* saveStatusMessage(SaveStatus status);

/// @brief Labels of the quality-preset combo, one per QualityPreset in enum
///        order, so a new preset appears without a second list to edit.
std::vector<const char*> qualityPresetComboLabels();

/// @brief An integer field whose typed value applies when the field is left
///        (Enter, Tab or a click elsewhere), not per keystroke: typing 1920
///        would otherwise set the window to 1, 19 and 192 first (3D_E-1111).
///        The step buttons apply at once.
/// @param current The saved value, shown while nothing is being typed.
/// @param typed   Holds the value being typed between frames.
/// @return The value to apply this frame, if any.
std::optional<int> deferredInputInt(const char* label, int current,
                                    std::optional<int>& typed, int step, int stepFast);

class SettingsEditorPanel
{
public:
    /// @brief Upper bound (Hz) of the "Max strobe Hz" slider rendered on
    ///        the Accessibility tab while `photosensitiveSafety.enabled`
    ///        is true.
    ///
    /// The slider is only drawn inside the safe-mode branch, where
    /// `PhotosensitiveSafety::clampStrobeHz()` runtime-caps effective
    /// output at `min(limits.maxStrobeHz, WCAG_MAX_STROBE_HZ)`. Any
    /// slider value above `WCAG_MAX_STROBE_HZ` is therefore written to
    /// the settings file but silently discarded at use time — a
    /// WCAG 2.2 SC 2.3.1 ("Three Flashes or Below Threshold") lie the
    /// user has no way to detect.
    ///
    /// F11 pins this slider bound to the WCAG ceiling so the UI cannot
    /// promise values the runtime does not honour. If you widen this
    /// later, widen the clamp too (or drop the slider in favour of a
    /// numeric input with an explicit "capped at X Hz in safe mode"
    /// label) — do not let them drift.
    static constexpr float SAFE_MODE_STROBE_HZ_SLIDER_MAX = WCAG_MAX_STROBE_HZ;

    /// @brief Attach to a live `SettingsEditor`. Caller keeps
    ///        ownership. Optional `inputMap` enables the Controls
    ///        tab's rebind table; if null, Controls renders a
    ///        one-line "no input map attached" notice.
    void initialize(SettingsEditor* editor,
                     InputActionMap* inputMap,
                     std::filesystem::path settingsPath);

    /// @brief Opens the panel. Invoked by the Help menu entry.
    void open() { m_open = true; }

    /// @brief Renders the panel. Call each editor frame.
    void draw();

    bool isOpen() const { return m_open; }

private:
    void drawDisplayTab();
    void drawAudioTab();
    void drawControlsTab();
    void drawGameplayTab();
    void drawAccessibilityTab();
    void drawLocalizationTab();
    void drawUpdatesTab();
    void drawFooter();
    /// @brief The height drawFooter() takes, kept free below the content.
    float footerHeight() const;

    /// @brief Capture-mode rebind modal (Phase 10 slice 13.5c).
    ///
    /// When the user clicks a Rebind button in the Controls tab,
    /// the panel enters capture mode: `m_captureActionId` + the
    /// three-way slot index are set, and the next frame renders
    /// a modal that polls ImGui key-down state for the first
    /// pressed key or mouse button, maps it to the equivalent
    /// GLFW code, and writes the new binding via the editor.
    void drawRebindModal();

    /// @brief Writes the live `InputActionMap` back into the pending
    ///        `Settings::controls.bindings` (3D_E-0628c).
    ///
    /// A rebind lands in the live map, but the map is not what
    /// survives a restart — `Settings::controls.bindings` is, and
    /// `Engine::initialize` replays it over the map at every boot.
    /// The old code called `mutate` with an empty mutator, which
    /// left `m_pending == m_applied`: `isDirty()` stayed false so
    /// Apply was greyed out, and the stale wire list then overwrote
    /// the new binding on the next settings change. Extracting the
    /// whole map fixes both — the pending Settings differ, and what
    /// they carry is current.
    ///
    /// Call AFTER mutating the map; the wire list is read from it.
    /// Requires `m_editor` and `m_inputMap` to be non-null.
    void persistBindings();

    enum class SlotIndex : int
    {
        Primary   = 0,
        Secondary = 1,
        Gamepad   = 2,
    };

    /// @brief Writes @a binding into one slot of action @a id on the live map.
    ///        The one place that maps a slot to its setter.
    void setSlotBinding(const std::string& id, SlotIndex slot, const InputBinding& binding);

    SettingsEditor*         m_editor       = nullptr;
    InputActionMap*         m_inputMap     = nullptr;
    std::filesystem::path   m_settingsPath;
    bool                    m_open         = false;
    int                     m_activeTab    = 0;

    // Rebind capture state — empty id = not capturing.
    std::string             m_captureActionId;
    SlotIndex               m_captureSlot  = SlotIndex::Primary;
    /// Gamepad buttons seen last frame while capturing a gamepad slot.
    GamepadButtons          m_gamepadButtonsBefore{};
    std::optional<int>      m_typedWidth;   ///< Width being typed (3D_E-1111).
    std::optional<int>      m_typedHeight;
    bool                    m_gamepadSeen  = false;  ///< first frame not yet polled
    bool                    m_keyboardSeen = false;  ///< first capture frame not yet passed
    /// Why the last Apply failed to save; empty when it did not fail.
    std::string             m_saveError;
    /// Conflict note from the last rebind, shown under the bindings table
    /// until the next capture starts (3D_E-0867).
    std::string             m_rebindNote;
};

} // namespace Vestige
