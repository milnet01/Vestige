// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file tonemap_mode.h
/// @brief The tone-mapping operators the final composite can apply.
#pragma once

#include <array>
#include <cstddef>

namespace Vestige
{

/// @brief Tone-mapping operator. The value is what screen_quad.frag.glsl reads
///        from `u_tonemapMode`.
enum class TonemapMode : int
{
    Reinhard = 0,
    AcesFilmic = 1,
    None = 2,  ///< No operator: the colour is only clamped to [0, 1].
};

/// @brief Number of TonemapMode values; they run from 0 to this minus 1.
constexpr int TONEMAP_MODE_COUNT = 3;

/// @brief Display name of @p mode, shared by the editor menu, the F2 cycle log
///        and frame diagnostics. "Unknown" for a value outside the enum.
inline const char* tonemapModeName(TonemapMode mode)
{
    constexpr std::array<const char*, TONEMAP_MODE_COUNT> NAMES = {
        "Reinhard", "ACES Filmic", "None (linear clamp)"};
    const int i = static_cast<int>(mode);
    return (i >= 0 && i < TONEMAP_MODE_COUNT) ? NAMES[static_cast<std::size_t>(i)] : "Unknown";
}

} // namespace Vestige
