// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ir_level.h
/// @brief Brings every impulse response to one level.
#pragma once

#include <cstdint>
#include <vector>

namespace Vestige
{

/// @brief @p samples (interleaved 16-bit) as floats, scaled so the loudest
///        channel has an energy (sum of its squared samples) of 1.
///
/// The convolution then returns a steady noise about as loud as it went in,
/// however long the room rings and at whatever level its file was written, so
/// a room's wet gain alone says how loud its reverb is. Floats, because at
/// that level the end of a long tail is below the smallest 16-bit step.
/// Silence stays silent.
std::vector<float> irAtUnitEnergy(const std::vector<std::int16_t>& samples,
                                  std::uint32_t channels);

} // namespace Vestige
