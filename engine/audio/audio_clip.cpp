// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file audio_clip.cpp
/// @brief AudioClip implementation — loads and decodes audio files.
#include "audio/audio_clip.h"
#include "profiler/run_inputs.h"
#include "core/logger.h"

#include <AL/al.h>
#include <AL/alext.h>

#include <dr_wav.h>
#include <dr_mp3.h>
#include <dr_flac.h>

// stb_vorbis declarations only (implementation compiled in stb_vorbis_impl.cpp)
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <system_error>

namespace Vestige
{

/// @brief Maximum audio duration in frames (CVE-2025-14369), and maximum
/// samples across all channels: 30 minutes of 48 kHz stereo, so an 8-channel
/// file cannot reach four times that (3D_E-1032). loadWav checks both before
/// allocating; the MP3, FLAC and OGG loaders decode a chunk at a time and stop
/// at them (decodeCapped), so no file allocates past them.
static constexpr uint64_t MAX_AUDIO_FRAMES = 48000ULL * 60 * 30;  // ~30 minutes at 48kHz
static constexpr uint64_t MAX_AUDIO_SAMPLES = MAX_AUDIO_FRAMES * 2;
static constexpr uint32_t MAX_AUDIO_CHANNELS = 8;
static constexpr uint32_t MIN_SAMPLE_RATE = 8000;
static constexpr uint32_t MAX_SAMPLE_RATE = 192000;

bool formatInRange(uint32_t channels, uint32_t sampleRate)
{
    return channels > 0 && channels <= MAX_AUDIO_CHANNELS
        && sampleRate >= MIN_SAMPLE_RATE && sampleRate <= MAX_SAMPLE_RATE;
}

namespace
{

/// Decodes into @a out a chunk at a time and refuses a file longer than
/// MAX_AUDIO_FRAMES, or holding more than MAX_AUDIO_SAMPLES, once it passes it. @a readFrames fills up to the asked
/// number of interleaved frames and returns how many it read, 0 at the end.
/// @a expectedFrames is the length the file's header gives (0 = unknown); @a out
/// is reserved for it, up to the caps, so it is not regrown while decoding.
template <typename ReadFrames>
bool decodeCapped(uint32_t channels, std::vector<int16_t>& out, uint64_t& frames,
                  uint64_t expectedFrames, ReadFrames readFrames)
{
    constexpr uint64_t CHUNK_FRAMES = 4096;
    const uint64_t reserveFrames =
        std::min({expectedFrames, MAX_AUDIO_FRAMES, MAX_AUDIO_SAMPLES / channels});
    out.reserve(static_cast<size_t>(reserveFrames * channels));
    std::vector<int16_t> chunk(static_cast<size_t>(CHUNK_FRAMES) * channels);
    frames = 0;
    for (;;)
    {
        const uint64_t got = readFrames(chunk.data(), CHUNK_FRAMES);
        if (got == 0)
        {
            return true;
        }
        if (frames + got > MAX_AUDIO_FRAMES || (frames + got) * channels > MAX_AUDIO_SAMPLES)
        {
            return false;
        }
        out.insert(out.end(), chunk.begin(),
                   chunk.begin() + static_cast<std::ptrdiff_t>(got * channels));
        frames += got;
    }
}

/// 3D_E-1258 — Vorbis (Vorbis I spec §4.3.9) orders 5.1 as FL FC FR BL BR LFE and 7.1 as
/// FL FC FR SL SR BL BR LFE; OpenAL's AL_FORMAT_51CHN16 / 71CHN16 want
/// FL FR FC LFE BL BR (SL SR), the WAV order dr_wav and dr_flac already give.
/// stb_vorbis does not reorder, so a 6- or 8-channel OGG is put in OpenAL's
/// order here. Other counts are the same in both (mono, stereo) or not a
/// speaker layout (4 is played as ambisonics).
void vorbisToOpenAlOrder(std::vector<int16_t>& pcm, uint32_t channels)
{
    // kFrom[c]: the Vorbis channel that becomes OpenAL channel c.
    static constexpr uint32_t kFrom51[6] = {0, 2, 1, 5, 3, 4};
    static constexpr uint32_t kFrom71[8] = {0, 2, 1, 7, 5, 6, 3, 4};
    const uint32_t* from = channels == 6 ? kFrom51 : channels == 8 ? kFrom71 : nullptr;
    if (from == nullptr)
    {
        return;
    }
    int16_t frame[8];
    for (std::size_t base = 0; base + channels <= pcm.size(); base += channels)
    {
        std::copy(pcm.begin() + static_cast<std::ptrdiff_t>(base),
                  pcm.begin() + static_cast<std::ptrdiff_t>(base + channels), frame);
        for (uint32_t c = 0; c < channels; ++c)
        {
            pcm[base + c] = frame[from[c]];
        }
    }
}

}  // namespace

float AudioClip::getDurationSeconds() const
{
    if (m_sampleRate == 0 || m_channels == 0)
    {
        return 0.0f;
    }
    return static_cast<float>(m_frameCount) / static_cast<float>(m_sampleRate);
}

int alFormatForChannels(std::uint32_t channels)
{
    switch (channels)
    {
    case 1: return AL_FORMAT_MONO16;
    case 2: return AL_FORMAT_STEREO16;
    case 4: return AL_FORMAT_BFORMAT3D_16;
    case 6: return AL_FORMAT_51CHN16;
    case 8: return AL_FORMAT_71CHN16;
    default: return 0;
    }
}

bool uploadPcm16(unsigned int buffer, std::uint32_t channels,
                 const std::int16_t* samples, std::size_t bytes,
                 std::uint32_t sampleRate)
{
    const int format = alFormatForChannels(channels);
    if (format == 0)
    {
        return false;
    }
    alBufferData(buffer, static_cast<ALenum>(format), samples,
                 static_cast<ALsizei>(bytes), static_cast<ALsizei>(sampleRate));
    if (channels == 4)
    {
        alBufferi(buffer, AL_AMBISONIC_LAYOUT_SOFT, AL_ACN_SOFT);
        alBufferi(buffer, AL_AMBISONIC_SCALING_SOFT, AL_SN3D_SOFT);
    }
    return true;
}

int AudioClip::getALFormat() const
{
    return alFormatForChannels(m_channels);
}

namespace
{

/// The file's extension with its dot, in lower case; empty when it has none.
std::string lowerCaseExtension(const std::string& filePath)
{
    std::string ext;
    auto dotPos = filePath.rfind('.');
    if (dotPos != std::string::npos)
    {
        ext = filePath.substr(dotPos);
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return std::tolower(c); });
    }
    return ext;
}

}  // namespace

/// @brief The bit rate of the first MP3 frame at or after @a start, in kbit/s;
///        0 when there is none or it does not say.
static uint64_t firstMp3FrameKbps(const std::string& filePath, uint64_t start)
{
    // More than the few frames in a row by which the decoder knows an MP3.
    std::vector<uint8_t> bytes(16384);
    std::ifstream file(filePath, std::ios::binary);
    file.seekg(static_cast<std::streamoff>(start));
    file.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    drmp3dec decoder;
    drmp3dec_init(&decoder);
    drmp3dec_frame_info frame{};
    drmp3dec_decode_frame(&decoder, bytes.data(), static_cast<int>(file.gcount()), nullptr, &frame);
    return static_cast<uint64_t>(std::max(frame.bitrate_kbps, 0));
}

std::optional<size_t> AudioClip::decodedBytesFromHeader(const std::string& filePath)
{
    uint64_t frames = 0;
    uint32_t channels = 0;
    const std::string ext = lowerCaseExtension(filePath);
    if (ext == ".wav")
    {
        drwav wav;
        if (drwav_init_file(&wav, filePath.c_str(), nullptr))
        {
            frames = wav.totalPCMFrameCount;
            channels = wav.channels;
            drwav_uninit(&wav);
        }
    }
    else if (ext == ".mp3")
    {
        drmp3 mp3;
        if (drmp3_init_file(&mp3, filePath.c_str(), nullptr))
        {
            constexpr uint64_t LENGTH_UNKNOWN = ~uint64_t{0};
            channels = mp3.channels;
            frames = mp3.totalPCMFrameCount;
            if (frames == LENGTH_UNKNOWN)
            {
                // A file that does not state its length mostly keeps one bit
                // rate. A quarter more covers one that varies a little.
                const uint64_t kbps = firstMp3FrameKbps(filePath, mp3.streamStartOffset);
                std::error_code sizeError;
                const uint64_t fileBytes = std::filesystem::file_size(filePath, sizeError);
                frames = sizeError || kbps == 0 ? 0
                    : fileBytes * 8 * mp3.sampleRate / (kbps * 1000) * 5 / 4;
            }
            drmp3_uninit(&mp3);
        }
    }
    else if (ext == ".flac")
    {
        if (drflac* flac = drflac_open_file(filePath.c_str(), nullptr))
        {
            frames = flac->totalPCMFrameCount;  // 0 when unknown
            channels = flac->channels;
            drflac_close(flac);
        }
    }
    else if (ext == ".ogg")
    {
        int error = 0;
        if (stb_vorbis* vorbis = stb_vorbis_open_filename(filePath.c_str(), &error, nullptr))
        {
            frames = stb_vorbis_stream_length_in_samples(vorbis);
            channels = static_cast<uint32_t>(std::max(stb_vorbis_get_info(vorbis).channels, 0));
            stb_vorbis_close(vorbis);
        }
    }
    if (frames == 0 || channels == 0)
    {
        return std::nullopt;
    }
    const uint64_t samples = std::min(frames, MAX_AUDIO_FRAMES) * channels;
    return static_cast<size_t>(std::min(samples, MAX_AUDIO_SAMPLES) * sizeof(int16_t));
}

std::optional<AudioClip> AudioClip::loadFromFile(const std::string& filePath)
{
    // Auto-detect format by extension
    const std::string ext = lowerCaseExtension(filePath);

    std::optional<AudioClip> clip;
    if (ext == ".wav")
    {
        clip = loadWav(filePath);
    }
    else if (ext == ".mp3")
    {
        clip = loadMp3(filePath);
    }
    else if (ext == ".flac")
    {
        clip = loadFlac(filePath);
    }
    else if (ext == ".ogg")
    {
        clip = loadOgg(filePath);
    }
    else
    {
        Logger::error("[AudioClip] Unsupported audio format: " + ext);
        return std::nullopt;
    }

    // 3D_E-1258 — a clip that decoded no frames would play nothing.
    if (clip && clip->getFrameCount() == 0)
    {
        Logger::error("[AudioClip] No audio frames decoded: " + Logger::fileNameForLog(filePath));
        return std::nullopt;
    }

    // 3D_E-0743 — refuse a channel layout nothing can play, rather than
    // upload it in the wrong format and play noise.
    if (clip && alFormatForChannels(clip->getChannels()) == 0)
    {
        Logger::error("[AudioClip] " + std::to_string(clip->getChannels())
                      + " channels is not a supported layout (1 mono, 2 stereo, "
                        "4 first-order ambisonics, 6 for 5.1, 8 for 7.1): " + Logger::fileNameForLog(filePath));
        return std::nullopt;
    }
    return clip;
}

std::optional<AudioClip> AudioClip::loadWav(const std::string& filePath)
{
    drwav wav;
    noteRunInput(filePath);
    if (!drwav_init_file(&wav, filePath.c_str(), nullptr))
    {
        Logger::error("[AudioClip] Failed to open WAV: " + Logger::fileNameForLog(filePath));
        return std::nullopt;
    }

    auto totalFrames = wav.totalPCMFrameCount;
    auto channels = wav.channels;
    auto sampleRate = wav.sampleRate;

    if (channels == 0 || channels > MAX_AUDIO_CHANNELS ||
        sampleRate < MIN_SAMPLE_RATE || sampleRate > MAX_SAMPLE_RATE ||
        totalFrames > MAX_AUDIO_FRAMES || totalFrames * channels > MAX_AUDIO_SAMPLES)
    {
        Logger::error("[AudioClip] WAV metadata out of range: " + Logger::fileNameForLog(filePath));
        drwav_uninit(&wav);
        return std::nullopt;
    }

    AudioClip clip;
    clip.m_channels = channels;
    clip.m_sampleRate = sampleRate;
    clip.m_frameCount = totalFrames;
    clip.m_samples.resize(static_cast<size_t>(totalFrames) * static_cast<size_t>(channels));

    drwav_uint64 framesRead = drwav_read_pcm_frames_s16(
        &wav, totalFrames, clip.m_samples.data());
    drwav_uninit(&wav);

    // The header's length can overstate the data (a Wave64 "fact" chunk does;
    // dr_wav trims only a RIFF data chunk to the file). Keep what was read so
    // no zero-filled tail plays as silence or skews the loudness reading.
    if (framesRead != totalFrames)
    {
        Logger::warning("[AudioClip] WAV partial read: " + Logger::fileNameForLog(filePath));
        clip.m_frameCount = framesRead;
        clip.m_samples.resize(static_cast<size_t>(framesRead) * static_cast<size_t>(channels));
        clip.m_samples.shrink_to_fit();
    }

    Logger::info("[AudioClip] Loaded WAV: " + Logger::fileNameForLog(filePath) +
                 " (" + std::to_string(channels) + "ch, " +
                 std::to_string(sampleRate) + "Hz, " +
                 std::to_string(clip.getDurationSeconds()) + "s)");
    return clip;
}

std::optional<AudioClip> AudioClip::loadMp3(const std::string& filePath)
{
    drmp3 mp3;
    noteRunInput(filePath);
    if (!drmp3_init_file(&mp3, filePath.c_str(), nullptr))
    {
        Logger::error("[AudioClip] Failed to open MP3: " + Logger::fileNameForLog(filePath));
        return std::nullopt;
    }
    const uint32_t channels = mp3.channels;
    const uint32_t sampleRate = mp3.sampleRate;
    if (!formatInRange(channels, sampleRate))
    {
        Logger::error("[AudioClip] MP3 metadata out of range: " + Logger::fileNameForLog(filePath));
        drmp3_uninit(&mp3);
        return std::nullopt;
    }

    AudioClip clip;
    const bool fits = decodeCapped(channels, clip.m_samples, clip.m_frameCount,
        0,  // dr_mp3 learns the length only by decoding the whole file
        [&mp3](int16_t* buffer, uint64_t frames)
        {
            return drmp3_read_pcm_frames_s16(&mp3, frames, buffer);
        });
    drmp3_uninit(&mp3);
    if (!fits)
    {
        Logger::error("[AudioClip] MP3 longer than the frame cap: " + Logger::fileNameForLog(filePath));
        return std::nullopt;
    }
    clip.m_channels = channels;
    clip.m_sampleRate = sampleRate;

    Logger::info("[AudioClip] Loaded MP3: " + Logger::fileNameForLog(filePath) +
                 " (" + std::to_string(channels) + "ch, " +
                 std::to_string(sampleRate) + "Hz, " +
                 std::to_string(clip.getDurationSeconds()) + "s)");
    return clip;
}

std::optional<AudioClip> AudioClip::loadFlac(const std::string& filePath)
{
    noteRunInput(filePath);
    drflac* flac = drflac_open_file(filePath.c_str(), nullptr);
    if (!flac)
    {
        Logger::error("[AudioClip] Failed to open FLAC: " + Logger::fileNameForLog(filePath));
        return std::nullopt;
    }
    const uint32_t channels = flac->channels;
    const uint32_t sampleRate = flac->sampleRate;
    if (!formatInRange(channels, sampleRate))
    {
        Logger::error("[AudioClip] FLAC metadata out of range: " + Logger::fileNameForLog(filePath));
        drflac_close(flac);
        return std::nullopt;
    }

    // The header can claim any length, so reserve no more than the file could
    // hold: real audio decodes to a few times its FLAC size.
    constexpr uint64_t MAX_FLAC_PCM_BYTES_PER_FILE_BYTE = 8;
    std::error_code sizeError;
    const uint64_t fileBytes = std::filesystem::file_size(filePath, sizeError);
    const uint64_t plausibleFrames = sizeError ? 0
        : fileBytes * MAX_FLAC_PCM_BYTES_PER_FILE_BYTE / (sizeof(int16_t) * channels);

    AudioClip clip;
    const bool fits = decodeCapped(channels, clip.m_samples, clip.m_frameCount,
        std::min<uint64_t>(flac->totalPCMFrameCount, plausibleFrames),
        [flac](int16_t* buffer, uint64_t frames)
        {
            return drflac_read_pcm_frames_s16(flac, frames, buffer);
        });
    drflac_close(flac);
    if (!fits)
    {
        Logger::error("[AudioClip] FLAC longer than the frame cap: " + Logger::fileNameForLog(filePath));
        return std::nullopt;
    }
    clip.m_channels = channels;
    clip.m_sampleRate = sampleRate;

    Logger::info("[AudioClip] Loaded FLAC: " + Logger::fileNameForLog(filePath) +
                 " (" + std::to_string(channels) + "ch, " +
                 std::to_string(sampleRate) + "Hz, " +
                 std::to_string(clip.getDurationSeconds()) + "s)");
    return clip;
}

std::optional<AudioClip> AudioClip::loadOgg(const std::string& filePath)
{
    noteRunInput(filePath);
    int error = 0;
    stb_vorbis* vorbis = stb_vorbis_open_filename(filePath.c_str(), &error, nullptr);
    if (!vorbis)
    {
        Logger::error("[AudioClip] Failed to open OGG: " + Logger::fileNameForLog(filePath));
        return std::nullopt;
    }
    const stb_vorbis_info info = stb_vorbis_get_info(vorbis);
    const auto channels = static_cast<uint32_t>(std::max(info.channels, 0));
    const uint32_t sampleRate = info.sample_rate;
    if (!formatInRange(channels, sampleRate))
    {
        Logger::error("[AudioClip] OGG metadata out of range: " + Logger::fileNameForLog(filePath));
        stb_vorbis_close(vorbis);
        return std::nullopt;
    }

    AudioClip clip;
    const bool fits = decodeCapped(channels, clip.m_samples, clip.m_frameCount,
        0,  // stb_vorbis finds the length only by seeking to the last page
        [vorbis, channels](int16_t* buffer, uint64_t frames)
        {
            const int got = stb_vorbis_get_samples_short_interleaved(
                vorbis, static_cast<int>(channels), buffer,
                static_cast<int>(frames * channels));
            return static_cast<uint64_t>(std::max(got, 0));
        });
    stb_vorbis_close(vorbis);
    if (!fits)
    {
        Logger::error("[AudioClip] OGG longer than the frame cap: " + Logger::fileNameForLog(filePath));
        return std::nullopt;
    }
    clip.m_channels = channels;
    clip.m_sampleRate = sampleRate;
    vorbisToOpenAlOrder(clip.m_samples, channels);

    Logger::info("[AudioClip] Loaded OGG: " + Logger::fileNameForLog(filePath) +
                 " (" + std::to_string(channels) + "ch, " +
                 std::to_string(sampleRate) + "Hz, " +
                 std::to_string(clip.getDurationSeconds()) + "s)");
    return clip;
}

} // namespace Vestige
