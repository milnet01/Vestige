// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file pcm_resample.cpp
/// @brief Windowed-sinc sample-rate conversion.
#include "audio/pcm_resample.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numeric>

namespace Vestige
{

namespace
{

constexpr double PI = 3.14159265358979323846;

/// Zero crossings of the sinc kept on each side: more is a sharper cut-off.
constexpr double HALF_WIDTH = 16.0;

/// Kernels tabulated between two input samples. A common rate pair needs fewer
/// (160 for 44.1 to 48 kHz) and is then exact; others use the nearest one.
constexpr std::uint64_t MAX_PHASES = 512;

/// The filter weights for every tabulated position between two input samples,
/// `taps` weights each.
struct KernelTable
{
    std::uint64_t phases = 1;
    std::ptrdiff_t taps = 0;
    std::vector<float> weights;
};

KernelTable buildKernels(std::uint64_t phases, double cutoff)
{
    const double reach = HALF_WIDTH / cutoff;
    KernelTable table;
    table.phases = phases;
    table.taps = 2 * static_cast<std::ptrdiff_t>(std::ceil(reach));
    table.weights.resize(static_cast<std::size_t>(phases)
                         * static_cast<std::size_t>(table.taps));
    for (std::uint64_t p = 0; p < phases; ++p)
    {
        const double offset = static_cast<double>(p) / static_cast<double>(phases);
        float* row = table.weights.data()
            + static_cast<std::ptrdiff_t>(p) * table.taps;
        double sum = 0.0;
        for (std::ptrdiff_t k = 0; k < table.taps; ++k)
        {
            const double x = static_cast<double>(k - table.taps / 2 + 1) - offset;
            const double angle = PI * cutoff * x;
            const double sinc = std::abs(x) < 1e-9 ? 1.0 : std::sin(angle) / angle;
            const double window = std::abs(x) >= reach
                ? 0.0 : 0.5 + 0.5 * std::cos(PI * x / reach);
            row[k] = static_cast<float>(sinc * window);
            sum += static_cast<double>(row[k]);
        }
        // Weights that add up to 1 keep the level the same at every position.
        for (std::ptrdiff_t k = 0; k < table.taps; ++k)
        {
            row[k] = static_cast<float>(static_cast<double>(row[k]) / sum);
        }
    }
    return table;
}

} // namespace

std::vector<std::int16_t> resamplePcm16(const std::vector<std::int16_t>& samples,
                                        std::uint32_t channels,
                                        std::uint32_t fromHz, std::uint32_t toHz)
{
    if (channels == 0 || fromHz == 0 || toHz == 0 || fromHz == toHz)
    {
        return samples;
    }
    const std::uint64_t divisor = std::gcd(fromHz, toHz);
    const std::uint64_t up      = toHz / divisor;
    const std::uint64_t down    = fromHz / divisor;
    // Going down, everything above the new half-rate has to be filtered out.
    const double cutoff = std::min(1.0, static_cast<double>(toHz) / static_cast<double>(fromHz));
    const KernelTable table = buildKernels(std::min(up, MAX_PHASES), cutoff);

    const auto inFrames = static_cast<std::ptrdiff_t>(samples.size() / channels);
    const std::uint64_t outFrames =
        (static_cast<std::uint64_t>(inFrames) * up + down - 1) / down;
    std::vector<std::int16_t> out(static_cast<std::size_t>(outFrames) * channels);
    for (std::uint64_t i = 0; i < outFrames; ++i)
    {
        const std::uint64_t position = i * down;
        const auto whole = static_cast<std::ptrdiff_t>(position / up);
        const std::uint64_t phase = (position % up) * table.phases / up;
        const float* weights = table.weights.data()
            + static_cast<std::ptrdiff_t>(phase) * table.taps;
        const std::ptrdiff_t start = whole - table.taps / 2 + 1;
        const std::ptrdiff_t first = std::max<std::ptrdiff_t>(0, -start);
        const std::ptrdiff_t last  = std::min(table.taps, inFrames - start);
        for (std::uint32_t c = 0; c < channels; ++c)
        {
            float sum = 0.0f;
            for (std::ptrdiff_t k = first; k < last; ++k)
            {
                sum += weights[k] * static_cast<float>(
                    samples[static_cast<std::size_t>(start + k) * channels + c]);
            }
            const float held = std::clamp(
                std::round(sum),
                static_cast<float>(std::numeric_limits<std::int16_t>::min()),
                static_cast<float>(std::numeric_limits<std::int16_t>::max()));
            out[static_cast<std::size_t>(i) * channels + c] = static_cast<std::int16_t>(held);
        }
    }
    return out;
}

} // namespace Vestige
