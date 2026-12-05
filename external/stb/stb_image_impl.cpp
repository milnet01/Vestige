/// @file stb_image_impl.cpp
/// @brief stb_image implementation — compiled exactly once.
// Refuse an image larger than the engine's texture limit before decoding it,
// not after (3D_E-1034, 3D_E-1035). Every engine caller shares this build.
#define STBI_MAX_DIMENSIONS 16384
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"
