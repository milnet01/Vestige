// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file pcm_resample.h
/// @brief Changes the sample rate of 16-bit audio held in memory.
#pragma once

#include <cstdint>
#include <vector>

namespace Vestige
{

/// @brief Converts interleaved 16-bit PCM from @a fromHz to @a toHz with a
///        windowed-sinc filter, keeping its length in seconds and its level.
///        Returns the input unchanged when the rates match, or when a rate or
///        the channel count is 0. Costs a few milliseconds per second of
///        stereo sound: for load time, not for every frame.
std::vector<std::int16_t> resamplePcm16(const std::vector<std::int16_t>& samples,
                                        std::uint32_t channels,
                                        std::uint32_t fromHz, std::uint32_t toHz);

} // namespace Vestige
