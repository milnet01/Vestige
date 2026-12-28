// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file obj_loader.h
/// @brief Wavefront OBJ file loader.
#pragma once

#include "renderer/mesh.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace Vestige
{

/// @brief Size limits for one OBJ file, the same as GltfLoadLimits has. A few
///        bytes of text can name a corner, so the file's size does not bound them.
struct ObjLoadLimits
{
    std::size_t maxVertices = std::size_t{8} * 1024 * 1024;
    /// Also the most positions, texture coordinates or normals the file may
    /// list: no more than this many can be used.
    std::size_t maxIndices = std::size_t{24} * 1024 * 1024;
};

/// @brief Loads 3D geometry from Wavefront OBJ files.
class ObjLoader
{
public:
    /// @brief Loads an OBJ file and returns the mesh data.
    /// @param filePath Path to the .obj file.
    /// @param outVertices Output vertex data.
    /// @param outIndices Output index data.
    /// @param limits A file past one of these is refused.
    /// @return True if loading succeeded.
    static bool load(const std::string& filePath,
                     std::vector<Vertex>& outVertices,
                     std::vector<uint32_t>& outIndices,
                     const ObjLoadLimits& limits = {});

    /// @brief Loads an OBJ file and creates a Mesh directly.
    /// @param filePath Path to the .obj file.
    /// @param outMesh Output mesh (uploaded to GPU).
    /// @return True if loading succeeded.
    static bool loadMesh(const std::string& filePath, Mesh& outMesh);
};

} // namespace Vestige
