// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file reverb_ir_file.h
/// @brief Reads a room's impulse response from a file, ready for the driver.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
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

/// @brief One read of an impulse response on a worker, and its answer.
class ReverbIrRead
{
public:
    /// @brief Runs @a read, on the worker. The answer is there afterwards
    ///        whatever happens: a read that throws, for want of memory say,
    ///        counts as a file that cannot be read.
    void run(const std::function<std::optional<ReverbIrSamples>()>& read);

    /// @brief Whether `answer` may be looked at.
    bool isDone() const { return m_done.load(std::memory_order_acquire); }

    /// @brief What was read; nothing when it failed. Only once `isDone`.
    const std::optional<ReverbIrSamples>& answer() const { return m_answer; }

private:
    std::optional<ReverbIrSamples> m_answer;  ///< Written before m_done is set, read after.
    std::atomic<bool> m_done{false};
};

} // namespace Vestige
