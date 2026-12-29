// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file audio_engine.cpp
/// @brief AudioEngine implementation — OpenAL device, source pool, buffer cache.
#include "audio/audio_engine.h"
#include "audio/audio_source_state.h"
#include "audio/procedural/audio_curves.h"
#include "core/logger.h"
#include "utils/path_sandbox.h"
#include "utils/asset_path.h"

#include <AL/al.h>
#include <AL/alc.h>
#include <AL/alext.h>
#include <AL/efx.h>

#include "core/job_system.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <memory>
#include <string_view>

namespace Vestige
{

namespace
{

/// @brief AX11 — OpenAL `ALC_SOFT_system_events` callback trampoline.
///
/// Runs on OpenAL's internal event thread. Forwards a default-*playback*-
/// device change to `AudioEngine::onDeviceChanged` via @p userParam (the
/// engine `this`). Ignores every other event type / device type, and the
/// message: it is a sentence for a person ("Default playback device changed:
/// ..."), and opening a device by that name fails. The minimal-work-on-a-
/// foreign-thread contract lives in `onDeviceChanged`.
void ALC_APIENTRY deviceEventTrampoline(ALCenum eventType, ALCenum deviceType,
                                        ALCdevice* /*device*/, ALCsizei /*length*/,
                                        const ALCchar* /*message*/, void* userParam) noexcept
{
    if (eventType != ALC_EVENT_TYPE_DEFAULT_DEVICE_CHANGED_SOFT
        || deviceType != ALC_PLAYBACK_DEVICE_SOFT)
    {
        return;
    }
    auto* self = static_cast<AudioEngine*>(userParam);
    if (self == nullptr)
    {
        return;
    }
    self->onDeviceChanged();
}

/// Integrated loudness (LUFS) of a decoded clip, as loadBuffer stores it.
float clipLoudnessLufs(const AudioClip& clip)
{
    return integratedLoudnessLufs(clip.getSamples().data(),
                                  static_cast<std::size_t>(clip.getFrameCount()),
                                  static_cast<int>(clip.getChannels()),
                                  static_cast<int>(clip.getSampleRate()));
}

} // namespace

AudioEngine::AudioEngine() = default;

AudioEngine::~AudioEngine()
{
    shutdown();
}

bool AudioEngine::initialize()
{
    // Open default audio device
    m_device = alcOpenDevice(nullptr);
    if (!m_device)
    {
        Logger::warning("[AudioEngine] No audio device found — audio unavailable");
        m_available = false;
        return false;
    }

    // Create context
    m_context = alcCreateContext(m_device, nullptr);
    if (!m_context || !alcMakeContextCurrent(m_context))
    {
        Logger::warning("[AudioEngine] Failed to create OpenAL context");
        if (m_context)
        {
            alcDestroyContext(m_context);
            m_context = nullptr;
        }
        alcCloseDevice(m_device);
        m_device = nullptr;
        m_available = false;
        return false;
    }

    // Preallocate source pool
    constexpr int POOL_SIZE = MAX_SOURCES + STRIKE_SOURCES;
    m_sourcePool.resize(POOL_SIZE);
    m_sourceInUse.assign(POOL_SIZE, 0u);
    m_sourceTicket.assign(POOL_SIZE, 0u);
    alGenSources(POOL_SIZE, m_sourcePool.data());

    ALenum err = alGetError();
    if (err != AL_NO_ERROR)
    {
        // With no sources nothing can play, so run without sound as with no
        // device, rather than warn on every play.
        Logger::error("[AudioEngine] Failed to allocate the source pool — audio unavailable");
        m_sourcePool.clear();
        m_sourceInUse.clear();
        m_sourceTicket.clear();
        alcMakeContextCurrent(nullptr);
        alcDestroyContext(m_context);
        m_context = nullptr;
        alcCloseDevice(m_device);
        m_device = nullptr;
        m_available = false;
        return false;
    }

    // Set default distance model. Keep in sync with m_distanceModel so
    // setDistanceModel() + getDistanceModel() report truth even if the
    // caller never explicitly set it.
    alDistanceModel(static_cast<ALenum>(alDistanceModelFor(m_distanceModel)));
    // 3D_E-1057 — let each source carry its own curve (AL_EXT_source_distance_model,
    // in OpenAL Soft); applySourceState sets it from the component.
    alEnable(AL_SOURCE_DISTANCE_MODEL);

    // Push Doppler defaults so OpenAL's native shift (the only one that
    // plays; computeDopplerPitchRatio is a reference the tests check it
    // against) uses the engine's parameters from the first frame.
    //
    // AUDIT Au2 — clamp speedOfSound > 0 at the init push. OpenAL rejects
    // `alSpeedOfSound(0)` and silently keeps its internal default (343.3),
    // which would leave OpenAL and the reference `computeDopplerPitchRatio`
    // disagreeing on the first frame if a caller default-constructed a
    // zero `DopplerParams` and assigned it via `setDopplerParams`. Mirror
    // the existing setter clamp here.
    if (m_doppler.speedOfSound <= 0.0f)
    {
        m_doppler.speedOfSound = 1e-3f;
    }
    alDopplerFactor(m_doppler.dopplerFactor);
    alSpeedOfSound(m_doppler.speedOfSound);

    // Load ALC_SOFT_HRTF extension entry points. `alcIsExtensionPresent`
    // gates the lookup so drivers without the extension simply leave
    // the pointers null and every HRTF method short-circuits.
    if (alcIsExtensionPresent(m_device, "ALC_SOFT_HRTF") == ALC_TRUE)
    {
        m_alcResetDeviceSOFT = reinterpret_cast<void*>(
            alcGetProcAddress(m_device, "alcResetDeviceSOFT"));
        m_alcGetStringiSOFT = reinterpret_cast<void*>(
            alcGetProcAddress(m_device, "alcGetStringiSOFT"));
    }

    // AX6 — load ALC_EXT_EFX and create one reusable low-pass filter
    // object for per-source air absorption + occlusion HF damping.
    // The EFX entry points are core-context AL functions, so they load
    // via alGetProcAddress (not the ALC variant). Absent extension or a
    // refused filter ⟹ pointers/filter stay null and the per-source
    // filter path in applySourceState is a silent no-op.
    if (alcIsExtensionPresent(m_device, "ALC_EXT_EFX") == ALC_TRUE)
    {
        m_alGenFilters = reinterpret_cast<void*>(
            alGetProcAddress("alGenFilters"));
        m_alDeleteFilters = reinterpret_cast<void*>(
            alGetProcAddress("alDeleteFilters"));
        m_alFilteri = reinterpret_cast<void*>(
            alGetProcAddress("alFilteri"));
        m_alFilterf = reinterpret_cast<void*>(
            alGetProcAddress("alFilterf"));

        if (m_alGenFilters && m_alDeleteFilters && m_alFilteri && m_alFilterf)
        {
            alGetError();  // clear any stale error before probing
            auto genFilters = reinterpret_cast<LPALGENFILTERS>(m_alGenFilters);
            auto filteri    = reinterpret_cast<LPALFILTERI>(m_alFilteri);
            genFilters(1, &m_lowPassFilter);
            filteri(m_lowPassFilter, AL_FILTER_TYPE, AL_FILTER_LOWPASS);
            if (alGetError() != AL_NO_ERROR || m_lowPassFilter == 0)
            {
                // Driver refused the LOWPASS filter type — fall back to
                // gain-only by dropping the (possibly partial) object.
                if (m_lowPassFilter != 0)
                {
                    auto delFilters =
                        reinterpret_cast<LPALDELETEFILTERS>(m_alDeleteFilters);
                    delFilters(1, &m_lowPassFilter);
                }
                m_lowPassFilter = 0;
            }
        }

        // AX2 R1 — auxiliary effect slot + one parametric AL_EFFECT_REVERB
        // object for engine-wide room reverb. Same graceful-fallback posture
        // as the AX6 filter: a null proc, a 0 slot/effect, or a device with 0
        // auxiliary sends leaves reverb unavailable and every source dry.
        m_alGenAuxiliaryEffectSlots = reinterpret_cast<void*>(
            alGetProcAddress("alGenAuxiliaryEffectSlots"));
        m_alDeleteAuxiliaryEffectSlots = reinterpret_cast<void*>(
            alGetProcAddress("alDeleteAuxiliaryEffectSlots"));
        m_alAuxiliaryEffectSloti = reinterpret_cast<void*>(
            alGetProcAddress("alAuxiliaryEffectSloti"));
        m_alAuxiliaryEffectSlotf = reinterpret_cast<void*>(
            alGetProcAddress("alAuxiliaryEffectSlotf"));
        m_alGenEffects    = reinterpret_cast<void*>(alGetProcAddress("alGenEffects"));
        m_alDeleteEffects = reinterpret_cast<void*>(alGetProcAddress("alDeleteEffects"));
        m_alEffecti       = reinterpret_cast<void*>(alGetProcAddress("alEffecti"));
        m_alEffectf       = reinterpret_cast<void*>(alGetProcAddress("alEffectf"));

        // A new effect holds none of the parameters pushed to an old one.
        m_lastReverbParams.reset();

        // Auxiliary sends the device advertises; 0 ⟹ no reverb send path.
        alcGetIntegerv(m_device, ALC_MAX_AUXILIARY_SENDS, 1, &m_maxAuxSends);

        const bool reverbProcs = m_alGenAuxiliaryEffectSlots &&
            m_alDeleteAuxiliaryEffectSlots && m_alAuxiliaryEffectSloti &&
            m_alAuxiliaryEffectSlotf && m_alGenEffects && m_alDeleteEffects &&
            m_alEffecti && m_alEffectf;
        if (reverbProcs && m_maxAuxSends > 0)
        {
            alGetError();  // clear any stale error before probing
            auto genSlots = reinterpret_cast<LPALGENAUXILIARYEFFECTSLOTS>(
                m_alGenAuxiliaryEffectSlots);
            auto genEffects = reinterpret_cast<LPALGENEFFECTS>(m_alGenEffects);
            auto effecti    = reinterpret_cast<LPALEFFECTI>(m_alEffecti);
            genSlots(1, &m_reverbSlots[kPresetReverbSlot]);
            genEffects(1, &m_reverbEffect);
            effecti(m_reverbEffect, AL_EFFECT_TYPE, AL_EFFECT_REVERB);
            const bool parametricOk = (alGetError() == AL_NO_ERROR);

            // AX2 R2 — backend selection (once, at init). Prefer the
            // experimental convolution effect when the driver advertises it;
            // the parametric effect stays for rooms with no impulse response.
            // Spelling trap (design §4.2): the runtime probe string carries the X
            // ("AL_SOFTX_convolution_effect", per alconvolve.c), while the
            // header feature macro (AL_SOFT_convolution_effect) does not — the
            // X-form is only ever the alIsExtensionPresent argument.
            // AX2 R4 — `m_reverbConvolutionAllowed` (from the persisted
            // `reverbConvolutionEnabled` setting, pushed by forceLiveApply()
            // before this runs) lets a user force the parametric backend even
            // when the driver advertises convolution.
            m_reverbBackend = ReverbBackend::Parametric;
            if (m_reverbConvolutionAllowed &&
                alIsExtensionPresent("AL_SOFTX_convolution_effect"))
            {
                // Value from the fetched alc/inprogext.h experimental extension.
                constexpr ALenum AL_EFFECT_CONVOLUTION_SOFT = 0xA000;
                genEffects(1, &m_convolutionEffect);
                effecti(m_convolutionEffect, AL_EFFECT_TYPE, AL_EFFECT_CONVOLUTION_SOFT);
                if (alGetError() == AL_NO_ERROR && createIrSlots())
                {
                    m_reverbBackend = ReverbBackend::Convolution;
                }
                else
                {
                    deleteReverbEffect(m_convolutionEffect);
                }
            }
            if (!parametricOk || m_reverbSlots[kPresetReverbSlot] == 0 || m_reverbEffect == 0)
            {
                // Even plain reverb refused — drop the objects and degrade to
                // dry (applySourceState skips the aux-send path).
                deleteReverbEffect(m_reverbEffect);
                deleteReverbEffect(m_convolutionEffect);
                deleteReverbSlots();
                m_reverbBackend = ReverbBackend::Parametric;
            }
            else
            {
                // Parametric backend: seed a sane default preset. The
                // convolution backend waits for ReverbSystem to choose an IR
                // (attachReverbIr) or a preset (setReverbParams). Wet gain
                // starts at 0 for both backends, so the engine is dry until a
                // zone/setting raises it (R3/R4); the driver's own default is 1.
                if (m_reverbBackend == ReverbBackend::Parametric)
                {
                    setReverbParams(reverbPresetParams(ReverbPreset::Generic));
                }
                for (int slot = 0; slot < kReverbSlots; ++slot)
                {
                    setReverbWetGain(slot, reverbWetGain(slot));
                }
            }
        }
    }

    // AX11 — audio device hot-swap. `ALC_SOFT_reopen_device` is a
    // per-device extension (swap onto a new device without losing the
    // context / sources / buffers); `ALC_SOFT_system_events` is
    // device-independent (queried on a null device) and delivers the
    // default-device-changed event on OpenAL's own thread. Both absent on
    // older OpenAL Soft ⟹ hot-swap silently disables.
    if (alcIsExtensionPresent(m_device, "ALC_SOFT_reopen_device") == ALC_TRUE)
    {
        m_alcReopenDeviceSOFT = reinterpret_cast<void*>(
            alcGetProcAddress(m_device, "alcReopenDeviceSOFT"));
    }
    if (alcIsExtensionPresent(nullptr, "ALC_SOFT_system_events") == ALC_TRUE)
    {
        m_alcEventControlSOFT = reinterpret_cast<void*>(
            alcGetProcAddress(nullptr, "alcEventControlSOFT"));
        m_alcEventCallbackSOFT = reinterpret_cast<void*>(
            alcGetProcAddress(nullptr, "alcEventCallbackSOFT"));
        if (m_alcEventControlSOFT != nullptr && m_alcEventCallbackSOFT != nullptr)
        {
            reinterpret_cast<LPALCEVENTCALLBACKSOFT>(m_alcEventCallbackSOFT)(
                &deviceEventTrampoline, this);
            const ALCenum events[1] = {ALC_EVENT_TYPE_DEFAULT_DEVICE_CHANGED_SOFT};
            reinterpret_cast<LPALCEVENTCONTROLSOFT>(m_alcEventControlSOFT)(
                1, events, ALC_TRUE);
            m_deviceEventsActive = true;
        }
    }
    m_disconnectExtPresent =
        alcIsExtensionPresent(m_device, "ALC_EXT_disconnect") == ALC_TRUE;
    m_alcGetInteger64vSOFT = nullptr;
    if (alcIsExtensionPresent(m_device, "ALC_SOFT_device_clock") == ALC_TRUE)
    {
        m_alcGetInteger64vSOFT = reinterpret_cast<void*>(
            alcGetProcAddress(m_device, "alcGetInteger64vSOFT"));
    }
    m_clockSample = ClockSample{};

    if (m_alcReopenDeviceSOFT == nullptr || !m_deviceEventsActive)
    {
        Logger::info("[AudioEngine] Device hot-swap unavailable "
                     "(ALC_SOFT_reopen_device / ALC_SOFT_system_events absent)");
    }

    // Phase 10.9 Slice 2 P8 — flip to available *before* applying HRTF.
    // `applyHrtfSettings()` guards on `m_available` and on the
    // extension pointer, so setting the flag first lets pre-init
    // `setHrtfMode` / `setHrtfDataset` calls actually reach the driver
    // on startup. The previous order silently short-circuited the
    // first pass.
    m_available = true;

    // Apply the stored HRTF settings so callers that configured the
    // engine before initialize() see their preference honoured.
    applyHrtfSettings();

    Logger::info("[AudioEngine] Initialized (" +
                 std::string(alcGetString(m_device, ALC_DEVICE_SPECIFIER)) +
                 ", " + std::to_string(m_sourcePool.size()) + " sources)");
    return true;
}

void AudioEngine::shutdown()
{
    dropPrefetchedClips();
    m_irReads.clear();
    dropQueuedProbe();
    m_deviceProbe.reset();  // a running one keeps its own hold on the answer

    // Keyed on the device, not m_available: a lost device leaves the engine
    // unavailable with its context and sources still to release.
    if (m_device == nullptr)
    {
        return;
    }

    m_deviceLost = false;

    // Stop and delete all sources
    for (size_t i = 0; i < m_sourcePool.size(); ++i)
    {
        alSourceStop(m_sourcePool[i]);
        alSourcei(m_sourcePool[i], AL_BUFFER, 0);  // Detach buffer
    }
    if (!m_sourcePool.empty())
    {
        alDeleteSources(static_cast<int>(m_sourcePool.size()), m_sourcePool.data());
    }
    m_sourcePool.clear();
    m_sourceInUse.clear();
    m_sourceTicket.clear();

    // Delete all cached buffers (W8: also clears the recency list).
    for (auto& [path, buffer] : m_bufferCache)
    {
        alDeleteBuffers(1, &buffer);
    }
    m_bufferCache.clear();
    m_bufferBytes.clear();
    m_bufferCacheBytes = 0;
    m_bufferOrder.clear();
    m_loudnessLufs.clear();  // AX9 — measurements are parallel to the cache

    // AX4 S5 — delete the per-source synth buffers. Sources were stopped and
    // had their buffers detached above, so none of these are still attached.
    for (auto& [source, buffer] : m_synthBuffers)
    {
        alDeleteBuffers(1, &buffer);
    }
    m_synthBuffers.clear();

    // AX6 — release the reusable EFX low-pass filter while the context
    // is still current.
    if (m_lowPassFilter != 0 && m_alDeleteFilters)
    {
        reinterpret_cast<LPALDELETEFILTERS>(m_alDeleteFilters)(
            1, &m_lowPassFilter);
        m_lowPassFilter = 0;
    }

    // AX2 R1 — release the reverb aux-effect slots + effects while the context
    // is still current.
    deleteReverbSlots();
    deleteReverbEffect(m_reverbEffect);
    deleteReverbEffect(m_convolutionEffect);
    m_lastReverbParams.reset();

    // AX2 R2 — delete the convolution IR buffers. The slots are already gone
    // (deleted just above), so no IR is attached and every buffer is free to
    // delete. Ordinary AL buffers, released with the core alDeleteBuffers.
    for (unsigned int id : m_reverbIrPool.clear())
    {
        alDeleteBuffers(1, &id);
    }

    // AX11 — deregister the global system-events callback BEFORE tearing
    // the context / device down, so OpenAL's event thread cannot call back
    // into a half-destroyed AudioEngine.
    if (m_deviceEventsActive)
    {
        if (m_alcEventControlSOFT != nullptr)
        {
            const ALCenum events[1] = {ALC_EVENT_TYPE_DEFAULT_DEVICE_CHANGED_SOFT};
            reinterpret_cast<LPALCEVENTCONTROLSOFT>(m_alcEventControlSOFT)(
                1, events, ALC_FALSE);
        }
        if (m_alcEventCallbackSOFT != nullptr)
        {
            reinterpret_cast<LPALCEVENTCALLBACKSOFT>(m_alcEventCallbackSOFT)(
                nullptr, nullptr);
        }
        m_deviceEventsActive = false;
    }

    // Destroy context and close device
    alcMakeContextCurrent(nullptr);
    if (m_context)
    {
        alcDestroyContext(m_context);
        m_context = nullptr;
    }
    if (m_device)
    {
        alcCloseDevice(m_device);
        m_device = nullptr;
    }

    m_available = false;
    Logger::info("[AudioEngine] Shut down");
}

void AudioEngine::updateListener(const glm::vec3& position,
                                  const glm::vec3& forward,
                                  const glm::vec3& up)
{
    m_listenerPosition = position;
    if (!m_available)
    {
        return;
    }

    alListener3f(AL_POSITION, position.x, position.y, position.z);
    alListener3f(AL_VELOCITY,
                 m_listenerVelocity.x,
                 m_listenerVelocity.y,
                 m_listenerVelocity.z);

    // OpenAL orientation: forward (at) + up as 6 floats
    float orientation[6] = {
        forward.x, forward.y, forward.z,
        up.x, up.y, up.z
    };
    alListenerfv(AL_ORIENTATION, orientation);

    // Reclaim any sources that have finished playing
    reclaimFinishedSources();
}

void AudioEngine::setSandboxRoots(std::vector<std::filesystem::path> roots)
{
    m_sandboxRoots = std::move(roots);
    forgetFailedLoads();
    dropPrefetchedClips();
}

std::string AudioEngine::validatePath(const std::string& filePath) const
{
    // A relative clip path names a file under the asset root (3D_E-0874).
    const std::filesystem::path resolved = AssetPath::resolve(m_assetRoot, filePath);
    if (m_sandboxRoots.empty())
        return resolved.string();  // Sandbox disabled.

    auto canon = PathSandbox::validateInsideRoots(resolved, m_sandboxRoots);
    if (canon.empty())
    {
        Logger::warning("[AudioEngine] path rejected (" + PathSandbox::refusalReason(filePath)
                        + "): " + filePath);
    }
    return canon;
}

unsigned int AudioEngine::loadBuffer(const std::string& filePath)
{
    // Path sandbox (Slice 5 D11): reject before opening file. Run before
    // the m_available short-circuit so callers can't probe paths via the
    // audio API on machines without a device. A remembered failure answers
    // first: it opens nothing, and says no more than the rejection did.
    if (m_failedClipLoads.count(filePath) != 0)
    {
        return 0;
    }
    std::string safePath = validatePath(filePath);
    if (safePath.empty())
    {
        m_failedClipLoads.insert(filePath);
        return 0;
    }

    if (!m_available)
    {
        return 0;
    }

    // Check cache first
    auto it = m_bufferCache.find(filePath);
    if (it != m_bufferCache.end())
    {
        // Cache hit: splice the key to the most-recently-used front. The
        // find is O(cache size), which stays near the configured limit
        // (`setBufferCacheLimit`, plus any buffers sources still hold); at
        // the default limit that is cheap. Storing a list iterator beside
        // each buffer would make it O(1) at the cost of more per-entry state.
        auto orderIt = std::find(m_bufferOrder.begin(), m_bufferOrder.end(), filePath);
        if (orderIt != m_bufferOrder.end())
        {
            m_bufferOrder.splice(m_bufferOrder.begin(), m_bufferOrder, orderIt);
        }
        return it->second;
    }

    // Use the clip prefetchClip decoded, or decode the file here when there is
    // none ready.
    std::optional<PrefetchedDecode> prefetched = takePrefetchedClip(filePath, safePath);
    std::optional<AudioClip> clip;
    if (prefetched)
    {
        clip = std::move(prefetched->clip);
    }
    else
    {
        clip = AudioClip::loadFromFile(safePath);
    }
    if (!clip)
    {
        m_failedClipLoads.insert(filePath);
        return 0;
    }

    // Create OpenAL buffer and upload PCM data.
    // AUDIT Au3 — initialise to 0 before alGenBuffers. If gen fails (very
    // rare, but possible under context loss / OOM), `buffer` would otherwise
    // hold an indeterminate ID and the alDeleteBuffers cleanup path below
    // could ask the driver to delete a garbage handle.
    ALuint buffer = 0;
    alGetError();  // clear an earlier, unrelated error so the check below is this upload's
    alGenBuffers(1, &buffer);
    uploadPcm16(buffer, clip->getChannels(), clip->getSamples().data(),
                clip->getDataSizeBytes(), clip->getSampleRate());

    ALenum err = alGetError();
    if (err != AL_NO_ERROR)
    {
        // Not remembered: an upload can fail for a passing reason (memory).
        Logger::error("[AudioEngine] Failed to upload buffer: " + filePath);
        alDeleteBuffers(1, &buffer);
        return 0;
    }

    // AX9 — measure integrated loudness once per clip (off the frame path),
    // keyed by the same path as the buffer cache. Stored as the intrinsic
    // LUFS (not a makeup gain) so a runtime target-LUFS change recomputes
    // makeup with no re-measure. Runs regardless of m_loudnessEnabled so
    // toggling the feature on applies to already-cached clips immediately.
    m_loudnessLufs[filePath] = prefetched ? prefetched->lufs : clipLoudnessLufs(*clip);

    // Phase 10.9 Slice 8 W8: insert at MRU-front, then evict from the
    // LRU tail until cache size is at-or-below the configured cap.
    m_bufferCache[filePath] = buffer;
    m_bufferBytes[filePath] = clip->getDataSizeBytes();
    m_bufferCacheBytes += clip->getDataSizeBytes();
    m_bufferOrder.push_front(filePath);
    enforceBufferCacheLimit(/*keepNewest=*/true);  // the caller is about to use this one
    return buffer;
}

void AudioEngine::prefetchClip(const std::string& filePath, JobSystem& jobs)
{
    // loadBuffer's gates, except that nothing is remembered as failed here:
    // loadBuffer decides that when the clip is played.
    if (!m_available || m_failedClipLoads.count(filePath) != 0
        || m_bufferCache.count(filePath) != 0
        || m_prefetchedClips.count(filePath) != 0
        || m_prefetchedClips.size() >= m_bufferCacheLimit)
    {
        return;
    }
    const std::string safePath = validatePath(filePath);
    if (safePath.empty())
    {
        return;
    }
    std::error_code ec;
    const auto writeTime = std::filesystem::last_write_time(safePath, ec);
    const std::uintmax_t fileBytes = ec ? 0 : std::filesystem::file_size(safePath, ec);
    if (ec)
    {
        return;
    }
    settlePrefetchedClips();
    const size_t decodedBytes = AudioClip::decodedBytesFromHeader(safePath)
        .value_or(static_cast<size_t>(fileBytes));
    if (m_bufferCacheBytes + prefetchedBytes() + decodedBytes > m_prefetchByteBudget)
    {
        return;
    }

    // The worker holds only the shared job and the path, so a dropped entry,
    // or this engine going away, leaves it nothing dangling.
    auto job = std::make_shared<PrefetchJob>();
    jobs.submitBackground([job, safePath]()
    {
        {
            std::lock_guard<std::mutex> lock(job->mutex);
            if (job->cancelled)
            {
                job->done = true;
                return;
            }
        }
        std::optional<AudioClip> clip = AudioClip::loadFromFile(safePath);
        const float lufs = clip ? clipLoudnessLufs(*clip) : 0.0f;
        std::lock_guard<std::mutex> lock(job->mutex);
        job->clip = std::move(clip);
        job->lufs = lufs;
        job->done = true;
    });
    m_prefetchedClips[filePath] = PrefetchedClip{job, writeTime, fileBytes, decodedBytes};
}

void AudioEngine::settlePrefetchedClips()
{
    for (auto it = m_prefetchedClips.begin(); it != m_prefetchedClips.end(); )
    {
        PrefetchedClip& entry = it->second;
        bool justFinished = false;
        if (!entry.sizeIsActual)
        {
            std::lock_guard<std::mutex> lock(entry.job->mutex);
            if (entry.job->done)
            {
                entry.sizeIsActual = true;
                entry.decodedBytes = entry.job->clip ? entry.job->clip->getDataSizeBytes() : 0;
                justFinished = true;
            }
        }
        const bool overBudget =
            justFinished && m_bufferCacheBytes + prefetchedBytes() > m_prefetchByteBudget;
        it = overBudget ? m_prefetchedClips.erase(it) : std::next(it);
    }
}

std::optional<AudioEngine::PrefetchedDecode> AudioEngine::takePrefetchedClip(
    const std::string& filePath, const std::string& safePath)
{
    auto it = m_prefetchedClips.find(filePath);
    if (it == m_prefetchedClips.end())
    {
        return std::nullopt;
    }
    const PrefetchedClip entry = std::move(it->second);
    m_prefetchedClips.erase(it);

    std::optional<PrefetchedDecode> decoded;
    {
        std::lock_guard<std::mutex> lock(entry.job->mutex);
        if (!entry.job->done)
        {
            // Waiting could mean waiting behind every queued decode; loading
            // the file here costs no more than it did with no prefetch.
            entry.job->cancelled = true;
            return std::nullopt;
        }
        if (!entry.job->clip)
        {
            return std::nullopt;  // loadBuffer reads the file and decides
        }
        decoded = PrefetchedDecode{std::move(*entry.job->clip), entry.job->lufs};
    }
    std::error_code ec;
    const auto writeTime = std::filesystem::last_write_time(safePath, ec);
    const std::uintmax_t fileBytes = ec ? 0 : std::filesystem::file_size(safePath, ec);
    if (ec || writeTime != entry.writeTime || fileBytes != entry.fileBytes)
    {
        return std::nullopt;  // changed or gone since the prefetch
    }
    return decoded;
}

bool AudioEngine::isPrefetchDone(const std::string& filePath) const
{
    auto it = m_prefetchedClips.find(filePath);
    if (it == m_prefetchedClips.end())
    {
        return false;
    }
    std::lock_guard<std::mutex> lock(it->second.job->mutex);
    return it->second.job->done;
}

size_t AudioEngine::prefetchedBytes() const
{
    size_t bytes = 0;
    for (const auto& [path, entry] : m_prefetchedClips)
    {
        bytes += entry.decodedBytes;
    }
    return bytes;
}

void AudioEngine::dropPrefetchedClips()
{
    for (auto& [path, entry] : m_prefetchedClips)
    {
        std::lock_guard<std::mutex> lock(entry.job->mutex);
        entry.job->cancelled = true;
    }
    m_prefetchedClips.clear();
}

bool AudioEngine::isBufferAttached(unsigned int buffer) const
{
    for (ALuint source : m_sourcePool)
    {
        ALint attached = 0;
        alGetSourcei(source, AL_BUFFER, &attached);
        if (static_cast<ALuint>(attached) == buffer)
        {
            return true;
        }
    }
    return false;
}

void AudioEngine::enforceBufferCacheLimit(bool keepNewest)
{
    // Evict least-recently-used first. A buffer a source still holds stays
    // cached (see tryEvictCached), so the cache can sit over its limit until
    // that source lets go; a later eviction pass then frees it.
    auto it = m_bufferOrder.end();
    const auto anyLeft = [this, keepNewest, &it]
    {
        return it != m_bufferOrder.begin()
            && !(keepNewest && std::prev(it) == m_bufferOrder.begin());
    };
    while ((m_bufferCache.size() > m_bufferCacheLimit
            || m_bufferCacheBytes > kBufferCacheByteBudget)
           && anyLeft())
    {
        --it;
        tryEvictCached(it);
    }
}

bool AudioEngine::tryEvictCached(std::list<std::string>::iterator& orderIt)
{
    // A buffer a source still holds is kept: OpenAL refuses to delete it
    // (AL_INVALID_OPERATION), which would leak the buffer and leave an error
    // that fails the next upload, and dropping the entry would lose the only
    // name it has.
    auto cached = m_bufferCache.find(*orderIt);
    if (cached != m_bufferCache.end())
    {
        ALuint buffer = cached->second;
        if (m_context != nullptr && buffer != 0)  // a lost device keeps its context
        {
            if (isBufferAttached(buffer))
            {
                return false;
            }
            alDeleteBuffers(1, &buffer);
        }
        m_bufferCache.erase(cached);
        if (auto bytes = m_bufferBytes.find(*orderIt); bytes != m_bufferBytes.end())
        {
            m_bufferCacheBytes -= bytes->second;
            m_bufferBytes.erase(bytes);
        }
    }
    m_loudnessLufs.erase(*orderIt);  // AX9 — measurements are parallel to the cache
    orderIt = m_bufferOrder.erase(orderIt);
    return true;
}

void AudioEngine::setBufferCacheLimit(size_t maxEntries)
{
    m_bufferCacheLimit = maxEntries;
    enforceBufferCacheLimit();
}

void AudioEngine::flushBufferCache()
{
    forgetFailedLoads();
    dropPrefetchedClips();

    // Free every cached buffer no source holds; a held one stays cached.
    for (auto it = m_bufferOrder.begin(); it != m_bufferOrder.end(); )
    {
        if (!tryEvictCached(it))
        {
            ++it;
        }
    }
}

float AudioEngine::loudnessMakeupForPath(const std::string& path) const
{
    // AX9 — disabled, or never measured (e.g. a streamed clip that never
    // went through loadBuffer) → unity, leaving the source volume untouched.
    if (!m_loudnessEnabled)
    {
        return 1.0f;
    }
    auto it = m_loudnessLufs.find(path);
    if (it == m_loudnessLufs.end())
    {
        return 1.0f;
    }
    // Makeup is derived from the stored intrinsic LUFS against the *current*
    // target, so a runtime target change is reflected without re-measuring.
    return loudnessMakeupGain(it->second, m_loudnessTargetLufs);
}

unsigned int AudioEngine::claimFreeSource(bool forStrike)
{
    const std::optional<std::size_t> free = freeSourceIndex(forStrike);
    if (!free)
    {
        return 0;
    }
    m_sourceInUse[*free] = true;
    m_sourceTicket[*free] = m_nextTicket++;
    const ALuint source = m_sourcePool[*free];
    // applySourceState may have left the last owner's pitch, low-pass
    // filter and reverb send on the source; only it sets them again.
    alSourcef(source, AL_PITCH, 1.0f);
    alSourcei(source, AL_DISTANCE_MODEL, static_cast<ALint>(alDistanceModelFor(m_distanceModel)));
    alSourcei(source, AL_SOURCE_SPATIALIZE_SOFT, AL_AUTO_SOFT);  // see spatializeBuffer
    if (m_lowPassFilter != 0)
    {
        alSourcei(source, AL_DIRECT_FILTER, AL_FILTER_NULL);
    }
    applyReverbSends(source, false);
    return source;
}

unsigned int AudioEngine::acquireSource(SoundPriority incomingPriority, float incomingGain,
                                        bool incomingIsStrike)
{
    if (!m_available)
    {
        return 0;
    }

    if (const unsigned int source = claimFreeSource(incomingIsStrike); source != 0)
    {
        return source;
    }

    // Pool exhausted — try reclaiming finished sources
    reclaimFinishedSources();
    if (const unsigned int source = claimFreeSource(incomingIsStrike); source != 0)
    {
        return source;
    }

    // Phase 10.9 P7 — still no slot. Take over a voice that matters less; with
    // none, the incoming drops.
    if (const unsigned int victimSource =
            findSourceToEvict(incomingPriority, incomingGain, incomingIsStrike);
        victimSource != 0)
    {
        releaseSource(victimSource);  // stops the voice, frees pool slot
        if (const unsigned int source = claimFreeSource(incomingIsStrike); source != 0)
        {
            return source;
        }
        // Defensive: releaseSource must have freed a slot, so reaching
        // here means the pool vector and m_sourceInUse got out of sync.
        Logger::warning("[AudioEngine] Eviction freed no slot (pool state desynchronised)");
        return 0;
    }

    Logger::warning("[AudioEngine] Source pool exhausted — no voice gives way to the incoming sound");
    return 0;
}

std::optional<std::size_t> AudioEngine::freeSourceIndex(bool forStrike) const
{
    const auto firstFree = [this](std::size_t from, std::size_t to) -> std::optional<std::size_t>
    {
        for (std::size_t i = from; i < std::min(to, m_sourceInUse.size()); ++i)
        {
            if (!m_sourceInUse[i])
            {
                return i;
            }
        }
        return std::nullopt;
    };
    // A strike takes one of the strikes' own first, and leaves the others to
    // the sounds that can have no other.
    std::optional<std::size_t> free;
    if (forStrike)
    {
        free = firstFree(MAX_SOURCES, m_sourceInUse.size());
    }
    return free ? free : firstFree(0, MAX_SOURCES);
}

bool AudioEngine::isStrikesOwn(unsigned int source) const
{
    for (std::size_t i = MAX_SOURCES; i < m_sourcePool.size(); ++i)
    {
        if (m_sourcePool[i] == source)
        {
            return true;
        }
    }
    return false;
}

bool AudioEngine::canAcquireSource(SoundPriority incomingPriority, float incomingGain,
                                   bool incomingIsStrike)
{
    if (!m_available)
    {
        return false;
    }
    if (freeSourceIndex(incomingIsStrike))
    {
        return true;
    }
    reclaimFinishedSources();
    return freeSourceIndex(incomingIsStrike).has_value()
        || findSourceToEvict(incomingPriority, incomingGain, incomingIsStrike) != 0;
}

unsigned int AudioEngine::findSourceToEvict(SoundPriority incomingPriority,
                                            float incomingGain, bool incomingIsStrike) const
{
    const auto now = std::chrono::steady_clock::now();
    std::vector<VoiceCandidate> candidates;
    std::vector<unsigned int>   candidateSources;
    candidates.reserve(m_livePlaybacks.size());
    candidateSources.reserve(m_livePlaybacks.size());
    for (const auto& [source, mix] : m_livePlaybacks)
    {
        if (!incomingIsStrike && isStrikesOwn(source))
        {
            continue;
        }
        // 3D_E-1257 — what the listener hears: the mix gain (a component's
        // composed gain, with occlusion, volume, LOD tier and mute) times the
        // distance attenuation OpenAL applies and the level of the samples,
        // so a faint voice goes before a loud one of the same tier.
        const float distanceGain = distanceGainOf(mix);
        const float mixGain = mix.componentDriven
            ? mix.audibleGain
            : resolveSourceGain(currentMixer(), mix.bus, mix.sourceVolume,
                                effectiveDuck(mix.bus));
        VoiceCandidate c;
        c.priority      = mix.priority;
        c.effectiveGain = mixGain * distanceGain * mix.contentGain;
        c.replaceable   = mix.strike;
        c.ageSeconds = std::chrono::duration<float>(now - mix.startTime).count();
        candidates.push_back(c);
        candidateSources.push_back(source);
    }

    const std::size_t victimIdx =
        chooseVoiceToEvictForIncoming(candidates, incomingPriority, incomingGain, incomingIsStrike);
    return victimIdx != static_cast<std::size_t>(-1) ? candidateSources[victimIdx] : 0;
}

void AudioEngine::releaseSource(unsigned int source)
{
    for (size_t i = 0; i < m_sourcePool.size(); ++i)
    {
        if (m_sourcePool[i] == source)
        {
            alSourceStop(source);
            alSourcei(source, AL_BUFFER, 0);
            m_sourceInUse[i] = false;
            m_sourceTicket[i] = 0;
            m_livePlaybacks.erase(source);
            return;
        }
    }
}

std::uint64_t AudioEngine::playbackTicket(unsigned int source) const
{
    for (size_t i = 0; i < m_sourcePool.size(); ++i)
    {
        if (m_sourcePool[i] == source && m_sourceInUse[i])
        {
            return m_sourceTicket[i];
        }
    }
    return 0;
}

bool AudioEngine::ownsPlayback(unsigned int source, std::uint64_t ticket) const
{
    return ticket != 0 && playbackTicket(source) == ticket;
}

bool AudioEngine::isOwnedPlaybackPlaying(unsigned int source, std::uint64_t ticket) const
{
    if (!ownsPlayback(source, ticket))
    {
        return false;
    }
    // A voice the pause menu holds has not ended: its owner must not forget
    // it or start it again.
    const auto it = m_livePlaybacks.find(source);
    return (it != m_livePlaybacks.end() && it->second.heldByPause) || isSourcePlaying(source);
}

namespace
{

/// Whether a pause menu stops the sounds of @a bus. The user's choice
/// (2026-12-24): music plays on. The menu's own clicks do too.
bool stopsWithWorld(AudioBus bus)
{
    return bus != AudioBus::Music && bus != AudioBus::Ui;
}

} // namespace

void AudioEngine::setWorldPaused(bool paused)
{
    if (paused == m_worldPaused)
    {
        return;
    }
    m_worldPaused = paused;
    if (!m_available)
    {
        return;
    }
    for (auto& [source, mix] : m_livePlaybacks)
    {
        if (paused && stopsWithWorld(mix.bus) && isSourcePlaying(source))
        {
            alSourcePause(source);
            mix.heldByPause = true;
        }
        else if (!paused && mix.heldByPause)
        {
            alSourcePlay(source);
            mix.heldByPause = false;
        }
    }
}

void AudioEngine::startPlayback(unsigned int source)
{
    const auto it = m_livePlaybacks.find(source);
    if (m_worldPaused && it != m_livePlaybacks.end() && stopsWithWorld(it->second.bus))
    {
        it->second.heldByPause = true;
        return;
    }
    alSourcePlay(source);
}

namespace
{

/// True when `source` plays a 4-channel buffer, which `uploadPcm16` only
/// ever makes as first-order ambisonics (3D_E-0743).
bool holdsAmbisonicBuffer(ALuint source)
{
    ALint buffer = 0;
    alGetSourcei(source, AL_BUFFER, &buffer);
    if (buffer == 0)
    {
        return false;
    }
    ALint channels = 0;
    alGetBufferi(static_cast<ALuint>(buffer), AL_CHANNELS, &channels);
    return channels == 4;
}

/// Makes a positioned source's buffer play from its position. Left to itself
/// OpenAL places only mono buffers: a stereo or surround one plays at full
/// volume wherever its source is. An ambisonic soundfield surrounds the
/// listener by nature and stays as it is.
void spatializeBuffer(ALuint source)
{
    alSourcei(source, AL_SOURCE_SPATIALIZE_SOFT,
              holdsAmbisonicBuffer(source) ? AL_AUTO_SOFT : AL_TRUE);
}

/// 3D_E-S0099 — a non-positional playback. An ambisonic soundfield is
/// world-locked (not listener-relative, no distance falloff) so it turns
/// as the listener turns; anything else is pinned to the listener.
void applyNonSpatialMode(ALuint source)
{
    alSourcei(source, AL_SOURCE_SPATIALIZE_SOFT, AL_AUTO_SOFT);  // stereo keeps its two sides
    if (holdsAmbisonicBuffer(source))
    {
        alSourcei(source, AL_SOURCE_RELATIVE, AL_FALSE);
        alSourcef(source, AL_ROLLOFF_FACTOR, 0.0f);
    }
    else
    {
        alSourcei(source, AL_SOURCE_RELATIVE, AL_TRUE);
    }
}

}  // namespace

void AudioEngine::setSourceVolume(unsigned int source, float volume)
{
    auto it = m_livePlaybacks.find(source);
    if (it != m_livePlaybacks.end())
    {
        it->second.sourceVolume = volume * it->second.makeup;
    }
}

float AudioEngine::distanceGainOf(const SourceMix& mix) const
{
    return mix.positioned
        ? computeAttenuation(mix.model, mix.attenuation,
                             glm::length(mix.position - m_listenerPosition))
        : 1.0f;
}

std::array<bool, AudioBusCount> AudioEngine::busesWithLivePlayback(float minGain) const
{
    std::array<bool, AudioBusCount> active{};
    for (const auto& [source, mix] : m_livePlaybacks)
    {
        const float mixGain = mix.componentDriven
            ? mix.unduckedGain
            : resolveSourceGain(currentMixer(), mix.bus, mix.sourceVolume, 1.0f);
        if (mixGain * distanceGainOf(mix) * mix.contentGain > minGain && isSourcePlaying(source))
        {
            active[static_cast<std::size_t>(mix.bus)] = true;
        }
    }
    return active;
}

namespace
{

/// A positioned (not listener-relative) source with the given attenuation.
void placeInWorld(ALuint source, const glm::vec3& position, const glm::vec3& velocity,
                  const AttenuationParams& params)
{
    alSource3f(source, AL_POSITION, position.x, position.y, position.z);
    alSource3f(source, AL_VELOCITY, velocity.x, velocity.y, velocity.z);
    alSourcef(source, AL_REFERENCE_DISTANCE, params.referenceDistance);
    alSourcef(source, AL_MAX_DISTANCE,       params.maxDistance);
    alSourcef(source, AL_ROLLOFF_FACTOR,     params.rolloffFactor);
    alSourcei(source, AL_SOURCE_RELATIVE, AL_FALSE);
    spatializeBuffer(source);
}

/// Added to a strike's number to seed its random variation; any fixed value
/// makes a session replay the same.
constexpr std::uint32_t kSynthSeed = 1337u;

/// The fixed attenuation of `playSound` and `playSynth`.
AttenuationParams defaultPointAttenuation()
{
    AttenuationParams params;
    params.referenceDistance = 1.0f;
    params.maxDistance       = AudioEngine::ONE_SHOT_HEARING_DISTANCE;
    params.rolloffFactor     = 1.0f;
    return params;
}

}  // namespace

void AudioEngine::recordPlacement(unsigned int source, const glm::vec3& position,
                                  const AttenuationParams& params)
{
    auto it = m_livePlaybacks.find(source);
    if (it == m_livePlaybacks.end())
    {
        return;
    }
    it->second.positioned  = true;
    it->second.position    = position;
    it->second.model       = m_distanceModel;  // claimFreeSource set this curve
    it->second.attenuation = params;
    applyRegionReverb(source, it->second);
}

void AudioEngine::applyRegionReverb(unsigned int source, SourceMix& mix)
{
    mix.inReverb = isInReverb(mix.position);
    applyReverbSends(source, mix.inReverb);
}

bool AudioEngine::isSourceInReverb(unsigned int source) const
{
    const auto it = m_livePlaybacks.find(source);
    return it != m_livePlaybacks.end() && it->second.inReverb;
}

float AudioEngine::beginPlayback(unsigned int source, unsigned int buffer, AudioBus bus,
                                 float volume, float makeup, SoundPriority priority,
                                 bool loop)
{
    // AX9 — the per-clip loudness makeup is folded into the stored volume, so
    // updateGains and the eviction candidate scan reuse it.
    const float mixedVolume = volume * makeup;
    m_livePlaybacks[source] = SourceMix{
        bus, mixedVolume, priority, std::chrono::steady_clock::now(), makeup};
    m_livePlaybacks[source].looping = loop;
    const float initialGain =
        resolveSourceGain(currentMixer(), bus, mixedVolume, effectiveDuck(bus));

    alSourcei(source, AL_BUFFER, static_cast<ALint>(buffer));
    alSourcef(source, AL_GAIN, initialGain);
    alSourcei(source, AL_LOOPING, loop ? AL_TRUE : AL_FALSE);
    // A pooled source keeps the last sound's velocity; a stale one would
    // Doppler-shift this sound. Positioned callers set their own after this.
    alSource3f(source, AL_VELOCITY, 0.0f, 0.0f, 0.0f);
    return initialGain;
}

unsigned int AudioEngine::prepareFilePlayback(const std::string& filePath, float volume,
                                              bool loop, AudioBus bus,
                                              SoundPriority priority,
                                              CaptionCue caption, float distanceGain)
{
    // Phase 10.9 P4: fire the caption announcer BEFORE the availability
    // check — a user with broken audio hardware / deafness still needs
    // the caption when game code intends to play a sound.
    if (m_captionAnnouncer && caption == CaptionCue::Show)
    {
        m_captionAnnouncer(filePath);
    }
    if (!m_available)
    {
        return 0;
    }

    const ALuint buffer = loadBuffer(filePath);
    if (buffer == 0)
    {
        return 0;
    }

    // Returns 1.0 (no-op) when loudness is disabled or the clip has no
    // cached measurement.
    const float makeup = loudnessMakeupForPath(filePath);
    const ALuint source = acquireSource(priority, distanceGain * resolveSourceGain(
        currentMixer(), bus, volume * makeup, effectiveDuck(bus)));
    if (source == 0)
    {
        return 0;
    }
    beginPlayback(source, buffer, bus, volume, makeup, priority, loop);
    return source;
}

unsigned int AudioEngine::playSound(const std::string& filePath, const glm::vec3& position,
                                     float volume, bool loop, AudioBus bus,
                                     SoundPriority priority)
{
    const ALuint source =
        prepareFilePlayback(filePath, volume, loop, bus, priority, CaptionCue::Show,
                            distanceGainAt(position, defaultPointAttenuation()));
    if (source == 0)
    {
        return 0;
    }
    placeInWorld(source, position, glm::vec3(0.0f), defaultPointAttenuation());
    recordPlacement(source, position, defaultPointAttenuation());
    startPlayback(source);
    return source;
}

unsigned int AudioEngine::playSoundSpatial(const std::string& filePath,
                                           const glm::vec3& position,
                                           const AttenuationParams& params,
                                           float volume,
                                           bool loop,
                                           AudioBus bus,
                                           SoundPriority priority)
{
    return playSoundSpatial(filePath, position, glm::vec3(0.0f), params, volume, loop, bus,
                            priority);
}

unsigned int AudioEngine::playSoundSpatial(const std::string& filePath,
                                           const glm::vec3& position,
                                           const glm::vec3& velocity,
                                           const AttenuationParams& params,
                                           float volume,
                                           bool loop,
                                           AudioBus bus,
                                           SoundPriority priority,
                                           CaptionCue caption)
{
    const ALuint source = prepareFilePlayback(filePath, volume, loop, bus, priority, caption,
                                              distanceGainAt(position, params));
    if (source == 0)
    {
        return 0;
    }
    placeInWorld(source, position, velocity, params);
    recordPlacement(source, position, params);
    startPlayback(source);
    return source;
}

unsigned int AudioEngine::playSound2D(const std::string& filePath, float volume,
                                       AudioBus bus,
                                       SoundPriority priority,
                                       bool loop,
                                       CaptionCue caption)
{
    const ALuint source =
        prepareFilePlayback(filePath, volume, loop, bus, priority, caption, 1.0f);
    if (source == 0)
    {
        return 0;
    }
    alSource3f(source, AL_POSITION, 0.0f, 0.0f, 0.0f);
    applyNonSpatialMode(source);  // listener-pinned, or a world-locked soundfield
    startPlayback(source);
    return source;
}

unsigned int AudioEngine::playSynth(SurfaceMaterial material, float approachSpeed,
                                    const glm::vec3& position, float envelopeScale,
                                    AudioBus bus, SoundPriority priority)
{
    // AX4 S9 — master procedural-audio gate. Off mutes every synthesised
    // footstep/impact (both route through here) without touching sample
    // playback or the Sfx bus gain.
    if (!m_available || !m_proceduralAudioEnabled)
    {
        return 0;
    }

    // A strike takes tens to hundreds of microseconds to synthesise, so first
    // make sure it can be heard. Its number seeds its variation (§5c), so
    // whether an earlier strike found a voice does not change this one.
    ++m_synthStrikes;
    const float audibleGain = synthLoudnessAt(approachSpeed, position)
        * resolveSourceGain(currentMixer(), bus, 1.0f, effectiveDuck(bus));
    if (!canAcquireSource(priority, audibleGain, true))
    {
        if (!m_strikeDropLogged)
        {
            m_strikeDropLogged = true;
            Logger::info("[AudioEngine] A footstep or knock was not played: every voice it may take "
                         "plays another as loud. Said once.");
        }
        return 0;
    }

    // Synthesise into the reused staging buffer. PhISEM clamps the injected
    // uniform away from 0 internally.
    ++m_synthesisCount;
    m_synthRng.seed(kSynthSeed + m_synthStrikes);
    std::uniform_real_distribution<float> dist(1e-6f, 1.0f);
    auto sample = [this, &dist]() { return dist(m_synthRng); };
    const std::size_t produced =
        m_synthBank.synthesize(material, approachSpeed, envelopeScale, sample, m_synthScratch);
    if (produced == 0 || m_synthScratch.empty())
    {
        return 0;  // silent strike (no modes / zero rate) — nothing to play.
    }

    ALuint source = acquireSource(priority, audibleGain, true);
    if (source == 0)
    {
        return 0;
    }

    // Per-source dedicated synth buffer: generated once on this slot's first
    // synth use, reused thereafter. Refilling is safe because acquireSource
    // only returns a slot whose prior buffer was detached (AL_BUFFER, 0) by
    // releaseSource / reclaimFinishedSources, so it is not attached to any
    // playing source.
    alGetError();  // clear an earlier, unrelated error so the check below is this upload's
    ALuint buffer = 0;
    auto it = m_synthBuffers.find(source);
    if (it == m_synthBuffers.end())
    {
        alGenBuffers(1, &buffer);
        if (buffer == 0)
        {
            releaseSource(source);
            return 0;
        }
        m_synthBuffers[source] = buffer;
    }
    else
    {
        buffer = it->second;
    }

    alBufferData(buffer, AL_FORMAT_MONO16, m_synthScratch.data(),
                 static_cast<ALsizei>(m_synthScratch.size() * sizeof(std::int16_t)),
                 static_cast<ALsizei>(Procedural::kSynthSampleRate));
    if (alGetError() != AL_NO_ERROR)
    {
        Logger::error("[AudioEngine] Failed to upload synth buffer");
        releaseSource(source);
        return 0;
    }

    // Amplitude is the impactLoudnessGain curve baked into the samples, so the
    // per-source volume is unity (no AX9 LUFS makeup — synth has no path key).
    const float initialGain =
        beginPlayback(source, buffer, bus, 1.0f, 1.0f, priority, false);
    SourceMix& mix = m_livePlaybacks[source];
    mix.contentGain = Procedural::impactLoudnessGain(approachSpeed);
    mix.strike = true;

    // AX12 — feed the editor spectrum viewer this freshly-synthesised block
    // (content gain = initialGain, no solo). Only while the Debug tab is active
    // and the bus is graphed (§1.2). Synth PCM is already mono int16.
    if (m_mixMonitor.isActive() && isMixMonitorGraphedBus(bus))
    {
        m_mixMonitorScratch.resize(m_synthScratch.size());
        for (std::size_t i = 0; i < m_synthScratch.size(); ++i)
        {
            m_mixMonitorScratch[i] = static_cast<float>(m_synthScratch[i]) / 32768.0f;
        }
        m_mixMonitor.submit(bus, m_mixMonitorScratch.data(),
                            m_mixMonitorScratch.size(), initialGain,
                            static_cast<int>(Procedural::kSynthSampleRate));
    }

    placeInWorld(source, position, glm::vec3(0.0f), defaultPointAttenuation());
    recordPlacement(source, position, defaultPointAttenuation());
    startPlayback(source);
    return source;
}

float AudioEngine::synthLoudnessAt(float approachSpeed, const glm::vec3& position) const
{
    return Procedural::impactLoudnessGain(approachSpeed)
         * distanceGainAt(position, defaultPointAttenuation());
}

float AudioEngine::distanceGainAt(const glm::vec3& position, const AttenuationParams& params) const
{
    return computeAttenuation(m_distanceModel, params, glm::length(position - m_listenerPosition));
}

void AudioEngine::setDistanceModel(AttenuationModel model)
{
    m_distanceModel = model;
    if (m_available)
    {
        alDistanceModel(static_cast<ALenum>(alDistanceModelFor(model)));
        // Sources keep their own curve once per-source models are on, so
        // each takes the new one, except a component-driven voice: its curve
        // is the component's (applySourceState sets it every frame).
        for (const ALuint source : m_sourcePool)
        {
            auto it = m_livePlaybacks.find(source);
            if (it != m_livePlaybacks.end())
            {
                if (it->second.componentDriven)
                {
                    continue;
                }
                it->second.model = model;  // the eviction score follows AL's curve
            }
            alSourcei(source, AL_DISTANCE_MODEL,
                      static_cast<ALint>(alDistanceModelFor(model)));
        }
    }
}

void AudioEngine::setDopplerFactor(float factor)
{
    // Clamp negatives — OpenAL rejects them with AL_INVALID_VALUE
    // and our own pure-function math returns unity for factor <= 0
    // anyway, so normalise to 0.0 (Doppler disabled) at the boundary.
    m_doppler.dopplerFactor = (factor < 0.0f) ? 0.0f : factor;
    if (m_available)
    {
        alDopplerFactor(m_doppler.dopplerFactor);
    }
}

void AudioEngine::setSpeedOfSound(float speed)
{
    // Speed must be strictly positive; clamp to a small epsilon so
    // OpenAL doesn't throw AL_INVALID_VALUE and our formula stays
    // well-defined. Values <= 0 would also trip the pure-function
    // guard in computeDopplerPitchRatio.
    m_doppler.speedOfSound = (speed > 0.0f) ? speed : 1e-3f;
    if (m_available)
    {
        alSpeedOfSound(m_doppler.speedOfSound);
    }
}

void AudioEngine::stopAll()
{
    if (!m_available)
    {
        return;
    }

    // Every source stops, but only the engine's own playbacks are freed: a
    // source a caller took with acquireSource and kept (a music layer's)
    // stays its caller's, as in reclaimFinishedSources (3D_E-0740).
    for (size_t i = 0; i < m_sourcePool.size(); ++i)
    {
        if (!m_sourceInUse[i])
        {
            continue;
        }
        alSourceStop(m_sourcePool[i]);
        if (m_livePlaybacks.erase(m_sourcePool[i]) != 0)
        {
            alSourcei(m_sourcePool[i], AL_BUFFER, 0);
            m_sourceInUse[i] = false;
            m_sourceTicket[i] = 0;
        }
    }
}

void AudioEngine::setHrtfMode(HrtfMode mode)
{
    if (m_hrtf.mode == mode)
    {
        return;
    }
    m_hrtf.mode = mode;
    applyHrtfSettings();
}

void AudioEngine::setHrtfDataset(const std::string& name)
{
    if (m_hrtf.preferredDataset == name)
    {
        return;
    }
    m_hrtf.preferredDataset = name;
    applyHrtfSettings();
}

void AudioEngine::setOutputLayout(AudioOutputLayout layout)
{
    if (m_outputLayout == layout)
    {
        return;
    }
    m_outputLayout = layout;
    // AX8 — the speaker layout rides the same device-reset path as HRTF;
    // applyHrtfSettings() rebuilds both attributes in a single reset.
    applyHrtfSettings();
}

bool AudioEngine::isSurroundOutputSupported() const
{
    // A layout change applies through alcResetDeviceSOFT (applyHrtfSettings),
    // so the mode extension alone cannot change anything.
    return m_available && m_device != nullptr && m_alcResetDeviceSOFT != nullptr
        && alcIsExtensionPresent(m_device, "ALC_SOFT_output_mode") == ALC_TRUE;
}

HrtfStatus AudioEngine::getHrtfStatus() const
{
    if (!m_available || m_alcResetDeviceSOFT == nullptr)
    {
        return HrtfStatus::Unknown;
    }
    ALCint status = ALC_HRTF_DISABLED_SOFT;
    alcGetIntegerv(m_device, ALC_HRTF_STATUS_SOFT, 1, &status);
    switch (status)
    {
        case ALC_HRTF_DISABLED_SOFT:            return HrtfStatus::Disabled;
        case ALC_HRTF_ENABLED_SOFT:             return HrtfStatus::Enabled;
        case ALC_HRTF_DENIED_SOFT:              return HrtfStatus::Denied;
        case ALC_HRTF_REQUIRED_SOFT:            return HrtfStatus::Required;
        case ALC_HRTF_HEADPHONES_DETECTED_SOFT: return HrtfStatus::HeadphonesDetected;
        case ALC_HRTF_UNSUPPORTED_FORMAT_SOFT:  return HrtfStatus::UnsupportedFormat;
        default:                                return HrtfStatus::Unknown;
    }
}

std::vector<std::string> AudioEngine::getAvailableHrtfDatasets() const
{
    std::vector<std::string> names;
    if (!m_available || m_alcGetStringiSOFT == nullptr)
    {
        return names;
    }
    ALCint count = 0;
    alcGetIntegerv(m_device, ALC_NUM_HRTF_SPECIFIERS_SOFT, 1, &count);
    if (count <= 0)
    {
        return names;
    }
    auto getStringi =
        reinterpret_cast<LPALCGETSTRINGISOFT>(m_alcGetStringiSOFT);
    names.reserve(static_cast<size_t>(count));
    for (ALCint i = 0; i < count; ++i)
    {
        const ALCchar* name =
            getStringi(m_device, ALC_HRTF_SPECIFIER_SOFT, i);
        names.emplace_back(name ? name : "");
    }
    return names;
}

void AudioEngine::applyHrtfSettings()
{
    // Phase 10.9 Slice 2 P8 — device-reset path is gated on a live
    // device + the ALC_SOFT_HRTF extension, but the event listener
    // fires unconditionally so the Settings UI can reflect pre-init
    // user choices too (in which case `actualStatus` is Unknown).
    if (m_available && m_alcResetDeviceSOFT != nullptr)
    {
        // Build an ALC attribute list that instructs the driver how to
        // treat HRTF on the next context reset. Auto mode omits the
        // attribute entirely — the driver's own heuristics (headphone
        // detection, output-format check) then apply.
        //
        // AX8 — the same reset also carries the ALC_OUTPUT_MODE_SOFT
        // (speaker layout) attribute when the extension is present, so a
        // layout change and an HRTF change share one reset (no double
        // reset). Capacity: HRTF (2) + HRTF_ID (2) + output mode (2) +
        // terminator (1) = 7.
        ALCint attrs[7] = {0, 0, 0, 0, 0, 0, 0};
        int n = 0;
        switch (m_hrtf.mode)
        {
            case HrtfMode::Disabled:
                attrs[n++] = ALC_HRTF_SOFT;
                attrs[n++] = ALC_FALSE;
                break;
            case HrtfMode::Forced:
                attrs[n++] = ALC_HRTF_SOFT;
                attrs[n++] = ALC_TRUE;
                break;
            case HrtfMode::Auto:
                // Leave ALC_HRTF_SOFT unset so the driver's own auto
                // detection path runs. An explicit dataset may still
                // follow below.
                break;
        }

        if (!m_hrtf.preferredDataset.empty())
        {
            const auto available = getAvailableHrtfDatasets();
            const int idx = resolveHrtfDatasetIndex(available, m_hrtf.preferredDataset);
            if (idx >= 0)
            {
                attrs[n++] = ALC_HRTF_ID_SOFT;
                attrs[n++] = idx;
            }
        }

        // AX8 — speaker layout. Only request it when the device
        // advertises ALC_SOFT_output_mode; otherwise leave it unset and
        // the driver keeps its default downmix (graceful degrade to
        // today's behaviour). resolveOutputMode honours the HRTF
        // precedence rule (HRTF on => ALC_ANY_SOFT, never surround).
        if (alcIsExtensionPresent(m_device, "ALC_SOFT_output_mode") == ALC_TRUE)
        {
            const bool hrtfEnabledSetting = (m_hrtf.mode != HrtfMode::Disabled);
            attrs[n++] = ALC_OUTPUT_MODE_SOFT;
            attrs[n++] = resolveOutputMode(m_outputLayout, hrtfEnabledSetting);
        }

        attrs[n] = 0;  // ALC attribute list terminator

        auto resetDevice =
            reinterpret_cast<LPALCRESETDEVICESOFT>(m_alcResetDeviceSOFT);
        if (resetDevice(m_device, attrs) != ALC_TRUE)
        {
            Logger::warning("[AudioEngine] alcResetDeviceSOFT failed — HRTF settings may not be applied");
        }
    }

    notifyHrtfStatus();
}

void AudioEngine::notifyHrtfStatus()
{
    if (m_hrtfStatusListener)
    {
        m_hrtfStatusListener(composeHrtfStatusEvent(m_hrtf, getHrtfStatus()));
    }
}

void AudioEngine::onDeviceChanged()
{
    // Runs on OpenAL's event thread (or a test thread), so it only flags the
    // main thread: no ALC calls and no other engine state.
    m_deviceChangePending.store(true, std::memory_order_release);
}

bool AudioEngine::isDeviceConnected() const
{
    if (m_deviceConnectedQuery)
    {
        return m_deviceConnectedQuery();
    }
    ALCint value = ALC_TRUE;
    if (m_disconnectExtPresent)
    {
        alcGetIntegerv(m_device, ALC_CONNECTED, 1, &value);
    }
    return value != ALC_FALSE;
}

std::optional<std::int64_t> AudioEngine::deviceClock() const
{
    if (m_alcGetInteger64vSOFT == nullptr || m_device == nullptr)
    {
        return std::nullopt;
    }
    ALCint64SOFT nanoseconds = 0;
    reinterpret_cast<LPALCGETINTEGER64VSOFT>(m_alcGetInteger64vSOFT)(
        m_device, ALC_DEVICE_CLOCK_SOFT, 1, &nanoseconds);
    return nanoseconds;
}

void AudioEngine::sampleDeviceClock()
{
    // Longer than the driver goes between two blocks of sound.
    constexpr std::chrono::milliseconds SAMPLE_INTERVAL(250);
    const auto now = std::chrono::steady_clock::now();
    if (now - m_clockSample.takenAt < SAMPLE_INTERVAL)
    {
        return;
    }
    if (const auto clock = deviceClock())
    {
        m_clockSample = {*clock, now, *clock != m_clockSample.deviceNanoseconds};
    }
}

bool AudioEngine::deviceClockRuns() const
{
    // Unchanged since a sample taken only just now says nothing; what that
    // sample found does.
    const auto clock = deviceClock();
    return !clock || *clock != m_clockSample.deviceNanoseconds || m_clockSample.moved;
}

bool AudioEngine::playsOnDefaultDevice() const
{
    if (!m_available || m_device == nullptr || !isDeviceConnected() || !deviceClockRuns())
    {
        return false;
    }
    // Reading the list of devices is what refreshes the default one's name.
    alcGetString(nullptr, ALC_ALL_DEVICES_SPECIFIER);
    const ALCchar* const defaultName = alcGetString(nullptr, ALC_DEFAULT_ALL_DEVICES_SPECIFIER);
    const ALCchar* const openName = alcGetString(m_device, ALC_ALL_DEVICES_SPECIFIER);
    return defaultName != nullptr && openName != nullptr && *openName != '\0'
        && std::string_view(defaultName) == openName;
}

bool AudioEngine::pollAndHandleDeviceChange(JobSystem* workers)
{
    // An unplugged device reads ALC_CONNECTED false (ALC_EXT_disconnect).
    if (m_available && m_device != nullptr)
    {
        if (!isDeviceConnected())
        {
            return onDeviceDisconnected();
        }
        sampleDeviceClock();
    }
    if (advanceReopenRetry(workers))
    {
        return true;
    }
    if (m_deviceChangePending.load(std::memory_order_acquire))
    {
        // The queue may be held up by a long job, and the change is news now.
        dropQueuedProbe();
    }
    if (m_deviceProbe)
    {
        return false;  // a change waits for the answer of a probe that runs
    }

    // Idle fast path: a single relaxed-acquire exchange per frame. The
    // exchange also clears the flag so a change is handled exactly once.
    if (!m_deviceChangePending.exchange(false, std::memory_order_acquire))
    {
        return false;
    }

    switch (decideDeviceSwapAction(m_deviceHotSwapMode))
    {
        case DeviceSwapAction::Ignore:
            return false;
        case DeviceSwapAction::Notify:
            if (m_deviceChangeListener)
            {
                m_deviceChangeListener(AudioDeviceChange::NewDefault);
            }
            return false;
        case DeviceSwapAction::Swap:
            return reopenToDefaultDevice();
    }
    return false;
}

bool AudioEngine::onDeviceDisconnected()
{
    if (!m_available)
    {
        return false;
    }
    const DeviceSwapAction action = decideDeviceSwapAction(m_deviceHotSwapMode);
    if (action == DeviceSwapAction::Swap && reopenToDefaultDevice())
    {
        return true;
    }
    Logger::error("[AudioEngine] Audio device disconnected — audio unavailable");
    m_available = false;
    m_deviceLost = true;
    constexpr std::chrono::milliseconds FIRST_RETRY_DELAY(2000);
    scheduleReopenRetry(FIRST_RETRY_DELAY);
    // The device stays open, so the UI can offer to reopen onto the default,
    // as for a default-device change.
    if (action == DeviceSwapAction::Notify && m_deviceChangeListener)
    {
        m_deviceChangeListener(AudioDeviceChange::Lost);
    }
    return false;
}

void AudioEngine::scheduleReopenRetry(std::chrono::milliseconds delay)
{
    m_reopenRetryDelay = delay;
    m_nextReopenRetry = m_retryClock() + delay;
}

void AudioEngine::dropQueuedProbe()
{
    DeviceProbe::State expected = DeviceProbe::State::Queued;
    if (m_deviceProbe
        && m_deviceProbe->state.compare_exchange_strong(expected, DeviceProbe::State::Dropped))
    {
        m_deviceProbe.reset();
    }
}

bool AudioEngine::advanceReopenRetry(JobSystem* workers)
{
    const bool wanted = m_deviceLost && !m_available
        && decideDeviceSwapAction(m_deviceHotSwapMode) == DeviceSwapAction::Swap;
    if (m_deviceProbe)
    {
        if (m_deviceProbe->state.load(std::memory_order_acquire) != DeviceProbe::State::Done)
        {
            return false;
        }
        const bool opens = m_deviceProbe->opens;
        m_deviceProbe.reset();
        if (!wanted)
        {
            return false;  // back by another way, or the policy changed
        }
        // The reopen tests the device once more, on this thread: the sound
        // server may have gone since, and then a reopen would never return.
        if (opens && reopenToDefaultDevice())
        {
            // The change that brought the device is handled with it.
            m_deviceChangePending.store(false, std::memory_order_release);
            return true;
        }
        constexpr std::chrono::milliseconds LONGEST_RETRY_DELAY(30000);
        scheduleReopenRetry(std::min(m_reopenRetryDelay * 2, LONGEST_RETRY_DELAY));
        return false;
    }
    if (wanted && workers != nullptr && m_retryClock() >= m_nextReopenRetry)
    {
        // The worker holds only the shared answer and a copy of the call, so
        // this engine going away leaves it nothing dangling.
        m_deviceProbe = std::make_shared<DeviceProbe>();
        DeviceProbeCall opens = m_deviceProbeCall ? m_deviceProbeCall : &defaultDeviceOpens;
        workers->submitBackground([probe = m_deviceProbe, opens = std::move(opens)]
        {
            DeviceProbe::State expected = DeviceProbe::State::Queued;
            if (!probe->state.compare_exchange_strong(expected, DeviceProbe::State::Running))
            {
                return;  // dropped while it waited
            }
            probe->opens = opens();
            probe->state.store(DeviceProbe::State::Done, std::memory_order_release);
        });
    }
    return false;
}

bool AudioEngine::defaultDeviceOpens()
{
    ALCdevice* const device = alcOpenDevice(nullptr);
    if (device == nullptr)
    {
        return false;
    }
    alcCloseDevice(device);
    return true;
}

bool AudioEngine::reopenToDefaultDevice()
{
    constexpr const ALCchar* DRIVER_DEFAULT = nullptr;
    // Keyed on the open device, not m_available, so a lost device can come back.
    bool swapped = false;
    m_noDeviceFound = false;
    dropQueuedProbe();  // this call finds out for itself
    if (m_deviceReopenCall)
    {
        swapped = m_deviceReopenCall(DRIVER_DEFAULT);
    }
    else if (m_device == nullptr)
    {
        m_noDeviceFound = true;
    }
    else if (m_alcReopenDeviceSOFT != nullptr && !defaultDeviceOpens())
    {
        m_noDeviceFound = true;
        Logger::warning("[AudioEngine] The system offers no sound device — device unchanged");
    }
    else if (m_alcReopenDeviceSOFT != nullptr)
    {
        auto reopen = reinterpret_cast<LPALCREOPENDEVICESOFT>(m_alcReopenDeviceSOFT);
        if (reopen(m_device, DRIVER_DEFAULT, nullptr) == ALC_TRUE)
        {
            swapped = true;
            Logger::info("[AudioEngine] Reopened audio on the default device");
        }
        else
        {
            Logger::warning(
                "[AudioEngine] alcReopenDeviceSOFT failed — device unchanged");
        }
    }

    if (swapped && m_device != nullptr)
    {
        m_available = true;  // a lost device is back
        m_deviceLost = false;
    }

    // Re-evaluate HRTF after the change so `Auto` re-detects headphones and
    // the surround layout is re-applied on the (possibly new) device.
    // A device that could not be left is not reset, since it may be dead and a
    // reset waits for its stream; the status listener is told all the same.
    if (swapped)
    {
        applyHrtfSettings();
    }
    else
    {
        notifyHrtfStatus();
    }
    return swapped;
}

void AudioEngine::setDuckingSnapshot(float duckingGain)
{
    // Phase 10.9 P3: clamp on ingest so every downstream reader sees
    // a canonical [0, 1] value and doesn't need to re-clamp.
    m_duckingSnapshot = std::max(0.0f, std::min(1.0f, duckingGain));
}

void AudioEngine::setBusDuckSnapshot(
    const std::array<float, AudioBusCount>& duck)
{
    // AX13: clamp each per-bus router duck on ingest, mirroring the
    // global snapshot's canonical-[0,1] contract.
    for (std::size_t i = 0; i < AudioBusCount; ++i)
    {
        m_busDuckSnapshot[i] = std::max(0.0f, std::min(1.0f, duck[i]));
    }
}

bool AudioEngine::isSourcePlaying(unsigned int source) const
{
    if (!m_available || source == 0)
    {
        return false;
    }
    ALint state = AL_INITIAL;
    alGetSourcei(source, AL_SOURCE_STATE, &state);
    return state == AL_PLAYING;
}

std::optional<float> AudioEngine::playbackSeconds(unsigned int source) const
{
    if (!m_available || source == 0)
    {
        return std::nullopt;
    }
    ALint state = AL_INITIAL;
    alGetSourcei(source, AL_SOURCE_STATE, &state);
    if (state != AL_PLAYING && state != AL_PAUSED)
    {
        return std::nullopt;
    }
    ALfloat seconds = 0.0f;
    alGetSourcef(source, AL_SEC_OFFSET, &seconds);
    return seconds;
}

void AudioEngine::applySourceState(unsigned int source,
                                   const AudioSourceAlState& state)
{
    // Phase 10.9 P2: per-frame AL state push for component-driven
    // sources. Same call shape as playSoundSpatial's initial
    // upload but issued every frame so edits to the component
    // (pitch slider, moving velocity, changing material) are heard
    // immediately rather than only on next playback.
    if (!m_available || source == 0)
    {
        return;
    }
    // 3D_E-1257 — this voice's gain and curve now come from its component:
    // keep the eviction score's view current and mark it so the engine-wide
    // passes leave it alone.
    if (auto it = m_livePlaybacks.find(source); it != m_livePlaybacks.end())
    {
        SourceMix& mix = it->second;
        mix.componentDriven = true;
        mix.audibleGain     = state.audibleGain;
        mix.unduckedGain    = state.unduckedGain;
        mix.positioned      = state.spatial;
        mix.position        = state.position;
        mix.model           = state.attenuationModel;
        mix.attenuation     = {state.referenceDistance, state.maxDistance, state.rolloffFactor};
    }
    alSource3f(source, AL_POSITION,
               state.position.x, state.position.y, state.position.z);
    alSource3f(source, AL_VELOCITY,
               state.velocity.x, state.velocity.y, state.velocity.z);
    alSourcef(source, AL_PITCH,               state.pitch);
    alSourcef(source, AL_GAIN,                state.gain);
    alSourcef(source, AL_REFERENCE_DISTANCE,  state.referenceDistance);
    alSourcef(source, AL_MAX_DISTANCE,        state.maxDistance);
    alSourcef(source, AL_ROLLOFF_FACTOR,      state.rolloffFactor);
    alSourcei(source, AL_DISTANCE_MODEL,
              static_cast<ALint>(alDistanceModelFor(state.attenuationModel)));
    if (state.spatial)
    {
        alSourcei(source, AL_SOURCE_RELATIVE, AL_FALSE);
        spatializeBuffer(source);
    }
    else
    {
        applyNonSpatialMode(source);  // after the rolloff above, which it may zero
    }

    // AX6 — per-source high-frequency damping via the EFX direct
    // low-pass filter. Binding AL_DIRECT_FILTER copies the filter's
    // *current* params into the source, so we rewrite GAINHF and
    // re-bind every frame. Skipped for 2D/non-spatial sources (distance
    // is meaningless) and when EFX is unavailable. A gainHf at unity
    // means "no damping" → clear any previously-bound filter, since
    // pool sources are reused and a stale filter must not linger.
    if (m_lowPassFilter != 0)
    {
        const float hf = std::clamp(state.lowPassGainHf, 0.0f, 1.0f);
        if (state.spatial && hf < 0.9999f)
        {
            auto filterf = reinterpret_cast<LPALFILTERF>(m_alFilterf);
            filterf(m_lowPassFilter, AL_LOWPASS_GAIN,   1.0f);  // broadband: AL_GAIN already set
            filterf(m_lowPassFilter, AL_LOWPASS_GAINHF, hf);
            alSourcei(source, AL_DIRECT_FILTER,
                      static_cast<ALint>(m_lowPassFilter));
        }
        else
        {
            alSourcei(source, AL_DIRECT_FILTER, AL_FILTER_NULL);
        }
    }

    const bool inReverb = state.spatial && state.reverbSend > 0.0f;
    applyReverbSends(source, inReverb);
    if (const auto it = m_livePlaybacks.find(source); it != m_livePlaybacks.end())
    {
        it->second.inReverb = inReverb;
    }
}

void AudioEngine::applyReverbSends(unsigned int source, bool inReverb)
{
    // Pool sources are reused, so one that is dry (or 2D) must be cleared, or
    // it would still feed the slots of its last owner.
    for (int send = 0; isReverbAvailable() && send < reverbSendCount(); ++send)
    {
        const int slot = inReverb ? m_reverbSends[static_cast<std::size_t>(send)] : -1;
        const unsigned int slotId = slot >= 0 ? m_reverbSlots[static_cast<std::size_t>(slot)] : 0;
        alSource3i(source, AL_AUXILIARY_SEND_FILTER, static_cast<ALint>(slotId), send,
                   AL_FILTER_NULL);
    }
}

void AudioEngine::setReverbSends(int first, int second)
{
    const auto valid = [](int slot) { return slot >= 0 && slot < kReverbSlots ? slot : -1; };
    m_reverbSends = {{valid(first), valid(second)}};
}

bool AudioEngine::createIrSlots()
{
    constexpr ALsizei COUNT = kReverbSlots - kPresetReverbSlot - 1;
    unsigned int* slots = &m_reverbSlots[kPresetReverbSlot + 1];
    reinterpret_cast<LPALGENAUXILIARYEFFECTSLOTS>(m_alGenAuxiliaryEffectSlots)(COUNT, slots);
    if (alGetError() == AL_NO_ERROR)
    {
        return true;
    }
    std::fill(slots, slots + COUNT, 0u);
    return false;
}

void AudioEngine::deleteReverbSlots()
{
    for (int slot = 0; slot < kReverbSlots; ++slot)
    {
        unsigned int& id = m_reverbSlots[static_cast<std::size_t>(slot)];
        if (id != 0)
        {
            attachReverbEffect(slot, AL_EFFECT_NULL);  // or the effect could not be deleted
            reinterpret_cast<LPALDELETEAUXILIARYEFFECTSLOTS>(m_alDeleteAuxiliaryEffectSlots)(1, &id);
            id = 0;
        }
    }
    m_attachedIrs.fill(0);
    m_reverbSends = {{-1, -1}};
}

void AudioEngine::deleteReverbEffect(unsigned int& effect)
{
    if (effect != 0 && m_alDeleteEffects)
    {
        reinterpret_cast<LPALDELETEEFFECTS>(m_alDeleteEffects)(1, &effect);
    }
    effect = 0;
}

void AudioEngine::attachReverbEffect(int slot, unsigned int effect)
{
    reinterpret_cast<LPALAUXILIARYEFFECTSLOTI>(m_alAuxiliaryEffectSloti)(
        m_reverbSlots[static_cast<std::size_t>(slot)], AL_EFFECTSLOT_EFFECT,
        static_cast<ALint>(effect));
}

AudioEngine::ReverbSlotEffect AudioEngine::reverbSlotEffect(int slot) const
{
    const unsigned int slotId =
        slot >= 0 && slot < kReverbSlots ? m_reverbSlots[static_cast<std::size_t>(slot)] : 0;
    auto getSloti = reinterpret_cast<LPALGETAUXILIARYEFFECTSLOTI>(
        slotId != 0 ? alGetProcAddress("alGetAuxiliaryEffectSloti") : nullptr);
    if (getSloti == nullptr)
    {
        return ReverbSlotEffect::None;
    }
    ALint effect = 0;
    getSloti(slotId, AL_EFFECTSLOT_EFFECT, &effect);
    if (effect == 0)
    {
        return ReverbSlotEffect::None;
    }
    return static_cast<unsigned int>(effect) == m_convolutionEffect
        ? ReverbSlotEffect::ImpulseResponse : ReverbSlotEffect::Preset;
}

void AudioEngine::setReverbParams(const ReverbParams& params)
{
    // Push the standard (non-EAX) AL_REVERB_* properties onto the effect,
    // then re-attach the effect to the slot so the change takes hold. No-op
    // until the slot + effect exist (EFX absent or driver-refused).
    if (m_reverbEffect == 0 || m_reverbSlots[kPresetReverbSlot] == 0)
    {
        return;
    }
    // ReverbSystem calls this every frame; most frames repeat the last set.
    if (m_lastReverbParams.has_value() && *m_lastReverbParams == params)
    {
        return;
    }
    auto effectf = reinterpret_cast<LPALEFFECTF>(m_alEffectf);
    effectf(m_reverbEffect, AL_REVERB_DECAY_TIME,        params.decayTime);
    effectf(m_reverbEffect, AL_REVERB_DENSITY,           params.density);
    effectf(m_reverbEffect, AL_REVERB_DIFFUSION,         params.diffusion);
    effectf(m_reverbEffect, AL_REVERB_GAIN,              params.gain);
    effectf(m_reverbEffect, AL_REVERB_GAINHF,            params.gainHf);
    effectf(m_reverbEffect, AL_REVERB_REFLECTIONS_DELAY, params.reflectionsDelay);
    effectf(m_reverbEffect, AL_REVERB_LATE_REVERB_DELAY, params.lateReverbDelay);
    attachReverbEffect(kPresetReverbSlot, m_reverbEffect);
    m_lastReverbParams = params;
    ++m_reverbParamPushes;
}

void AudioEngine::setReverbWetGain(int slot, float gain)
{
    if (slot < 0 || slot >= kReverbSlots)
    {
        return;
    }
    const auto index = static_cast<std::size_t>(slot);
    m_reverbWetGains[index] = std::clamp(gain, 0.0f, 1.0f);
    if (m_reverbSlots[index] == 0)
    {
        return;
    }
    auto slotf =
        reinterpret_cast<LPALAUXILIARYEFFECTSLOTF>(m_alAuxiliaryEffectSlotf);
    slotf(m_reverbSlots[index], AL_EFFECTSLOT_GAIN, m_reverbWetGains[index]);
}

float AudioEngine::reverbWetGain(int slot) const
{
    return slot >= 0 && slot < kReverbSlots ? m_reverbWetGains[static_cast<std::size_t>(slot)] : 0.0f;
}

unsigned int AudioEngine::attachedReverbIr(int slot) const
{
    return slot >= 0 && slot < kReverbSlots ? m_attachedIrs[static_cast<std::size_t>(slot)] : 0;
}

unsigned int AudioEngine::loadReverbIr(const std::string& path)
{
    const std::string safePath = reverbIrPathToRead(path);
    if (safePath.empty())
    {
        return pooledReverbIr(path);
    }
    return poolReverbIr(path, readReverbIr(safePath, deviceSampleRate()),
                        std::numeric_limits<size_t>::max());
}

unsigned int AudioEngine::requestReverbIr(const std::string& path, JobSystem& jobs)
{
    return requestReverbIrWithin(path, jobs, std::numeric_limits<size_t>::max()).buffer;
}

bool AudioEngine::preloadReverbIr(const std::string& path, JobSystem& jobs)
{
    // Fitting under the limit, it evicts none that is pooled already.
    return requestReverbIrWithin(path, jobs, m_reverbIrPool.limitBytes()).settled;
}

AudioEngine::IrRequest AudioEngine::requestReverbIrWithin(const std::string& path, JobSystem& jobs,
                                                          size_t budgetBytes)
{
    ++m_irRequests;
    auto it = m_irReads.find(path);
    if (it == m_irReads.end())
    {
        const std::string safePath = reverbIrPathToRead(path);
        if (safePath.empty())
        {
            return {pooledReverbIr(path), true};
        }
        // What was read for a room that nobody asks for any more goes. A room
        // still wanted asks every frame, among at most a few others.
        constexpr std::uint64_t FORGOTTEN_AFTER_REQUESTS = 8 * kReverbSlots;
        for (auto old = m_irReads.begin(); old != m_irReads.end();)
        {
            const bool forgotten =
                m_irRequests - old->second.lastAsked > FORGOTTEN_AFTER_REQUESTS;
            old = forgotten && old->second.read->isDone() ? m_irReads.erase(old) : std::next(old);
        }
        // The worker holds only the shared result and copies, so a dropped
        // entry, or this engine going away, leaves it nothing dangling.
        auto read = std::make_shared<ReverbIrRead>();
        jobs.submitBackground([read, safePath, rate = deviceSampleRate()]()
        {
            read->run([&] { return readReverbIr(safePath, rate); });
        });
        it = m_irReads.emplace(path, IrReadInFlight{std::move(read), 0}).first;
    }
    it->second.lastAsked = m_irRequests;
    if (!it->second.read->isDone())
    {
        return {0, false};
    }
    const std::shared_ptr<ReverbIrRead> read = it->second.read;
    m_irReads.erase(it);
    return {m_available ? poolReverbIr(path, read->answer(), budgetBytes) : 0, true};
}

bool AudioEngine::isReadingReverbIr(const std::string& path) const
{
    return m_irReads.count(path) != 0;
}

bool AudioEngine::reverbIrReadsDone() const
{
    return std::all_of(m_irReads.begin(), m_irReads.end(), [](const auto& read)
                       { return read.second.read->isDone(); });
}

unsigned int AudioEngine::pooledReverbIr(const std::string& path)
{
    return m_available && m_failedIrLoads.count(path) == 0 ? m_reverbIrPool.find(path) : 0;
}

std::uint32_t AudioEngine::deviceSampleRate() const
{
    ALCint rate = 0;
    alcGetIntegerv(m_device, ALC_FREQUENCY, 1, &rate);
    return rate > 0 ? static_cast<std::uint32_t>(rate) : 0;
}

std::string AudioEngine::reverbIrPathToRead(const std::string& path)
{
    // Path sandbox (design §4.1) — same gate as loadBuffer, run before the
    // availability check so paths can't be probed via the audio API. A
    // remembered failure answers first, as in loadBuffer.
    if (m_failedIrLoads.count(path) != 0)
    {
        return {};
    }
    std::string safePath;
    if (!m_sceneAcousticsDir.empty())
    {
        safePath = PathSandbox::validateDirectlyInFolder(path, m_sceneAcousticsDir);
    }
    if (safePath.empty())
    {
        safePath = validatePath(path);
    }
    if (safePath.empty())
    {
        m_failedIrLoads.insert(path);
        return {};
    }
    // Pooled by the caller's path (mirrors loadBuffer), read from safePath.
    return m_available && m_reverbIrPool.find(path) == 0 ? safePath : std::string();
}

unsigned int AudioEngine::poolReverbIr(const std::string& path,
                                       const std::optional<ReverbIrSamples>& ir, size_t budgetBytes)
{
    if (!ir)
    {
        m_failedIrLoads.insert(path);
        return 0;
    }
    const size_t bytes = ir->bytes();
    if (m_reverbIrPool.bytes() + bytes > budgetBytes)
    {
        return 0;  // would push the pool past the caller's budget
    }

    ALuint buffer = 0;
    alGetError();  // clear an earlier, unrelated error so the check below is this upload's
    alGenBuffers(1, &buffer);
    if (ir->pcm.empty())
    {
        alBufferData(buffer, ir->channels == 1 ? AL_FORMAT_MONO_FLOAT32 : AL_FORMAT_STEREO_FLOAT32,
                     ir->floats.data(), static_cast<ALsizei>(bytes), static_cast<ALsizei>(ir->rate));
    }
    else
    {
        uploadPcm16(buffer, ir->channels, ir->pcm.data(), bytes, ir->rate);
    }
    if (alGetError() != AL_NO_ERROR)
    {
        // Not remembered, as in loadBuffer.
        Logger::error("[AudioEngine] Failed to upload reverb IR: " + path);
        alDeleteBuffers(1, &buffer);
        return 0;
    }

    reapEvictedReverbIrs(
        m_reverbIrPool.insert(path, buffer, bytes));
    return buffer;
}

void AudioEngine::attachReverbIr(int slot, unsigned int irBuffer)
{
    // Only the convolution backend consumes IRs, and only it has these slots.
    if (slot <= kPresetReverbSlot || slot >= kReverbSlots
        || m_reverbSlots[static_cast<std::size_t>(slot)] == 0)
    {
        return;
    }
    const auto index = static_cast<std::size_t>(slot);
    const auto setBuffer = [this, index](unsigned int buffer)
    {
        reinterpret_cast<LPALAUXILIARYEFFECTSLOTI>(m_alAuxiliaryEffectSloti)(
            m_reverbSlots[index], AL_BUFFER, static_cast<ALint>(buffer));
    };
    // The driver prepares the IR when the slot has both it and the convolution
    // effect, so the effect comes last on the way in and goes first on the way
    // out: the work is then done once, and not at all to empty the slot.
    if (irBuffer != 0)
    {
        setBuffer(irBuffer);
        attachReverbEffect(slot, m_convolutionEffect);
        ++m_reverbIrAttaches;
    }
    else
    {
        attachReverbEffect(slot, AL_EFFECT_NULL);
        setBuffer(0);
    }
    m_attachedIrs[index] = irBuffer;
    m_reverbIrPool.setPinned({m_attachedIrs.begin(), m_attachedIrs.end()});
}

void AudioEngine::setReverbIrPoolLimitBytes(size_t bytes)
{
    reapEvictedReverbIrs(m_reverbIrPool.setLimit(bytes));
}

void AudioEngine::reapEvictedReverbIrs(const std::vector<unsigned int>& evicted)
{
    for (unsigned int id : evicted)
    {
        alDeleteBuffers(1, &id);
    }
    if (m_reverbIrPool.bytes() > m_reverbIrPool.limitBytes())
    {
        // Rule 5 — surface the overflow rather than silently exceeding the cap.
        // Only reachable when the pinned + MRU-front IRs alone exceed the limit.
        Logger::warning("[AudioEngine] Reverb IR pool " +
                        std::to_string(m_reverbIrPool.bytes()) +
                        " B exceeds limit " +
                        std::to_string(m_reverbIrPool.limitBytes()) +
                        " B (attached + MRU IRs pinned).");
    }
}

void AudioEngine::updateGains()
{
    if (!m_available) return;

    settlePrefetchedClips();

    // Reap stopped sources first so we don't burn an AL_GAIN upload
    // on a source that is about to drop out of m_livePlaybacks.
    reclaimFinishedSources();

    for (auto& [source, mix] : m_livePlaybacks)
    {
        // A component-driven voice gets its whole gain (duck, occlusion, LOD
        // tier, mute) from applySourceState. AudioSystem calls it after this
        // pass every frame the voice is still its component's, and stops the
        // voice once the entity or component is gone or the scene stops
        // playing. Writing the bare mix gain here would let OpenAL play it,
        // unoccluded and unmuted, until that push lands (3D_E-1257).
        if (mix.componentDriven)
        {
            continue;
        }
        // Phase 10.9 P3: fold the ducking snapshot into every AL_GAIN
        // upload so the engine-wide duck reaches every live source.
        const float gain = resolveSourceGain(
            currentMixer(), mix.bus, mix.sourceVolume, effectiveDuck(mix.bus));
        // AX12: editor solo gate applied at the output upload only (binary
        // {0,1}); resolveSourceGain stays untouched so the eviction/occlusion
        // callers of it remain solo-agnostic.
        alSourcef(source, AL_GAIN,
                  gain * busSoloMultiplier(currentMixer(), mix.bus));
        // The listener may have walked into another room since it started.
        if (mix.positioned)
        {
            applyRegionReverb(source, mix);
        }
    }
}

void AudioEngine::reclaimFinishedSources()
{
    // 3D_E-0740 — only the engine's own playbacks are reclaimed. A source a
    // caller took with acquireSource and kept (a music layer's streaming
    // source) reads AL_STOPPED after an underrun; freeing it detached its
    // queued buffers and let the next playSound take it from under its owner.
    for (size_t i = 0; i < m_sourcePool.size(); ++i)
    {
        if (m_sourceInUse[i] && m_livePlaybacks.count(m_sourcePool[i]) != 0)
        {
            ALint state;
            alGetSourcei(m_sourcePool[i], AL_SOURCE_STATE, &state);
            if (state == AL_STOPPED)
            {
                alSourcei(m_sourcePool[i], AL_BUFFER, 0);
                m_sourceInUse[i] = false;
                m_sourceTicket[i] = 0;
                m_livePlaybacks.erase(m_sourcePool[i]);
            }
        }
    }
}

} // namespace Vestige
