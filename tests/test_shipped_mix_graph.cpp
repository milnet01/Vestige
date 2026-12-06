// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_shipped_mix_graph.cpp
/// @brief 3D_E-1056 (D-13) — the engine ships a default mix graph, so music
///        ducks under voice without anyone writing a file first.

#include "audio/audio_ducking.h"

#include <gtest/gtest.h>

#include <string>

using namespace Vestige;

TEST(ShippedMixGraph, DucksMusicUnderVoice_1056)
{
    const std::string path = std::string(VESTIGE_AUDIO_ASSETS_DIR) + "/mix_graph.json";
    const auto routes = loadDuckingRoutesFile(path);
    ASSERT_TRUE(routes.has_value()) << "assets/audio/mix_graph.json is missing or invalid";

    bool found = false;
    for (const DuckingRoute& r : *routes)
    {
        if (r.source == AudioBus::Voice && r.target == AudioBus::Music)
        {
            found = true;
            EXPECT_LT(r.params.duckFactor, 1.0f) << "the route does not lower the music";
            EXPECT_GT(r.params.duckFactor, 0.0f);
        }
    }
    EXPECT_TRUE(found) << "no Voice -> Music route shipped";
}
