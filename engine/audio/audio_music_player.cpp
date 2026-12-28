// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file audio_music_player.cpp
/// @brief Streaming-music player implementation (W8 part 2/2).

#include "audio/audio_music_player.h"
#include "profiler/run_inputs.h"
#include "audio/audio_clip.h"

#include "audio/audio_engine.h"
#include "audio/audio_mixer.h"
#include "core/logger.h"

#include <AL/al.h>

#include <algorithm>
#include <cstdint>
#include <vector>

// stb_vorbis declarations only; implementation symbols come from the
// existing external/stb/stb_vorbis_impl.cpp TU (mirrors audio_clip.cpp).
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

namespace Vestige
{

namespace
{
/// Bound on the per-tick refill loop. A healthy track returns data on
/// every non-EOF decode, so the loop terminates when the planner's
/// keep-ahead target is met or the ring is full (≤ kBuffersPerLayer
/// queues). The +1 absorbs a single EOF/rewind hiccup mid-fill. A
/// corrupt or zero-length file (perpetual 0-frame reads) would otherwise
/// spin; this cap stops it. A chunk OpenAL refuses ends the loop at once.
constexpr std::size_t kMaxRefillIterations = kBuffersPerLayer + 1;

/// How often a playing layer that got no source asks the pool again. A
/// full pool asks the evictor and logs a warning on every refusal, so the
/// retry is spaced out rather than made every frame.
constexpr float kSourceRetrySeconds = 0.25f;

/// First and longest wait before a layer decodes again after OpenAL refused
/// a chunk. The wait doubles on each refusal in a row, so a lasting error
/// skips a chunk at most every few seconds instead of racing through the
/// track.
constexpr float kQueueRetryFirstSeconds = 0.25f;
constexpr float kQueueRetryMaxSeconds = 4.0f;

/// Clears the gain, spatial and looping state a pooled source's last
/// owner may have left; update() pushes the layer's gain next frame. Music is not positional: a plain layer plays pinned to the
/// listener; an ambisonic one stays world-locked, matching the engine's
/// non-spatial playbacks. Neither falls off with distance.
void resetMusicSourceState(ALuint source, int channels)
{
    alSourcef(source, AL_GAIN, 0.0f);
    alSourcei(source, AL_LOOPING, AL_FALSE);
    alSourcei(source, AL_SOURCE_RELATIVE, channels == 4 ? AL_FALSE : AL_TRUE);
    alSource3f(source, AL_POSITION, 0.0f, 0.0f, 0.0f);
    alSource3f(source, AL_VELOCITY, 0.0f, 0.0f, 0.0f);
    alSourcef(source, AL_ROLLOFF_FACTOR, 0.0f);
}

/// Whether a track that does not loop for ever has nothing left to decode:
/// it finished, or was stopped while its last buffers played.
bool hasPlayedOut(const StreamingLayer& layer)
{
    const MusicStreamState& stream = layer.stream;
    return stream.finished
        || (layer.decoderJustHitEof && stream.maxLoops >= 0
            && stream.loopCount > static_cast<std::uint32_t>(stream.maxLoops));
}

/// Puts a stopped layer back to the start of its track, as if just loaded;
/// its loop policy and gain stay.
void rewindToStart(StreamingLayer& layer)
{
    stb_vorbis_seek_start(layer.decoder);
    layer.decoderJustHitEof = false;
    layer.stream.totalFramesDecoded = 0;
    layer.stream.totalFramesConsumed = 0;
    layer.stream.loopCount = 0;
    layer.stream.trackFullyDecodedOnce = false;
    layer.stream.finished = false;
}
}

AudioMusicPlayer::AudioMusicPlayer(AudioEngine& engine)
    : m_engine(engine)
{
    for (std::size_t i = 0; i < MusicLayerCount; ++i)
    {
        m_layers[i].id = static_cast<MusicLayer>(i);
    }
}

AudioMusicPlayer::~AudioMusicPlayer()
{
    clearAllLayers();
}

StreamingLayer& AudioMusicPlayer::layerFor(MusicLayer layer)
{
    return m_layers[static_cast<std::size_t>(layer)];
}

const StreamingLayer& AudioMusicPlayer::layerFor(MusicLayer layer) const
{
    return m_layers[static_cast<std::size_t>(layer)];
}

bool AudioMusicPlayer::loadLayer(MusicLayer layer, const std::string& clipPath)
{
    // Drop any existing track on this layer first (closes the decoder,
    // releases the source + AL buffers).
    unloadLayer(layer);

    // Sandbox the path the same way AudioEngine::loadBuffer does before
    // any decoder touches it. Empty return == rejected (escaped roots).
    const std::string safePath = m_engine.resolveSandboxedPath(clipPath);
    if (safePath.empty())
    {
        Logger::warning("[AudioMusicPlayer] music clip rejected by sandbox: "
                        + clipPath);
        return false;
    }

    int error = 0;
    noteRunInput(safePath);
    stb_vorbis* decoder =
        stb_vorbis_open_filename(safePath.c_str(), &error, nullptr);
    if (decoder == nullptr)
    {
        Logger::warning("[AudioMusicPlayer] failed to open music clip "
                        + safePath + " (stb_vorbis error "
                        + std::to_string(error) + ")");
        return false;
    }

    const stb_vorbis_info info = stb_vorbis_get_info(decoder);
    if (!formatInRange(static_cast<std::uint32_t>(info.channels), info.sample_rate))
    {
        Logger::warning("[AudioMusicPlayer] music clip " + clipPath + " has "
                        + std::to_string(info.channels) + " channels at "
                        + std::to_string(info.sample_rate)
                        + " Hz, outside the supported range; not loaded");
        stb_vorbis_close(decoder);
        return false;
    }
    if (alFormatForChannels(static_cast<std::uint32_t>(info.channels)) == 0)
    {
        // 3D_E-0743 — a layout nothing can play would stream as noise.
        Logger::warning("[AudioMusicPlayer] music clip " + clipPath + " has "
                        + std::to_string(info.channels)
                        + " channels, not a supported layout; not loaded");
        stb_vorbis_close(decoder);
        return false;
    }

    StreamingLayer& slot = layerFor(layer);
    slot.id         = layer;
    slot.clipPath   = clipPath;
    slot.decoder    = decoder;
    slot.channels   = info.channels;
    slot.sampleRate = static_cast<int>(info.sample_rate);
    slot.active     = false;
    slot.decoderJustHitEof = false;

    slot.stream = MusicStreamState{};
    slot.stream.sampleRate = info.sample_rate;
    slot.stream.totalFramesInFile =
        stb_vorbis_stream_length_in_samples(decoder);

    slot.gain = MusicLayerState{};

    // With no device now, startOnNewSource makes the AL buffers once one is
    // there. freeBuffers is seeded all the same, so the refill loop decodes.
    slot.buffers.fill(0);
    slot.freeBuffers.assign(slot.buffers.begin(), slot.buffers.end());
    if (m_engine.isAvailable())
    {
        makeBuffers(slot);
    }

    return true;
}

bool AudioMusicPlayer::makeBuffers(StreamingLayer& slot)
{
    if (slot.buffers[0] != 0)
    {
        return true;
    }
    alGetError();  // clear an earlier, unrelated error so the check below is this call's
    alGenBuffers(static_cast<ALsizei>(kBuffersPerLayer), slot.buffers.data());
    if (alGetError() != AL_NO_ERROR)
    {
        slot.buffers.fill(0);
        if (!m_warnedNoBuffers)
        {
            Logger::warning("[AudioMusicPlayer] OpenAL gave no buffers for music clip "
                            + slot.clipPath + "; trying again");
            m_warnedNoBuffers = true;
        }
        return false;
    }
    slot.freeBuffers.assign(slot.buffers.begin(), slot.buffers.end());
    return true;
}

void AudioMusicPlayer::playLayer(MusicLayer layer)
{
    StreamingLayer& slot = layerFor(layer);
    if (slot.decoder == nullptr || slot.active)
    {
        return;  // No track loaded, or already playing.
    }

    if (hasPlayedOut(slot))
    {
        rewindToStart(slot);
    }
    slot.active = true;
    slot.gain.targetGain = 1.0f;

    if (!m_engine.isAvailable())
    {
        // No device: only advance the decode state machine.
        refillLayer(slot);
        return;
    }
    startOnNewSource(slot);
}

bool AudioMusicPlayer::startOnNewSource(StreamingLayer& slot)
{
    slot.source = m_engine.acquireSource(SoundPriority::Normal);
    if (slot.source == 0)
    {
        // Pool full: stay active and ask again from update(). Nothing is
        // decoded meanwhile, since there is nowhere to queue it.
        slot.sourceRetrySeconds = kSourceRetrySeconds;
        return false;
    }
    if (!makeBuffers(slot))
    {
        m_engine.releaseSource(slot.source);
        slot.source = 0;
        slot.sourceRetrySeconds = kSourceRetrySeconds;
        return false;
    }
    resetMusicSourceState(slot.source, slot.channels);
    // Nothing is queued on a new source, so audio decoded while there was no
    // device counts as played; else the planner sees a full keep-ahead.
    slot.stream.totalFramesConsumed = slot.stream.totalFramesDecoded;

    // Prime the ring to the planner's keep-ahead target before play so
    // the source never starts underran.
    refillLayer(slot);

    if (slot.source != 0)  // refillLayer stops a track that has finished.
    {
        alSourcePlay(slot.source);
    }
    return true;
}

void AudioMusicPlayer::setLayerTargetGain(MusicLayer layer, float targetGain)
{
    layerFor(layer).gain.targetGain = std::clamp(targetGain, 0.0f, 1.0f);
}

void AudioMusicPlayer::setLayerLooping(MusicLayer layer, bool loop)
{
    layerFor(layer).stream.maxLoops = loop ? -1 : 0;
}

void AudioMusicPlayer::stopLayer(MusicLayer layer)
{
    StreamingLayer& slot = layerFor(layer);
    if (slot.source != 0)
    {
        m_engine.releaseSource(slot.source);  // stops and unqueues all.
        slot.source = 0;
    }
    // Every buffer is off the source now. The decoder stays where it is,
    // so the audio that was queued but unplayed counts as played; without
    // this the planner sees a full keep-ahead and a restart queues nothing.
    slot.freeBuffers.assign(slot.buffers.begin(), slot.buffers.end());
    slot.stream.totalFramesConsumed = slot.stream.totalFramesDecoded;
    slot.active = false;
    slot.queueRetrySeconds = 0.0f;
    slot.queueRetryDelaySeconds = 0.0f;
}

void AudioMusicPlayer::unloadLayer(MusicLayer layer)
{
    StreamingLayer& slot = layerFor(layer);
    stopLayer(layer);

    if (m_engine.isAvailable() && slot.buffers[0] != 0)
    {
        alDeleteBuffers(static_cast<ALsizei>(kBuffersPerLayer),
                        slot.buffers.data());
    }
    slot.buffers.fill(0);
    slot.freeBuffers.clear();

    if (slot.decoder != nullptr)
    {
        stb_vorbis_close(slot.decoder);
        slot.decoder = nullptr;
    }
    slot.clipPath.clear();
    slot.channels = 0;
    slot.decoderJustHitEof = false;
    slot.stream = MusicStreamState{};
    slot.gain = MusicLayerState{};
}

void AudioMusicPlayer::clearAllLayers()
{
    for (std::size_t i = 0; i < MusicLayerCount; ++i)
    {
        unloadLayer(static_cast<MusicLayer>(i));
    }
    clearStingers();
}

void AudioMusicPlayer::clearStingers()
{
    m_stingers.clear();
}

void AudioMusicPlayer::applyIntensity(float intensity, float silence)
{
    const MusicLayerWeights weights = intensityToLayerWeights(intensity, silence);
    for (StreamingLayer& slot : m_layers)
    {
        if (slot.decoder != nullptr)
        {
            slot.gain.targetGain = std::clamp(weights.weightOf(slot.id), 0.0f, 1.0f);
        }
    }
}

StreamTickPlan AudioMusicPlayer::stepDecodeOnce(StreamingLayer& layer)
{
    // Pass the *transient* per-tick EOF flag, never the sticky
    // MusicStreamState::trackFullyDecodedOnce — the sticky flag would
    // re-fire rewindForLoop every call.
    StreamTickPlan plan = planStreamTick(layer.stream, layer.decoderJustHitEof);

    if (plan.rewindForLoop)
    {
        stb_vorbis_seek_start(layer.decoder);
        layer.decoderJustHitEof = false;
    }

    if (plan.framesToDecode == 0)
    {
        return plan;  // Keep-ahead met / back-pressure / finished.
    }

    // planStreamTick clamps framesToDecode to one chunk; decode exactly that.
    const int channels = std::max(1, layer.channels);
    std::vector<short> scratch(static_cast<std::size_t>(plan.framesToDecode)
                               * static_cast<std::size_t>(channels));
    const int gotFrames = stb_vorbis_get_samples_short_interleaved(
        layer.decoder, channels, scratch.data(),
        static_cast<int>(scratch.size()));

    // 0 frames == EOF (or an unrecoverable decode error). A genuinely
    // corrupt file rewinds, re-hits the bad packet, and would loop fast;
    // warn once so the operator can spot it. Partial reads (0 < got <
    // requested) are packet-boundary short reads, NOT EOF.
    const bool reachedEof = (gotFrames <= 0);
    if (reachedEof)
    {
        layer.decoderJustHitEof = true;
        if (!m_warnedCorruptDecode && layer.stream.totalFramesInFile > 0
            && layer.stream.totalFramesDecoded == 0)
        {
            Logger::warning("[AudioMusicPlayer] music clip " + layer.clipPath
                            + " decoded 0 frames on first read — corrupt or "
                              "empty input?");
            m_warnedCorruptDecode = true;
        }
    }

    bool droppedChunk = false;
    if (gotFrames > 0 && layer.source != 0 && !layer.freeBuffers.empty())
    {
        const ALuint dst = layer.freeBuffers.front();
        alGetError();  // clear an earlier, unrelated error so the checks below are this chunk's
        bool queued = uploadPcm16(dst, static_cast<std::uint32_t>(channels), scratch.data(),
                                  static_cast<std::size_t>(gotFrames * channels)
                                      * sizeof(std::int16_t),
                                  static_cast<std::uint32_t>(layer.sampleRate))
                      && alGetError() == AL_NO_ERROR;
        if (queued)
        {
            alSourceQueueBuffers(layer.source, 1, &dst);
            queued = (alGetError() == AL_NO_ERROR);
        }
        if (queued)
        {
            layer.freeBuffers.pop_front();
            layer.queueRetryDelaySeconds = 0.0f;
        }
        else
        {
            // The buffer stays free; the chunk is skipped, and the layer
            // waits before decoding again.
            droppedChunk = true;
            layer.queueRetryDelaySeconds =
                layer.queueRetryDelaySeconds <= 0.0f
                    ? kQueueRetryFirstSeconds
                    : std::min(layer.queueRetryDelaySeconds * 2.0f, kQueueRetryMaxSeconds);
            layer.queueRetrySeconds = layer.queueRetryDelaySeconds;
            if (!m_warnedQueueError)
            {
                Logger::warning("[AudioMusicPlayer] music clip " + layer.clipPath
                                + " chunk could not be uploaded or queued; "
                                  "skipping it");
                m_warnedQueueError = true;
            }
        }
    }

    // AX12 — accumulate this chunk (down-mixed to mono float) into the layer's
    // frame buffer for the spectrum viewer. Concatenated across a frame's chunks
    // (§3.2), submitted once per layer in update(). Only while the tap is active.
    if (gotFrames > 0 && m_engine.mixMonitor().isActive())
    {
        const std::size_t base = layer.analysisFrame.size();
        layer.analysisFrame.resize(base + static_cast<std::size_t>(gotFrames));
        for (int f = 0; f < gotFrames; ++f)
        {
            float acc = 0.0f;
            for (int c = 0; c < channels; ++c)
            {
                acc += static_cast<float>(
                    scratch[static_cast<std::size_t>(f) *
                                static_cast<std::size_t>(channels) +
                            static_cast<std::size_t>(c)]);
            }
            layer.analysisFrame[base + static_cast<std::size_t>(f)] =
                (acc / static_cast<float>(channels)) / 32768.0f;
        }
    }

    notifyStreamFramesDecoded(layer.stream,
                              static_cast<std::uint64_t>(std::max(0, gotFrames)),
                              reachedEof);
    if (droppedChunk)
    {
        // Counted as played, so the keep-ahead plan matches what is queued.
        notifyStreamFramesConsumed(layer.stream, static_cast<std::uint64_t>(gotFrames));
    }
    return plan;
}

void AudioMusicPlayer::refillLayer(StreamingLayer& layer)
{
    // Top the ring up to the planner's keep-ahead target. Bounded so a
    // corrupt/empty file can't spin (see kMaxRefillIterations).
    for (std::size_t i = 0; i < kMaxRefillIterations; ++i)
    {
        if (layer.queueRetrySeconds > 0.0f)
        {
            break;  // OpenAL refused a chunk; wait out the back-off.
        }
        // With a live device the ring caps in-flight chunks; once every
        // buffer is queued, wait for the next unqueue.
        if (m_engine.isAvailable() && layer.freeBuffers.empty())
        {
            break;
        }

        const StreamTickPlan plan = stepDecodeOnce(layer);
        if (plan.trackFinished)
        {
            stopLayer(layer.id);
            return;
        }
        if (plan.framesToDecode == 0 && !plan.rewindForLoop)
        {
            break;  // Keep-ahead met / back-pressure — nothing more to do.
        }
    }
}

void AudioMusicPlayer::creditConsumedFrames(StreamingLayer& layer, bool deviceLive,
                                            float deltaSeconds)
{
    if (deviceLive && layer.source != 0)
    {
        // OpenAL drains the queue; reap processed buffers and credit
        // their frames to the consume counter.
        ALint processed = 0;
        alGetSourcei(layer.source, AL_BUFFERS_PROCESSED, &processed);
        while (processed-- > 0)
        {
            ALuint freed = 0;
            alSourceUnqueueBuffers(layer.source, 1, &freed);
            ALint sizeBytes = 0;
            alGetBufferi(freed, AL_SIZE, &sizeBytes);
            const int channels = std::max(1, layer.channels);
            const std::uint64_t framesConsumed =
                static_cast<std::uint64_t>(sizeBytes)
                / (sizeof(short) * static_cast<std::uint64_t>(channels));
            notifyStreamFramesConsumed(layer.stream, framesConsumed);
            layer.freeBuffers.push_back(freed);
        }
    }
    else if (layer.active)
    {
        // No AL device to drain the queue: advance the consume counter by
        // wall-clock so the planner's back-pressure and loop logic progress
        // deterministically in headless tests. Capped at the in-flight gap
        // so consumed never outruns decoded.
        const std::uint64_t elapsed = static_cast<std::uint64_t>(
            deltaSeconds * static_cast<float>(layer.sampleRate));
        const std::uint64_t inFlight =
            layer.stream.totalFramesDecoded >= layer.stream.totalFramesConsumed
                ? layer.stream.totalFramesDecoded - layer.stream.totalFramesConsumed
                : 0;
        notifyStreamFramesConsumed(layer.stream, std::min(elapsed, inFlight));
    }
}

void AudioMusicPlayer::refillLayerAndTap(StreamingLayer& layer)
{
    const bool tapActive = m_engine.mixMonitor().isActive();
    if (tapActive)
    {
        layer.analysisFrame.clear();  // fresh per-frame accumulation
    }
    refillLayer(layer);
    // AX12: submit this layer's concatenated newly-decoded PCM once (Music
    // bus, content gain = pre-solo analysisGain) to the spectrum viewer.
    if (tapActive && !layer.analysisFrame.empty())
    {
        m_engine.mixMonitor().submit(AudioBus::Music,
                                     layer.analysisFrame.data(),
                                     layer.analysisFrame.size(),
                                     layer.analysisGain, layer.sampleRate);
    }
}

void AudioMusicPlayer::update(float deltaSeconds)
{
    // True no-op for non-positive dt (mirrors MusicStingerQueue::advance).
    if (deltaSeconds <= 0.0f)
    {
        return;
    }

    const bool deviceLive = m_engine.isAvailable();
    const AudioMixer* mixer = m_engine.getMixerSnapshot();
    // AX13 — streaming music is the prime side-chain target (it dips under
    // dialogue), so fold in the router's Music-bus duck on top of the
    // global manual duck. The music player is a separate gain path from
    // AudioEngine::updateGains, so it resolves the effective duck itself.
    const float duckGain =
        m_engine.getDuckingSnapshot()
        * m_engine.getBusDuckSnapshot()[static_cast<std::size_t>(AudioBus::Music)];

    for (StreamingLayer& layer : m_layers)
    {
        if (layer.decoder == nullptr)
        {
            continue;  // Not loaded.
        }

        // A playing layer whose start found the pool full asks again
        // now and then, and does nothing else until it holds a source.
        // Its gain holds too, so a late start fades in like a prompt one.
        if (deviceLive && layer.active && layer.source == 0)
        {
            layer.sourceRetrySeconds -= deltaSeconds;
            if (layer.sourceRetrySeconds > 0.0f || !startOnNewSource(layer))
            {
                continue;
            }
        }

        // 1. Advance the gain slew.
        advanceMusicLayer(layer.gain, deltaSeconds);

        // 2. Push the composed gain to the source. Fold the Music-bus +
        //    master + ducking gain in so the mixer's Music slider
        //    actually controls streaming music (a raw pool source is not
        //    in AudioEngine::updateGains' registered set, so we resolve
        //    it here — same math playSound* uses at upload time).
        if (deviceLive && layer.source != 0)
        {
            const float contentGain =
                mixer != nullptr
                    ? resolveSourceGain(*mixer, AudioBus::Music,
                                        layer.gain.currentGain, duckGain)
                    : layer.gain.currentGain * duckGain;  // no snapshot yet: all buses at 1
            layer.analysisGain = contentGain;  // AX12: pre-solo content gain (§3.4)
            float effective = contentGain;
            // AX12: editor solo gate on the live music output (output-only).
            if (mixer != nullptr)
            {
                effective *= busSoloMultiplier(*mixer, AudioBus::Music);
            }
            alSourcef(layer.source, AL_GAIN, effective);
        }

        // 3. Advance the consume counter.
        creditConsumedFrames(layer, deviceLive, deltaSeconds);

        // 4. Skip the rest for a loaded-but-stopped layer.
        if (!layer.active)
        {
            continue;
        }

        // 5. Top the buffer ring back up to the keep-ahead target, unless
        //    the layer is waiting after OpenAL refused a chunk.
        layer.queueRetrySeconds = std::max(0.0f, layer.queueRetrySeconds - deltaSeconds);
        const bool wasFinished = layer.stream.finished;
        refillLayerAndTap(layer);
        if (layer.stream.finished && !wasFinished)
        {
            // refillLayer already called stopLayer on a finished track.
            continue;
        }

        // 6. Resume if OpenAL stopped the source on a transient underrun
        //    (queue briefly emptied between ticks). Only when we still
        //    have queued buffers to play.
        if (deviceLive && layer.source != 0)
        {
            ALint state = 0;
            alGetSourcei(layer.source, AL_SOURCE_STATE, &state);
            ALint queued = 0;
            alGetSourcei(layer.source, AL_BUFFERS_QUEUED, &queued);
            if (state == AL_STOPPED && queued > 0)
            {
                alSourcePlay(layer.source);
                if (!m_warnedUnderrun)
                {
                    Logger::warning("[AudioMusicPlayer] streaming-music underrun "
                                    "(queue emptied); resuming. Recurrence means "
                                    "the chunk size is too small for the IO budget.");
                    m_warnedUnderrun = true;
                }
            }
        }
    }

    // Drain ready stingers onto the one-shot path, routed through the
    // Music bus so they duck with the streaming layers.
    const std::vector<MusicStinger> ready = m_stingers.advance(deltaSeconds);
    for (const MusicStinger& s : ready)
    {
        m_engine.playSound2D(s.clipPath, s.volume, AudioBus::Music,
                             SoundPriority::Normal);
    }
}

void AudioMusicPlayer::enqueueStinger(const MusicStinger& stinger)
{
    m_stingers.enqueue(stinger);
}

bool AudioMusicPlayer::isLayerLoaded(MusicLayer layer) const
{
    return layerFor(layer).decoder != nullptr;
}

bool AudioMusicPlayer::isLayerPlaying(MusicLayer layer) const
{
    return layerFor(layer).active;
}

bool AudioMusicPlayer::isLayerFinished(MusicLayer layer) const
{
    return layerFor(layer).stream.finished;
}

float AudioMusicPlayer::getLayerGain(MusicLayer layer) const
{
    return layerFor(layer).gain.currentGain;
}

float AudioMusicPlayer::getLayerTargetGain(MusicLayer layer) const
{
    return layerFor(layer).gain.targetGain;
}

float AudioMusicPlayer::getLayerBufferedSeconds(MusicLayer layer) const
{
    return computeStreamBufferedSeconds(layerFor(layer).stream);
}

std::size_t AudioMusicPlayer::getActiveLayerCount() const
{
    std::size_t count = 0;
    for (const StreamingLayer& layer : m_layers)
    {
        if (layer.active && layer.source != 0)
        {
            ++count;
        }
    }
    return count;
}

std::size_t AudioMusicPlayer::getLayerFreeBufferCount(MusicLayer layer) const
{
    return layerFor(layer).freeBuffers.size();
}

const MusicStreamState& AudioMusicPlayer::getLayerStreamState(MusicLayer layer) const
{
    return layerFor(layer).stream;
}

bool AudioMusicPlayer::getLayerDecoderAtEof(MusicLayer layer) const
{
    return layerFor(layer).decoderJustHitEof;
}

} // namespace Vestige
