// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file settings_editor.h
/// @brief Phase 10 slice 13.5 — Settings editor orchestrator.
///
/// `SettingsEditor` is the pure-C++ state machine behind the
/// Settings UI. It owns two copies of the `Settings` struct:
///
///   - `m_applied` — the last-committed state. Matches what is
///     persisted to disk and what subsystems believe they have.
///   - `m_pending` — the user's in-progress edits. Diverges from
///     `m_applied` as soon as the user adjusts any control, and
///     re-converges on Apply (commit) or Revert (discard).
///
/// **Live-apply semantics:** every mutation of `m_pending` pushes
/// the changed values through the configured `ApplyTargets` so the
/// user sees / hears the effect immediately. The Apply button only
/// performs the *persistence* step (save to disk + move `m_applied`
/// forward). This gives the UX of "I can see my changes as I drag
/// the slider" while still keeping a clear Apply / Revert contract
/// for discarding unwanted changes (Revert re-applies `m_applied`
/// to the sinks, rolling back the live preview).
///
/// **Per-category restore:** five dedicated reset methods
/// (`restoreDisplayDefaults`, `restoreAudioDefaults`, etc.) plus
/// `restoreAllDefaults`. Granular so a user's 2.0× scale +
/// high-contrast doesn't disappear when they hit a single category
/// reset. Restore operations are live-applied in the same way as
/// regular mutations.
#pragma once

#include "core/settings.h"
#include "core/settings_apply.h"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <vector>

namespace Vestige
{

class InputActionMap;   // input/input_bindings.h

class SettingsEditor
{
public:
    /// @brief Subsystem sinks the editor pushes through on every
    ///        `m_pending` mutation (live-apply).
    ///
    /// Any target may be null — pass only the sinks for subsystems
    /// the caller actually wants driven by this editor. Tests
    /// typically leave most null and verify per-category behaviour.
    ///
    /// The editor does NOT take ownership of any of these pointers;
    /// they must outlive the editor.
    struct ApplyTargets
    {
        DisplayApplySink*               display         = nullptr;
        AudioApplySink*                 audio           = nullptr;
        AudioHrtfApplySink*             audioHrtf       = nullptr;
        AudioOutputApplySink*           audioOutput     = nullptr;
        AudioAirAbsorptionApplySink*    audioAirAbsorb  = nullptr;
        AudioLodApplySink*              audioLod        = nullptr;
        AudioDeviceHotSwapApplySink*    audioDeviceHotSwap = nullptr;  // AX11
        AudioLoudnessApplySink*         audioLoudness   = nullptr;     // AX9
        ProceduralAudioApplySink*       proceduralAudio = nullptr;     // AX4 S9
        AudioOcclusionApplySink*        audioOcclusion  = nullptr;     // AX1
        AudioReverbApplySink*           audioReverb     = nullptr;     // AX2 R4
        UIAccessibilityApplySink*       uiAccessibility = nullptr;
        RendererAccessibilityApplySink* rendererAccess  = nullptr;
        RendererQualitySink*            rendererQuality = nullptr;   // Tier-1 preset
        SubtitleApplySink*              subtitle        = nullptr;
        PhotosensitiveApplySink*        photosensitive  = nullptr;
        InputActionMap*                 inputMap        = nullptr;
        ControlsApplySink*              controls        = nullptr;     // 3D_E-0628a
        LocalizationApplySink*          localization    = nullptr;
    };

    /// @brief Constructs with a starting `Settings` value + apply
    ///        targets. The starting value populates both
    ///        `m_applied` and `m_pending` — so the editor opens
    ///        in a clean (not-dirty) state.
    ///
    /// The constructor does NOT push through sinks. Subsystems are
    /// assumed to already reflect `initial` (the engine loads
    /// Settings + applies them at bootstrap, then hands the same
    /// Settings to this editor). If the caller wants the sinks
    /// re-pushed on construction, call `forceLiveApply()` after.
    SettingsEditor(Settings initial, const ApplyTargets& targets);

    const Settings& pending() const { return m_pending; }
    const Settings& applied() const { return m_applied; }

    /// @brief True iff `m_pending` differs from `m_applied`.
    bool isDirty() const { return m_pending != m_applied; }

    /// @brief Apply a caller-supplied mutator to `m_pending`, then
    ///        push the modified state through the apply sinks.
    ///
    /// The mutator is free to change any field across any category.
    /// The editor makes no attempt to diff — it pushes every category
    /// on every mutation. This is intentional; sinks are cheap,
    /// mutations are user-rate (one per slider drag tick), and the
    /// simpler "push everything" policy means a slider that affects
    /// multiple subsystems (e.g. a future "brightness" that touches
    /// both renderer and UI) stays consistent.
    void mutate(const std::function<void(Settings&)>& mutator);

    /// @brief The size to show for the window: its real one, which the user may
    ///        have dragged, or in fullscreen the one the settings ask for.
    glm::ivec2 shownWindowSize() const;

    /// @brief Puts @a width by @a height in the settings and gives the window
    ///        that size, also when only the window had moved away from it.
    void setWindowSize(int width, int height);

    /// @brief Commit `m_pending` → `m_applied` and persist to disk.
    ///
    /// The live state in subsystems is already `m_pending` (due to
    /// the live-apply invariant), so this method doesn't need to
    /// re-push. It just advances `m_applied` and writes to disk.
    /// A failed save leaves `m_applied` unchanged — the user still
    /// sees the live preview, but `isDirty()` stays true so they
    /// know the change isn't persisted yet.
    SaveStatus apply(const std::filesystem::path& settingsPath);

    /// @brief Sets the self-update preferences in both the pending and the
    ///        applied state and saves the applied state — so an answer to the
    ///        update prompt persists without committing any other edit the
    ///        user has pending in the Settings window (3D_E-0729).
    SaveStatus commitUpdatePreferences(const UpdateSettings& updates,
                                       const std::filesystem::path& settingsPath);

    /// @brief Sets the first-run onboarding state in both the pending and the
    ///        applied copies and saves the applied state — so the welcome
    ///        wizard closing and the update answer share this one owner and
    ///        neither overwrites the other on disk (3D_E-1051).
    SaveStatus commitOnboarding(const OnboardingSettings& onboarding,
                                const std::filesystem::path& settingsPath);

    /// @brief Discard pending edits: `m_pending` ← `m_applied`, and
    ///        re-push `m_applied` through every sink so subsystems
    ///        roll back from whatever live-preview state they were
    ///        left in. The display sink is told only what differs
    ///        from the last video mode sent.
    void revert();

    /// @brief What `restorePending` goes back to; take one with
    ///        `snapshotPending()`.
    struct PendingSnapshot
    {
        Settings pending;
        std::vector<ActionBindingWire> mapBindings;  ///< The input map's; empty without a map.
        std::uint32_t commitCount = 0;               ///< Commits and reverts made before it.
    };

    /// @brief The pending edits and the input map's bindings as they are now.
    PendingSnapshot snapshotPending() const;

    /// @brief Drops the edits and rebinds made since @a earlier was taken and
    ///        re-pushes the sinks. It keeps the edits that were pending before,
    ///        where `revert()` would drop both. The player's Settings screen
    ///        uses it on close, because the in-editor settings panel shares
    ///        this editor.
    ///
    /// When `apply()` or `revert()` has run since, from any window, there is
    /// nothing older left to keep, so this does what `revert()` does.
    ///
    /// The update and onboarding fields stay as they are now. The update prompt
    /// and the first-run wizard have saved theirs already; a change on the
    /// editor panel's Updates tab is an ordinary unsaved edit, and stays
    /// pending there.
    void restorePending(const PendingSnapshot& earlier);

    /// @brief Reset one category of `m_pending` to struct defaults.
    ///        Live-applies the change through the affected sinks.
    void restoreDisplayDefaults();
    /// @brief Resets the player graphics page's fields — preset, render
    ///        scale, graphics options, vsync, window mode — and keeps the
    ///        window size, which that page does not show (3D_E-0035).
    void restoreGraphicsDefaults();
    void restoreAudioDefaults();
    void restoreControlsDefaults();
    void restoreGameplayDefaults();
    void restoreAccessibilityDefaults();

    /// @brief Sets the post-process accessibility flags to `safeDefaults()`:
    ///        no depth of field or motion blur, half fog with frozen drift, no
    ///        volumetric fog or god rays, frozen GI. One click for a
    ///        motion-sensitive player (3D_E-1060). Live-applies.
    void applySafeVisualPreset();
    void restoreLocalizationDefaults();

    /// @brief Reset every category to struct defaults except
    ///        accessibility, updates, onboarding and schemaVersion.
    void restoreAllDefaults();

    /// @brief Re-push `m_pending` through every sink, the video mode
    ///        included even when unchanged; only a window size the last run
    ///        saved stays (`DisplayApplySink::isKeepingSavedSize`). Useful after construction if
    ///        the caller wants the editor to drive subsystems from scratch
    ///        rather than assuming they already reflect the starting Settings.
    void forceLiveApply();

private:
    /// The four values `applyDisplay` sends to the display sink.
    struct VideoMode
    {
        int  width = 0;
        int  height = 0;
        bool fullscreen = false;
        bool vsync = false;
    };

    /// Push `m_pending` through every configured non-null sink.
    void pushPendingToSinks();

    /// Sends @a sink only what differs from the last video mode sent, since
    /// setting a mode can resize or flash the window (3D_E-0865).
    void pushDisplay(DisplayApplySink& sink);

    Settings      m_applied;
    Settings      m_pending;
    ApplyTargets  m_targets;
    std::optional<VideoMode> m_lastVideoMode;  ///< last mode sent; none yet

    /// The input map's bindings when the settings were last committed
    /// (construction or a successful apply). The committed wire list may
    /// name no action ("use the registered default"), so re-pushing it
    /// cannot undo a rebind; revert() restores this first (3D_E-0866).
    std::vector<ActionBindingWire> m_appliedMapBindings;

    /// How often `apply()` has saved or `revert()` has run. A snapshot taken
    /// at an older count holds edits that are already saved or dropped.
    std::uint32_t m_commitCount = 0;
};

} // namespace Vestige
