// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file audio_engine.h
/// @brief OpenAL wrapper for device management, source pooling, and listener control.
#pragma once

#include "audio/audio_attenuation.h"
#include "audio/audio_clip.h"
#include "audio/audio_device_hotswap.h"
#include "audio/audio_doppler.h"
#include "audio/audio_hrtf.h"
#include "audio/audio_loudness.h"
#include "audio/audio_mixer.h"
#include "audio/audio_mix_monitor.h"
#include "audio/audio_output_mode.h"
#include "audio/audio_reverb.h"                     // AX2 ReverbParams
#include "audio/reverb_ir_file.h"
#include "audio/reverb_ir_pool.h"                   // AX2 R2 convolution IR pool
#include "audio/procedural/material_sound_bank.h"  // AX4 S5 synth bank
#include "physics/surface_material.h"              // AX4 S5 SurfaceMaterial

#include <glm/glm.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <utility>
#include <mutex>
#include <random>
#include <string>
#include <list>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// Forward declarations for OpenAL types (avoid including AL headers in engine headers)
typedef struct ALCdevice ALCdevice;
typedef struct ALCcontext ALCcontext;

namespace Vestige
{

class JobSystem;

/// @brief Wraps OpenAL for audio playback with 3D spatial positioning.
///
/// Manages the audio device, context, a preallocated source pool, and a
/// buffer cache. The listener position is synced to the camera each frame.
/// Fails gracefully if no audio hardware is available.
class AudioEngine
{
public:
    /// @brief Voices for sounds of every kind.
    static constexpr int MAX_SOURCES = 32;

    /// @brief Voices beside those that only synthesised strikes (footsteps and
    ///        knocks) may take: a strike cuts off no other sound, so with every
    ///        other voice busy it would not be heard at all.
    static constexpr int STRIKE_SOURCES = 4;

    /// How far `playSound` and `playSynth` carry (m): no quieter beyond it, and
    /// by then as good as silent.
    static constexpr float ONE_SHOT_HEARING_DISTANCE = 50.0f;

    AudioEngine();
    ~AudioEngine();

    // Non-copyable
    AudioEngine(const AudioEngine&) = delete;
    AudioEngine& operator=(const AudioEngine&) = delete;

    /// @brief Opens the default audio device and creates an OpenAL context.
    /// @return True if audio is available; false if no device found (non-fatal).
    bool initialize();

    /// @brief Releases all sources, buffers, and destroys the OpenAL context.
    void shutdown();

    /// @brief Updates the listener position and orientation (call once per frame).
    ///
    /// The listener's velocity is read from `getListenerVelocity()`
    /// and uploaded as `AL_VELOCITY` so OpenAL's native Doppler
    /// calculation matches the engine's. Update the velocity via
    /// `setListenerVelocity` before calling this.
    ///
    /// @param position Listener world position (typically camera position).
    /// @param forward Listener forward direction.
    /// @param up Listener up direction.
    void updateListener(const glm::vec3& position, const glm::vec3& forward,
                        const glm::vec3& up);

    /// @brief Where the listener was put last.
    const glm::vec3& getListenerPosition() const { return m_listenerPosition; }

    /// @brief Sets the listener velocity (m/s) for Doppler-shift
    ///        calculations. The stored value is uploaded to OpenAL
    ///        on the next `updateListener` call.
    void setListenerVelocity(const glm::vec3& velocity) { m_listenerVelocity = velocity; }

    /// @brief Returns the most recently set listener velocity.
    const glm::vec3& getListenerVelocity() const { return m_listenerVelocity; }

    /// @brief Loads an audio file into an OpenAL buffer (cached by path).
    /// @param filePath Path to the audio file. Subject to the
    ///                 path-sandbox set by `setSandboxRoots` (Phase 10.9
    ///                 Slice 5 D11) — paths that escape every configured
    ///                 root are rejected before any decoder reads them.
    /// @return OpenAL buffer ID, or 0 on failure. A path that was rejected or
    ///         could not be decoded is remembered and returns 0 at once,
    ///         without touching the disk again, until `flushBufferCache`, a new
    ///         asset root or new sandbox roots.
    unsigned int loadBuffer(const std::string& filePath);

    /// @brief Queues a clip's decode and loudness measurement as background
    ///        work on `jobs` (`JobSystem::submitBackground`), so the first
    ///        `loadBuffer` of `filePath` only uploads it to OpenAL.
    ///
    /// A `loadBuffer` that comes before the decode has finished does not
    /// wait: it decodes the file itself, as without a prefetch, and the
    /// prefetch is dropped. So is a prefetch whose file has changed size or
    /// modification time since. Does nothing without a device; for a path
    /// already cached, prefetched, remembered as failed, rejected by the
    /// sandbox or missing (none of which is remembered here); once as many
    /// clips are prefetched as the buffer cache's entry limit; or when the
    /// cached and prefetched bytes would pass `getPrefetchByteBudget`.
    /// Prefetched clips are dropped by `flushBufferCache`, a new asset root,
    /// new sandbox roots and `shutdown`. Main thread only.
    void prefetchClip(const std::string& filePath, JobSystem& jobs);

    /// @brief Clips `prefetchClip` queued that `loadBuffer` has not taken.
    size_t getPrefetchedClipCount() const { return m_prefetchedClips.size(); }

    /// @brief True when `filePath`'s prefetch has finished decoding. Tests.
    bool isPrefetchDone(const std::string& filePath) const;

    /// @brief Most bytes the buffer cache and the prefetched clips hold
    ///        together before `prefetchClip` queues no more. A clip still
    ///        decoding counts what `AudioClip::decodedBytesFromHeader` says,
    ///        or its file's size when that says nothing; one that turns out too large is dropped once
    ///        decoded, by the next `prefetchClip` or `updateGains`. Default
    ///        `kBufferCacheByteBudget`.
    void setPrefetchByteBudget(size_t bytes) { m_prefetchByteBudget = bytes; }
    size_t getPrefetchByteBudget() const { return m_prefetchByteBudget; }

    /// @brief Phase 10.9 Slice 5 D11 — installs the path-sandbox roots
    ///        used by `loadBuffer`. Mirrors `ResourceManager::setSandboxRoots`.
    ///
    /// Empty `roots` (the default) means "no sandbox active" — any
    /// path the caller supplies is forwarded to the decoder. Production
    /// wires the install + project + asset-library roots once at startup;
    /// tests typically leave it empty so fixture paths work as-is.
    void setSandboxRoots(std::vector<std::filesystem::path> roots);

    /// @brief Returns the currently configured sandbox roots.
    const std::vector<std::filesystem::path>& getSandboxRoots() const
    {
        return m_sandboxRoots;
    }

    /// @brief Sets the asset root a relative clip path resolves against
    ///        (docs/specs/3D_E-0874-asset-relative-paths.md). Empty (the
    ///        default) keeps paths as given.
    void setAssetRoot(std::filesystem::path root)
    {
        m_assetRoot = std::move(root);
        forgetFailedLoads();
        dropPrefetchedClips();
    }

    /// @brief Phase 10.9 W8 — public sandbox check for streaming
    ///        consumers (`AudioMusicPlayer`) that open decoders
    ///        directly instead of going through `loadBuffer`.
    ///
    /// Returns the canonical in-sandbox path, or an empty string when
    /// the path escapes every configured root. With no sandbox active
    /// (empty roots) the path is returned unchanged. Mirrors the gate
    /// `loadBuffer` applies internally — reuses the same `validatePath`.
    std::string resolveSandboxedPath(const std::string& filePath) const
    {
        return validatePath(filePath);
    }

    // -- Buffer cache management (Phase 10.9 Slice 8 W8) -------------------
    //
    // The cache used to be unbounded — every `loadBuffer` insertion lived
    // in `m_bufferCache` for the lifetime of the AudioEngine. W8 adds an
    // LRU recency list + soft entry cap so streaming sound libraries
    // (footstep variants, ambient one-shots) don't grow VRAM/CPU memory
    // forever. The per-scene flush drops what is no longer playing when a
    // scene unloads, without tearing down the engine.

    /// @brief Sets the buffer-cache entry limit. Default
    ///        `kDefaultBufferCacheLimit`. Tightening retroactively
    ///        evicts from the LRU tail until size ≤ limit.
    void setBufferCacheLimit(size_t maxEntries);

    /// @brief Returns the configured buffer-cache entry limit.
    size_t getBufferCacheLimit() const { return m_bufferCacheLimit; }

    /// @brief Returns the current number of cached buffers.
    size_t getBufferCacheSize() const { return m_bufferCache.size(); }

    /// @brief Frees every cached buffer that no pooled source holds.
    ///        `AudioSystem::onSceneUnload` calls it. A buffer still attached
    ///        to a source stays cached, because OpenAL refuses to delete it;
    ///        a later flush or eviction frees it. New `loadBuffer` calls
    ///        re-decode from disk. Also forgets the clip and IR paths that
    ///        failed to load, so they are tried again.
    void flushBufferCache();

    /// @brief Default buffer-cache cap. 256 entries comfortably covers
    ///        a level's worth of unique sound files (footstep banks +
    ///        ambient one-shots + UI clips); streaming projects that
    ///        load thousands of unique clips can raise via
    ///        `setBufferCacheLimit`.
    static constexpr size_t kDefaultBufferCacheLimit = 256;

    /// @brief Most decoded PCM bytes the buffer cache holds; past it the
    ///        least recently used buffers no source holds are freed, as for
    ///        the entry limit (3D_E-1032).
    static constexpr size_t kBufferCacheByteBudget = size_t{512} * 1024 * 1024;

    // -- Loudness normalisation (Phase 10 AX9) ----------------------------
    //
    // EBU R128 / ITU-R BS.1770 per-clip loudness. `loadBuffer` measures
    // each decoded clip's integrated loudness (LUFS) once and caches it
    // parallel to the buffer cache; `loudnessMakeupForPath` turns that into
    // a linear makeup gain toward the current target, which the play paths
    // fold into the per-source volume. Measurement always runs at decode
    // (off the frame path); the enabled flag only gates application, so a
    // runtime toggle takes effect on already-cached clips with no re-decode.

    /// @brief Enables/disables loudness-makeup application. Default on.
    ///        Does not affect measurement — toggling on applies the cached
    ///        per-clip loudness immediately.
    void setLoudnessEnabled(bool enabled) { m_loudnessEnabled = enabled; }

    /// @brief Whether loudness-makeup application is active.
    bool isLoudnessEnabled() const { return m_loudnessEnabled; }

    /// @brief Sets the reference loudness target (LUFS). −16 (game norm,
    ///        the default) … −23 (EBU R128 broadcast / streamer preset).
    void setLoudnessTargetLufs(float lufs) { m_loudnessTargetLufs = lufs; }

    /// @brief Returns the reference loudness target (LUFS).
    float getLoudnessTargetLufs() const { return m_loudnessTargetLufs; }

    /// @brief Linear makeup gain for the clip at @a path: 1.0 when loudness
    ///        is disabled or the path has no cached measurement, else the
    ///        gain that moves the clip's measured loudness toward the
    ///        target (clamped, silence-gated). The play paths multiply this
    ///        into the per-source volume before `resolveSourceGain`.
    float loudnessMakeupForPath(const std::string& path) const;

    /// @brief Acquires a source from the pool.
    ///
    /// A source taken here and not played through a `playSound*` path stays
    /// the caller's until `releaseSource`: reclaiming frees only the
    /// engine's own playbacks (3D_E-0740).
    ///
    /// Lookup order:
    ///  1. First unused slot: for a strike one of the `STRIKE_SOURCES` first,
    ///     for any other sound none of them.
    ///  2. Reclaim finished sources, then re-scan.
    ///  3. Phase 10.9 P7 — eviction: build the live playbacks into
    ///     `VoiceCandidate`s and ask `chooseVoiceToEvictForIncoming` for
    ///     a victim: a voice of lower priority, or a strike of the same one
    ///     that is clearly quieter. For an incoming strike only other strikes
    ///     are asked about. Release it and return that slot.
    ///     With none, the incoming drops — return 0.
    ///
    /// @param incomingPriority Priority of the sound about to start —
    ///        drives the eviction admission gate. Defaults to Normal
    ///        so fire-and-forget `playSound` calls from the editor /
    ///        script graph pick the same tier as generic gameplay SFX.
    /// @param incomingGain What the listener would hear of it, from 0 to 1:
    ///        its own loudness, bus and distance. 0 (the default) takes no
    ///        voice of the same priority.
    /// @param incomingIsStrike Whether it is a synthesised strike, which takes
    ///        the place of other strikes only.
    /// @return OpenAL source ID, or 0 when the pool is full and no
    ///         existing voice gives way.
    unsigned int acquireSource(
        SoundPriority incomingPriority = SoundPriority::Normal, float incomingGain = 0.0f,
        bool incomingIsStrike = false);

    /// @brief True when `acquireSource` would get a source now. Stops no
    ///        voice; the caller can skip costly work for a sound that has none.
    bool canAcquireSource(SoundPriority incomingPriority = SoundPriority::Normal,
                          float incomingGain = 0.0f, bool incomingIsStrike = false);

    /// @brief Whether a `playSound*` call shows the clip's caption. A caller
    ///        trying a failed start again passes `AlreadyShown`.
    enum class CaptionCue { Show, AlreadyShown };

    /// @brief Returns a source to the pool (stops it first).
    /// @param source The OpenAL source ID to release.
    void releaseSource(unsigned int source);

    /// @brief Plays a sound at a 3D position.
    /// @param filePath Path to the audio file.
    /// @param position World position of the sound.
    /// @param volume Volume (0.0 to 1.0).
    /// @param loop Whether the sound loops.
    /// @param bus Mixer bus the source is routed through. The effective
    ///            uploaded gain is `resolveSourceGain(mixer, bus, volume,
    ///            duckingSnapshot)` whenever a mixer has been published
    ///            via `setMixerSnapshot` (defaults to the neutral all-1
    ///            mixer otherwise).
    /// @param priority Phase 10.9 P7 — tier used by the pool-exhaustion
    ///            eviction gate. When all `MAX_SOURCES` are busy, a sound
    ///            from a file takes the place of any voice of a lower tier
    ///            or, with none, of a clearly quieter synthesised strike of
    ///            its own tier; otherwise it drops. (`playSynth`'s strikes
    ///            take the place of other strikes only.)
    /// @returns The acquired OpenAL source ID, or 0 on failure (no
    ///          audio hardware, buffer load failure, pool exhausted
    ///          with no evictable voice).
    ///          Fire-and-forget callers can discard the return;
    ///          per-frame trackers (Phase 10.9 P2 AudioSystem) store it
    ///          to keep pushing state each frame via `applySourceState`.
    unsigned int playSound(const std::string& filePath, const glm::vec3& position,
                           float volume = 1.0f, bool loop = false,
                           AudioBus bus = AudioBus::Sfx,
                           SoundPriority priority = SoundPriority::Normal);

    /// @brief Plays a spatial sound with explicit attenuation parameters.
    ///
    /// The engine-wide distance model (`setDistanceModel`) determines
    /// which curve OpenAL evaluates; per-source `referenceDistance`
    /// / `maxDistance` / `rolloffFactor` tune that curve.
    /// @param priority Phase 10.9 P7 eviction tier — see `playSound`.
    /// @returns Acquired OpenAL source ID, or 0 on failure.
    unsigned int playSoundSpatial(const std::string& filePath,
                                  const glm::vec3& position,
                                  const AttenuationParams& params,
                                  float volume = 1.0f,
                                  bool loop = false,
                                  AudioBus bus = AudioBus::Sfx,
                                  SoundPriority priority = SoundPriority::Normal);

    /// @brief Plays a spatial sound with attenuation + per-source
    ///        velocity for Doppler shift.
    ///
    /// Velocity is in engine meters per second. Combined with the
    /// listener velocity (`setListenerVelocity`) and the engine-wide
    /// Doppler parameters (`setDopplerFactor`, `setSpeedOfSound`),
    /// OpenAL will apply the pitch shift from the formula in
    /// `audio_doppler.h`.
    /// @param caption See `CaptionCue`.
    /// @param priority Phase 10.9 P7 eviction tier — see `playSound`.
    /// @returns Acquired OpenAL source ID, or 0 on failure.
    unsigned int playSoundSpatial(const std::string& filePath,
                                  const glm::vec3& position,
                                  const glm::vec3& velocity,
                                  const AttenuationParams& params,
                                  float volume = 1.0f,
                                  bool loop = false,
                                  AudioBus bus = AudioBus::Sfx,
                                  SoundPriority priority = SoundPriority::Normal,
                                  CaptionCue caption = CaptionCue::Show);

    /// @brief Plays a non-spatial (2D) sound. A 4-channel (first-order
    ///        ambisonic) clip plays as a world-locked soundfield that turns
    ///        as the listener turns, with no distance falloff (3D_E-S0099);
    ///        anything else is pinned to the listener.
    /// @param filePath Path to the audio file.
    /// @param volume Volume (0.0 to 1.0).
    /// @param bus Mixer bus (defaults to `Ui` — 2D sounds are most
    ///            commonly UI clicks / menu accents).
    /// @param priority Phase 10.9 P7 eviction tier — see `playSound`.
    /// @param loop Whether the sound loops. A looping caller must keep the
    ///             returned handle and `stopSound` it (see below).
    /// @param caption See `CaptionCue`.
    /// @returns Acquired OpenAL source ID, or 0 on failure.
    unsigned int playSound2D(const std::string& filePath, float volume = 1.0f,
                             AudioBus bus = AudioBus::Ui,
                             SoundPriority priority = SoundPriority::Normal,
                             bool loop = false,
                             CaptionCue caption = CaptionCue::Show);

    /// @brief Phase 10.9 Slice 15 Au1 — stops a previously-acquired source
    ///        and returns it to the pool.
    ///
    /// **Looping callers must hold the source ID returned from any
    /// `playSound*` overload and call `stopSound(handle)` to terminate
    /// playback.** A looping sound played without storing the handle
    /// holds a pool slot for the lifetime of the OpenAL context — call
    /// 32 of those and the pool is exhausted, the mixer effectively
    /// frozen until shutdown. The fire-and-forget shape is appropriate
    /// for one-shots; `loop = true` is not a one-shot.
    ///
    /// Passing 0 (the failure return from `playSound*`) is a no-op so
    /// the call is safe even if the caller did not check the return.
    /// Passing an already-released handle is a no-op only while no later sound
    /// has reused that pool source. There is no `alIsSource` check: the source
    /// is matched by name, so a stale handle can stop the new owner. Compare
    /// `playbackTicket` before calling if the handle may be old.
    void stopSound(unsigned int source) { releaseSource(source); }

    // -- Procedural material-aware audio (AX4 S5) -------------------------
    //
    // The one place synthesis meets the source pool (design §8). `playSynth`
    // turns a (material, approach-speed) request into a fresh 16-bit mono PCM
    // one-shot via the material bank (`material_sound_bank.*`), uploads it into
    // a per-source synth buffer, and plays it as an ordinary positional voice —
    // so LOD / occlusion / air-absorption all apply unchanged. No AX9 LUFS
    // makeup: synth buffers have no path key, and amplitude is already the
    // `impactLoudnessGain` curve baked into the samples.

    /// @brief Loads the procedural-audio material bank from @a path (design §6
    ///        schema). Returns false (built-in fallback retained) on a missing /
    ///        malformed file. Wired once at startup by `Engine`.
    bool loadSynthBank(const std::string& path) { return m_synthBank.loadFromFile(path); }

    /// @brief Read access to the loaded material bank (editor preview / tests).
    const Procedural::MaterialSoundBank& synthBank() const { return m_synthBank; }

    /// @brief Synthesises and plays a material-aware one-shot at @a position.
    /// @param material      Surface struck (selects the bank entry).
    /// @param approachSpeed Contact speed (m/s) — drives the FW loudness / pitch
    ///                      / grain-rate curves. Raw m/s, one energy domain.
    /// @param position      World position of the strike.
    /// @param envelopeScale 1.0 = footstep (bank `durSec`); >1 = longer impact
    ///                      ring (clamped to the synth duration cap).
    /// @param bus           Mixer bus (defaults to `Sfx`).
    /// @param priority      Pool-exhaustion eviction tier — see `playSound`.
    /// @returns The acquired OpenAL source ID, or 0 on failure (no hardware,
    ///          silent strike, pool exhausted, or buffer-upload error). With no
    ///          voice to be had, nothing is synthesised.
    unsigned int playSynth(SurfaceMaterial material, float approachSpeed,
                           const glm::vec3& position, float envelopeScale = 1.0f,
                           AudioBus bus = AudioBus::Sfx,
                           SoundPriority priority = SoundPriority::Normal);

    /// @brief How many strikes `playSynth` has synthesised, played or not.
    std::uint64_t synthesisCount() const { return m_synthesisCount; }

    /// @brief How loud a `playSynth` strike would reach the listener, 0..1:
    ///        its loudness at that speed times the fall-off with distance.
    float synthLoudnessAt(float approachSpeed, const glm::vec3& position) const;

    /// @brief Phase 10.9 P2 — polls the OpenAL state of `source` and
    ///        returns true iff it is currently in `AL_PLAYING`.
    ///        Used by AudioSystem to reap stopped entries from its
    ///        per-entity tracking map. Returns false when the engine
    ///        is unavailable or the source ID is 0.
    bool isSourcePlaying(unsigned int source) const;

    /// @brief How far into its clip a source is, in seconds, while it plays or
    ///        is paused. nullopt otherwise, and without an audio device.
    std::optional<float> playbackSeconds(unsigned int source) const;

    /// @brief 3D_E-0739 — the ticket of the playback now holding `source`,
    ///        or 0 when the source is free or unknown. Every grant of a
    ///        pool slot gets a new ticket that never repeats, so a caller
    ///        that keeps a source across frames stores the ticket and
    ///        treats the source as its own only while they match:
    ///        eviction hands the victim's source name to the new sound.
    std::uint64_t playbackTicket(unsigned int source) const;

    /// @brief True while `source` still belongs to the playback that was
    ///        given `ticket`, playing or not. False for ticket 0.
    bool ownsPlayback(unsigned int source, std::uint64_t ticket) const;

    /// @brief `ownsPlayback`, and the source is playing or held by
    ///        `setWorldPaused`: the playback has not ended.
    bool isOwnedPlaybackPlaying(unsigned int source, std::uint64_t ticket) const;

    /// @brief 3D_E-S0016 — replaces the volume of a playback the engine is
    ///        tracking; the next `updateGains` uploads it. `volume` is
    ///        pre-makeup, as passed to `playSound2D`: the engine applies the
    ///        clip's loudness makeup again. An unknown or released source is
    ///        ignored.
    void setSourceVolume(unsigned int source, float volume);

    /// @brief 3D_E-0742 — per bus, whether the listener hears a playing
    ///        playback on it louder than `minGain`: its volume, the mixer's
    ///        sliders, a component's mute and occlusion, and distance count.
    ///        Ducking does not, or a ducked bus could switch its own route
    ///        off. Every `playSound*` path records a playback, so this covers
    ///        sounds from any caller.
    std::array<bool, AudioBusCount> busesWithLivePlayback(float minGain) const;

    /// @brief Caption-routing callback (Phase 10.9 P4).
    ///
    /// Every `playSound*` overload invokes this at the top of the
    /// function — before the `!m_available` early-return — with the
    /// clip path the caller requested, unless the caller passes
    /// `CaptionCue::AlreadyShown`. The engine wires it to
    /// `CaptionMap::enqueueFor(clip, SubtitleQueue&)` at startup, so
    /// captions are announced at source-acquire rather than polled
    /// every frame from somewhere else.
    ///
    /// Firing BEFORE the availability check is deliberate: users with
    /// broken audio hardware, zero-volume output, or deafness /
    /// hearing loss still need the caption when game code *intends*
    /// to play a sound. Captions are the accessibility substitute for
    /// the audio itself, not a side-effect of audio actually reaching
    /// the speakers.
    /// @brief Holds every voice of the world while a pause menu stops it, and
    ///        lets the same voices carry on where they were after. Music and
    ///        menu clicks (the Music and Ui buses) play on. A world sound
    ///        started meanwhile waits, silent, until the world runs again.
    ///        Call every frame; only a change does anything.
    void setWorldPaused(bool paused);

    using CaptionAnnouncer = std::function<void(const std::string& clipPath)>;
    void setCaptionAnnouncer(CaptionAnnouncer announcer)
    {
        m_captionAnnouncer = std::move(announcer);
    }

    /// @brief Publishes the engine-owned mixer into the audio engine.
    ///
    /// **Lifetime contract**: the pointer must remain valid for the
    /// AudioEngine's lifetime — typically `&Engine::m_audioMixer`, which
    /// outlives the AudioEngine in the destruction order. Pass `nullptr`
    /// to revert to the default all-1 mixer (e.g. in test fixtures or on
    /// teardown). Call it, and change the mixer, only on the thread that
    /// runs `AudioSystem::update`: the engine reads the mixer through
    /// this pointer with no lock.
    void setMixerSnapshot(const AudioMixer* mixer) { m_mixerSnapshot = mixer; }

    /// @brief Accessor for the published mixer.
    /// Returns the snapshot pointer; `nullptr` if the AudioSystem hasn't
    /// pushed one yet. Reads inside `AudioEngine` use the private
    /// `currentMixer()` helper that falls back to a default all-1 mixer.
    const AudioMixer* getMixerSnapshot() const { return m_mixerSnapshot; }

    /// @brief AX12 — enable/disable the editor spectrum/waveform tap. Polled by
    ///        `AudioPanel` every frame (active only while the Debug tab shows).
    void setMixMonitorActive(bool active) { m_mixMonitor.setActive(active); }
    /// @brief AX12 — the per-bus analysis-signal monitor (read by the panel;
    ///        producers submit into it).
    AudioMixMonitor& mixMonitor() { return m_mixMonitor; }
    const AudioMixMonitor& mixMonitor() const { return m_mixMonitor; }

    /// @brief Phase 10.9 P3 — publishes the engine-owned
    ///        `DuckingState::currentGain` snapshot so `updateGains`
    ///        folds it into every `AL_GAIN` push alongside the mixer.
    ///        Clamped to [0, 1] on ingest so `updateGains` can treat
    ///        the value as canonical.
    void setDuckingSnapshot(float duckingGain);

    /// @brief Most recently published duck snapshot (defaults 1.0).
    ///        Exposed so the editor's AudioPanel preview can mirror
    ///        what the engine is actually pushing to AL.
    float getDuckingSnapshot() const { return m_duckingSnapshot; }

    /// @brief AX13 — publishes the per-target-bus duck gains from the
    ///        side-chain router. Each is multiplied on top of the global
    ///        `setDuckingSnapshot` value for sources on that bus, so the
    ///        effective duck is `manualGlobal × routerBus[bus]`. Default
    ///        (all 1.0) reproduces the pre-AX13 single-duck behaviour.
    ///        Values clamped to [0, 1] on ingest.
    void setBusDuckSnapshot(const std::array<float, AudioBusCount>& duck);

    /// @brief The per-bus router-duck snapshot (defaults all 1.0).
    const std::array<float, AudioBusCount>& getBusDuckSnapshot() const
    {
        return m_busDuckSnapshot;
    }

    /// @brief Per-frame sweep that (a) releases sources whose
    ///        OpenAL state has drifted to `AL_STOPPED` and (b)
    ///        re-uploads the composed `master × bus × sourceVolume`
    ///        gain for every still-playing registered source, except a
    ///        component-driven one (`applySourceState` owns its gain).
    ///        Uses the most-recent `setMixerSnapshot` value.
    ///
    /// Safe to call when the engine is unavailable — short-circuits
    /// to a no-op. Safe to call when no sources are live — iterates
    /// an empty map.
    void updateGains();

    /// @brief Sets the engine-wide distance-attenuation model.
    ///
    /// Every playing source follows this curve, except one driven by an
    /// `AudioSourceComponent`, which keeps the component's own
    /// `attenuationModel`; per-source `AttenuationParams` tune it.
    /// Defaults to `InverseDistance`
    /// (matches OpenAL's own default + the engine's Phase 9C
    /// behaviour, so adopting this API is non-breaking).
    void setDistanceModel(AttenuationModel model);

    /// @brief Returns the engine-wide distance-attenuation model.
    AttenuationModel getDistanceModel() const { return m_distanceModel; }

    /// @brief Sets the Doppler-factor multiplier (`AL_DOPPLER_FACTOR`).
    ///
    /// 0.0 disables Doppler shift; 1.0 matches the canonical formula;
    /// >1.0 exaggerates. Stored in `DopplerParams` (the
    /// reference `computeDopplerPitchRatio` reads it in tests) and pushed to OpenAL.
    void setDopplerFactor(float factor);

    /// @brief Sets the speed of sound (`AL_SPEED_OF_SOUND`, m/s).
    /// Defaults to 343.3 (dry air, 20 °C).
    void setSpeedOfSound(float speed);

    /// @brief Returns the current Doppler-shift parameters.
    const DopplerParams& getDopplerParams() const { return m_doppler; }

    /// @brief Phase 10.9 P2 — pushes a pre-composed
    ///        `AudioSourceAlState` into the given OpenAL source ID.
    ///        Issues the full set of `alSource*` calls for
    ///        position / velocity / pitch / gain / attenuation /
    ///        spatial routing. Safe no-op when the engine is
    ///        unavailable or the source ID is 0.
    void applySourceState(unsigned int source,
                          const struct AudioSourceAlState& state);

    /// @brief Sets the HRTF activation policy.
    ///
    /// Calls `alcResetDeviceSOFT` to apply the change mid-session
    /// when the ALC_SOFT_HRTF extension is present. Safe to call
    /// before `initialize()` — the value is stored and applied once
    /// the context is live.
    void setHrtfMode(HrtfMode mode);

    /// @brief Sets the preferred HRTF dataset by name.
    ///
    /// Empty string means "driver default" (typically index 0).
    /// The value is validated against `getAvailableHrtfDatasets()`
    /// when applied; an unknown name is stored but ignored at
    /// reset time.
    void setHrtfDataset(const std::string& name);

    /// @brief Returns the current HRTF configuration.
    const HrtfSettings& getHrtfSettings() const { return m_hrtf; }

    /// @brief AX8 — sets the requested speaker layout (mono / stereo /
    ///        5.1 / 7.1 / auto).
    ///
    /// Applied through the **same** `alcResetDeviceSOFT` path as HRTF
    /// (one reset rebuilds both the HRTF and `ALC_OUTPUT_MODE_SOFT`
    /// attributes). Safe to call before `initialize()` — the value is
    /// stored and applied once the context is live. A no-op when the
    /// layout is unchanged. When the layout cannot be honoured (device
    /// lacks `ALC_SOFT_output_mode`, or HRTF is enabled), OpenAL Soft
    /// falls back to the nearest layout — see `resolveOutputMode`.
    void setOutputLayout(AudioOutputLayout layout);

    /// @brief Returns the currently requested speaker layout.
    AudioOutputLayout getOutputLayout() const { return m_outputLayout; }

    /// @brief AX8 — true iff the live device advertises
    ///        `ALC_SOFT_output_mode` (i.e. 5.1/7.1 can be requested).
    ///        False before `initialize()` or when the extension is
    ///        absent — the settings UI greys the surround options.
    bool isSurroundOutputSupported() const;

    /// @brief AX6 — master toggle for distance-driven air absorption.
    ///
    /// Stored only; read each frame by `AudioSystem` when it fills the
    /// per-frame `AirAbsorptionParams`. Off restores the pre-AX6
    /// gain-only attenuation (no per-source HF rolloff) for users who
    /// find the muffling unwelcome. Does **not** touch the device.
    void setAirAbsorptionEnabled(bool enabled) { m_airAbsorptionEnabled = enabled; }

    /// @brief Returns whether air absorption is enabled (default true).
    bool isAirAbsorptionEnabled() const { return m_airAbsorptionEnabled; }

    /// @brief AX5 — master toggle for the audio level-of-detail ladder.
    ///
    /// Stored only; read each frame by `AudioSystem` to gate the per-source
    /// tier decision. Off keeps every source at `Full` (the pre-AX5
    /// behaviour). Does **not** touch the device.
    void setLodEnabled(bool enabled) { m_lodEnabled = enabled; }

    /// @brief Returns whether the audio LOD ladder is enabled (default true).
    bool isLodEnabled() const { return m_lodEnabled; }

    /// @brief AX1 — geometric audio occlusion settings. Stored only; read each
    ///        frame by `AudioOcclusionSystem` (which owns no settings of its
    ///        own). Off casts no rays and releases every source to unoccluded.
    ///        Do **not** touch the device.
    void setOcclusionEnabled(bool enabled)   { m_occlusionEnabled = enabled; }
    bool isOcclusionEnabled() const          { return m_occlusionEnabled; }
    void setOcclusionRayCount(int count)     { m_occlusionRayCount = count; }
    int  occlusionRayCount() const           { return m_occlusionRayCount; }
    void setOcclusionMaxDistance(float m)    { m_occlusionMaxDistance = m; }
    float occlusionMaxDistance() const       { return m_occlusionMaxDistance; }
    void setOcclusionSourceRadius(float r)   { m_occlusionSourceRadius = r; }
    float occlusionSourceRadius() const      { return m_occlusionSourceRadius; }

    /// @brief AX2 R2 — which OpenAL backend drives the reverb.
    ///        `Convolution` when the driver advertises the experimental
    ///        `AL_SOFTX_convolution_effect` (IRs loaded via `loadReverbIr` +
    ///        `attachReverbIr`, and `setReverbParams` where there is no IR);
    ///        else `Parametric` (R1's `AL_EFFECT_REVERB` driven by
    ///        `setReverbParams`). Selected once at `initialize()`.
    enum class ReverbBackend { Parametric, Convolution };

    /// @brief What a reverb slot plays now. See reverbSlotEffect().
    enum class ReverbSlotEffect
    {
        None,            ///< Nothing: no reverb is heard, whatever the wet gain.
        Preset,          ///< The parametric reverb, from `setReverbParams`.
        ImpulseResponse  ///< The recorded or baked room, from `attachReverbIr`.
    };

    /// @name AX2 reverb (R1 aux-slot + parametric; R2 IR convolution)
    /// @{
    /// @brief Push a `ReverbParams` set onto the parametric `AL_EFFECT_REVERB`
    ///        object and attach it to `kPresetReverbSlot`. Works on both
    ///        backends. Silent no-op when the reverb slot/effect are
    ///        unavailable (EFX absent or driver-refused). The zone-selection
    ///        layer (R3) calls this with the blended per-frame params.
    void setReverbParams(const ReverbParams& params);
    /// @brief Set the wet gain of reverb slot @a slot (0 to kReverbSlots - 1)
    ///        in [0, 1] (clamped). 0 (the default) is fully dry. Stored even
    ///        when the slot is unavailable so a getter reflects the request.
    void setReverbWetGain(int slot, float gain);
    float reverbWetGain(int slot) const;
    /// @brief The two slots that sounds inside a reverb region feed from now
    ///        on; -1 for none. A slot takes in sound whatever its wet gain, so
    ///        a room fed before the listener enters it is heard in full from
    ///        the first moment. A device with a single send feeds only
    ///        @a first.
    void setReverbSends(int first, int second);
    /// @brief How many of the two the device can feed.
    int reverbSendCount() const { return std::min(m_maxAuxSends, 2); }
    /// @brief Where sounds are given reverb: every positioned sound, a
    ///        synthesised strike included, whose position is inside a region.
    ///        A component-driven sound goes by its own `reverbSend` instead.
    void setReverbRegions(const std::vector<ReverbRegion>& regions) { m_reverbRegions = regions; }
    /// @brief Whether a sound at @a position is given reverb.
    bool isInReverb(const glm::vec3& position) const { return isInsideReverb(m_reverbRegions, position); }
    /// @brief Whether playing source @a source was last given reverb.
    bool isSourceInReverb(unsigned int source) const;
    /// @brief How many times `setReverbParams` reached the effect. A call with
    ///        the parameters last sent is skipped and not counted.
    std::uint64_t reverbParamPushCount() const { return m_reverbParamPushes; }
    /// @brief True once an EFX aux-effect slot + reverb effect exist and the
    ///        device advertises ≥ 1 auxiliary send. False ⟹ reverb degrades to
    ///        dry and `applySourceState` never sets an aux send.
    bool  isReverbAvailable() const { return m_reverbSlots[kPresetReverbSlot] != 0 && m_maxAuxSends > 0; }
    /// @brief AX2 R2 — the backend chosen at init. Convolution ⟹ IRs, and
    ///        `ReverbParams` where a room has none; Parametric ⟹
    ///        `ReverbParams` only. Defaults Parametric before init.
    ReverbBackend reverbBackend() const { return m_reverbBackend; }
    /// @brief Asks the driver what reverb slot @a slot plays; None for a slot
    ///        there is not. For tests and debugging, not for every frame.
    ReverbSlotEffect reverbSlotEffect(int slot) const;

    /// @brief AX2 R4 — reverb master toggle (default on). When off, the
    ///        `ReverbSystem` gathers no zones, so the slot fades to dry and no
    ///        source carries a reverb send. A stored flag read each frame.
    void setReverbEnabled(bool enabled) { m_reverbEnabled = enabled; }
    bool isReverbEnabled() const        { return m_reverbEnabled; }

    /// @brief AX2 R4 — accessibility ceiling in [0, 1] on any zone's wet gain
    ///        (default 0.5, taming loud convolution IRs). `ReverbSystem` clamps
    ///        its target slot gain to this before slewing. Stored raw here;
    ///        `Settings::validate()` guarantees the [0, 1] range on load.
    void setReverbWetCap(float cap) { m_reverbWetCap = cap; }
    float reverbWetCap() const      { return m_reverbWetCap; }

    /// @brief AX2 R4 — allow the experimental convolution backend (default on).
    ///        Read once at `initialize()` to gate the `AL_SOFTX_convolution_effect`
    ///        probe: off forces the parametric backend. Because the backend is
    ///        selected once at init (a live effect-type swap is out of scope), a
    ///        runtime flip takes effect at the next launch — the boot-time
    ///        `forceLiveApply()` pushes the persisted value before init, so a
    ///        saved preference is always honoured.
    void setReverbConvolutionAllowed(bool allowed) { m_reverbConvolutionAllowed = allowed; }
    bool isReverbConvolutionAllowed() const         { return m_reverbConvolutionAllowed; }
    /// @brief AX2 R2 — decode an impulse-response WAV at @a path into a
    ///        dedicated AL buffer for the convolution backend, cached by path
    ///        in a 64 MB LRU pool (`ReverbIrPool`). Reuses the
    ///        `AudioClip` decoder + the `validatePath` sandbox; deliberately
    ///        skips the clip LRU cache and AX9 loudness (an IR is not a played
    ///        clip). A cache hit returns the existing buffer (promoted to MRU).
    ///        The buffer holds it at unit energy (`irAtUnitEnergy`), whatever
    ///        level the file was written at.
    ///        Returns 0 on sandbox rejection, decode failure, upload error, or
    ///        when the engine is unavailable. The returned buffer is NOT
    ///        attached — call `attachReverbIr` (R3 drives that per winning zone).
    ///        A path that was rejected or could not be decoded is remembered and
    ///        returns 0 at once until `flushBufferCache`,
    ///        `forgetFailedReverbIrLoads`, `setAssetRoot` or `setSandboxRoots`.
    unsigned int loadReverbIr(const std::string& path);
    /// @brief Forgets the IR paths that failed to load, so they are tried
    ///        again (a re-bake may have written them).
    void forgetFailedReverbIrLoads()
    {
        m_failedIrLoads.clear();
        m_irReads.clear();
    }
    /// @brief The folder the loaded scene's own bake lies in. IRs directly in
    ///        it may be read although it is outside the sandbox roots: a scene
    ///        opened from elsewhere brings its bake with it. Not when the
    ///        folder is a link: it could lead anywhere. Empty for none.
    void setSceneAcousticsDir(std::filesystem::path dir)
    {
        m_sceneAcousticsDir = std::move(dir);
    }
    /// @brief Whether the IR at @a path was rejected or could not be decoded
    ///        (see `loadReverbIr`).
    bool isReverbIrKnownToFail(const std::string& path) const
    {
        return m_failedIrLoads.count(path) != 0;
    }
    /// @brief `loadReverbIr` for a frame that must not wait: the file is read
    ///        and brought to rate and level on @a jobs, and only the upload,
    ///        well under a millisecond, is done here. Call it each frame until
    ///        it answers.
    /// @return The buffer; 0 while the file is being read (see
    ///         `isReadingReverbIr`), and where `loadReverbIr` returns 0.
    unsigned int requestReverbIr(const std::string& path, JobSystem& jobs);
    /// @brief Whether a request for the IR at @a path is still to be answered.
    bool isReadingReverbIr(const std::string& path) const;
    /// @brief Whether the workers have read every file asked for. Tests.
    bool reverbIrReadsDone() const;
    /// @brief Pools the IR at @a path ahead of use, in the same way, but only
    ///        if it fits under the pool's byte limit: a preload evicts none.
    /// @return False while it is being read: ask again next frame.
    bool preloadReverbIr(const std::string& path, JobSystem& jobs);
    /// @brief AX2 R2 — make reverb slot @a slot (any but `kPresetReverbSlot`)
    ///        play an IR buffer (from `loadReverbIr`). The driver prepares it
    ///        here and now, for about 1 ms per second of IR, so do it before
    ///        the room is needed and for one room a frame. No-op unless the convolution backend is
    ///        active and the slot is live. An attached IR is pinned — exempt
    ///        from LRU eviction (the extension forbids deleting an attached
    ///        buffer). Pass 0 to empty the slot, which then costs nothing.
    void attachReverbIr(int slot, unsigned int irBuffer);
    /// @brief AX2 R2 — the IR attached to reverb slot @a slot (0 = none).
    unsigned int attachedReverbIr(int slot) const;
    /// @brief How many IRs `attachReverbIr` has had the driver prepare.
    std::uint64_t reverbIrAttachCount() const { return m_reverbIrAttaches; }
    /// @brief AX2 R2 — resident IR-buffer count / their total PCM bytes.
    size_t reverbIrCount() const     { return m_reverbIrPool.count(); }
    size_t reverbIrPoolBytes() const { return m_reverbIrPool.bytes(); }
    /// @brief AX2 R2 — set the IR-pool byte ceiling; tightening evicts LRU-tail
    ///        IRs immediately (never an attached one). Default 64 MB
    ///        (`ReverbIrPool::kDefaultLimitBytes`).
    void   setReverbIrPoolLimitBytes(size_t bytes);
    size_t reverbIrPoolLimitBytes() const { return m_reverbIrPool.limitBytes(); }
    /// @}

    /// @brief AX4 S9 — master toggle for procedural (synthesised) audio:
    ///        footsteps + collision impacts. When off, `playSynth` early-returns
    ///        without synthesising or acquiring a source, muting all procedural
    ///        emission while leaving sample-based sound (and the Sfx bus gain)
    ///        untouched. Stored only — read at the top of `playSynth`.
    void setProceduralAudioEnabled(bool enabled) { m_proceduralAudioEnabled = enabled; }

    /// @brief Returns whether procedural audio is enabled (default true).
    bool isProceduralAudioEnabled() const { return m_proceduralAudioEnabled; }

    /// @brief AX4 S9 — force-enable impact audio for Default↔Default (untagged)
    ///        collisions, off by default so an unauthored scene of untagged
    ///        boxes stays quiet (design §8). Stored only — read by
    ///        `ImpactAudioSystem` when it decides whether to synthesise.
    void setEmitUntaggedCollisions(bool enabled) { m_emitUntaggedCollisions = enabled; }

    /// @brief Returns whether untagged-collision impacts are emitted (default false).
    bool emitUntaggedCollisions() const { return m_emitUntaggedCollisions; }

    /// @brief AX11 — device hot-swap policy: what to do when the OS default
    ///        playback device changes mid-session.
    ///
    /// `Notify` (default) fires the device-change listener so the UI can
    /// ask whether to switch; `Auto` swaps silently; `Off` ignores the
    /// change. Stored only — `pollAndHandleDeviceChange` reads it each frame.
    void setDeviceHotSwapMode(DeviceHotSwapMode mode) { m_deviceHotSwapMode = mode; }

    /// @brief Returns the current device hot-swap policy (default Notify).
    DeviceHotSwapMode getDeviceHotSwapMode() const { return m_deviceHotSwapMode; }

    /// @brief AX11 — listener fired on the main thread (from
    ///        `pollAndHandleDeviceChange`) when the default device changed
    ///        and the policy is `Notify`, or the open device was lost.
    ///        `AudioDeviceQuestion` asks the user and, on yes, calls
    ///        `reopenToDefaultDevice`. May be null (no-op).
    using DeviceChangeListener = std::function<void(AudioDeviceChange change)>;
    void setDeviceChangeListener(DeviceChangeListener listener)
    {
        m_deviceChangeListener = std::move(listener);
    }

    /// @brief AX11 — main-thread poll for a pending device change.
    ///
    /// Called once per frame at the top of `AudioSystem::update`. If the
    /// OpenAL event thread flagged a default-device change, this clears the
    /// flag and dispatches per `getDeviceHotSwapMode()`: `Off` → ignore;
    /// `Notify` → fire the device-change listener; `Auto` → reopen onto the
    /// new device + re-evaluate HRTF. It also reads ALC_CONNECTED, where the
    /// driver offers it, and hands a lost device to `onDeviceDisconnected`.
    /// When idle: that one query and one atomic exchange.
    ///
    /// @return true iff a device swap actually occurred this call.
    ///
    /// Under `Auto` it also tries a lost device again, at growing intervals.
    /// Opening one can take seconds, so a background job of @a workers first
    /// tries whether the default device opens; only then does this call reopen
    /// it. With no @a workers it does not try again.
    bool pollAndHandleDeviceChange(JobSystem* workers = nullptr);

    /// @brief AX11 — true while a device change detected by the event
    ///        thread is still awaiting a poll. Lets the UI badge a pending
    ///        change; tests assert the callback→main hand-off contract.
    bool isDeviceChangePending() const
    {
        return m_deviceChangePending.load(std::memory_order_acquire);
    }

    /// @brief AX11 — reopen the live device onto the system's default one
    ///        via `alcReopenDeviceSOFT`, keeping the context, sources and
    ///        buffers alive, then re-evaluate HRTF so `Auto` HRTF re-detects
    ///        headphones. No name is passed: the driver knows its default, and
    ///        the change event carries none. The `Notify` confirm path
    ///        calls this directly; a success also brings back a lost device.
    ///        A no-op returning false when no device is open, the reopen
    ///        extension is absent or the system has no device to offer. The
    ///        HRTF status listener fires either way, so the Settings UI
    ///        reflects the change.
    bool reopenToDefaultDevice();

    /// @brief Whether sound already goes to the system's default device: that
    ///        is the open one, it is connected and it takes sound. The last is
    ///        seen from its clock, since a sound server that stopped may leave
    ///        the device "connected". Asks the driver for the list of devices,
    ///        so call it for a request of the user's, not every frame.
    bool playsOnDefaultDevice() const;

    /// @brief Whether a worker is now trying to open the default device for
    ///        `Auto`. A reopen would stop this thread until it is done.
    bool isDeviceProbeRunning() const
    {
        return m_deviceProbe
            && m_deviceProbe->state.load(std::memory_order_acquire) == DeviceProbe::State::Running;
    }

    /// @brief Whether `initialize` found a device. Without one nothing can be
    ///        reopened: the program must start again.
    bool isDeviceOpen() const { return m_device != nullptr; }

    /// @brief Whether the last `reopenToDefaultDevice` failed because the
    ///        system had no device to open.
    bool noDeviceFound() const { return m_noDeviceFound; }

    /// @brief Replaces the `alcReopenDeviceSOFT` call with @a reopen, which
    ///        gets the device name the driver would get (null = its default)
    ///        and returns whether it opened. For tests; empty restores the
    ///        driver's.
    using DeviceReopenCall = std::function<bool(const char* deviceName)>;
    void setDeviceReopenCall(DeviceReopenCall reopen)
    {
        m_deviceReopenCall = std::move(reopen);
    }

    /// @brief AX11 — records a default-device change. Normally invoked on
    ///        OpenAL's internal event thread via the engine's event
    ///        trampoline; public for headless testing. Does the minimum
    ///        safe on a foreign thread: sets the atomic pending flag. No ALC
    ///        calls, no other engine state, no allocation.
    void onDeviceChanged();

    /// @brief Handles the loss of the open device (ALC_CONNECTED read false;
    ///        `pollAndHandleDeviceChange` calls it, and tests do). Under the
    ///        `Auto` policy it reopens onto the driver default; otherwise, or
    ///        when that fails, it logs an error and the engine becomes
    ///        unavailable. Under `Notify` it then fires the device-change
    ///        listener with `AudioDeviceChange::Lost`. The device
    ///        stays open, so `reopenToDefaultDevice`, or a later default-device
    ///        change under `Auto`, brings audio back. Under `Auto` the poll
    ///        also tries again by itself, since a replugged device need not
    ///        raise a change. Main thread only.
    /// @return true iff the device was reopened.
    bool onDeviceDisconnected();

    /// @brief Replaces the ALC_CONNECTED read in `pollAndHandleDeviceChange`
    ///        with @a query (true = connected). Tests use it to unplug a
    ///        device the null backend cannot lose. Empty restores the driver's.
    using DeviceConnectedQuery = std::function<bool()>;
    void setDeviceConnectedQuery(DeviceConnectedQuery query)
    {
        m_deviceConnectedQuery = std::move(query);
    }

    /// @brief Replaces the worker's test of whether the default device opens.
    ///        For tests; empty restores the driver's. @a probe runs on a worker.
    using DeviceProbeCall = std::function<bool()>;
    void setDeviceProbeCall(DeviceProbeCall probe) { m_deviceProbeCall = std::move(probe); }

    /// @brief Replaces the clock that times the tries at a lost device. For tests.
    using RetryClock = std::function<std::chrono::steady_clock::time_point()>;
    void setRetryClock(RetryClock clock) { m_retryClock = std::move(clock); }

    /// @brief Queries the driver's current HRTF state.
    ///
    /// Reports what the driver actually decided after the last
    /// device reset. A `Forced` mode may still end up `Denied` if
    /// the output format doesn't support HRTF.
    HrtfStatus getHrtfStatus() const;

    /// @brief Enumerates the HRTF datasets the driver can offer.
    ///
    /// Empty if the extension is unavailable or the driver ships no
    /// datasets. Order is driver-defined; index 0 is the default
    /// `preferredDataset` target when the user hasn't picked one.
    std::vector<std::string> getAvailableHrtfDatasets() const;

    /// @brief Phase 10.9 Slice 2 P8 — hook invoked every time the
    ///        engine applies HRTF settings to the driver, i.e. from
    ///        `setHrtfMode`, `setHrtfDataset`, and from `initialize()`
    ///        once the context is live.
    ///
    /// The payload carries the engine's stored request alongside the
    /// driver's resolved status, so a listener can render
    /// "Requested: Forced / Actual: Denied (UnsupportedFormat)" from
    /// a single call — no extra `getHrtfStatus()` round-trip needed.
    ///
    /// Mirrors the `CaptionAnnouncer` pattern: fires even on an
    /// uninitialized engine (`actualStatus = Unknown`) so the
    /// Settings UI can reflect a user's pre-init mode choice the
    /// same way as a post-init device-reset outcome.
    using HrtfStatusListener = std::function<void(const HrtfStatusEvent&)>;
    void setHrtfStatusListener(HrtfStatusListener listener)
    {
        m_hrtfStatusListener = std::move(listener);
    }

    /// @brief Stops all playing sources. Frees the engine's own playbacks;
    ///        a source a caller holds from acquireSource stays held.
    void stopAll();

    /// @brief Checks if audio is available (device opened successfully).
    bool isAvailable() const { return m_available; }

private:
    // 3D_E-0869 — the one start-a-sound sequence. Every `playSound*` and
    // `playSynth` goes through `beginPlayback`, so state a pooled source kept
    // from its last sound (velocity, gain, looping) is reset in one place.

    /// @brief The shared front of the file-backed `playSound*` calls:
    ///        announces the caption, loads the clip, claims a source and
    ///        calls `beginPlayback` with the clip's loudness makeup.
    /// @param distanceGain How much of it reaches the listener, from 0 to 1.
    /// @return The source, not yet positioned or playing; 0 when the sound
    ///         cannot start.
    unsigned int prepareFilePlayback(const std::string& filePath, float volume,
                                     bool loop, AudioBus bus, SoundPriority priority,
                                     CaptionCue caption, float distanceGain);

    /// @brief How much of a sound at @a position reaches the listener, from 0
    ///        to 1, under the engine-wide distance model.
    float distanceGainAt(const glm::vec3& position, const AttenuationParams& params) const;

    /// @brief Records a voice placed in the world (position and attenuation,
    ///        under the engine-wide model) for the eviction score.
    void recordPlacement(unsigned int source, const glm::vec3& position,
                         const AttenuationParams& params);

    /// @brief Records the source's mix, attaches @a buffer and resets the
    ///        source: gain from the mixer, looping, velocity zero. The
    ///        caller sets position and attenuation, then plays it.
    /// @param volume The caller's volume before @a makeup is folded in.
    /// @return The gain the source starts at.
    float beginPlayback(unsigned int source, unsigned int buffer, AudioBus bus,
                        float volume, float makeup, SoundPriority priority, bool loop);

    struct IrReadInFlight
    {
        std::shared_ptr<ReverbIrRead> read;
        std::uint64_t lastAsked = 0;  ///< m_irRequests at the latest request for it.
    };
    /// The IR files that workers read, by the caller's path, from the request
    /// until its answer is taken or long not asked for.
    std::unordered_map<std::string, IrReadInFlight> m_irReads;
    std::uint64_t m_irRequests = 0;  ///< How often an IR was asked for.

    struct IrRequest
    {
        unsigned int buffer = 0;
        bool settled = false;  ///< Pooled, failed or too big: nothing more comes.
    };
    /// @brief `requestReverbIr`, except that a new IR which would take the
    ///        pool past @a budgetBytes is not uploaded.
    IrRequest requestReverbIrWithin(const std::string& path, JobSystem& jobs, size_t budgetBytes);

    /// @brief The checked path to read the IR at @a path from; empty when it is
    ///        pooled, rejected, known to fail or there is no sound.
    std::string reverbIrPathToRead(const std::string& path);

    /// @brief The buffer of a pooled IR, or 0. Marks it as used just now.
    unsigned int pooledReverbIr(const std::string& path);

    /// @brief Uploads what was read of @a path into the pool; an empty @a ir is
    ///        remembered as failed. One that would take the pool past
    ///        @a budgetBytes is not uploaded, and not remembered.
    /// @return The buffer, or 0.
    unsigned int poolReverbIr(const std::string& path, const std::optional<ReverbIrSamples>& ir,
                              size_t budgetBytes);

    /// @brief The open device's sample rate in Hz; 0 when it does not say.
    std::uint32_t deviceSampleRate() const;

    ALCdevice* m_device = nullptr;
    ALCcontext* m_context = nullptr;
    bool m_available = false;
    AttenuationModel m_distanceModel = AttenuationModel::InverseDistance;
    DopplerParams m_doppler{};
    glm::vec3 m_listenerVelocity{0.0f};
    /// Last position given to `updateListener`; the eviction score measures
    /// each voice's distance from it.
    glm::vec3 m_listenerPosition{0.0f};
    HrtfSettings m_hrtf{};
    AudioOutputLayout m_outputLayout = AudioOutputLayout::Auto;  ///< AX8 speaker layout.

    // ALC_SOFT_HRTF extension function pointers, loaded via
    // alcGetProcAddress after the device is open. Null when the
    // extension is unavailable — every HRTF call short-circuits.
    void* m_alcResetDeviceSOFT = nullptr;
    void* m_alcGetStringiSOFT  = nullptr;

    // AX6 — ALC_EXT_EFX low-pass filter. Function pointers loaded via
    // alGetProcAddress in initialize(); `m_lowPassFilter` is a single
    // reusable AL_FILTER_LOWPASS object whose AL_LOWPASS_GAINHF is
    // rewritten and re-bound (AL_DIRECT_FILTER) per spatial source each
    // frame in applySourceState. Null pointers / a 0 filter mean the
    // extension is absent — the low-pass path is a silent no-op and the
    // engine degrades to gain-only attenuation (pre-AX6 behaviour).
    void*        m_alGenFilters    = nullptr;
    void*        m_alDeleteFilters = nullptr;
    void*        m_alFilteri       = nullptr;
    void*        m_alFilterf       = nullptr;
    unsigned int m_lowPassFilter   = 0;

    // AX2 R1 — ALC_EXT_EFX auxiliary effect slots + one AL_EFFECT_REVERB
    // effect object for room reverb. Entry points load via
    // alGetProcAddress inside the same ALC_EXT_EFX gate as the AX6 filter.
    // A null proc / 0 slot / 0 aux-sends means reverb is unavailable — the
    // AL_AUXILIARY_SEND_FILTER path in applySourceState is a silent no-op and
    // every source stays dry (pre-AX2 behaviour). Slot
    // kPresetReverbSlot plays the AL_EFFECT_REVERB one; the others play IRs
    // through the native convolution effect (R2) and exist only when the
    // experimental extension is present.
    void*        m_alGenAuxiliaryEffectSlots    = nullptr;
    void*        m_alDeleteAuxiliaryEffectSlots = nullptr;
    void*        m_alAuxiliaryEffectSloti       = nullptr;
    void*        m_alAuxiliaryEffectSlotf       = nullptr;
    void*        m_alGenEffects                 = nullptr;
    void*        m_alDeleteEffects              = nullptr;
    void*        m_alEffecti                    = nullptr;
    void*        m_alEffectf                    = nullptr;
    std::array<unsigned int, kReverbSlots> m_reverbSlots{};    ///< 0 = no such slot.
    std::array<unsigned int, kReverbSlots> m_attachedIrs{};    ///< IR buffer in each; 0 = none.
    std::array<float, kReverbSlots>        m_reverbWetGains{}; ///< Slot gain [0,1]; 0 = dry.
    std::array<int, 2>                     m_reverbSends{{-1, -1}};  ///< See setReverbSends.
    std::vector<ReverbRegion>              m_reverbRegions;
    std::uint64_t                          m_reverbIrAttaches = 0;
    unsigned int m_reverbEffect = 0;       ///< AL_EFFECT_REVERB.
    unsigned int m_convolutionEffect = 0;  ///< Convolution backend only.
    std::optional<ReverbParams> m_lastReverbParams;  ///< Last set pushed to m_reverbEffect.
    std::uint64_t m_reverbParamPushes = 0;
    int          m_maxAuxSends   = 0;     ///< ALC_MAX_AUXILIARY_SENDS probe.
    ReverbBackend m_reverbBackend = ReverbBackend::Parametric;  ///< AX2 R2 backend.
    bool          m_reverbEnabled  = true;   ///< AX2 R4 master toggle (read by ReverbSystem).
    float         m_reverbWetCap   = 0.5f;   ///< AX2 R4 wet-gain ceiling [0,1].
    bool          m_reverbConvolutionAllowed = true;  ///< AX2 R4 init-time backend gate.

    // AX2 R2 — convolution IR pool: an LRU, byte-bounded store of decoded IR
    // buffers (device-free bookkeeping in `ReverbIrPool`; this class performs
    // the alGenBuffers/alDeleteBuffers around it and pins the attached IRs so the
    // extension's "don't delete an attached buffer" rule holds — design §4.1/§7).
    ReverbIrPool m_reverbIrPool;
    bool         m_airAbsorptionEnabled = true;  ///< AX6 master toggle (read by AudioSystem).
    bool         m_lodEnabled           = true;  ///< AX5 LOD-ladder toggle (read by AudioSystem).
    bool         m_proceduralAudioEnabled = true;  ///< AX4 S9 master procedural-audio toggle (gates playSynth).
    bool         m_emitUntaggedCollisions = false; ///< AX4 S9 Default↔Default impact gate (read by ImpactAudioSystem).
    bool         m_occlusionEnabled       = true;   ///< AX1 occlusion master toggle (read by AudioOcclusionSystem).
    int          m_occlusionRayCount      = 8;      ///< AX1 rays/source [1,16].
    float        m_occlusionMaxDistance   = 40.0f;  ///< AX1 cull radius (m).
    float        m_occlusionSourceRadius  = 0.5f;   ///< AX1 sample-sphere radius (m).

    // AX11 — audio device hot-swap. `m_alcReopenDeviceSOFT` is the per-device
    // `ALC_SOFT_reopen_device` entry point; the two event pointers are the
    // device-independent `ALC_SOFT_system_events` controls. Null pointers ⟹
    // the OpenAL Soft build lacks the extension and hot-swap silently
    // disables (logged once at init). `m_deviceEventsActive` records whether
    // the global event callback was registered, so `shutdown` deregisters it
    // before the engine dies (the callback runs on OpenAL's own thread).
    void* m_alcReopenDeviceSOFT  = nullptr;
    void* m_alcEventControlSOFT  = nullptr;
    void* m_alcEventCallbackSOFT = nullptr;
    bool  m_deviceEventsActive   = false;
    bool  m_disconnectExtPresent = false;  ///< ALC_EXT_disconnect: ALC_CONNECTED can be polled.
    DeviceHotSwapMode    m_deviceHotSwapMode = DeviceHotSwapMode::Notify;
    DeviceChangeListener m_deviceChangeListener;  ///< Notify-path UI hook (may be empty).
    DeviceConnectedQuery m_deviceConnectedQuery;  ///< Test override of the ALC_CONNECTED read.
    DeviceReopenCall     m_deviceReopenCall;      ///< Test override of the reopen call.
    std::atomic<bool>    m_deviceChangePending{false};  ///< set by event thread, cleared by poll.

    bool  m_deviceLost = false;  ///< The open device was lost and is not back.
    std::chrono::milliseconds m_reopenRetryDelay{0};  ///< The wait before the next try.
    std::chrono::steady_clock::time_point m_nextReopenRetry{};
    RetryClock      m_retryClock = [] { return std::chrono::steady_clock::now(); };
    DeviceProbeCall m_deviceProbeCall;  ///< Test override of defaultDeviceOpens.

    /// @brief A worker's answer to whether the default device opens.
    ///
    /// While one runs, OpenAL Soft holds a lock that closing the engine needs
    /// too: quitting then waits for the driver, for ever if that never answers.
    /// OpenAL has no way to break off an open.
    struct DeviceProbe
    {
        enum class State { Queued, Running, Done, Dropped };
        std::atomic<State> state{State::Queued};
        bool opens = false;  ///< Read only once `Done`.
    };
    std::shared_ptr<DeviceProbe> m_deviceProbe;  ///< The one asked for; null for none.

    /// @brief Takes back a probe no worker has begun; leaves a running one.
    void dropQueuedProbe();

    /// @brief Sets when a lost device is next tried, `delay` from now.
    void scheduleReopenRetry(std::chrono::milliseconds delay);

    /// @brief One step of the tries at a lost device: starts a probe when one
    ///        is due, or acts on the answer of the last.
    /// @return true iff the device was reopened.
    bool advanceReopenRetry(JobSystem* workers);

    bool  m_noDeviceFound = false;  ///< See noDeviceFound().
    void* m_alcGetInteger64vSOFT = nullptr;  ///< ALC_SOFT_device_clock; may be null.

    /// @brief The device clock at one moment, for deviceClockRuns().
    struct ClockSample
    {
        std::int64_t deviceNanoseconds = 0;
        std::chrono::steady_clock::time_point takenAt{};
        bool moved = true;  ///< Since the sample before it.
    };
    ClockSample m_clockSample;

    /// @brief Whether the open device reads connected.
    bool isDeviceConnected() const;

    /// @brief The open device's clock in nanoseconds, which counts the sound it
    ///        took; empty when the driver has none.
    std::optional<std::int64_t> deviceClock() const;

    /// @brief Takes a clock sample when the last one is old enough.
    void sampleDeviceClock();

    /// @brief Whether the device has taken sound in the last moments.
    bool deviceClockRuns() const;

    /// @brief Applies `m_hrtf` to the device via `alcResetDeviceSOFT`.
    ///        Called from `initialize()` and whenever the settings
    ///        change. Silent no-op if the extension is unavailable.
    void applyHrtfSettings();

    /// @brief Tells the HRTF status listener, if any, what is in force.
    void notifyHrtfStatus();

    /// @brief Whether the system's default device can be opened now. Any thread.
    ///        While it opens one, OpenAL Soft makes other ALC calls wait, so
    ///        the main thread makes none while the device is lost.
    ///        `alcReopenDeviceSOFT` must not be tried without: when it fails it
    ///        restarts the old stream, and with a sound server that has gone
    ///        that waits for ever.
    static bool defaultDeviceOpens();

    // Source pool. Using uint8_t rather than bool because std::vector<bool>
    // is a specialized proxy-reference container (not a true std::vector)
    // and on GCC 15 its resize() triggers a -Warray-bounds false positive
    // in libstdc++ stl_bvector.h.
    std::vector<unsigned int> m_sourcePool;
    std::vector<uint8_t> m_sourceInUse;
    /// 3D_E-0739 — ticket of the grant holding each slot (0 = free),
    /// parallel to m_sourcePool. m_nextTicket never repeats a value.
    std::vector<std::uint64_t> m_sourceTicket;
    std::uint64_t m_nextTicket = 1;
    bool m_strikeDropLogged = false;  ///< One line in the log says it all.

    // Phase 10.7 slice A2 / Phase 10.9 P7 — per-source mixer metadata.
    // Keyed by OpenAL source ID, populated by every `playSound*` that
    // acquires a source and cleared by `releaseSource`. The
    // per-frame `updateGains()` sweep reads this map + the
    // published mixer snapshot to re-upload `AL_GAIN`. Priority +
    // startTime drive the voice-eviction scoring when the pool is
    // exhausted.
    struct SourceMix
    {
        AudioBus      bus          = AudioBus::Sfx;
        float         sourceVolume = 1.0f;
        SoundPriority priority     = SoundPriority::Normal;
        std::chrono::steady_clock::time_point startTime{};
        /// 3D_E-S0016 — the clip's loudness makeup, already folded into
        /// `sourceVolume`; `setSourceVolume` applies it again.
        float         makeup       = 1.0f;
        /// What the eviction score needs to tell a voice the listener can
        /// hear from a faint one: where a positioned voice is and the curve
        /// OpenAL attenuates it with. A voice not positioned in the world
        /// has no distance attenuation.
        bool             positioned    = false;
        glm::vec3        position{0.0f};
        AttenuationModel model         = AttenuationModel::InverseDistance;
        AttenuationParams attenuation{};
        /// Set by `applySourceState`: the voice is driven by a component,
        /// whose composed state owns its gain and curve. `updateGains` and
        /// `setDistanceModel` leave it alone, and eviction scores
        /// `audibleGain` (occlusion, volume, LOD tier and the editor's
        /// per-source mute, but no bus or per-source solo) in place of the
        /// bus/volume mix.
        bool             componentDriven = false;
        float            audibleGain     = 1.0f;
        /// `audibleGain` before ducking, for `busesWithLivePlayback`.
        float            unduckedGain    = 1.0f;
        /// How loud the samples themselves are: below 1 for a synthesised
        /// strike, whose level is baked into them.
        float            contentGain     = 1.0f;
        /// Whether it is a synthesised strike (see `VoiceCandidate::replaceable`).
        bool             strike          = false;
        bool             looping         = false;
        /// Whether `applyReverbSends` last fed it to a reverb slot.
        bool             inReverb        = false;
        /// Held by `setWorldPaused`, or started while the world was paused.
        bool             heldByPause     = false;
    };
    std::unordered_map<unsigned int, SourceMix> m_livePlaybacks;

    /// @brief The gain OpenAL's distance curve gives a playback; 1 for one
    ///        not placed in the world.
    float distanceGainOf(const SourceMix& mix) const;
    bool m_worldPaused = false;

    /// @brief Starts a source `beginPlayback` prepared, or holds it when the
    ///        world is paused and it is a sound of the world.
    void startPlayback(unsigned int source);
    /// The engine-owned mixer, read with no lock (see `setMixerSnapshot`).
    /// `nullptr` means "no snapshot published yet" and the reader uses a
    /// function-local default-constructed `AudioMixer`.
    const AudioMixer* m_mixerSnapshot = nullptr;

    /// @brief Returns the current mixer (the snapshot pointer if set, or
    /// a default all-1 mixer if `setMixerSnapshot(nullptr)` was the most
    /// recent call).
    const AudioMixer& currentMixer() const
    {
        static const AudioMixer kDefault{};
        return m_mixerSnapshot ? *m_mixerSnapshot : kDefault;
    }
    float      m_duckingSnapshot = 1.0f;  ///< Phase 10.9 P3 global manual duck (1.0 = no duck).

    /// @brief AX13 — per-target-bus duck from the side-chain router.
    ///        Multiplied on top of `m_duckingSnapshot` per source bus.
    std::array<float, AudioBusCount> m_busDuckSnapshot{
        {1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f}};

    /// @brief AX13 — effective per-bus duck: global manual × router bus.
    float effectiveDuck(AudioBus bus) const
    {
        return m_duckingSnapshot
             * m_busDuckSnapshot[static_cast<std::size_t>(bus)];
    }

    CaptionAnnouncer m_captionAnnouncer;  ///< Phase 10.9 P4 caption hook (may be empty).

    /// @brief Phase 10.9 Slice 2 P8 — HRTF status-change listener.
    ///        Fired from `applyHrtfSettings()` once per invocation;
    ///        may be null (no-op) when no UI is attached.
    HrtfStatusListener m_hrtfStatusListener;

    // Buffer cache (path -> OpenAL buffer ID).
    // Phase 10.9 Slice 8 W8: parallel `m_bufferOrder` list maintains
    // LRU-recency (front = MRU). `loadBuffer` splices on hit and
    // push_fronts + evicts on insert.
    std::unordered_map<std::string, unsigned int> m_bufferCache;
    std::list<std::string> m_bufferOrder;
    size_t m_bufferCacheLimit = kDefaultBufferCacheLimit;
    std::unordered_map<std::string, size_t> m_bufferBytes;  ///< PCM bytes per cached path
    size_t m_bufferCacheBytes = 0;                          ///< Sum of m_bufferBytes

    /// @brief AX9 — per-clip integrated loudness (LUFS), keyed by the same
    ///        path as `m_bufferCache` and evicted alongside it. Stores the
    ///        intrinsic measured loudness (not a makeup gain) so a target
    ///        change recomputes makeup with no re-measure. Default target
    ///        −16 LUFS (game norm); makeup application enabled by default.
    std::unordered_map<std::string, float> m_loudnessLufs;
    bool  m_loudnessEnabled    = true;
    float m_loudnessTargetLufs = -16.0f;

    /// @brief Phase 10.9 Slice 5 D11 — sandbox roots; populated paths
    ///        force `loadBuffer` to reject paths that don't lie inside
    ///        any of them. Empty = sandbox disabled.
    std::vector<std::filesystem::path> m_sandboxRoots;

    /// @brief Asset root relative clip paths resolve against; empty = as given.
    std::filesystem::path m_assetRoot;

    /// @brief Caller paths whose clip or IR load failed, so a caller that
    ///        retries (an auto-play source each frame) costs no disk work and
    ///        no repeated log lines.
    std::unordered_set<std::string> m_failedClipLoads;
    std::unordered_set<std::string> m_failedIrLoads;
    std::filesystem::path m_sceneAcousticsDir;  ///< See setSceneAcousticsDir.

    void forgetFailedLoads()
    {
        m_failedClipLoads.clear();
        m_failedIrLoads.clear();
    }

    /// @brief One prefetch's result, shared by the main thread and the
    ///        worker and guarded by `mutex`. `done` stays false until the
    ///        decode has finished (or was skipped because `cancelled`).
    struct PrefetchJob
    {
        std::mutex mutex;
        bool done = false;
        bool cancelled = false;
        std::optional<AudioClip> clip;
        float lufs = 0.0f;
    };

    /// @brief A queued prefetch and the file's size and modification time
    ///        when it was queued.
    struct PrefetchedClip
    {
        std::shared_ptr<PrefetchJob> job;
        std::filesystem::file_time_type writeTime{};
        std::uintmax_t fileBytes = 0;
        size_t decodedBytes = 0;    ///< Expected, until `sizeIsActual`.
        bool sizeIsActual = false;  ///< The decode was seen to have finished.
    };

    /// @brief A prefetched clip ready to upload, with its integrated loudness.
    struct PrefetchedDecode
    {
        AudioClip clip;
        float lufs = 0.0f;
    };

    /// @brief Prefetches keyed by the caller's path, like `m_bufferCache`.
    std::unordered_map<std::string, PrefetchedClip> m_prefetchedClips;
    size_t m_prefetchByteBudget = kBufferCacheByteBudget;

    /// @brief Removes `filePath`'s prefetch and returns its clip when the
    ///        decode has finished, succeeded and the file is unchanged.
    std::optional<PrefetchedDecode> takePrefetchedClip(const std::string& filePath,
                                                       const std::string& safePath);

    /// @brief Bytes the prefetched clips hold, or are expected to once decoded.
    size_t prefetchedBytes() const;

    /// @brief Counts the real size of each decode that has finished since the
    ///        last call, and drops those that take the total past the budget.
    void settlePrefetchedClips();

    /// @brief Cancels every queued prefetch and forgets them all.
    void dropPrefetchedClips();

    /// @brief Validates @a filePath against `m_sandboxRoots`; returns
    ///        the canonical path (or @a filePath unchanged when the
    ///        sandbox is disabled), or empty string on rejection.
    std::string validatePath(const std::string& filePath) const;

    // -- Procedural material-aware audio (AX4 S5) -------------------------
    //
    // `m_synthBank` holds the per-material synthesis params (loaded from JSON,
    // built-in thud fallback). `m_synthRng` varies the strikes (§5c). It is
    // seeded afresh from the strike's number, so a strike that finds no voice
    // leaves the later ones as they were; footstep emitters (S6) own their own
    // generators. `m_synthBuffers` maps an OpenAL
    // source ID to a dedicated synth buffer, generated once on that slot's first
    // synth use and refilled per strike — never per-strike `alGenBuffers`, and
    // never overwritten while attached to a playing source (acquireSource only
    // hands back a slot whose prior buffer was already detached via AL_BUFFER,0).
    // This realises the design's "32-buffer ring, one per source slot" as a
    // source-keyed association. `m_synthScratch` is the reused float→int16 PCM
    // staging buffer (no per-strike heap churn).
    Procedural::MaterialSoundBank m_synthBank;
    std::mt19937 m_synthRng;
    std::uint32_t m_synthStrikes = 0;    ///< Strikes asked for, with a voice or not.
    std::uint64_t m_synthesisCount = 0;
    std::unordered_map<unsigned int, unsigned int> m_synthBuffers;
    std::vector<std::int16_t> m_synthScratch;

    // AX12 — editor spectrum/waveform viewer tap. Active only while the Debug
    // tab is shown; producers (synth here, music player elsewhere) push a
    // normalized-float copy of what they generate. `m_mixMonitorScratch` is the
    // reused int16→float staging buffer (no per-strike heap churn).
    AudioMixMonitor          m_mixMonitor;
    std::vector<float>       m_mixMonitorScratch;

    /// @brief Reclaims finished sources back to the pool.
    void reclaimFinishedSources();

    /// @brief Marks the first free pooled source in use and clears what
    ///        `applySourceState` may have left on it: pitch, the low-pass
    ///        filter, the reverb send and whether its buffer is spatialised.
    /// @return The source, or 0 when every source is in use.
    unsigned int claimFreeSource(bool forStrike);

    /// @brief Where in the pool a source is free: one of the strikes' own
    ///        (`STRIKE_SOURCES`, at the end) only for a strike.
    std::optional<std::size_t> freeSourceIndex(bool forStrike) const;

    /// @brief Whether @a source is one that only strikes may have.
    bool isStrikesOwn(unsigned int source) const;

    /// @brief The playing source that the incoming sound may take over (see
    ///        `acquireSource`), or 0 when there is none.
    unsigned int findSourceToEvict(SoundPriority incomingPriority, float incomingGain,
                                   bool incomingIsStrike) const;

    /// @brief Pops LRU-tail entries from `m_bufferCache` (with
    ///        `alDeleteBuffers`) while its size exceeds `m_bufferCacheLimit`
    ///        or its bytes exceed `kBufferCacheByteBudget`, skipping a buffer a pooled source
    ///        still holds. Called automatically after every
    ///        `loadBuffer` insert and from `setBufferCacheLimit`.
    /// @param keepNewest Keep the most recently used entry even over the limit.
    void enforceBufferCacheLimit(bool keepNewest = false);

    /// @brief Frees the buffer cached for `*orderIt` and drops its cache,
    ///        byte and loudness entries, moving @p orderIt to the next entry.
    ///        Keeps all of it, and returns false, while a pooled source still
    ///        holds the buffer.
    bool tryEvictCached(std::list<std::string>::iterator& orderIt);

    /// @brief True when any pooled source has @p buffer attached.
    bool isBufferAttached(unsigned int buffer) const;

    /// @brief Deletes a reverb effect object and zeroes @a effect; 0 is none.
    void deleteReverbEffect(unsigned int& effect);
    /// @brief Makes reverb slot @a slot play @a effect, in place of its last one.
    void attachReverbEffect(int slot, unsigned int effect);
    /// @brief Creates the IR slots beside the preset's; none on refusal.
    /// @return Whether every slot was made.
    bool createIrSlots();
    /// @brief Deletes the reverb slots, which no source may still feed.
    void deleteReverbSlots();
    /// @brief Feeds @a source to the current reverb sends, or to none.
    void applyReverbSends(unsigned int source, bool inReverb);
    /// @brief The same for one the engine places itself, by where it is.
    void applyRegionReverb(unsigned int source, SourceMix& mix);

    /// @brief AX2 R2 — deletes the evicted IR buffer IDs a pool operation
    ///        returned, then logs if the pool still exceeds its cap because the
    ///        only survivors are the pinned + MRU-front IRs (Rule 5 — no silent
    ///        caps). Central so both load and limit-change paths behave alike.
    void reapEvictedReverbIrs(const std::vector<unsigned int>& evicted);
};

} // namespace Vestige
