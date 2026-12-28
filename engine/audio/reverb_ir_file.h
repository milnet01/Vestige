// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file reverb_ir_file.h
/// @brief Reads a room's impulse response from a file, ready for the driver.
#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Vestige
{

/// @brief An impulse response at the device's sample rate and at unit energy
///        (`irAtUnitEnergy`), interleaved.
struct ReverbIrSamples
{
    std::uint32_t channels = 0;
    std::uint32_t rate = 0;
    /// Mono and stereo, all that a room is recorded or baked in.
    std::vector<float> floats;
    /// More channels, for which the uploader has the format and layout as
    /// 16-bit. One of the two is empty.
    std::vector<std::int16_t> pcm;

    std::size_t bytes() const
    {
        return floats.size() * sizeof(float) + pcm.size() * sizeof(std::int16_t);
    }
};

/// @brief Reads the WAV at @a path. Takes milliseconds, and touches neither
///        OpenAL nor the engine, so any thread may call it.
/// @param path Already checked against the sandbox.
/// @param deviceRate The device's sample rate, which the result is converted
///        to: the driver would take several times longer to. 0 keeps the file's.
/// @return Nothing when the file cannot be read as sound.
std::optional<ReverbIrSamples> readReverbIr(const std::string& path, std::uint32_t deviceRate);

} // namespace Vestige
