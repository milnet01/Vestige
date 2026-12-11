// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file ssao_kernel.h
/// @brief SSAO hemisphere sample kernel generation.
#pragma once

#include <glm/glm.hpp>

#include <random>
#include <vector>

namespace Vestige
{

/// Samples in the kernel the renderer uploads. The shader's `u_samples`
/// array holds up to 64; 32 cuts GPU time with no visible change (3D_E-1148).
inline constexpr int kSsaoKernelSize = 32;

/// @brief Builds @p kernelSize points in the +Z unit hemisphere, deterministic
///        (fixed seed), with lengths growing from 0.1 toward 1.0 along the
///        sequence so early samples sit close to the surface.
inline std::vector<glm::vec3> makeSsaoKernel(int kernelSize)
{
    std::vector<glm::vec3> kernel;
    kernel.reserve(static_cast<size_t>(kernelSize));
    std::mt19937 gen(42);
    std::uniform_real_distribution<float> dist(0.0f, 1.0f);

    for (int i = 0; i < kernelSize; i++)
    {
        glm::vec3 sample(
            dist(gen) * 2.0f - 1.0f,
            dist(gen) * 2.0f - 1.0f,
            dist(gen));

        sample = glm::normalize(sample);
        sample *= dist(gen);

        // Bias toward surface: lerp(0.1, 1.0, (i/kernelSize)^2)
        float scale = static_cast<float>(i) / static_cast<float>(kernelSize);
        scale = 0.1f + scale * scale * (1.0f - 0.1f);
        sample *= scale;

        kernel.push_back(sample);
    }
    return kernel;
}

} // namespace Vestige
