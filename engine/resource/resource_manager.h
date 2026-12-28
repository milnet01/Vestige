// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file resource_manager.h
/// @brief Caches loaded assets (meshes, textures, materials) to prevent reloading.
#pragma once

#include "renderer/mesh.h"
#include "renderer/texture.h"
#include "renderer/material.h"
#include "resource/lru_cache.h"

#include <filesystem>
#include <utility>
#include <list>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace Vestige { class Model; class SpriteAtlas; }  // Forward declarations

namespace Vestige
{

/// @brief Manages loading and caching of all engine assets.
class ResourceManager
{
public:
    ResourceManager();
    ~ResourceManager();

    // --- Textures ---

    /// @brief Loads a texture from file, or returns cached version.
    /// @param filePath Path to the image file.
    /// @param linear If true, load as linear data (normal/height maps). If false (default), load as sRGB.
    /// @return Shared pointer to the texture, or nullptr on failure.
    std::shared_ptr<Texture> loadTexture(const std::string& filePath, bool linear = false);

    /// @brief Re-reads a changed image file into its cached textures, in place.
    ///
    /// Both cached forms (sRGB and linear) are refreshed, so every material
    /// holding them shows the new image and findTexturePath still finds them.
    /// Each keeps its filter mode. A form whose reload fails keeps its old
    /// image. A file not in the cache is left alone.
    /// @return True if at least one cached form was reloaded.
    bool reloadTexture(const std::string& filePath);

    /// @brief Gets a texture by the key findTexturePath() returns: an image
    ///        file, or "models/fox.glb#2" for the third image of a model.
    ///
    /// A model's image was read as colour or as linear data when the model
    /// loaded, by how its materials use it, so @a linear applies to a file only.
    /// @return The texture, or the default one when it cannot be loaded.
    std::shared_ptr<Texture> getTextureByKey(const std::string& key, bool linear = false);

    /// @brief Whether @a texture is the white one that stands in for a texture
    ///        that could not be loaded.
    bool isDefaultTexture(const std::shared_ptr<Texture>& texture) const
    {
        return texture && texture == m_defaultTexture;
    }

    /// @brief Loads a sprite atlas file and the image it names, which is looked
    ///        for beside the file.
    ///
    /// Both paths pass the sandbox. An image that cannot be loaded leaves the
    /// atlas with the default texture, so its sprites show as plain shapes.
    /// Always reads the file; an atlas in use keeps what it has.
    /// @return The atlas, or nullptr when the file cannot be read as one.
    std::shared_ptr<SpriteAtlas> loadSpriteAtlas(const std::string& filePath);

    /// @brief The atlas already in use for this file, or else loadSpriteAtlas().
    std::shared_ptr<SpriteAtlas> getSpriteAtlas(const std::string& filePath);

    /// @brief Gets a solid-color fallback texture.
    std::shared_ptr<Texture> getDefaultTexture();

    // --- Meshes ---

    /// @brief Loads a mesh from an OBJ file, or returns cached version.
    /// @param filePath Path to the OBJ file.
    /// @return Shared pointer to the mesh, or nullptr on failure.
    std::shared_ptr<Mesh> loadMesh(const std::string& filePath);

    /// @brief Gets or creates a shared cube mesh.
    std::shared_ptr<Mesh> getCubeMesh();

    /// @brief Gets or creates a shared plane mesh.
    std::shared_ptr<Mesh> getPlaneMesh(float size = 10.0f);

    /// @brief Gets or creates a shared sphere mesh.
    std::shared_ptr<Mesh> getSphereMesh(uint32_t sectors = 32, uint32_t stacks = 16);

    /// @brief Gets or creates a shared cylinder mesh.
    std::shared_ptr<Mesh> getCylinderMesh(uint32_t sectors = 32);

    /// @brief Gets or creates a shared cone mesh.
    std::shared_ptr<Mesh> getConeMesh(uint32_t sectors = 32, uint32_t stacks = 4);

    /// @brief Gets or creates a shared wedge mesh.
    std::shared_ptr<Mesh> getWedgeMesh();

    // --- Materials ---

    /// @brief Creates and registers a named material.
    /// @param name Unique material name.
    /// @return Shared pointer to the new material.
    std::shared_ptr<Material> createMaterial(const std::string& name);

    /// @brief Gets a previously created material by name.
    std::shared_ptr<Material> getMaterial(const std::string& name);

    // --- Models ---

    /// @brief Loads a glTF model from file, or returns cached version.
    /// @param filePath Path to the .gltf or .glb file.
    /// @return Shared pointer to the model, or nullptr on failure.
    std::shared_ptr<Model> loadModel(const std::string& filePath);

    // --- Reverse lookup (for serialization) ---

    /// @brief Finds the cache key for a mesh: a builtin name ("__builtin_cube"),
    ///        a file path, or "models/fox.glb#2" for the third mesh of a model.
    /// @return The key string, or empty if the mesh is not in the cache.
    std::string findMeshKey(const std::shared_ptr<Mesh>& mesh) const;

    /// @brief Gets or creates a mesh by its cache key (builtin name or file path).
    /// @return The mesh, or nullptr if the key is invalid.
    std::shared_ptr<Mesh> getMeshByKey(const std::string& key);

    /// @brief Reads a segment count from a built-in mesh key.
    /// @throws std::invalid_argument if @a text is not a number.
    /// @throws std::out_of_range if it is outside 1 to 1024.
    static uint32_t parseBuiltinSegmentCount(const std::string& text);

    /// @brief Finds the key for a texture: its file path, or "models/fox.glb#2"
    ///        for the third image of a model that carries it inside.
    /// @return The key for getTextureByKey(), or empty if the texture is not
    ///         in a cache or is the default one.
    std::string findTexturePath(const std::shared_ptr<Texture>& texture) const;

    // --- Management ---

    /// @brief Releases all cached resources.
    void clearAll();

    /// @brief Gets the number of cached textures.
    size_t getTextureCount() const;

    /// @brief Gets the number of cached meshes.
    size_t getMeshCount() const;

    // --- Path sandboxing (Phase 10.9 Slice 5 D1) ---

    /// @brief Sets the allowed root directories for asset loads.
    ///
    /// A `loadTexture` / `loadMesh` / `loadModel` call that misses the cache
    /// canonicalises its path argument and rejects (returns default / nullptr
    /// + logs a warning) any path that does not lie inside one of these roots.
    /// A cache hit returns without checking, so set the roots before loading.
    ///
    /// Empty roots = sandbox disabled (the default). Production code wires
    /// `[install_root, project_root, asset_library_root]` once at startup.
    /// Tests typically leave it empty so the existing fixture paths keep
    /// working.
    void setSandboxRoots(std::vector<std::filesystem::path> roots);

    /// @brief Returns the configured sandbox roots (for diagnostics).
    const std::vector<std::filesystem::path>& getSandboxRoots() const { return m_sandboxRoots; }

    /// @brief Sets the asset root a relative path resolves against
    ///        (docs/specs/3D_E-0874-asset-relative-paths.md). Cache keys, and
    ///        so the paths findTexturePath and findMeshKey return for saving,
    ///        are root-relative. Empty (the default) keeps paths as given.
    void setAssetRoot(std::filesystem::path root) { m_assetRoot = std::move(root); }

    // --- LRU cache limits (Phase 10.9 Slice 13 Pe5) -----------------------
    //
    // Each on-disk cache (textures, meshes, models) tracks recency in a
    // doubly-linked list of keys, MRU-front. Each cache hit splices the
    // entry to front; each cache insert pushes to front. After every
    // insert, the cache evicts from the LRU tail until size ≤ limit,
    // skipping entries with `use_count() > 1` (still held by callers) so
    // the shared-instance invariant — "for a given path, at most one
    // Texture/Mesh/Model lives in the engine" — is preserved across an
    // eviction-and-reload cycle. A model also counts as held while anything
    // outside it holds one of its meshes, materials or images.
    //
    // Defaults are generous (large enough that typical scenes never
    // evict). Level-streaming projects should call the setters explicitly
    // with project-appropriate values.

    /// @brief Sets the texture-cache entry limit. Default `kDefaultTextureLimit`.
    void setTextureCacheLimit(size_t maxEntries);
    /// @brief Sets the mesh-cache entry limit. Default `kDefaultMeshLimit`.
    void setMeshCacheLimit(size_t maxEntries);
    /// @brief Sets the model-cache entry limit. Default `kDefaultModelLimit`.
    void setModelCacheLimit(size_t maxEntries);

    /// @brief Returns the current texture-cache entry limit.
    size_t getTextureCacheLimit() const { return m_textureLimit; }
    /// @brief Returns the current mesh-cache entry limit.
    size_t getMeshCacheLimit() const { return m_meshLimit; }
    /// @brief Returns the current model-cache entry limit.
    size_t getModelCacheLimit() const { return m_modelLimit; }

    /// @brief Default texture entry cap. Sized for a detailed level
    ///        (about 256 materials of four maps each: albedo, normal, ...).
    static constexpr size_t kDefaultTextureLimit = 1024;
    /// @brief Default mesh entry cap. Disk-loaded plus a few dozen builtins.
    static constexpr size_t kDefaultMeshLimit    = 512;
    /// @brief Default model entry cap.
    static constexpr size_t kDefaultModelLimit   = 128;

private:
    /// @brief Validates @a filePath against @a m_sandboxRoots; returns the
    ///        canonical path on success, empty string on rejection. Empty
    ///        roots → returns the input unchanged for backwards compat.
    std::string validatePath(const std::string& filePath) const;

    /// @brief The file a root-relative cache key names: root / key, or the key
    ///        unchanged when it is absolute or no asset root is set.
    std::string openPathFor(const std::string& key) const;

    /// @brief Between a model's path and the index of one of its meshes or
    ///        images in a key.
    static constexpr char MODEL_PART_SEPARATOR = '#';

    /// @brief Where the '#' of a "path#index" model part key is, or npos when
    ///        @a key is not one: a plain file's own name may hold a '#'.
    static size_t modelPartSeparator(const std::string& key);

    /// @brief The model a "path#index" key names, loading it if needed.
    /// @param separator Position of the '#' in @a key.
    /// @param index Receives the index; the caller checks it against the model.
    /// @return nullptr when the model does not load or the index is unusable.
    std::shared_ptr<Model> loadModelOfPart(const std::string& key, size_t separator,
                                           size_t& index);

    /// @brief The mesh a "path#index" key names, loading the model if needed.
    /// @param separator Position of the '#' in @a key.
    /// @return nullptr when the model does not load or has no such mesh.
    std::shared_ptr<Mesh> getModelMesh(const std::string& key, size_t separator);

    /// @brief The key each cached mesh and texture is saved under, model parts
    ///        included, by its address.
    struct SavedKeys
    {
        std::unordered_map<const Mesh*, std::string> meshes;
        std::unordered_map<const Texture*, std::string> textures;
    };

    /// @brief m_savedKeys, built first when a cache changed since the last call.
    const SavedKeys& savedKeys() const;

    // Every change of a cache goes through these, clearAll or a limit setter:
    // each empties m_savedKeys, whose addresses would otherwise go stale.
    void cacheTexture(const std::string& key, const std::shared_ptr<Texture>& texture);
    void cacheMesh(const std::string& key, const std::shared_ptr<Mesh>& mesh);
    void cacheModel(const std::string& key, const std::shared_ptr<Model>& model);

    /// @brief Drops models over m_modelLimit, the least recently used first,
    ///        except one a scene still uses a part of: the part's saved key
    ///        names its model, so without it a save would lose the part.
    void enforceModelLimit();

    // LRU helpers live in `resource/lru_cache.h` so they can be unit-
    // tested against a non-GL value type.
    Cache<Texture>  m_textures;
    Cache<Mesh>     m_meshes;
    Cache<Model>    m_models;
    std::list<std::string> m_textureOrder;  ///< MRU at front.
    std::list<std::string> m_meshOrder;
    std::list<std::string> m_modelOrder;
    size_t m_textureLimit = kDefaultTextureLimit;
    size_t m_meshLimit    = kDefaultMeshLimit;
    size_t m_modelLimit   = kDefaultModelLimit;

    std::unordered_map<std::string, std::shared_ptr<Material>> m_materials;
    std::shared_ptr<Texture> m_defaultTexture;
    mutable std::optional<SavedKeys> m_savedKeys;
    std::vector<std::filesystem::path> m_sandboxRoots;
    std::filesystem::path m_assetRoot;
};

} // namespace Vestige
