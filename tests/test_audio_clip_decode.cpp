// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_audio_clip_decode.cpp
/// @brief 3D_E-0874 lane-10 — the MP3, FLAC and OGG loaders decode a chunk
///        at a time so a long file stops at the frame cap instead of
///        decoding whole first. A chunked decode must give exactly the
///        samples the libraries' whole-file decoders give.
///
/// Fixtures (tests/fixtures/audio): clip_test.mp3 and clip_test.flac are a
/// 0.5 s 440 Hz stereo sine at 44.1 kHz made with ffmpeg; music_loop_test.ogg
/// is the music player's fixture.

#include "audio/audio_clip.h"
#include "test_helpers.h"

#include <gtest/gtest.h>

#include <dr_flac.h>
#include <dr_mp3.h>

#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace Vestige;

namespace
{

std::string fixture(const char* name)
{
    return std::string(VESTIGE_AUDIO_FIXTURES_DIR) + "/" + name;
}

}  // namespace

TEST(AudioClipDecode, Mp3MatchesTheWholeFileDecoder)
{
    const std::string path = fixture("clip_test.mp3");
    drmp3_config config{};
    drmp3_uint64 frames = 0;
    drmp3_int16* whole = drmp3_open_file_and_read_pcm_frames_s16(path.c_str(), &config,
                                                                 &frames, nullptr);
    ASSERT_NE(whole, nullptr);
    const std::vector<int16_t> expected(whole, whole + frames * config.channels);
    drmp3_free(whole, nullptr);

    const auto clip = AudioClip::loadFromFile(path);
    ASSERT_TRUE(clip.has_value());
    EXPECT_EQ(clip->getChannels(), config.channels);
    EXPECT_EQ(clip->getFrameCount(), frames);
    EXPECT_EQ(clip->getSamples(), expected);
}

TEST(AudioClipDecode, FlacMatchesTheWholeFileDecoder)
{
    const std::string path = fixture("clip_test.flac");
    unsigned int channels = 0;
    unsigned int sampleRate = 0;
    drflac_uint64 frames = 0;
    drflac_int16* whole = drflac_open_file_and_read_pcm_frames_s16(path.c_str(), &channels,
                                                                   &sampleRate, &frames, nullptr);
    ASSERT_NE(whole, nullptr);
    const std::vector<int16_t> expected(whole, whole + frames * channels);
    drflac_free(whole, nullptr);

    const auto clip = AudioClip::loadFromFile(path);
    ASSERT_TRUE(clip.has_value());
    EXPECT_EQ(clip->getChannels(), channels);
    EXPECT_EQ(clip->getFrameCount(), frames);
    EXPECT_EQ(clip->getSamples(), expected);
}

TEST(AudioClipDecode, OggMatchesTheWholeFileDecoder)
{
    const std::string path = fixture("music_loop_test.ogg");
    int channels = 0;
    int sampleRate = 0;
    short* whole = nullptr;
    const int frames = stb_vorbis_decode_filename(path.c_str(), &channels, &sampleRate, &whole);
    ASSERT_GT(frames, 0);
    const std::vector<int16_t> expected(whole, whole + static_cast<size_t>(frames) * channels);
    std::free(whole);

    const auto clip = AudioClip::loadFromFile(path);
    ASSERT_TRUE(clip.has_value());
    EXPECT_EQ(clip->getChannels(), static_cast<uint32_t>(channels));
    EXPECT_EQ(clip->getFrameCount(), static_cast<uint64_t>(frames));
    EXPECT_EQ(clip->getSamples(), expected);
}

// A FLAC header gives its length, so the decode reserves it once instead of
// regrowing the sample vector chunk by chunk.
TEST(AudioClipDecode, FlacReservesItsHeaderLength)
{
    const auto clip = AudioClip::loadFromFile(fixture("clip_test.flac"));
    ASSERT_TRUE(clip.has_value());
    EXPECT_EQ(clip->getSamples().capacity(), clip->getSamples().size());
}

// The header can claim any length: a small file claiming nearly 30 minutes
// must not reserve hundreds of megabytes before decoding a frame.
TEST(AudioClipDecode, FlacReserveIsBoundedByTheFileSize)
{
    namespace fs = std::filesystem;
    const fs::path path = fs::temp_directory_path() / ("vestige_" + Vestige::Testing::vestigeTestStamp() + ".flac");
    fs::copy_file(fixture("clip_test.flac"), path, fs::copy_options::overwrite_existing);
    {
        // STREAMINFO follows "fLaC" and its 4-byte block header; its total
        // sample count is the low 36 bits of the big-endian word at byte 10.
        std::fstream f(path, std::ios::in | std::ios::out | std::ios::binary);
        constexpr std::streamoff kWord = 4 + 4 + 10;
        unsigned char bytes[8] = {};
        f.seekg(kWord);
        f.read(reinterpret_cast<char*>(bytes), 8);
        std::uint64_t word = 0;
        for (unsigned char b : bytes)
        {
            word = (word << 8) | b;
        }
        constexpr std::uint64_t kClaimedFrames = 48000ULL * 60 * 29;
        word = (word & ~((1ULL << 36) - 1)) | kClaimedFrames;
        for (int i = 7; i >= 0; --i)
        {
            bytes[i] = static_cast<unsigned char>(word & 0xFFu);
            word >>= 8;
        }
        f.seekp(kWord);
        f.write(reinterpret_cast<const char*>(bytes), 8);
    }
    const auto fileBytes = fs::file_size(path);
    const auto clip = AudioClip::loadFromFile(path.string());
    fs::remove(path);
    ASSERT_TRUE(clip.has_value());
    EXPECT_LE(clip->getSamples().capacity() * sizeof(int16_t), fileBytes * 8)
        << "reserved " << clip->getSamples().capacity() << " samples for a "
        << fileBytes << "-byte file";
}

// 3D_E-1032: the cap counted frames, not samples, so an 8-channel file could
// allocate 1.38 GB. This file holds one 8-channel frame more than 30 minutes of
// 48 kHz stereo (under the frame cap). It is sparse: about 346 MB long, almost
// none of it on disk. dr_wav trims a header's claim to the file's length, so
// the file must really be this long.
TEST(AudioClipDecode, WavPastTheSampleBudgetIsRefusedBeforeDecoding)
{
    namespace fs = std::filesystem;
    const fs::path path = fs::temp_directory_path() / "vestige_wav_budget_test.wav";
    constexpr std::uint16_t channels = 8;
    constexpr std::uint32_t frames = 48000u * 60u * 30u * 2u / channels + 1u;
    constexpr std::uint32_t claimedBytes = frames * channels * 2u;
    {
        const auto u32 = [](std::ofstream& o, std::uint32_t v)
        {
            const char b[4] = {static_cast<char>(v), static_cast<char>(v >> 8),
                               static_cast<char>(v >> 16), static_cast<char>(v >> 24)};
            o.write(b, 4);
        };
        const auto u16 = [](std::ofstream& o, std::uint16_t v)
        {
            const char b[2] = {static_cast<char>(v), static_cast<char>(v >> 8)};
            o.write(b, 2);
        };
        constexpr std::uint32_t rate = 48000;
        std::ofstream out(path, std::ios::binary);
        out.write("RIFF", 4);
        u32(out, 36u + claimedBytes);
        out.write("WAVEfmt ", 8);
        u32(out, 16);
        u16(out, 1);  // PCM
        u16(out, channels);
        u32(out, rate);
        u32(out, rate * channels * 2u);
        u16(out, channels * 2u);
        u16(out, 16);
        out.write("data", 4);
        u32(out, claimedBytes);
    }
    fs::resize_file(path, 44u + claimedBytes);
    EXPECT_FALSE(AudioClip::loadFromFile(path.string()).has_value());
    std::error_code ec;
    fs::remove(path, ec);
}
