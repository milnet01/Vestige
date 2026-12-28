// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ir_level.cpp
/// @brief irAtUnitEnergy implementation.
#include "audio/ir_level.h"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace Vestige
{

std::vector<float> irAtUnitEnergy(const std::vector<std::int16_t>& samples,
                                  std::uint32_t channels)
{
    const std::size_t stride = std::max<std::uint32_t>(channels, 1u);
    std::vector<double> energy(stride, 0.0);
    for (std::size_t i = 0; i < samples.size(); ++i)
    {
        const double s = samples[i];
        energy[i % stride] += s * s;
    }
    const double loudest = *std::max_element(energy.begin(), energy.end());
    const double scale = loudest > 0.0 ? 1.0 / std::sqrt(loudest) : 0.0;

    std::vector<float> out;
    out.reserve(samples.size());
    for (const std::int16_t s : samples)
    {
        out.push_back(static_cast<float>(s * scale));
    }
    return out;
}

} // namespace Vestige
