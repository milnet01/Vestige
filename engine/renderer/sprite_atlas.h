// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file sprite_atlas.h
/// @brief SpriteAtlas — TexturePacker JSON-Array atlas loader (Phase 9F-1).
///
/// Loads a packed-texture atlas produced by TexturePacker (or any tool that
/// emits the same JSON-Array schema: free-texture-packer, Aseprite's
/// `--sheet` export, rTexPacker). The atlas exposes named frames, each with
/// its UV rectangle inside the source texture and the original pixel size
/// before packing.
///
/// Reading an atlas file makes no GL calls. ResourceManager::loadSpriteAtlas
/// also loads the image the file names and gives it to the atlas, which keeps
/// it for as long as the atlas is used.
#pragma once

#include <glad/gl.h>
#include <glm/glm.hpp>

#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Vestige
{

class Texture;

/// @brief A single frame entry inside a SpriteAtlas.
///
/// The UV rect is pre-normalised (0..1) for the atlas texture. Source size
/// is the frame's original pixel extent — useful for per-frame pivots and
/// for sprite components that want to preserve the packed art's aspect
/// ratio regardless of how the packer trimmed transparent borders.
struct SpriteAtlasFrame
{
    std::string name;
    glm::vec4   uv;           ///< (u0, v0, u1, v1), v0 top, v1 bottom.
    glm::vec2   sourceSize;   ///< Pixels before packing/trimming.
    glm::vec2   pivot;        ///< Default pivot in 0..1 of source size.
};

/// @brief Loaded sprite atlas.
class SpriteAtlas
{
public:
    /// @brief Loads an atlas from a TexturePacker JSON-Array file.
    ///
    /// The image the atlas names is not loaded here, so nothing draws from
    /// it: load an atlas to draw with ResourceManager::loadSpriteAtlas.
    ///
    /// @param jsonPath Path to the TexturePacker JSON file.
    /// @param sourcePath The path to know the atlas by, as sourcePath() and
    ///        findInUse() take it. Empty means @p jsonPath.
    /// @return A populated atlas on success, nullptr on malformed input or
    ///         missing file. The first parse error is logged via
    ///         `Logger::error` so failures surface in the console.
    static std::shared_ptr<SpriteAtlas> loadFromJson(const std::string& jsonPath,
                                                     const std::string& sourcePath = "");

    /// @brief The atlas last loaded from @p jsonPath, while something still
    ///        uses it; nullptr otherwise. Main thread only, as loadFromJson is.
    static std::shared_ptr<SpriteAtlas> findInUse(const std::string& jsonPath);

    /// @brief An atlas with no frames that keeps the path of a file that could
    ///        not be loaded, so saving a scene does not lose the reference.
    static std::shared_ptr<SpriteAtlas> makeMissing(const std::string& jsonPath);

    /// @brief Looks up a frame by name.
    /// @param name Frame name (matches the `filename` field in JSON).
    /// @return Pointer to the frame, or nullptr if not found.
    const SpriteAtlasFrame* find(const std::string& name) const;

    /// @brief Returns all frame names in declaration order.
    std::vector<std::string> frameNames() const;

    /// @brief Returns the number of frames.
    std::size_t frameCount() const { return m_frames.size(); }

    /// @brief Gives the atlas its image, uploaded bottom row first as Texture
    ///        does.
    void setTexture(std::shared_ptr<Texture> texture) { m_texture = std::move(texture); }

    /// @brief The atlas's own image; null when it has none.
    const std::shared_ptr<Texture>& texture() const { return m_texture; }

    /// @brief Sets a GL texture id owned elsewhere, for an atlas with no image
    ///        of its own.
    void setTextureId(GLuint id) { m_textureId = id; }

    /// @brief The GL texture id to bind at draw time (0 if none).
    GLuint textureId() const;

    /// @brief Returns the pixel size of the atlas texture as declared in JSON.
    glm::vec2 atlasSize() const { return m_atlasSize; }

    /// @brief Returns the image name recorded in the JSON `meta` block.
    const std::string& imageName() const { return m_imageName; }

    /// @brief Returns the source JSON path (useful for editor hot-reload).
    const std::string& sourcePath() const { return m_sourcePath; }

private:
    std::vector<SpriteAtlasFrame> m_frames;
    std::unordered_map<std::string, std::size_t> m_index;
    glm::vec2 m_atlasSize = glm::vec2(0.0f);
    std::string m_imageName;
    std::string m_sourcePath;
    std::shared_ptr<Texture> m_texture;
    GLuint m_textureId = 0;
};

} // namespace Vestige
