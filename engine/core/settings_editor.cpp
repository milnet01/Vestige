// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file settings_editor.cpp
/// @brief Phase 10 slice 13.5 — Settings editor orchestrator.
#include "core/settings_editor.h"

#include "input/input_bindings.h"

namespace Vestige
{

SettingsEditor::SettingsEditor(Settings initial, const ApplyTargets& targets)
    : m_applied(initial)
    , m_pending(std::move(initial))
    , m_targets(targets)
{
    if (m_targets.inputMap)
    {
        m_appliedMapBindings = extractInputBindings(*m_targets.inputMap);
    }
}

void SettingsEditor::mutate(const std::function<void(Settings&)>& mutator)
{
    mutator(m_pending);
    // Run the same clamp / validation chain as Settings::fromJson
    // so live slider input can't drive subsystems past the policy
    // thresholds (bus gains > 1.0 would clip the mixer, renderScale
    // > 2.0 would blow the GPU budget, strobe Hz > 30 would dodge
    // the persistence cap). Phase 10.9 Slice 1 F8.
    validate(m_pending);
    pushPendingToSinks();
}

SaveStatus SettingsEditor::apply(const std::filesystem::path& settingsPath)
{
    SaveStatus status = m_pending.saveAtomic(settingsPath);
    if (status == SaveStatus::Ok)
    {
        // Advance the applied snapshot only after disk write succeeds.
        // A failed save leaves the subsystems still reflecting pending
        // (from the live-apply invariant) but isDirty() stays true so
        // the caller knows persistence didn't happen.
        m_applied = m_pending;
        ++m_commitCount;
        if (m_targets.inputMap)
        {
            m_appliedMapBindings = extractInputBindings(*m_targets.inputMap);
        }
    }
    return status;
}

SaveStatus SettingsEditor::commitUpdatePreferences(const UpdateSettings& updates,
                                                   const std::filesystem::path& settingsPath)
{
    Settings next = m_applied;
    next.updates = updates;
    const SaveStatus status = next.saveAtomic(settingsPath);
    if (status == SaveStatus::Ok)
    {
        m_applied.updates = updates;
    }
    // The pending copy follows either way, so the Settings window shows the
    // choice and a later Apply does not undo it.
    m_pending.updates = updates;
    return status;
}

SaveStatus SettingsEditor::commitOnboarding(const OnboardingSettings& onboarding,
                                            const std::filesystem::path& settingsPath)
{
    Settings next = m_applied;
    next.onboarding = onboarding;
    const SaveStatus status = next.saveAtomic(settingsPath);
    if (status == SaveStatus::Ok)
    {
        m_applied.onboarding = onboarding;
    }
    m_pending.onboarding = onboarding;
    return status;
}

void SettingsEditor::revert()
{
    m_pending = m_applied;
    ++m_commitCount;
    // Rebinds are reverted too: put the map back as it was committed,
    // then the push below lays the committed wire list on top.
    if (m_targets.inputMap)
    {
        applyInputBindings(m_appliedMapBindings, *m_targets.inputMap);
    }
    pushPendingToSinks();
}

SettingsEditor::PendingSnapshot SettingsEditor::snapshotPending() const
{
    PendingSnapshot now;
    now.pending     = m_pending;
    now.commitCount = m_commitCount;
    if (m_targets.inputMap)
    {
        now.mapBindings = extractInputBindings(*m_targets.inputMap);
    }
    return now;
}

void SettingsEditor::restorePending(const PendingSnapshot& earlier)
{
    Settings next = (earlier.commitCount == m_commitCount) ? earlier.pending : m_applied;
    next.updates    = m_pending.updates;
    next.onboarding = m_pending.onboarding;
    m_pending = std::move(next);
    // As in revert(): the wire list may not name a rebound action, so the map
    // goes back first and the push lays the list on top.
    if (m_targets.inputMap)
    {
        applyInputBindings(earlier.commitCount == m_commitCount ? earlier.mapBindings
                                                                : m_appliedMapBindings,
                           *m_targets.inputMap);
    }
    pushPendingToSinks();
}

void SettingsEditor::restoreDisplayDefaults()
{
    m_pending.display = DisplaySettings{};
    pushPendingToSinks();
}

void SettingsEditor::restoreGraphicsDefaults()
{
    const DisplaySettings defaults{};
    DisplaySettings& d = m_pending.display;
    d.qualityPreset = defaults.qualityPreset;
    d.renderScale   = defaults.renderScale;
    d.graphics      = defaults.graphics;
    d.vsync         = defaults.vsync;
    d.fullscreen    = defaults.fullscreen;
    pushPendingToSinks();
}

void SettingsEditor::restoreAudioDefaults()
{
    m_pending.audio = AudioSettings{};
    pushPendingToSinks();
}

void SettingsEditor::restoreControlsDefaults()
{
    m_pending.controls = ControlsSettings{};
    // If the caller wired an InputActionMap, also reset its stored
    // bindings to the action-registered defaults so the live state
    // matches the struct default (which has no bindings — an empty
    // wire vector means "whatever was registered on the map").
    if (m_targets.inputMap)
    {
        m_targets.inputMap->resetToDefaults();
    }
    pushPendingToSinks();
}

void SettingsEditor::restoreGameplayDefaults()
{
    m_pending.gameplay = GameplaySettings{};
    pushPendingToSinks();
}

void SettingsEditor::applySafeVisualPreset()
{
    const PostProcessAccessibilitySettings safe = safeDefaults();
    mutate([&safe](Settings& s)
    {
        PostProcessAccessibilityWire& w = s.accessibility.postProcess;
        w.depthOfFieldEnabled  = safe.depthOfFieldEnabled;
        w.motionBlurEnabled    = safe.motionBlurEnabled;
        w.fogEnabled           = safe.fogEnabled;
        w.fogIntensityScale    = safe.fogIntensityScale;
        w.reduceMotionFog      = safe.reduceMotionFog;
        w.volumetricFogEnabled = safe.volumetricFogEnabled;
        w.godRaysEnabled       = safe.godRaysEnabled;
        w.dynamicGiEnabled     = safe.dynamicGiEnabled;
        w.reduceMotionGi       = safe.reduceMotionGi;
    });
}

void SettingsEditor::restoreAccessibilityDefaults()
{
    m_pending.accessibility = AccessibilitySettings{};
    pushPendingToSinks();
}

void SettingsEditor::restoreLocalizationDefaults()
{
    m_pending.localization = LocalizationSettings{};
    pushPendingToSinks();
}

void SettingsEditor::restoreAllDefaults()
{
    // Restore All spares:
    //  - accessibility (design decision 5): no one-click reset of a setting
    //    a user may need to use the menus at all; its tab has its own button;
    //  - updates: resetting must not ask "check for updates?" again or forget
    //    a skipped version;
    //  - onboarding: the first-run wizard must not re-open;
    //  - schemaVersion: the next load's migration reads it.
    const AccessibilitySettings savedAccessibility = m_pending.accessibility;
    const UpdateSettings        savedUpdates       = m_pending.updates;
    const OnboardingSettings    savedOnboarding    = m_pending.onboarding;
    const int                   savedSchema        = m_pending.schemaVersion;

    m_pending = Settings{};
    m_pending.accessibility = savedAccessibility;
    m_pending.updates       = savedUpdates;
    m_pending.onboarding    = savedOnboarding;
    m_pending.schemaVersion = savedSchema;
    if (m_targets.inputMap)
    {
        m_targets.inputMap->resetToDefaults();
    }
    pushPendingToSinks();
}

void SettingsEditor::forceLiveApply()
{
    m_lastVideoMode.reset();  // send the display settings even if unchanged
    pushPendingToSinks();
}

void SettingsEditor::pushDisplay(DisplayApplySink& sink)
{
    const DisplaySettings& d = m_pending.display;
    const VideoMode mode{d.windowWidth, d.windowHeight, d.fullscreen, d.vsync};
    const std::optional<VideoMode> last = m_lastVideoMode;
    m_lastVideoMode = mode;

    // The user may have dragged the window to another size since the settings
    // were written, so a size is sent only when the settings change it.
    const bool keepsSize = last ? last->width == mode.width && last->height == mode.height
                                : sink.isKeepingSavedSize(mode.width, mode.height);
    const bool wasFullscreen = last && last->fullscreen;
    if (!keepsSize || (mode.fullscreen && !wasFullscreen))
    {
        applyDisplay(d, sink);
        // Fullscreen covers the window: a size chosen now shows when it ends.
        if (mode.fullscreen && !keepsSize)
        {
            sink.setWindowedSize(mode.width, mode.height);
        }
        return;
    }
    if (wasFullscreen && !mode.fullscreen)
    {
        sink.leaveFullscreen();
    }
    if (!last || last->vsync != mode.vsync)
    {
        sink.setVsync(mode.vsync);
    }
}

glm::ivec2 SettingsEditor::shownWindowSize() const
{
    const DisplaySettings& d = m_pending.display;
    if (d.fullscreen || !m_targets.display)
    {
        return {d.windowWidth, d.windowHeight};
    }
    return m_targets.display->windowSize();
}

void SettingsEditor::setWindowSize(int width, int height)
{
    // What was last sent is no longer the window's size once the user has
    // dragged it, and an equal size would not be sent.
    if (m_lastVideoMode)
    {
        const glm::ivec2 shown = shownWindowSize();
        m_lastVideoMode->width = shown.x;
        m_lastVideoMode->height = shown.y;
    }
    mutate([width, height](Settings& s)
    {
        s.display.windowWidth = width;
        s.display.windowHeight = height;
    });
}

void SettingsEditor::pushPendingToSinks()
{
    if (m_targets.display)
    {
        pushDisplay(*m_targets.display);
    }
    if (m_targets.audio)
    {
        applyAudio(m_pending.audio, *m_targets.audio);
    }
    if (m_targets.audioHrtf)
    {
        applyAudioHrtf(m_pending.audio, *m_targets.audioHrtf);
    }
    if (m_targets.audioOutput)
    {
        applyAudioOutput(m_pending.audio, *m_targets.audioOutput);
    }
    if (m_targets.audioAirAbsorb)
    {
        applyAudioAirAbsorption(m_pending.audio, *m_targets.audioAirAbsorb);
    }
    if (m_targets.audioLod)
    {
        applyAudioLod(m_pending.audio, *m_targets.audioLod);
    }
    if (m_targets.audioDeviceHotSwap)
    {
        applyAudioDeviceHotSwap(m_pending.audio, *m_targets.audioDeviceHotSwap);
    }
    if (m_targets.audioLoudness)
    {
        applyAudioLoudness(m_pending.audio, *m_targets.audioLoudness);
    }
    if (m_targets.audioOcclusion)
    {
        applyAudioOcclusion(m_pending.audio, *m_targets.audioOcclusion);
    }
    if (m_targets.audioReverb)
    {
        applyAudioReverb(m_pending.audio, *m_targets.audioReverb);
    }
    if (m_targets.proceduralAudio)
    {
        applyProceduralAudio(m_pending.audio, *m_targets.proceduralAudio);
    }
    if (m_targets.uiAccessibility)
    {
        applyUIAccessibility(m_pending.accessibility,
                             *m_targets.uiAccessibility);
    }
    if (m_targets.rendererAccess)
    {
        applyRendererAccessibility(m_pending.accessibility,
                                   *m_targets.rendererAccess);
    }
    if (m_targets.rendererQuality)
    {
        // 3D_E-0035: pushes the saved options and never writes m_pending,
        // so loading leaves the editor clean. The engine reads
        // pending().display.renderScale per frame.
        applyGraphics(m_pending.display, *m_targets.rendererQuality);
    }
    if (m_targets.subtitle)
    {
        applySubtitleSettings(m_pending.accessibility,
                              *m_targets.subtitle);
    }
    if (m_targets.photosensitive)
    {
        applyPhotosensitiveSafety(m_pending.accessibility,
                                  *m_targets.photosensitive);
    }
    if (m_targets.inputMap)
    {
        applyInputBindings(m_pending.controls.bindings,
                           *m_targets.inputMap);
    }
    if (m_targets.controls)
    {
        applyControls(m_pending.controls, *m_targets.controls);
    }
    if (m_targets.localization)
    {
        applyLocalization(m_pending.localization, *m_targets.localization);
    }
}

} // namespace Vestige
