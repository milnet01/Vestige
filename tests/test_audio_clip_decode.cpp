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

#include <cmath>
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
    const fs::path path = fs::temp_directory_path()
        / (Testing::vestigeTestStamp() + "_vestige_wav_budget.wav");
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

// 3D_E-1258: a Sony Wave64 file's "fact" chunk gives the length, and dr_wav
// trusts it over the data chunk (it trims a plain RIFF header's claim to the
// file, but not this). Here the fact claims 1000 frames and the data holds
// @a actualFrames; the loader named the file by its .wav extension.
namespace
{

std::filesystem::path writeWave64(const std::string& name, std::uint32_t claimedFrames,
                                  std::uint32_t actualFrames)
{
    namespace fs = std::filesystem;
    const fs::path path = fs::temp_directory_path() / (Testing::vestigeTestStamp() + "_" + name);
    std::ofstream out(path, std::ios::binary);
    const auto put = [&out](std::uint64_t v, int bytes)
    {
        for (int i = 0; i < bytes; ++i)
        {
            out.put(static_cast<char>((v >> (8 * i)) & 0xFFu));
        }
    };
    static const unsigned char kRiff[16] = {0x72, 0x69, 0x66, 0x66, 0x2E, 0x91, 0xCF, 0x11,
                                            0xA5, 0xD6, 0x28, 0xDB, 0x04, 0xC1, 0x00, 0x00};
    static const unsigned char kTail[12] = {0xF3, 0xAC, 0xD3, 0x11, 0x8C, 0xD1,
                                            0x00, 0xC0, 0x4F, 0x8E, 0xDB, 0x8A};
    const auto guid = [&out](const char* fourcc)
    {
        out.write(fourcc, 4);
        out.write(reinterpret_cast<const char*>(kTail), 12);
    };
    const std::uint64_t dataBytes = std::uint64_t{actualFrames} * 2u;
    out.write(reinterpret_cast<const char*>(kRiff), 16);
    put(16 + 8 + 16 + (24 + 16) + (24 + 8) + 24 + dataBytes, 8);
    guid("wave");
    guid("fmt ");
    put(24 + 16, 8);
    put(1, 2);          // PCM
    put(1, 2);          // mono
    put(22050, 4);
    put(22050 * 2, 4);  // byte rate
    put(2, 2);          // block align
    put(16, 2);         // bits per sample
    guid("fact");
    put(24 + 8, 8);
    put(claimedFrames, 8);
    guid("data");
    put(24 + dataBytes, 8);
    for (std::uint32_t i = 0; i < actualFrames; ++i)
    {
        put(1000, 2);
    }
    return path;
}

}  // namespace

TEST(AudioClipDecode, WavShorterThanItsLengthKeepsOnlyTheFramesRead)
{
    const auto path = writeWave64("vestige_w64_short.wav", 1000, 400);
    const auto clip = AudioClip::loadFromFile(path.string());
    std::filesystem::remove(path);
    ASSERT_TRUE(clip.has_value());
    EXPECT_EQ(clip->getFrameCount(), 400u);
    EXPECT_EQ(clip->getSamples().size(), std::size_t{400});
}

TEST(AudioClipDecode, WavWithNoReadableFramesIsRefused)
{
    const auto path = writeWave64("vestige_w64_empty.wav", 1000, 0);
    const auto clip = AudioClip::loadFromFile(path.string());
    std::filesystem::remove(path);
    EXPECT_FALSE(clip.has_value());
}

// 3D_E-1258: a loader that decodes no frames gives a clip that plays nothing;
// it is refused whatever the format. This FLAC has a STREAMINFO block and no
// audio frames.
TEST(AudioClipDecode, FlacWithNoFramesIsRefused)
{
    namespace fs = std::filesystem;
    const fs::path path = fs::temp_directory_path()
        / (Testing::vestigeTestStamp() + "_vestige_flac_empty.flac");
    {
        std::ofstream out(path, std::ios::binary);
        out.write("fLaC", 4);
        const unsigned char header[4] = {0x80, 0x00, 0x00, 0x22};  // last block, STREAMINFO, 34 bytes
        out.write(reinterpret_cast<const char*>(header), 4);
        const unsigned char blockSizes[4] = {0x10, 0x00, 0x10, 0x00};  // 4096 / 4096
        out.write(reinterpret_cast<const char*>(blockSizes), 4);
        const unsigned char frameSizes[6] = {0, 0, 0, 0, 0, 0};
        out.write(reinterpret_cast<const char*>(frameSizes), 6);
        // 20 bits rate 44100, 3 bits channels-1 = 0, 5 bits bps-1 = 15, 36 bits samples = 0.
        const std::uint64_t packed = (std::uint64_t{44100} << 44) | (std::uint64_t{15} << 36);
        for (int i = 7; i >= 0; --i)
        {
            out.put(static_cast<char>((packed >> (8 * i)) & 0xFFu));
        }
        const char md5[16] = {};
        out.write(md5, 16);
    }
    // The file must open, or the test would pass for the wrong reason.
    drflac* opened = drflac_open_file(path.string().c_str(), nullptr);
    ASSERT_NE(opened, nullptr) << "dr_flac refused the hand-built file";
    drflac_close(opened);
    const auto clip = AudioClip::loadFromFile(path.string());
    fs::remove(path);
    EXPECT_FALSE(clip.has_value());
}

// 3D_E-1258: Vorbis orders 5.1 as FL FC FR BL BR LFE and 7.1 as
// FL FC FR SL SR BL BR LFE; OpenAL wants FL FR FC LFE BL BR (SL SR). The
// fixtures were made with ffmpeg from a 200 Hz sine whose amplitude on the
// k-th channel in OpenAL order is 0.05 * (k + 1).
namespace
{

void expectChannelsInOpenAlOrder(const char* name, std::uint32_t channels)
{
    const auto clip = AudioClip::loadFromFile(fixture(name));
    ASSERT_TRUE(clip.has_value());
    ASSERT_EQ(clip->getChannels(), channels);
    const auto& pcm = clip->getSamples();
    const std::size_t frames = pcm.size() / channels;
    for (std::uint32_t c = 0; c < channels; ++c)
    {
        double sum = 0.0;
        for (std::size_t f = 0; f < frames; ++f)
        {
            const double v = pcm[f * channels + c] / 32768.0;
            sum += v * v;
        }
        const double rms = std::sqrt(sum / static_cast<double>(frames));
        const double expected = 0.05 * (c + 1) / std::sqrt(2.0);
        EXPECT_NEAR(rms, expected, expected * 0.15) << name << " channel " << c;
    }
}

}  // namespace

TEST(AudioClipDecode, VorbisFiveOneIsReorderedToOpenAlOrder)
{
    expectChannelsInOpenAlOrder("vorbis_51_channels.ogg", 6);
}

TEST(AudioClipDecode, VorbisSevenOneIsReorderedToOpenAlOrder)
{
    expectChannelsInOpenAlOrder("vorbis_71_channels.ogg", 8);
}
