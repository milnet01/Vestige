// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file gltf_loader_impl.cpp
/// @brief tinygltf implementation unit — compiled separately to avoid symbol conflicts.
#define TINYGLTF_IMPLEMENTATION
#define TINYGLTF_NO_STB_IMAGE
#define TINYGLTF_NO_STB_IMAGE_WRITE
// Image files are read by loadTextures(), through the ResourceManager's cache.
#define TINYGLTF_NO_EXTERNAL_IMAGE
#include <tiny_gltf.h>
