// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file resource_manager.cpp
/// @brief ResourceManager implementation.
#include "resource/resource_manager.h"
#include "resource/model.h"
#include "renderer/sprite_atlas.h"
#include "utils/obj_loader.h"
#include "utils/gltf_loader.h"
#include "utils/path_sandbox.h"
#include "utils/asset_path.h"
#include "core/logger.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <unordered_set>

namespace Vestige
{

ResourceManager::ResourceManager() = default;
ResourceManager::~ResourceManager() = default;

void ResourceManager::setSandboxRoots(std::vector<std::filesystem::path> roots)
{
    m_sandboxRoots = std::move(roots);
}

std::string ResourceManager::validatePath(const std::string& filePath) const
{
    if (m_sandboxRoots.empty())
        return filePath;  // Sandbox disabled.

    auto canon = PathSandbox::validateInsideRoots(
        std::filesystem::path(filePath), m_sandboxRoots);
    if (canon.empty())
    {
        Logger::warning("ResourceManager: path rejected (" + PathSandbox::refusalReason(filePath)
                        + "): " + filePath);
    }
    return canon;
}

std::string ResourceManager::openPathFor(const std::string& key) const
{
    // The key is already root-relative (AssetPath::toKey), so join it directly:
    // AssetPath::resolve would apply the legacy-prefix rule a second time.
    const std::filesystem::path given(key);
    if (m_assetRoot.empty() || key.empty() || given.is_absolute())
    {
        return key;
    }
    return (m_assetRoot / given).lexically_normal().string();
}

void ResourceManager::cacheTexture(const std::string& key, const std::shared_ptr<Texture>& texture)
{
    insertAndEnforceCache(m_textures, m_textureOrder, key, texture, m_textureLimit);
    m_savedKeys.reset();
}

void ResourceManager::cacheMesh(const std::string& key, const std::shared_ptr<Mesh>& mesh)
{
    insertAndEnforceCache(m_meshes, m_meshOrder, key, mesh, m_meshLimit);
    m_savedKeys.reset();
}

void ResourceManager::cacheModel(const std::string& key, const std::shared_ptr<Model>& model)
{
    insertIntoCache(m_models, m_modelOrder, key, model);
    enforceModelLimit();
    m_savedKeys.reset();
}

void ResourceManager::enforceModelLimit()
{
    if (m_models.size() <= m_modelLimit)
    {
        return;
    }
    // An image with a file of its own is saved by that file's name and needs
    // no model.
    std::unordered_set<const Texture*> ownFile;
    for (const auto& [key, cached] : m_textures)
    {
        ownFile.insert(cached.value.get());
    }

    const auto hasPartInUse = [this, &ownFile](const Model& model)
    {
        // How often the model itself holds each part.
        std::unordered_map<const void*, long> own;
        for (const auto& primitive : model.m_primitives)
        {
            ++own[primitive.mesh.get()];
        }
        for (const auto& texture : model.m_textures)
        {
            ++own[texture.get()];
        }
        for (const auto& material : model.m_materials)
        {
            if (!material)
            {
                continue;
            }
            if (material.use_count() > 1)
            {
                return true;
            }
            for (const Texture* texture :
                 {material->getDiffuseTexture().get(), material->getNormalMap().get(),
                  material->getHeightMap().get(), material->getMetallicRoughnessTexture().get(),
                  material->getEmissiveTexture().get(), material->getAoTexture().get()})
            {
                ++own[texture];
            }
        }
        const auto isHeldOutside = [&own](const auto& part)
        {
            return part && part.use_count() > own[part.get()];
        };
        return std::any_of(model.m_primitives.begin(), model.m_primitives.end(),
                           [&](const auto& primitive) { return isHeldOutside(primitive.mesh); })
            || std::any_of(model.m_textures.begin(), model.m_textures.end(),
                           [&](const auto& texture)
                           {
                               return ownFile.count(texture.get()) == 0
                                   && !isDefaultTexture(texture) && isHeldOutside(texture);
                           });
    };
    enforceCacheLimit(m_models, m_modelOrder, m_modelLimit,
                      [&hasPartInUse](const std::shared_ptr<Model>& model)
                      { return model.use_count() > 1 || hasPartInUse(*model); });
}

std::shared_ptr<Texture> ResourceManager::loadTexture(const std::string& filePath, bool linear)
{
    // Include linear flag in cache key so the same file can be loaded with different formats.
    // The cache key is the root-relative form (3D_E-0874), so every spelling of one
    // file shares an entry and findTexturePath returns what a scene can save. Only a
    // cache miss reaches validatePath, so a cached entry is not re-checked against
    // roots set after it was loaded.
    const std::string key = AssetPath::toKey(m_assetRoot, filePath);
    std::string cacheKey = key + (linear ? ":linear" : ":srgb");

    // Check cache
    auto it = m_textures.find(cacheKey);
    if (it != m_textures.end())
    {
        touchCache(m_textures, m_textureOrder, it);  // LRU bump (Pe5).
        return it->second.value;
    }

    // Path sandbox (Slice 5 D1): reject before opening file.
    std::string safePath = validatePath(openPathFor(key));
    if (safePath.empty())
    {
        return getDefaultTexture();
    }

    // Load new
    auto texture = std::make_shared<Texture>();
    if (!texture->loadFromFile(safePath, linear))
    {
        Logger::warning("Failed to load texture: " + filePath + " — using default");
        return getDefaultTexture();
    }

    cacheTexture(cacheKey, texture);
    return texture;
}

bool ResourceManager::reloadTexture(const std::string& filePath)
{
    const std::string key = AssetPath::toKey(m_assetRoot, filePath);
    bool reloaded = false;
    for (const bool linear : {false, true})
    {
        auto it = m_textures.find(key + (linear ? ":linear" : ":srgb"));
        if (it == m_textures.end())
        {
            continue;
        }
        const std::string safePath = validatePath(openPathFor(key));
        // Load beside the cached image, so a file caught mid-write leaves it intact.
        Texture fresh;
        if (safePath.empty() || !fresh.loadFromFile(safePath, linear))
        {
            Logger::warning("Failed to reload texture: " + filePath + " — keeping the old image");
            continue;
        }
        Texture& cached = *it->second.value;
        const TextureFilterMode mode = cached.getFilterMode();
        cached = std::move(fresh);
        cached.setFilterMode(mode);
        reloaded = true;
    }
    return reloaded;
}

std::shared_ptr<Texture> ResourceManager::getTextureByKey(const std::string& key, bool linear)
{
    // Apart from loadTexture() on purpose: a model names its image files to
    // loadTexture() while it loads, and one that named a part of itself there
    // would load itself without end.
    const size_t separator = modelPartSeparator(key);
    if (separator == std::string::npos)
    {
        return loadTexture(key, linear);
    }
    size_t index = 0;
    const auto model = loadModelOfPart(key, separator, index);
    if (!model || index >= model->m_textures.size())
    {
        Logger::warning("Model has no such texture: " + key + " — using default");
        return getDefaultTexture();
    }
    return model->m_textures[index];
}

std::shared_ptr<SpriteAtlas> ResourceManager::loadSpriteAtlas(const std::string& filePath)
{
    const std::string key = AssetPath::toKey(m_assetRoot, filePath);
    const std::string safePath = validatePath(openPathFor(key));
    if (safePath.empty())
    {
        return nullptr;
    }
    auto atlas = SpriteAtlas::loadFromJson(safePath, key);
    if (!atlas)
    {
        return nullptr;
    }

    // The name comes from the file, so it may only point below its folder.
    const std::string& image = atlas->imageName();
    if (image.empty() || !PathSandbox::isSafeRelativeAsset(image))
    {
        Logger::warning("Sprite atlas '" + Logger::fileNameForLog(key)
                        + "' names no image that may be loaded");
        atlas->setTexture(getDefaultTexture());
        return atlas;
    }
    // Sprites are drawn after tone mapping, onto the picture as it is shown,
    // so the image's colours are used unconverted (linear = true).
    const std::filesystem::path folder = std::filesystem::path(key).parent_path();
    atlas->setTexture(loadTexture((folder / image).generic_string(), true));
    return atlas;
}

std::shared_ptr<SpriteAtlas> ResourceManager::getSpriteAtlas(const std::string& filePath)
{
    auto inUse = SpriteAtlas::findInUse(AssetPath::toKey(m_assetRoot, filePath));
    return inUse ? inUse : loadSpriteAtlas(filePath);
}

std::shared_ptr<Texture> ResourceManager::getDefaultTexture()
{
    if (!m_defaultTexture)
    {
        m_defaultTexture = std::make_shared<Texture>();
        m_defaultTexture->createSolidColor(255, 255, 255);
        Logger::debug("Default white texture created");
    }
    return m_defaultTexture;
}

std::shared_ptr<Mesh> ResourceManager::loadMesh(const std::string& filePath)
{
    // Check cache (root-relative key, as loadTexture).
    const std::string key = AssetPath::toKey(m_assetRoot, filePath);
    auto it = m_meshes.find(key);
    if (it != m_meshes.end())
    {
        touchCache(m_meshes, m_meshOrder, it);
        return it->second.value;
    }

    // Path sandbox (Slice 5 D1).
    std::string safePath = validatePath(openPathFor(key));
    if (safePath.empty())
    {
        return nullptr;
    }

    // Load new
    auto mesh = std::make_shared<Mesh>();
    if (!ObjLoader::loadMesh(safePath, *mesh))
    {
        Logger::error("Failed to load mesh: " + filePath);
        return nullptr;
    }

    cacheMesh(key, mesh);
    return mesh;
}

std::shared_ptr<Mesh> ResourceManager::getCubeMesh()
{
    const std::string key = "__builtin_cube";
    auto it = m_meshes.find(key);
    if (it != m_meshes.end())
    {
        touchCache(m_meshes, m_meshOrder, it);
        return it->second.value;
    }

    auto mesh = std::make_shared<Mesh>(Mesh::createCube());
    cacheMesh(key, mesh);
    return mesh;
}

std::shared_ptr<Mesh> ResourceManager::getPlaneMesh(float size)
{
    // The size in full: cut to a whole number, a 0.5 plane and a 0.9 plane
    // shared one mesh. %.9g reads back to the same float in getMeshByKey and
    // prints a whole size as before ("30"), the key older scenes saved.
    char sizeText[32];
    std::snprintf(sizeText, sizeof(sizeText), "%.9g", static_cast<double>(size));
    std::string key = std::string("__builtin_plane_") + sizeText;
    auto it = m_meshes.find(key);
    if (it != m_meshes.end())
    {
        touchCache(m_meshes, m_meshOrder, it);
        return it->second.value;
    }

    auto mesh = std::make_shared<Mesh>(Mesh::createPlane(size));
    cacheMesh(key, mesh);
    return mesh;
}

std::shared_ptr<Mesh> ResourceManager::getSphereMesh(uint32_t sectors, uint32_t stacks)
{
    std::string key = "__builtin_sphere_" + std::to_string(sectors) + "x" + std::to_string(stacks);
    auto it = m_meshes.find(key);
    if (it != m_meshes.end())
    {
        touchCache(m_meshes, m_meshOrder, it);
        return it->second.value;
    }

    auto mesh = std::make_shared<Mesh>(Mesh::createSphere(sectors, stacks));
    cacheMesh(key, mesh);
    return mesh;
}

std::shared_ptr<Mesh> ResourceManager::getCylinderMesh(uint32_t sectors)
{
    std::string key = "__builtin_cylinder_" + std::to_string(sectors);
    auto it = m_meshes.find(key);
    if (it != m_meshes.end())
    {
        touchCache(m_meshes, m_meshOrder, it);
        return it->second.value;
    }

    auto mesh = std::make_shared<Mesh>(Mesh::createCylinder(sectors));
    cacheMesh(key, mesh);
    return mesh;
}

std::shared_ptr<Mesh> ResourceManager::getConeMesh(uint32_t sectors, uint32_t stacks)
{
    std::string key = "__builtin_cone_" + std::to_string(sectors) + "x" + std::to_string(stacks);
    auto it = m_meshes.find(key);
    if (it != m_meshes.end())
    {
        touchCache(m_meshes, m_meshOrder, it);
        return it->second.value;
    }

    auto mesh = std::make_shared<Mesh>(Mesh::createCone(sectors, stacks));
    cacheMesh(key, mesh);
    return mesh;
}

std::shared_ptr<Mesh> ResourceManager::getWedgeMesh()
{
    const std::string key = "__builtin_wedge";
    auto it = m_meshes.find(key);
    if (it != m_meshes.end())
    {
        touchCache(m_meshes, m_meshOrder, it);
        return it->second.value;
    }

    auto mesh = std::make_shared<Mesh>(Mesh::createWedge());
    cacheMesh(key, mesh);
    return mesh;
}

std::shared_ptr<Material> ResourceManager::createMaterial(const std::string& name)
{
    auto it = m_materials.find(name);
    if (it != m_materials.end())
    {
        return it->second;
    }

    auto material = std::make_shared<Material>();
    material->name = name;
    m_materials[name] = material;
    return material;
}

std::shared_ptr<Material> ResourceManager::getMaterial(const std::string& name)
{
    auto it = m_materials.find(name);
    if (it != m_materials.end())
    {
        return it->second;
    }
    return nullptr;
}

std::shared_ptr<Model> ResourceManager::loadModel(const std::string& filePath)
{
    // Check cache (root-relative key, as loadTexture).
    const std::string key = AssetPath::toKey(m_assetRoot, filePath);
    auto it = m_models.find(key);
    if (it != m_models.end())
    {
        touchCache(m_models, m_modelOrder, it);
        return it->second.value;
    }

    // Path sandbox (Slice 5 D1). The check uses the canonical path; the loader
    // gets the lexical one, so a model under a linked folder hands its textures
    // paths below the asset root, which a scene can save (3D_E-0874).
    const std::string openPath = openPathFor(key);
    if (validatePath(openPath).empty())
    {
        return nullptr;
    }

    // Load new
    auto model = GltfLoader::load(openPath, *this);
    if (!model)
    {
        Logger::error("Failed to load model: " + filePath);
        return nullptr;
    }

    auto shared = std::shared_ptr<Model>(std::move(model));
    shared->m_assetPath = key;
    cacheModel(key, shared);
    return shared;
}

const ResourceManager::SavedKeys& ResourceManager::savedKeys() const
{
    if (m_savedKeys)
    {
        return *m_savedKeys;
    }
    SavedKeys& keys = m_savedKeys.emplace();
    for (const auto& [key, cached] : m_meshes)
    {
        keys.meshes.emplace(cached.value.get(), key);
    }
    for (const auto& [key, cached] : m_textures)
    {
        // Without the ":linear" or ":srgb" that ends a cache key.
        keys.textures.emplace(cached.value.get(), key.substr(0, key.rfind(':')));
    }
    // A model's meshes and images are cached inside the model: name one by its
    // place in it. emplace keeps the first key, so a file of its own wins.
    for (const auto& [key, cached] : m_models)
    {
        const auto& primitives = cached.value->m_primitives;
        for (size_t i = 0; i < primitives.size(); ++i)
        {
            keys.meshes.emplace(primitives[i].mesh.get(),
                                key + MODEL_PART_SEPARATOR + std::to_string(i));
        }
        const auto& textures = cached.value->m_textures;
        for (size_t i = 0; i < textures.size(); ++i)
        {
            keys.textures.emplace(textures[i].get(),
                                  key + MODEL_PART_SEPARATOR + std::to_string(i));
        }
    }
    return keys;
}

std::string ResourceManager::findMeshKey(const std::shared_ptr<Mesh>& mesh) const
{
    if (!mesh)
    {
        return "";
    }
    const auto& keys = savedKeys().meshes;
    const auto found = keys.find(mesh.get());
    return found != keys.end() ? found->second : "";
}

size_t ResourceManager::modelPartSeparator(const std::string& key)
{
    const size_t separator = key.rfind(MODEL_PART_SEPARATOR);
    if (separator == std::string::npos || separator + 1 == key.size()
        || key.find_first_not_of("0123456789", separator + 1) != std::string::npos)
    {
        return std::string::npos;
    }
    std::string extension = std::filesystem::path(key.substr(0, separator)).extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return (extension == ".glb" || extension == ".gltf") ? separator : std::string::npos;
}

std::shared_ptr<Model> ResourceManager::loadModelOfPart(const std::string& key, size_t separator,
                                                        size_t& index)
{
    const std::string digits = key.substr(separator + 1);
    if (digits.size() > 9)  // nine digits always fit an int
    {
        Logger::warning("Model part key has no usable index: " + key);
        return nullptr;
    }
    index = static_cast<size_t>(std::stoi(digits));
    return loadModel(key.substr(0, separator));
}

std::shared_ptr<Mesh> ResourceManager::getModelMesh(const std::string& key, size_t separator)
{
    size_t index = 0;
    const auto model = loadModelOfPart(key, separator, index);
    if (!model || index >= model->m_primitives.size())
    {
        Logger::warning("Model has no such mesh: " + key);
        return nullptr;
    }
    return model->m_primitives[index].mesh;
}

uint32_t ResourceManager::parseBuiltinSegmentCount(const std::string& text)
{
    // A scene file supplies these keys, and a shape's vertex count grows with the
    // product of its segment counts. Zero would divide by zero in the generators.
    constexpr int MAX_SEGMENTS = 1024;
    const int segments = std::stoi(text);
    if (segments < 1 || segments > MAX_SEGMENTS)
    {
        throw std::out_of_range("built-in mesh segment count out of range");
    }
    return static_cast<uint32_t>(segments);
}

std::shared_ptr<Mesh> ResourceManager::getMeshByKey(const std::string& key)
{
    // Check cache first (handles exact matches for any previously created mesh)
    auto it = m_meshes.find(key);
    if (it != m_meshes.end())
    {
        touchCache(m_meshes, m_meshOrder, it);
        return it->second.value;
    }

    // Create built-in meshes on demand
    if (key == "__builtin_cube")
    {
        return getCubeMesh();
    }
    if (key == "__builtin_wedge")
    {
        return getWedgeMesh();
    }
    if (key.rfind("__builtin_plane_", 0) == 0)
    {
        try
        {
            const float size = std::stof(key.substr(16));
            if (!std::isfinite(size) || size <= 0.0f)
            {
                Logger::warning("Plane mesh key has no usable size: " + key + " — using the default");
                return getPlaneMesh();
            }
            return getPlaneMesh(size);
        }
        catch (const std::invalid_argument&)
        {
            return getPlaneMesh();
        }
        catch (const std::out_of_range&)
        {
            return getPlaneMesh();
        }
    }
    if (key.rfind("__builtin_sphere_", 0) == 0)
    {
        try
        {
            auto xPos = key.find('x', 17);
            if (xPos != std::string::npos)
            {
                uint32_t sectors = parseBuiltinSegmentCount(key.substr(17, xPos - 17));
                uint32_t stacks = parseBuiltinSegmentCount(key.substr(xPos + 1));
                return getSphereMesh(sectors, stacks);
            }
        }
        catch (const std::invalid_argument&)
        {
        }
        catch (const std::out_of_range&)
        {
        }
        return getSphereMesh();
    }
    if (key.rfind("__builtin_cylinder_", 0) == 0)
    {
        try
        {
            uint32_t sectors = parseBuiltinSegmentCount(key.substr(19));
            return getCylinderMesh(sectors);
        }
        catch (const std::invalid_argument&)
        {
            return getCylinderMesh();
        }
        catch (const std::out_of_range&)
        {
            return getCylinderMesh();
        }
    }
    if (key.rfind("__builtin_cone_", 0) == 0)
    {
        try
        {
            auto xPos = key.find('x', 15);
            if (xPos != std::string::npos)
            {
                uint32_t sectors = parseBuiltinSegmentCount(key.substr(15, xPos - 15));
                uint32_t stacks = parseBuiltinSegmentCount(key.substr(xPos + 1));
                return getConeMesh(sectors, stacks);
            }
        }
        catch (const std::invalid_argument&)
        {
        }
        catch (const std::out_of_range&)
        {
        }
        return getConeMesh();
    }

    const size_t separator = modelPartSeparator(key);
    if (separator != std::string::npos)
    {
        return getModelMesh(key, separator);
    }

    // Try loading as file path (OBJ)
    return loadMesh(key);
}

std::string ResourceManager::findTexturePath(const std::shared_ptr<Texture>& texture) const
{
    // A model's image that failed to load stands there as the default texture,
    // which belongs to no model.
    if (!texture || isDefaultTexture(texture))
    {
        return "";
    }
    const auto& keys = savedKeys().textures;
    const auto found = keys.find(texture.get());
    return found != keys.end() ? found->second : "";
}

void ResourceManager::clearAll()
{
    m_textures.clear();
    m_textureOrder.clear();
    m_meshes.clear();
    m_meshOrder.clear();
    m_materials.clear();
    m_models.clear();
    m_modelOrder.clear();
    m_defaultTexture.reset();
    m_savedKeys.reset();
    Logger::info("All resources cleared");
}

size_t ResourceManager::getTextureCount() const
{
    return m_textures.size();
}

size_t ResourceManager::getMeshCount() const
{
    return m_meshes.size();
}

void ResourceManager::setTextureCacheLimit(size_t maxEntries)
{
    m_textureLimit = maxEntries;
    enforceCacheLimit(m_textures, m_textureOrder, m_textureLimit);
    m_savedKeys.reset();
}

void ResourceManager::setMeshCacheLimit(size_t maxEntries)
{
    m_meshLimit = maxEntries;
    enforceCacheLimit(m_meshes, m_meshOrder, m_meshLimit);
    m_savedKeys.reset();
}

void ResourceManager::setModelCacheLimit(size_t maxEntries)
{
    m_modelLimit = maxEntries;
    enforceModelLimit();
    m_savedKeys.reset();
}

} // namespace Vestige
