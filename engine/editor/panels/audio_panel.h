// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file audio_panel.h
/// @brief Editor panel for the Phase 10 audio pipeline — mixer
///        buses, reverb / ambient zone placement, source mute/solo,
///        and debug visualisations over the live AudioEngine state.
#pragma once

#include "audio/audio_ambient.h"
#include "audio/audio_hrtf.h"
#include "audio/audio_mixer.h"
#include "audio/audio_reverb.h"
#include "audio/audio_source_mute_solo.h"
#include "editor/panels/i_panel.h"

#include <glm/glm.hpp>

#include <any>
#include <cstdint>
#include <string>
#include <vector>

namespace Vestige
{

class AmbientSystem;
class AudioEngine;
class AudioSourceComponent;
class AudioSystem;
class CommandHistory;
class Entity;
class ReverbSystem;
class Scene;
class SettingsEditor;

/// @brief Editor panel for audio placement, mixing, and debugging.
///
/// Hosts four tabs:
///   - **Mixer**  — per-bus gains and the dialogue-duck trigger.
///   - **Sources** — active `AudioSourceComponent`s in the scene
///                   with per-entity mute / solo toggles.
///   - **Zones**   — reverb-zone placement (real scene
///                   `ReverbZoneComponent` entities, AX2 R4),
///                   acoustic-probe placement + "Bake Acoustics"
///                   (real `AcousticProbeComponent` entities, AX3 B5),
///                   and ambient-zone placement (real
///                   `AmbientZoneComponent` entities played by
///                   `AmbientSystem`, 3D_E-S0016) with the time-of-day clock.
///   - **Debug**   — voice-pool utilisation, HRTF status + dataset
///                   selector, distance-model picker, and an
///                   overlay toggle so the viewport can draw each
///                   zone's falloff sphere.
///
/// The ImGui draw path is intentionally straightforward. All
/// non-GL state (mixer, ducking, zone lists, selection, mute/solo
/// sets, overlay toggles) is exposed through getters so unit tests
/// can exercise the panel without an ImGui context — matching the
/// `NavigationPanel` pattern.
class AudioPanel : public IPanel
{
public:
    const char* displayName() const override { return "Audio"; }

    /// @brief Draws the panel inside its own ImGui window. `scene`
    ///        and `audioSystem` may be null — the panel disables
    ///        the matching tab when either is missing.
    void draw(AudioSystem* audioSystem, Scene* scene);

    // -- Open/close -------------------------------------------------

    bool isOpen() const override { return m_open; }
    void setOpen(bool open) override { m_open = open; }
    void toggleOpen() { m_open = !m_open; }

    /// @brief AX12 — true iff the Debug tab was actually drawn this frame. The
    ///        editor polls this after `draw()` and toggles the engine's mix
    ///        monitor accordingly, so deactivation fires on every draw() exit
    ///        path (window closed / collapsed / other tab selected).
    bool isDebugTabActive() const { return m_debugTabActive; }

    // -- Mixer + ducking -------------------------------------------

    /// @brief Wires the panel to the engine's authoritative mixer +
    ///        SettingsEditor (Phase 10.7 slice A3). Once wired, bus-
    ///        gain sliders route through `SettingsEditor::mutate` so
    ///        the panel no longer owns a parallel copy of the mixer
    ///        state — edits flow through the Settings persistence
    ///        layer and land in the engine mixer via the existing
    ///        `AudioMixerApplySink`. Per-source mute / solo and ducking
    ///        are wired separately (`wireSourceMuteSolo`,
    ///        `wireEngineDucking`): editor affordances, not user
    ///        preferences, so they bypass Settings.
    ///
    /// Passing nullptr for either argument keeps the panel on its
    /// local fallback mixer — used by tests and any standalone
    /// usage outside the engine.
    void wireEngineMixer(AudioMixer* engineMixer, SettingsEditor* editor)
    {
        m_engineMixer = engineMixer;
        m_settingsEditor = editor;
    }

    /// @brief Phase 10.9 P3 — wires the panel to the engine-owned
    ///        authoritative DuckingState / DuckingParams so the Debug
    ///        tab's slew preview matches what AudioSystem is actually
    ///        publishing to AL_GAIN. Passing nullptr for either keeps
    ///        the panel on its local fallback (used by tests and
    ///        standalone editor usage).
    void wireEngineDucking(DuckingState* engineState,
                           DuckingParams* engineParams)
    {
        m_engineDuckingState  = engineState;
        m_engineDuckingParams = engineParams;
    }

    /// @brief Returns the active mixer — engine-owned when wired,
    ///        panel-local otherwise. Most callers should read gains
    ///        through this; live edits should go through
    ///        `SettingsEditor::mutate` when `m_settingsEditor` is
    ///        non-null.
    AudioMixer& mixer()
    {
        return m_engineMixer ? *m_engineMixer : m_mixer;
    }
    const AudioMixer& mixer() const
    {
        return m_engineMixer ? *m_engineMixer : m_mixer;
    }
    /// @brief Returns the active DuckingState — engine-owned when wired
    ///        (Phase 10.9 P3), panel-local otherwise.
    DuckingState& duckingState()
    {
        return m_engineDuckingState ? *m_engineDuckingState : m_duckingState;
    }
    const DuckingState& duckingState() const
    {
        return m_engineDuckingState ? *m_engineDuckingState : m_duckingState;
    }
    DuckingParams& duckingParams()
    {
        return m_engineDuckingParams ? *m_engineDuckingParams : m_duckingParams;
    }
    const DuckingParams& duckingParams() const
    {
        return m_engineDuckingParams ? *m_engineDuckingParams : m_duckingParams;
    }

    /// @brief The history every change to the scene is recorded in, so it can
    ///        be undone and counts as unsaved. Without one (tests) changes are
    ///        still made, but not recorded.
    void setCommandHistory(CommandHistory* history) { m_history = history; }

    // -- Reverb zones (scene-backed ReverbZoneComponent, AX2 R4) ---
    //
    // The reverb tab edits real scene entities carrying a
    // `ReverbZoneComponent` (created / removed here, serialised by the
    // scene, consumed by `ReverbSystem`). Selection is by entity id
    // (0 = none) rather than a list index. The management methods stay
    // ImGui-free so `test_audio_panel` can exercise them headlessly.

    /// @brief Creates a "Reverb Zone" entity with a default
    ///        `ReverbZoneComponent`, selects it, and returns it.
    Entity* createReverbZone(Scene& scene);

    /// @brief Removes the reverb-zone entity @a entityId from @a scene.
    ///        Clears the selection if it pointed at that entity. Returns
    ///        true iff an entity was removed.
    bool removeReverbZone(Scene& scene, std::uint32_t entityId);

    std::uint32_t selectedReverbZone() const     { return m_selectedReverbZoneEntity; }
    void selectReverbZone(std::uint32_t entityId) { m_selectedReverbZoneEntity = entityId; }

    // -- Acoustic probes (scene-backed AcousticProbeComponent, AX3 B5) ----
    //
    // Baked-reverb sample points. Placement mirrors the reverb-zone surface:
    // add / remove / select entities carrying an `AcousticProbeComponent`, edit
    // the influence radius, then "Bake Acoustics" runs the offline image-source
    // baker over the scene's static geometry and writes each probe's IR sidecar.
    // Management stays ImGui-free so `test_audio_panel` exercises it headlessly.

    /// @brief Creates an "Acoustic Probe" entity with a default
    ///        `AcousticProbeComponent`, selects it, and returns it.
    Entity* createAcousticProbe(Scene& scene);

    /// @brief Removes the acoustic-probe entity @a entityId from @a scene,
    ///        clearing the selection if it pointed at it. True iff removed.
    bool removeAcousticProbe(Scene& scene, std::uint32_t entityId);

    std::uint32_t selectedAcousticProbe() const     { return m_selectedAcousticProbeEntity; }
    void selectAcousticProbe(std::uint32_t entityId) { m_selectedAcousticProbeEntity = entityId; }

    /// @brief Wires the live `ReverbSystem` so the Debug tab can show the
    ///        current winning zone + slot wet gain, and the Zones tab's "Bake
    ///        Acoustics" button can drive the offline bake. Null keeps the tab on
    ///        the AudioEngine-derived backend line only (tests, standalone) and
    ///        disables the bake button.
    void wireReverbSystem(ReverbSystem* reverbSystem) { m_reverbSystem = reverbSystem; }

    // -- Ambient zones (scene-backed AmbientZoneComponent, 3D_E-S0016) ----

    /// @brief Creates an "Ambient Zone" entity with a default
    ///        `AmbientZoneComponent`, selects it, and returns it.
    Entity* createAmbientZone(Scene& scene);

    /// @brief Removes the ambient-zone entity @a entityId from @a scene,
    ///        clearing the selection if it pointed at it. True iff removed.
    bool removeAmbientZone(Scene& scene, std::uint32_t entityId);

    std::uint32_t selectedAmbientZone() const     { return m_selectedAmbientZoneEntity; }
    void selectAmbientZone(std::uint32_t entityId) { m_selectedAmbientZoneEntity = entityId; }

    /// @brief Wires the live `AmbientSystem` so the Zones tab can show and
    ///        set the time-of-day clock. Null hides the clock controls.
    void wireAmbientSystem(AmbientSystem* ambientSystem) { m_ambientSystem = ambientSystem; }

    // -- Sound emitters + preview (3D_E-S0022) ----------------------
    //
    // ImGui-free like the zone methods, so `test_audio_panel` can drive them.

    /// @brief Creates a "Sound Emitter" entity with a default
    ///        `AudioSourceComponent` and returns it. Position it like any
    ///        entity, with the gizmo.
    Entity* createSoundEmitter(Scene& scene);

    /// @brief Plays @a source's clip once, non-positionally on its bus, so an
    ///        author can hear it. Stops a preview this panel started first.
    ///        True iff a playback started.
    bool startPreview(AudioEngine& engine, const AudioSourceComponent& source);

    /// @brief Stops the preview this panel started, if its source still
    ///        carries the playback ticket it was given (3D_E-0739), so it
    ///        never stops a sound that took the source over.
    void stopPreview(AudioEngine& engine);

    /// @brief True while the preview this panel started is still playing.
    bool isPreviewing(const AudioEngine& engine) const;

    /// @brief Source the last preview was given (0 = none); for tests.
    unsigned int previewSource() const { return m_previewSource; }

    // -- Per-source mute / solo ------------------------------------

    /// @brief Points Mute / Solo at the state `AudioSystem` applies to
    ///        playback (`AudioSystem::sourceMuteSolo`). Null keeps the
    ///        panel on a local copy, which reaches no sound (tests).
    void wireSourceMuteSolo(AudioSourceMuteSolo* engineState) { m_engineMuteSolo = engineState; }

    void setSourceMuted(std::uint32_t entityId, bool muted);
    bool isSourceMuted(std::uint32_t entityId) const;
    void setSourceSoloed(std::uint32_t entityId, bool soloed);
    bool isSourceSoloed(std::uint32_t entityId) const;
    bool hasAnySoloedSource() const { return muteSolo().anySoloed(); }

    // -- Debug overlay ---------------------------------------------

    bool isZoneOverlayEnabled() const       { return m_showZoneOverlay; }
    void setZoneOverlayEnabled(bool on)     { m_showZoneOverlay = on; }

    /// @brief Returns the effective playback gain for a source,
    ///        taking its bus routing and the mute/solo state into
    ///        account. Playback applies the same mute/solo rule in
    ///        `AudioSystem` via `AudioSourceMuteSolo::gainMultiplier`.
    ///
    /// Rules:
    ///   - If any source is soloed and this one isn't → gain 0.
    ///   - If this source is muted → gain 0.
    ///   - Otherwise → `effectiveBusGain(mixer, bus) *
    ///                 duckingState.currentGain` (clamped to [0, 1]).
    float computeEffectiveSourceGain(std::uint32_t entityId, AudioBus bus) const;

private:
    void drawMixerTab();
    void drawSourcesTab(Scene* scene, AudioSystem* audioSystem);
    /// @brief Records an entity this panel just added as one step.
    void recordCreated(Scene& scene, const Entity& entity);

    /// @brief Deletes an entity as one step. False when the scene has none.
    bool removeEntity(Scene& scene, std::uint32_t entityId);

    /// @brief Draws the widgets that edit one entity's name and component, and
    ///        records what they change: one step per drag or typed value.
    template <typename Comp, typename DrawFn>
    void editEntity(Scene& scene, Entity& entity, Comp& component,
                    const char* description, DrawFn&& drawWidgets);

    void drawZonesTab(Scene* scene);
    void drawDebugTab(AudioSystem* audioSystem);
    void drawSpectrumViewer(AudioSystem* audioSystem);  ///< AX12

    CommandHistory* m_history = nullptr;
    /// The value from before the edit a held widget is making, and whose it
    /// is. ImGui holds one widget at a time, so one is enough.
    std::any      m_heldBefore;
    std::uint32_t m_heldEntity = 0;

    bool m_open = false;

    // Local fallback mixer — used when no engine mixer is wired in.
    // Once `wireEngineMixer` is called with a non-null pointer the
    // panel reads/writes through that pointer and leaves this one
    // untouched. Kept for tests and pre-wire display.
    AudioMixer    m_mixer{};
    AudioMixer*   m_engineMixer = nullptr;   ///< Engine-owned authoritative mixer.
    SettingsEditor* m_settingsEditor = nullptr; ///< Routes bus edits into Settings.
    DuckingState  m_duckingState{};
    DuckingParams m_duckingParams{};
    DuckingState*  m_engineDuckingState  = nullptr; ///< Phase 10.9 P3 authoritative state.
    DuckingParams* m_engineDuckingParams = nullptr; ///< Phase 10.9 P3 authoritative params.

    std::uint32_t m_selectedReverbZoneEntity = 0;  ///< AX2 R4 (0 = none).
    std::uint32_t m_selectedAcousticProbeEntity = 0;  ///< AX3 B5 (0 = none).
    std::uint32_t m_selectedAmbientZoneEntity = 0;  ///< 3D_E-S0016 (0 = none).
    unsigned int  m_previewSource = 0;  ///< 3D_E-S0022 preview, held by ticket.
    std::uint64_t m_previewTicket = 0;
    AmbientSystem* m_ambientSystem = nullptr;        ///< Clock controls; may be null.

    ReverbSystem* m_reverbSystem = nullptr;  ///< Debug read-outs + bake; may be null.

    // AX3 B5 — last "Bake Acoustics" outcome, for the Zones-tab status line.
    bool          m_bakeStartFailed    = false;  ///< The last click could not start a bake.

    AudioSourceMuteSolo  m_localMuteSolo;              ///< Used until wired.
    AudioSourceMuteSolo* m_engineMuteSolo = nullptr;   ///< AudioSystem's, applied to playback.
    AudioSourceMuteSolo& muteSolo()
    {
        return (m_engineMuteSolo != nullptr) ? *m_engineMuteSolo : m_localMuteSolo;
    }
    const AudioSourceMuteSolo& muteSolo() const
    {
        return (m_engineMuteSolo != nullptr) ? *m_engineMuteSolo : m_localMuteSolo;
    }

    bool m_showZoneOverlay = false;

    // AX12 — spectrum/waveform viewer state (Debug tab). All transient UI state
    // (not persisted): activation poll flag, reduce-motion freeze, per-bin
    // ballistic-smoothed dB, and the min/max waveform envelope (held when frozen).
    bool m_debugTabActive = false;
    // Debug-tab HRTF dataset list, queried on tab activation or a status change.
    std::vector<std::string> m_hrtfDatasets;
    HrtfStatus m_hrtfDatasetsStatus = HrtfStatus::Disabled;
    std::string m_hrtfDatasetsPreferred;
    bool m_hrtfDatasetsValid = false;
    bool m_freezeWaveform = false;
    std::vector<float> m_specDb;
    std::vector<float> m_specBlk;      ///< Input window of the last transform.
    std::vector<float> m_specBlkNext;  ///< Scratch for the current window.
    std::vector<float> m_specMags;     ///< Magnitudes of m_specBlk.
    std::vector<float> m_waveT;
    std::vector<float> m_waveMin;
    std::vector<float> m_waveMax;
};

} // namespace Vestige
