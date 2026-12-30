// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file stb_pixels.h
/// @brief Owns the pixels stb_image hands out, so a load that throws frees them.
#pragma once

#include <stb_image.h>

#include <memory>

namespace Vestige
{

/// @brief Frees pixels with stb_image's own function.
struct StbPixelsDeleter
{
    void operator()(void* pixels) const { stbi_image_free(pixels); }
};

/// @brief Pixels from stbi_load (unsigned char) or stbi_loadf (float).
template <typename Channel>
using StbPixels = std::unique_ptr<Channel, StbPixelsDeleter>;

} // namespace Vestige
