// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_bloom.cpp
/// @brief Headless checks of the bloom luminance helper `bloomLuminance`.
///        CPU↔GPU parity for the shader helpers (`bt709Luminance`,
///        `karisWeight`, `softThreshold`) lives in
///        `tests/test_bloom_parity.cpp`.
#include <gtest/gtest.h>
#include <glm/glm.hpp>

#include "renderer/bloom_downsample_karis.h"

using Vestige::bloomLuminance;

// =============================================================================
// BT.709 Luminance tests
// =============================================================================

TEST(BloomTest, LuminanceWhiteIsOne)
{
    float lum = bloomLuminance(glm::vec3(1.0f, 1.0f, 1.0f));
    EXPECT_NEAR(lum, 1.0f, 0.001f);
}

TEST(BloomTest, LuminanceBlackIsZero)
{
    float lum = bloomLuminance(glm::vec3(0.0f, 0.0f, 0.0f));
    EXPECT_FLOAT_EQ(lum, 0.0f);
}

TEST(BloomTest, LuminanceGreenIsBrightest)
{
    float redLum = bloomLuminance(glm::vec3(1.0f, 0.0f, 0.0f));
    float greenLum = bloomLuminance(glm::vec3(0.0f, 1.0f, 0.0f));
    float blueLum = bloomLuminance(glm::vec3(0.0f, 0.0f, 1.0f));
    EXPECT_GT(greenLum, redLum);
    EXPECT_GT(greenLum, blueLum);
}
