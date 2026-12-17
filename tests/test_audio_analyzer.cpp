// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_audio_analyzer.cpp
/// @brief Unit tests for the AudioAnalyzer RMS/FFT/centroid analysis.
#include "experimental/animation/audio_analyzer.h"
#include "alloc_counter.h"

#include <gtest/gtest.h>

#include <cmath>
#include <vector>

// M_PI is not standard C++ and is absent on MSVC; define it portably for the
// signal-generation helpers below (no-op where <cmath> already provides it).
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

using namespace Vestige;

class AudioAnalyzerTest : public ::testing::Test
{
protected:
    AudioAnalyzer analyzer;
};

TEST_F(AudioAnalyzerTest, InitialState)
{
    EXPECT_FLOAT_EQ(analyzer.getRMS(), 0.0f);
    EXPECT_FLOAT_EQ(analyzer.getSpectralCentroid(), 0.0f);
    EXPECT_FALSE(analyzer.hasSpectralData());
    EXPECT_EQ(analyzer.getEstimatedViseme(), Viseme::X);
}

TEST_F(AudioAnalyzerTest, SilenceGivesZeroRMS)
{
    std::vector<float> silence(1024, 0.0f);
    analyzer.feedSamples(silence.data(), silence.size(), 44100);
    EXPECT_FLOAT_EQ(analyzer.getRMS(), 0.0f);
    EXPECT_EQ(analyzer.getEstimatedViseme(), Viseme::X);
}

// The jaw ramps from the silence threshold up to 0.3 RMS. A threshold at or
// above 0.3 leaves no ramp: silence must still close the jaw.
TEST_F(AudioAnalyzerTest, HighSilenceThresholdKeepsJawShutOnSilence)
{
    std::vector<float> silence(1024, 0.0f);
    for (float threshold : {0.3f, 0.5f})
    {
        analyzer.setSilenceThreshold(threshold);
        analyzer.feedSamples(silence.data(), silence.size(), 44100);
        EXPECT_FLOAT_EQ(analyzer.getJawOpenWeight(), 0.0f) << "threshold " << threshold;
    }

    std::vector<float> loud(1024, 0.9f);
    analyzer.feedSamples(loud.data(), loud.size(), 44100);
    EXPECT_FLOAT_EQ(analyzer.getJawOpenWeight(), 1.0f);
}

TEST_F(AudioAnalyzerTest, LoudSignalGivesHighRMS)
{
    std::vector<float> loud(1024, 0.5f);
    analyzer.feedSamples(loud.data(), loud.size(), 44100);
    EXPECT_GT(analyzer.getRMS(), 0.3f);
}

TEST_F(AudioAnalyzerTest, SineWaveRMS)
{
    // 440 Hz sine wave at full amplitude: RMS should be ~0.707
    std::vector<float> sine(1024);
    for (size_t i = 0; i < sine.size(); ++i)
    {
        sine[i] = std::sin(2.0f * static_cast<float>(M_PI) * 440.0f *
                           static_cast<float>(i) / 44100.0f);
    }
    analyzer.feedSamples(sine.data(), sine.size(), 44100);
    EXPECT_NEAR(analyzer.getRMS(), 0.707f, 0.05f);
}

TEST_F(AudioAnalyzerTest, SilenceThreshold)
{
    analyzer.setSilenceThreshold(0.1f);
    EXPECT_FLOAT_EQ(analyzer.getSilenceThreshold(), 0.1f);

    // Very quiet signal (below threshold)
    std::vector<float> quiet(1024, 0.01f);
    analyzer.feedSamples(quiet.data(), quiet.size(), 44100);
    EXPECT_FLOAT_EQ(analyzer.getRMS(), 0.0f);
}

TEST_F(AudioAnalyzerTest, FFTWithEnoughSamples)
{
    // 512+ samples triggers FFT
    std::vector<float> signal(512);
    for (size_t i = 0; i < signal.size(); ++i)
    {
        signal[i] = std::sin(2.0f * static_cast<float>(M_PI) * 1000.0f *
                             static_cast<float>(i) / 44100.0f);
    }
    analyzer.feedSamples(signal.data(), signal.size(), 44100);
    EXPECT_TRUE(analyzer.hasSpectralData());
    EXPECT_GT(analyzer.getSpectralCentroid(), 0.0f);
}

TEST_F(AudioAnalyzerTest, FFTNotEnoughSamples)
{
    // Fewer than 512 samples — no FFT
    std::vector<float> signal(256, 0.5f);
    analyzer.feedSamples(signal.data(), signal.size(), 44100);
    EXPECT_FALSE(analyzer.hasSpectralData());
}

TEST_F(AudioAnalyzerTest, HighFrequencyHasHighCentroid)
{
    // 3000 Hz sine — should have high spectral centroid
    std::vector<float> high(1024);
    for (size_t i = 0; i < high.size(); ++i)
    {
        high[i] = std::sin(2.0f * static_cast<float>(M_PI) * 3000.0f *
                           static_cast<float>(i) / 44100.0f);
    }
    analyzer.feedSamples(high.data(), high.size(), 44100);

    AudioAnalyzer lowAnalyzer;
    // 200 Hz sine — should have low spectral centroid
    std::vector<float> low(1024);
    for (size_t i = 0; i < low.size(); ++i)
    {
        low[i] = std::sin(2.0f * static_cast<float>(M_PI) * 200.0f *
                          static_cast<float>(i) / 44100.0f);
    }
    lowAnalyzer.feedSamples(low.data(), low.size(), 44100);

    EXPECT_GT(analyzer.getSpectralCentroid(), lowAnalyzer.getSpectralCentroid());
}

TEST_F(AudioAnalyzerTest, JawOpenWeightFromAmplitude)
{
    // Silent → zero
    std::vector<float> silence(1024, 0.0f);
    analyzer.feedSamples(silence.data(), silence.size(), 44100);
    EXPECT_FLOAT_EQ(analyzer.getJawOpenWeight(), 0.0f);

    // Loud → close to 1
    std::vector<float> loud(1024, 0.4f);
    analyzer.feedSamples(loud.data(), loud.size(), 44100);
    EXPECT_GT(analyzer.getJawOpenWeight(), 0.8f);
}

TEST_F(AudioAnalyzerTest, Reset)
{
    std::vector<float> signal(1024, 0.5f);
    analyzer.feedSamples(signal.data(), signal.size(), 44100);
    EXPECT_GT(analyzer.getRMS(), 0.0f);

    analyzer.reset();
    EXPECT_FLOAT_EQ(analyzer.getRMS(), 0.0f);
    EXPECT_FALSE(analyzer.hasSpectralData());
}

TEST_F(AudioAnalyzerTest, NullSamplesHandled)
{
    analyzer.feedSamples(nullptr, 0, 44100);
    EXPECT_FLOAT_EQ(analyzer.getRMS(), 0.0f);
}

TEST_F(AudioAnalyzerTest, EstimatedVisemeVariesWithVolume)
{
    // Quiet signal → should not be wide open (D)
    std::vector<float> quiet(1024, 0.02f);
    analyzer.feedSamples(quiet.data(), quiet.size(), 44100);
    Viseme quietViseme = analyzer.getEstimatedViseme();

    // Loud signal
    AudioAnalyzer loudAnalyzer;
    std::vector<float> loud(1024, 0.5f);
    loudAnalyzer.feedSamples(loud.data(), loud.size(), 44100);
    Viseme loudViseme = loudAnalyzer.getEstimatedViseme();

    // A constant signal puts its energy at DC, so the centroid is dark (< 0.25):
    // quiet + dark is bilabial (A), loud + dark is wide open (D). The enum's
    // order is not an openness scale, so compare the exact shapes.
    EXPECT_EQ(quietViseme, Viseme::A);
    EXPECT_EQ(loudViseme, Viseme::D);
}

// 3D_E-1237 — the FFT buffers and the window are kept, not rebuilt per block.
TEST_F(AudioAnalyzerTest, FeedAllocatesNothingAfterWarmUp_1237)
{
    std::vector<float> block(1024);
    for (size_t i = 0; i < block.size(); ++i)
    {
        block[i] = 0.5f * std::sin(2.0f * static_cast<float>(M_PI) * 1000.0f *
                                   static_cast<float>(i) / 44100.0f);
    }
    analyzer.feedSamples(block.data(), block.size(), 44100);  // warm-up

    Vestige::Test::AllocationCounter allocations;
    for (int i = 0; i < 200; ++i)
    {
        analyzer.feedSamples(block.data(), block.size(), 44100);
    }
    EXPECT_EQ(allocations.count(), 0u);
}

// 3D_E-1237 — a block below the silence threshold skips the FFT and reports
// a centroid of 0, not the brightness of the noise under the threshold.
TEST_F(AudioAnalyzerTest, SilentBlockHasZeroCentroid_1237)
{
    std::vector<float> tone(1024);
    for (size_t i = 0; i < tone.size(); ++i)
    {
        tone[i] = 0.5f * std::sin(2.0f * static_cast<float>(M_PI) * 3000.0f *
                                  static_cast<float>(i) / 44100.0f);
    }
    analyzer.feedSamples(tone.data(), tone.size(), 44100);
    ASSERT_GT(analyzer.getSpectralCentroid(), 0.3f);

    for (float& sample : tone)
    {
        sample *= 0.01f;  // RMS about 0.0035, under the 0.01 threshold
    }
    analyzer.feedSamples(tone.data(), tone.size(), 44100);
    EXPECT_FLOAT_EQ(analyzer.getRMS(), 0.0f);
    EXPECT_TRUE(analyzer.hasSpectralData());
    EXPECT_FLOAT_EQ(analyzer.getSpectralCentroid(), 0.0f);
}
