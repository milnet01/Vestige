// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_audio_engine_sandbox.cpp
/// @brief Phase 10.9 Slice 5 D11 — pin AudioEngine's path-sandbox
///        choke-point. Mirrors test_resource_manager_sandbox.cpp.
///
/// The gate is observed through the public `resolveSandboxedPath`, which
/// needs no device. Without a device `loadBuffer` returns 0 for every
/// path, so the test that `loadBuffer` applies the gate opens OpenAL
/// Soft's null device and skips where none opens.

#include <gtest/gtest.h>
#include "audio/audio_engine.h"
#include "audio_device_helpers.h"

#include <filesystem>
#include <fstream>
#include <string>

#include "test_helpers.h"

namespace fs = std::filesystem;

namespace Vestige::AudioEngineSandbox::Test
{

class AudioEngineSandboxTest : public ::testing::Test
{
protected:
    fs::path m_root;
    fs::path m_outsidePath;

    void SetUp() override
    {
        // Unique per-process + per-test so `ctest -j` doesn't race
        // on a shared temp dir.
        m_root = fs::temp_directory_path()
               / ("vestige_audio_sandbox_test_" + Testing::vestigeTestStamp());
        std::error_code ec;
        fs::remove_all(m_root, ec);
        fs::create_directories(m_root / "assets");
        fs::create_directories(m_root / "outside");
        std::ofstream{m_root / "assets" / "ok.wav"} << "RIFF";
        std::ofstream{m_root / "outside" / "evil.wav"} << "RIFF";
        m_outsidePath = m_root / "outside" / "evil.wav";
    }

    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(m_root, ec);
    }
};

TEST_F(AudioEngineSandboxTest, GetSandboxRootsStartsEmpty_D11)
{
    AudioEngine engine;
    EXPECT_TRUE(engine.getSandboxRoots().empty());
}

TEST_F(AudioEngineSandboxTest, SetSandboxRootsRecordsRoots_D11)
{
    AudioEngine engine;
    engine.setSandboxRoots({m_root / "assets"});
    ASSERT_EQ(engine.getSandboxRoots().size(), 1u);
    EXPECT_EQ(engine.getSandboxRoots()[0], m_root / "assets");
}

TEST_F(AudioEngineSandboxTest, SetSandboxRootsAcceptsMultipleRoots_D11)
{
    AudioEngine engine;
    engine.setSandboxRoots({m_root / "assets", m_root / "other"});
    EXPECT_EQ(engine.getSandboxRoots().size(), 2u);
}

TEST_F(AudioEngineSandboxTest, ResolveRejectsAPathOutsideEveryRoot_D11)
{
    AudioEngine engine;
    engine.setSandboxRoots({m_root / "assets"});
    EXPECT_TRUE(engine.resolveSandboxedPath(m_outsidePath.string()).empty());
    // Starting under the root and climbing out of it is outside too.
    const fs::path climbing = m_root / "assets" / ".." / "outside" / "evil.wav";
    EXPECT_TRUE(engine.resolveSandboxedPath(climbing.string()).empty());
}

TEST_F(AudioEngineSandboxTest, ResolveAcceptsAPathInsideARoot_D11)
{
    AudioEngine engine;
    engine.setSandboxRoots({m_root / "other", m_root / "assets"});
    const fs::path inside = m_root / "assets" / "ok.wav";
    const std::string resolved = engine.resolveSandboxedPath(inside.string());
    ASSERT_FALSE(resolved.empty()) << "a file inside a root was rejected";
    EXPECT_EQ(fs::path(resolved), fs::canonical(inside));
}

TEST_F(AudioEngineSandboxTest, ResolvePassesEveryPathWithNoRoots_D11)
{
    AudioEngine engine;
    EXPECT_EQ(engine.resolveSandboxedPath(m_outsidePath.string()), m_outsidePath.string());
}

#ifndef _WIN32
// A playable clip outside the roots is refused by loadBuffer; the same clip
// loads once the sandbox is lifted, so the refusal was the sandbox's.
TEST_F(AudioEngineSandboxTest, LoadBufferRefusesAPlayableClipOutsideTheRoots_D11)
{
    AudioEngine engine;
    if (!TestAudio::openNullAudioDevice(engine))
    {
        GTEST_SKIP() << "no OpenAL device could be opened";
    }
    const fs::path clip = TestAudio::writeTestWavAt(m_root / "outside" / "playable.wav", 0.2f);
    engine.setSandboxRoots({m_root / "assets"});
    EXPECT_EQ(engine.loadBuffer(clip.string()), 0u) << "a clip outside the sandbox was loaded";

    engine.setSandboxRoots({});
    EXPECT_NE(engine.loadBuffer(clip.string()), 0u);
    engine.shutdown();
}
#endif

}  // namespace Vestige::AudioEngineSandbox::Test
