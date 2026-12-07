// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_light_probe_uninitialized.cpp
/// @brief A probe that was never initialized must not crash when generated.
#include "renderer/light_probe.h"

#include <gtest/gtest.h>

using namespace Vestige;

TEST(LightProbeTest, GenerateWithoutInitializeStaysNotReady_C073)
{
    LightProbe probe;
    probe.generateFromCubemap(0);
    EXPECT_FALSE(probe.isReady());
}
