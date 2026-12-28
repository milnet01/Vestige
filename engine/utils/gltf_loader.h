// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file gltf_loader.h
/// @brief Loads glTF 2.0 models (.gltf / .glb) via tinygltf.
#pragma once

#include "resource/model.h"
#include "resource/resource_manager.h"

#include <glm/glm.hpp>

#include <cstddef>
#include <memory>
#include <string>

namespace Vestige
{

/// @brief Size limits for one glTF model. Primitives may share one large
///        accessor, so per-accessor bounds checks do not bound the total.
struct GltfLoadLimits
{
    std::size_t maxTotalVertices = std::size_t{8} * 1024 * 1024;   ///< Across all primitives.
    std::size_t maxTotalIndices = std::size_t{24} * 1024 * 1024;   ///< Across all primitives.
    /// Vertices times morph targets, across all primitives. A mesh that would
    /// pass it loads without its morph targets.
    std::size_t maxTotalMorphDeltas = std::size_t{8} * 1024 * 1024;
    /// Nodes, plus the primitives of each node's mesh: each becomes an object
    /// in the scene. Many nodes may show one mesh, so the file's size does not
    /// bound this. The largest of 292 models tried makes 8,139.
    std::size_t maxPlacedParts = std::size_t{256} * 1024;
    /// Lists and objects in the JSON text. Two bytes of text can stand for
    /// hundreds in memory. The largest model tried has 73,436.
    std::size_t maxJsonLists = std::size_t{2} * 1024 * 1024;
    /// Commas between the values of the JSON text, which counts the plain ones
    /// too: a number takes 152 bytes. The largest model tried has 266,315.
    std::size_t maxJsonCommas = std::size_t{8} * 1024 * 1024;
    /// Numbers read for animations: key times, values and rest weights. An
    /// animation that would pass it does not play at all, so that no figure
    /// moves with some of its joints still. Five minutes at 60 keys a second of
    /// 100 joints that move, turn and change size take 23 million.
    std::size_t maxTotalAnimationNumbers = std::size_t{128} * 1024 * 1024;
    /// Decoded image bytes, across all images. An image that would pass it
    /// gets the default texture.
    std::size_t maxTotalImageBytes = std::size_t{4} * 1024 * 1024 * 1024;
    /// Bytes of one image file beside the model.
    std::size_t maxImageFileBytes = std::size_t{256} * 1024 * 1024;
    /// Bytes of all buffer and image files beside the model together. A buffer
    /// that would pass it refuses the model; an image gets the default texture.
    std::size_t maxTotalExternalBytes = std::size_t{2} * 1024 * 1024 * 1024;
};

/// @brief Loads glTF 2.0 files into Model objects.
class GltfLoader
{
public:
    /// @brief Loads a glTF model from file.
    /// @param filePath Path to the .gltf or .glb file.
    /// @param resourceManager Resource manager for texture caching.
    /// @return Loaded model, or nullptr on failure.
    static std::unique_ptr<Model> load(const std::string& filePath,
                                        ResourceManager& resourceManager);

    /// @brief Loads a glTF model, refusing it (nullptr) once its primitives
    ///        together pass the vertex or index limit in @p limits.
    static std::unique_ptr<Model> load(const std::string& filePath,
                                        ResourceManager& resourceManager,
                                        const GltfLoadLimits& limits);

    /// @brief Drops each bone influence whose joint index is outside
    ///        [0, @p jointLimit): the skinning shaders index the bone buffer
    ///        with it unchecked. The other weights are scaled up to sum to 1.
    ///        With none left, the vertex follows joint 0, or no joint when
    ///        @p jointLimit is 0.
    static void sanitizeBoneInfluences(glm::ivec4& ids, glm::vec4& weights, int jointLimit);
};

} // namespace Vestige
