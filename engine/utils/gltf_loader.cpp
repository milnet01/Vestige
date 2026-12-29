// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file gltf_loader.cpp
/// @brief glTF 2.0 loading implementation with native PBR material support.
#include "utils/gltf_loader.h"
#include "profiler/run_inputs.h"
#include "animation/skeleton.h"
#include "animation/animation_clip.h"
#include "animation/mirror_generator.h"
#include "animation/morph_target.h"
#include "core/logger.h"
#include "utils/json_size_cap.h"
#include "utils/load_guard.h"
#include "utils/path_sandbox.h"

// Must match defines in gltf_loader_impl.cpp to avoid stb_image conflicts
#define TINYGLTF_NO_STB_IMAGE
#define TINYGLTF_NO_STB_IMAGE_WRITE
#include <tiny_gltf.h>
#include <stb_image.h>
#include <glm/gtc/quaternion.hpp>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <functional>
#include <limits>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <unordered_map>

namespace Vestige
{

/// @brief Resolves a relative glTF URI against the gltf-file directory.
///
/// Forwards to `Vestige::PathSandbox::resolveUriIntoBase` (single source
/// of truth per Phase 10.9 Slice 5 D1). The local wrapper retains
/// glTF-specific Logger::warning messages on rejection.
static std::string resolveUri(const std::string& gltfDir, const std::string& uri)
{
    if (uri.empty())
        return {};

    auto resolved = Vestige::PathSandbox::resolveUriIntoBase(
        std::filesystem::path(gltfDir), uri);
    if (resolved.empty())
    {
        Logger::warning("glTF: URI "
            + PathSandbox::refusalReason(uri, "escapes asset directory or cannot be resolved")
            + ": " + uri);
    }
    return resolved;
}

/// @brief Reads a vec3 from a byte buffer using memcpy (avoids strict aliasing violation).
static glm::vec3 readVec3(const unsigned char* ptr)
{
    float v[3];
    std::memcpy(v, ptr, sizeof(v));
    return glm::vec3(v[0], v[1], v[2]);
}

/// @brief Reads a vec4 from a byte buffer using memcpy.
static glm::vec4 readVec4(const unsigned char* ptr)
{
    float v[4];
    std::memcpy(v, ptr, sizeof(v));
    return glm::vec4(v[0], v[1], v[2], v[3]);
}

/// @brief Reads a typed value from a byte buffer using memcpy.
template <typename T>
static T readValue(const unsigned char* ptr)
{
    T value;
    std::memcpy(&value, ptr, sizeof(T));
    return value;
}

/// @brief Where one accessor's elements lie in its buffer. Null, with no
///        elements, when the file's numbers do not fit the buffer.
struct AccessorData
{
    const unsigned char* base = nullptr;
    size_t stride = 0;  ///< Bytes from one element to the next.
    size_t count = 0;

    explicit operator bool() const { return base != nullptr; }

    /// @brief The first byte of element @a index, which must be below count.
    const unsigned char* at(size_t index) const { return base + stride * index; }
};

/// @brief Finds an accessor's elements; null, with a warning, unless it is safe to read them.
/// Checks that accessor, bufferView, and buffer indices are in range, and that the data
/// region (offset + stride * count) fits within the buffer.
static AccessorData validateAccessorData(
    const tinygltf::Model& model,
    int accessorIndex,
    size_t elementSize,
    const char* attributeName)
{
    if (accessorIndex < 0
        || static_cast<size_t>(accessorIndex) >= model.accessors.size())
    {
        Logger::warning("glTF: accessor index out of range for "
            + std::string(attributeName));
        return {};
    }

    const auto& accessor = model.accessors[static_cast<size_t>(accessorIndex)];

    if (accessor.bufferView < 0
        || static_cast<size_t>(accessor.bufferView) >= model.bufferViews.size())
    {
        Logger::warning("glTF: bufferView index out of range for "
            + std::string(attributeName));
        return {};
    }

    const auto& bufferView = model.bufferViews[static_cast<size_t>(accessor.bufferView)];

    if (bufferView.buffer < 0
        || static_cast<size_t>(bufferView.buffer) >= model.buffers.size())
    {
        Logger::warning("glTF: buffer index out of range for "
            + std::string(attributeName));
        return {};
    }

    const auto& buffer = model.buffers[static_cast<size_t>(bufferView.buffer)];

    // Every value below comes straight from the file, so a sum or product can
    // wrap and pass a bounds check. Compare by subtracting and dividing from a
    // size already known to fit.
    const size_t bufferSize = buffer.data.size();
    if (bufferView.byteOffset > bufferSize
        || accessor.byteOffset > bufferSize - bufferView.byteOffset)
    {
        Logger::warning("glTF: data offset exceeds buffer for "
            + std::string(attributeName));
        return {};
    }

    // Validate stride
    size_t stride = bufferView.byteStride > 0
        ? bufferView.byteStride : elementSize;
    if (stride < elementSize)
    {
        Logger::warning("glTF: stride smaller than element for "
            + std::string(attributeName));
        return {};
    }

    const size_t totalOffset = bufferView.byteOffset + accessor.byteOffset;
    const size_t available = bufferSize - totalOffset;

    // Validate that all elements fit within buffer
    if (accessor.count > 0)
    {
        if (elementSize > available
            || accessor.count - 1 > (available - elementSize) / stride)
        {
            Logger::warning("glTF: accessor data extends beyond buffer for "
                + std::string(attributeName));
            return {};
        }
    }

    return {buffer.data.data() + totalOffset, stride, accessor.count};
}

/// @brief One number of an accessor. A normalised integer stands for a fraction
///        from -1 to 1, or from 0 to 1 when unsigned (glTF 2.0, "Animations").
static float readComponent(const unsigned char* ptr, int componentType)
{
    switch (componentType)
    {
        case TINYGLTF_COMPONENT_TYPE_BYTE:
            return std::max(static_cast<float>(readValue<int8_t>(ptr)) / 127.0f, -1.0f);
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:
            return static_cast<float>(readValue<uint8_t>(ptr)) / 255.0f;
        case TINYGLTF_COMPONENT_TYPE_SHORT:
            return std::max(static_cast<float>(readValue<int16_t>(ptr)) / 32767.0f, -1.0f);
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT:
            return static_cast<float>(readValue<uint16_t>(ptr)) / 65535.0f;
        default:
            return readValue<float>(ptr);
    }
}

/// @brief The bytes of one number that readComponent() can read, or 0 when the
///        accessor's numbers are neither floats nor normalised integers.
static size_t readableComponentSize(const tinygltf::Accessor& accessor)
{
    switch (accessor.componentType)
    {
        case TINYGLTF_COMPONENT_TYPE_FLOAT:
            return sizeof(float);
        case TINYGLTF_COMPONENT_TYPE_BYTE:
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:
            return accessor.normalized ? 1 : 0;
        case TINYGLTF_COMPONENT_TYPE_SHORT:
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT:
            return accessor.normalized ? 2 : 0;
        default:
            return 0;
    }
}

/// @brief Reads an accessor of floats or normalised integers into a flat vector
///        of floats, at most @a maxElements elements of it. Empty, with a
///        warning, when it holds anything else.
static std::vector<float> readFloatAccessor(const tinygltf::Model& gltfModel,
                                             int accessorIndex,
                                             int componentsPerElement,
                                             const char* label,
                                             size_t maxElements = SIZE_MAX)
{
    std::vector<float> result;

    int componentType = TINYGLTF_COMPONENT_TYPE_FLOAT;
    size_t componentSize = sizeof(float);
    // An index out of range is reported by validateAccessorData.
    if (accessorIndex >= 0 && static_cast<size_t>(accessorIndex) < gltfModel.accessors.size())
    {
        const auto& accessor = gltfModel.accessors[static_cast<size_t>(accessorIndex)];
        componentType = accessor.componentType;
        componentSize = readableComponentSize(accessor);
        if (componentSize == 0)
        {
            Logger::warning("glTF: numbers are neither floats nor normalised integers for "
                + std::string(label));
            return result;
        }
    }

    const size_t cpe = static_cast<size_t>(componentsPerElement);
    const AccessorData data = validateAccessorData(
        gltfModel, accessorIndex, componentSize * cpe, label);
    if (!data)
    {
        return result;
    }
    const size_t count = std::min(data.count, maxElements);

    // Guard against attacker-controlled accessor.count * componentsPerElement
    // overflowing size_t — silent overflow would size result to a tiny vector
    // and the loop below would walk off the end. (AUDIT H2.)
    if (componentsPerElement <= 0 || count > SIZE_MAX / cpe)
    {
        Logger::warning("glTF: accessor.count * componentsPerElement overflows size_t for "
            + std::string(label));
        return result;
    }
    result.resize(count * cpe);

    for (size_t i = 0; i < count; i++)
    {
        for (size_t c = 0; c < cpe; c++)
        {
            result[i * cpe + c] = readComponent(data.at(i) + c * componentSize, componentType);
        }
    }

    return result;
}

/// @brief Pre-scans materials to determine which image indices are used as sRGB (color) textures.
/// Images used as baseColor or emissive textures are sRGB; all others (normal, metallic-roughness, AO) are linear.
static std::set<int> determineSrgbImages(const tinygltf::Model& gltfModel)
{
    std::set<int> srgbImageIndices;
    for (const auto& mat : gltfModel.materials)
    {
        // Base color texture → sRGB
        int bcTexIdx = mat.pbrMetallicRoughness.baseColorTexture.index;
        if (bcTexIdx >= 0 && bcTexIdx < static_cast<int>(gltfModel.textures.size()))
        {
            int imgIdx = gltfModel.textures[static_cast<size_t>(bcTexIdx)].source;
            if (imgIdx >= 0)
            {
                srgbImageIndices.insert(imgIdx);
            }
        }

        // Emissive texture → sRGB
        int emTexIdx = mat.emissiveTexture.index;
        if (emTexIdx >= 0 && emTexIdx < static_cast<int>(gltfModel.textures.size()))
        {
            int imgIdx = gltfModel.textures[static_cast<size_t>(emTexIdx)].source;
            if (imgIdx >= 0)
            {
                srgbImageIndices.insert(imgIdx);
            }
        }
    }
    return srgbImageIndices;
}

/// @brief Adds up the memory a model's decoded images take, against
///        GltfLoadLimits::maxTotalImageBytes. A small file can hold images that
///        decode to many gigabytes.
class ImageBudget
{
public:
    explicit ImageBudget(size_t bytes) : m_left(bytes) {}

    /// @brief Takes a width x height image out of the budget. False, with a
    ///        warning naming @a image, when it does not fit; nothing is taken.
    bool take(int width, int height, size_t bytesPerPixel, const std::string& image)
    {
        const size_t bytes = static_cast<size_t>(std::max(width, 0))
            * static_cast<size_t>(std::max(height, 0)) * bytesPerPixel;
        if (bytes > m_left)
        {
            Logger::warning("glTF: the model's images take too much memory; left out "
                + image + " (" + std::to_string(width) + "x" + std::to_string(height) + ")");
            return false;
        }
        m_left -= bytes;
        return true;
    }

private:
    size_t m_left;
};

/// @brief Adds up the sizes of the files beside a model, against
///        GltfLoadLimits::maxTotalExternalBytes. The model file itself may be tiny.
class ExternalFileBudget
{
public:
    explicit ExternalFileBudget(size_t bytes) : m_left(bytes) {}

    /// @brief Takes a file out of the budget. False, with a warning, when it does
    ///        not fit or has more than @a mostBytes; nothing is taken. A file
    ///        whose size cannot be read is left for its reader to report.
    bool take(const std::string& path, size_t mostBytes = SIZE_MAX)
    {
        std::error_code ec;
        const std::uintmax_t bytes = std::filesystem::file_size(path, ec);
        if (ec)
        {
            return true;
        }
        if (bytes > mostBytes || bytes > m_left)
        {
            Logger::warning("glTF: a file beside the model is too large, or its files are "
                "together; left out " + Logger::fileNameForLog(path) + " ("
                + std::to_string(bytes) + " bytes)");
            return false;
        }
        m_left -= static_cast<size_t>(bytes);
        return true;
    }

private:
    size_t m_left;
};

/// Bytes per pixel an 8-bit image is counted at, whatever its channels.
static constexpr size_t RGBA8_BYTES = 4;
/// Bytes per pixel of an EXR image on the GPU (RGBA16F).
static constexpr size_t RGBA16F_BYTES = 8;

/// @brief Turns each %XX of a URI back into the character it stands for. A %
///        that starts no such code stays, and so does %00, which would cut the
///        path short.
static std::string decodeUri(const std::string& uri)
{
    std::string decoded;
    decoded.reserve(uri.size());
    for (size_t i = 0; i < uri.size(); ++i)
    {
        if (uri[i] == '%' && i + 2 < uri.size())
        {
            const char* const digits = uri.data() + i + 1;
            unsigned int code = 0;
            const auto [end, error] = std::from_chars(digits, digits + 2, code, 16);
            if (error == std::errc() && end == digits + 2 && code != 0)
            {
                decoded += static_cast<char>(code);
                i += 2;
                continue;
            }
        }
        decoded += uri[i];
    }
    return decoded;
}

/// @brief What loading the image files beside one model needs and has done.
struct ImageFiles
{
    const std::string& gltfDir;
    ResourceManager& resourceManager;
    ImageBudget& pixels;
    ExternalFileBudget& files;
    size_t mostFileBytes;
    /// By path and colour space; null for one that was refused.
    std::map<std::string, std::shared_ptr<Texture>> loaded = {};
};

/// @brief Loads an image file beside the model. Null when its path is refused
///        or it does not fit a budget.
static std::shared_ptr<Texture> loadImageFile(const tinygltf::Image& image, bool linear,
                                              ImageFiles& context)
{
    // Decoded before the sandbox check, so an escaped ".." is refused too.
    const std::string uri = decodeUri(image.uri);

    // Phase 10.9 Slice 5 D5: a path that resolveUri rejects gets the default
    // texture without passing "" on to loadTexture, which would log a second
    // warning that names no path.
    const std::string fullPath = resolveUri(context.gltfDir, uri);
    if (fullPath.empty())
    {
        return nullptr;
    }

    // One file loads, or is refused, once for each colour space, however many
    // images name it.
    const auto [entry, isNew] =
        context.loaded.try_emplace(fullPath + (linear ? ":linear" : ":srgb"));
    std::shared_ptr<Texture>& result = entry->second;
    if (!isNew)
    {
        return result;
    }
    if (!context.files.take(fullPath, context.mostFileBytes))
    {
        return nullptr;
    }
    int width = 0;
    int height = 0;
    bool isFloat = false;
    const bool measured = Texture::readFileSize(fullPath, width, height, isFloat);
    if (!measured && isFloat)
    {
        return nullptr;  // the log has the reason
    }
    if (measured
        && !context.pixels.take(width, height, isFloat ? RGBA16F_BYTES : RGBA8_BYTES, uri))
    {
        return nullptr;
    }

    // resolveUri decided the sandbox question on the canonical
    // path. Load by the lexical join instead, so a model under a
    // linked folder keys its textures below the asset root and a
    // saved scene keeps them (3D_E-0874).
    const std::string lexicalPath =
        (std::filesystem::path(context.gltfDir) / uri).lexically_normal().string();
    result = context.resourceManager.loadTexture(lexicalPath, linear);
    return result;
}

/// @brief The part of a buffer that holds an embedded image, or null (with a
///        warning) when the model names a part that does not exist.
static const unsigned char* embeddedImageData(const tinygltf::Model& gltfModel,
                                              const tinygltf::Image& image, size_t& outSize)
{
    if (static_cast<size_t>(image.bufferView) >= gltfModel.bufferViews.size())
    {
        Logger::warning("glTF: invalid bufferView for embedded image: " + image.name);
        return nullptr;
    }
    const auto& bufferView = gltfModel.bufferViews[static_cast<size_t>(image.bufferView)];
    if (bufferView.buffer < 0
        || static_cast<size_t>(bufferView.buffer) >= gltfModel.buffers.size())
    {
        Logger::warning("glTF: invalid buffer for embedded image: " + image.name);
        return nullptr;
    }
    const auto& buffer = gltfModel.buffers[static_cast<size_t>(bufferView.buffer)];
    // Both operands are size_t straight from the file, so the sum can
    // wrap: byteOffset = 2^64-8 with byteLength = 16 sums to 8 and
    // passes, after which data() + byteOffset is a wild pointer.
    // Compare without adding.
    if (bufferView.byteOffset > buffer.data.size() ||
        bufferView.byteLength > buffer.data.size() - bufferView.byteOffset)
    {
        Logger::warning("glTF: buffer data out of range for embedded image: " + image.name);
        return nullptr;
    }
    outSize = bufferView.byteLength;
    return buffer.data.data() + bufferView.byteOffset;
}

/// @brief Decodes an image file held in memory. Null, with a warning, when it
///        cannot be decoded or does not fit @a budget.
static std::shared_ptr<Texture> decodeImage(const unsigned char* data, size_t size, bool linear,
                                            const std::string& name, ImageBudget& budget)
{
    int width = 0;
    int height = 0;
    int channels = 0;
    const bool measured = size <= static_cast<size_t>(std::numeric_limits<int>::max())
        && stbi_info_from_memory(data, static_cast<int>(size), &width, &height, &channels) != 0;
    if (measured && !budget.take(width, height, RGBA8_BYTES, "embedded image " + name))
    {
        return nullptr;
    }
    auto texture = std::make_shared<Texture>();
    if (!texture->loadFromMemory(data, size, linear))
    {
        Logger::warning("Failed to decode embedded glTF texture: " + name);
        return nullptr;
    }
    return texture;
}

/// @brief Whether an image's URI holds the image itself. Those tinygltf can
///        decode never reach here: it leaves no URI for them.
static bool isDataUri(const std::string& uri)
{
    // "Data:" is what hideEmptyDataUris leaves.
    return uri.compare(0, 5, "data:") == 0 || uri.compare(0, 5, "Data:") == 0;
}

/// @brief Loads all textures from a glTF model with correct sRGB/linear format.
///        An image that cannot be used gets the default texture, so the rest of
///        the model still loads.
static void loadTextures(const tinygltf::Model& gltfModel,
                          const std::string& gltfDir,
                          ResourceManager& resourceManager,
                          Model& outModel,
                          const std::set<int>& srgbImageIndices,
                          const GltfLoadLimits& limits,
                          ExternalFileBudget& files)
{
    ImageBudget budget(limits.maxTotalImageBytes);
    ImageFiles imageFiles{gltfDir, resourceManager, budget, files, limits.maxImageFileBytes};
    for (size_t imgIdx = 0; imgIdx < gltfModel.images.size(); imgIdx++)
    {
        const auto& image = gltfModel.images[imgIdx];
        const bool linear = srgbImageIndices.count(static_cast<int>(imgIdx)) == 0;

        std::shared_ptr<Texture> texture;
        if (image.bufferView >= 0)
        {
            size_t size = 0;
            if (const unsigned char* data = embeddedImageData(gltfModel, image, size))
            {
                texture = decodeImage(data, size, linear, image.name, budget);
            }
        }
        else if (isDataUri(image.uri))
        {
            // Name its type only: the rest of the URI can be megabytes long.
            Logger::warning("glTF: image " + std::to_string(imgIdx)
                + " is written in the file as text that is empty or of a kind that cannot be read ("
                + image.uri.substr(0, std::min<size_t>(image.uri.find(','), 40)) + ")");
        }
        else if (!image.uri.empty())
        {
            texture = loadImageFile(image, linear, imageFiles);
        }
        else if (!image.image.empty())
        {
            // A data URI: the loader's image callback kept its bytes.
            texture = decodeImage(image.image.data(), image.image.size(), linear, image.name,
                                  budget);
        }
        else
        {
            Logger::warning("glTF image has no data: " + image.name);
        }
        outModel.m_textures.push_back(texture ? texture : resourceManager.getDefaultTexture());
    }
}

/// @brief Gets the texture shared_ptr from the model's texture list, given a glTF texture index.
static std::shared_ptr<Texture> getTextureByIndex(const tinygltf::Model& gltfModel,
                                                    const Model& outModel,
                                                    int textureIndex)
{
    if (textureIndex < 0 || textureIndex >= static_cast<int>(gltfModel.textures.size()))
    {
        return nullptr;
    }
    int imageIndex = gltfModel.textures[static_cast<size_t>(textureIndex)].source;
    if (imageIndex < 0 || imageIndex >= static_cast<int>(outModel.m_textures.size()))
    {
        return nullptr;
    }
    return outModel.m_textures[static_cast<size_t>(imageIndex)];
}

/// @brief Warns, once per load, when a model's materials use a second UV set,
///        clamped or mirrored edges, nearest magnification, a normal map scale,
///        an occlusion strength or KHR_texture_transform. The engine's
///        materials have none of these, so the model may look wrong.
static void warnAboutIgnoredTextureSettings(const tinygltf::Model& gltfModel,
                                            const std::string& filePath)
{
    bool secondUvSet = false;
    bool edgesNotRepeated = false;
    bool nearestFilter = false;
    bool normalScale = false;
    bool occlusionStrength = false;
    bool textureTransform = false;

    // Notes one texture's settings. Returns whether the model has that texture.
    const auto note = [&](const auto& info)
    {
        const int textureIndex = info.index;
        if (textureIndex < 0 || static_cast<size_t>(textureIndex) >= gltfModel.textures.size())
        {
            return false;
        }
        secondUvSet = secondUvSet || info.texCoord != 0;
        textureTransform = textureTransform || info.extensions.count("KHR_texture_transform") > 0;
        const int samplerIndex = gltfModel.textures[static_cast<size_t>(textureIndex)].sampler;
        if (samplerIndex >= 0 && static_cast<size_t>(samplerIndex) < gltfModel.samplers.size())
        {
            const auto& sampler = gltfModel.samplers[static_cast<size_t>(samplerIndex)];
            edgesNotRepeated = edgesNotRepeated || sampler.wrapS != TINYGLTF_TEXTURE_WRAP_REPEAT
                || sampler.wrapT != TINYGLTF_TEXTURE_WRAP_REPEAT;
            // Only magnification: many exporters write a nearest minFilter,
            // and the engine's smoother one is hardly seen to differ.
            nearestFilter = nearestFilter
                || sampler.magFilter == TINYGLTF_TEXTURE_FILTER_NEAREST;
        }
        return true;
    };
    const auto isNotOne = [](double value) { return std::abs(value - 1.0) > 1.0e-6; };

    for (const auto& material : gltfModel.materials)
    {
        const auto& pbr = material.pbrMetallicRoughness;
        note(pbr.baseColorTexture);
        note(pbr.metallicRoughnessTexture);
        note(material.emissiveTexture);
        if (note(material.normalTexture))
        {
            normalScale = normalScale || isNotOne(material.normalTexture.scale);
        }
        if (note(material.occlusionTexture))
        {
            occlusionStrength = occlusionStrength || isNotOne(material.occlusionTexture.strength);
        }
    }

    std::string ignored;
    const auto add = [&ignored](bool used, const std::string& what)
    {
        if (used)
        {
            ignored += (ignored.empty() ? "" : ", ") + what;
        }
    };
    add(secondUvSet, "a second UV set");
    add(edgesNotRepeated, "clamped or mirrored texture edges");
    add(nearestFilter, "nearest texture filtering");
    add(normalScale, "a normal map scale");
    add(occlusionStrength, "an occlusion strength");
    add(textureTransform, "a texture transform (KHR_texture_transform)");
    if (!ignored.empty())
    {
        Logger::warning("glTF: " + filePath + " may look different, because the engine ignores "
            + ignored);
    }
}

/// @brief Loads all materials from a glTF model as native PBR materials.
static void loadMaterials(const tinygltf::Model& gltfModel, Model& outModel)
{
    for (const auto& gltfMat : gltfModel.materials)
    {
        auto material = std::make_shared<Material>();
        material->name = gltfMat.name;
        material->setType(MaterialType::PBR);

        const auto& pbr = gltfMat.pbrMetallicRoughness;

        // Base color → PBR albedo
        glm::vec3 baseColor(
            static_cast<float>(pbr.baseColorFactor[0]),
            static_cast<float>(pbr.baseColorFactor[1]),
            static_cast<float>(pbr.baseColorFactor[2]));
        material->setAlbedo(baseColor);

        // Also set diffuse color for backward compat (used by shared texture path)
        material->setDiffuseColor(baseColor);

        // Base color texture → diffuse/albedo texture (shared slot, unit 0)
        auto diffuseTex = getTextureByIndex(gltfModel, outModel, pbr.baseColorTexture.index);
        if (diffuseTex)
        {
            material->setDiffuseTexture(diffuseTex);
        }

        // Normal map
        auto normalTex = getTextureByIndex(gltfModel, outModel, gltfMat.normalTexture.index);
        if (normalTex)
        {
            material->setNormalMap(normalTex);
        }

        // Metallic and roughness factors
        material->setMetallic(static_cast<float>(pbr.metallicFactor));
        material->setRoughness(static_cast<float>(pbr.roughnessFactor));

        // Metallic-roughness texture (glTF packing: G=roughness, B=metallic)
        auto mrTex = getTextureByIndex(gltfModel, outModel,
            pbr.metallicRoughnessTexture.index);
        if (mrTex)
        {
            material->setMetallicRoughnessTexture(mrTex);
        }

        // Occlusion texture
        auto aoTex = getTextureByIndex(gltfModel, outModel, gltfMat.occlusionTexture.index);
        if (aoTex)
        {
            material->setAoTexture(aoTex);
        }

        // Emissive factor and texture
        glm::vec3 emissive(
            static_cast<float>(gltfMat.emissiveFactor[0]),
            static_cast<float>(gltfMat.emissiveFactor[1]),
            static_cast<float>(gltfMat.emissiveFactor[2]));
        material->setEmissive(emissive);

        auto emissiveTex = getTextureByIndex(gltfModel, outModel, gltfMat.emissiveTexture.index);
        if (emissiveTex)
        {
            material->setEmissiveTexture(emissiveTex);
        }

        // Alpha mode
        if (gltfMat.alphaMode == "MASK")
        {
            material->setAlphaMode(AlphaMode::MASK);
        }
        else if (gltfMat.alphaMode == "BLEND")
        {
            material->setAlphaMode(AlphaMode::BLEND);
        }
        // else OPAQUE (default)

        // Alpha cutoff (glTF default is 0.5, same as ours)
        material->setAlphaCutoff(static_cast<float>(gltfMat.alphaCutoff));

        // Double-sided
        material->setDoubleSided(gltfMat.doubleSided);

        // Base color alpha from the 4th component of baseColorFactor
        material->setBaseColorAlpha(static_cast<float>(pbr.baseColorFactor[3]));

        // POM disabled for glTF materials (no height maps in standard glTF)
        material->setPomEnabled(false);

        outModel.m_materials.push_back(material);
    }
}

/// @brief Gives each part without a material, or with one the file lacks, glTF's
///        default: white, and as rough and metallic as can be.
static void addDefaultMaterial(tinygltf::Model& gltfModel)
{
    const int fileCount = static_cast<int>(gltfModel.materials.size());
    for (tinygltf::Mesh& mesh : gltfModel.meshes)
    {
        for (tinygltf::Primitive& part : mesh.primitives)
        {
            if (part.material >= 0 && part.material < fileCount)
            {
                continue;
            }
            if (static_cast<int>(gltfModel.materials.size()) == fileCount)
            {
                tinygltf::Material material;
                material.name = "Default";
                material.emissiveFactor = {0.0, 0.0, 0.0};
                gltfModel.materials.push_back(material);
            }
            part.material = fileCount;
        }
    }
}

/// @brief Gives each corner of each triangle a vertex of its own, with the morph
///        target moves that go with it, so a face's normal can be its alone.
static void unshareVertices(std::vector<Vertex>& vertices, std::vector<uint32_t>& indices,
                            MorphTargetData& morphData)
{
    const auto unshare = [&indices](auto& values)
    {
        std::remove_reference_t<decltype(values)> unshared;
        unshared.reserve(indices.size());
        for (const uint32_t index : indices)
        {
            unshared.push_back(values[index]);
        }
        values = std::move(unshared);
    };
    unshare(vertices);
    for (MorphTarget& target : morphData.targets)
    {
        for (auto* deltas : {&target.positionDeltas, &target.normalDeltas, &target.tangentDeltas})
        {
            if (!deltas->empty())  // the target does not move this
            {
                unshare(*deltas);
            }
        }
    }
    if (!morphData.empty())
    {
        morphData.vertexCount = vertices.size();
    }
    std::iota(indices.begin(), indices.end(), 0u);
}

/// @brief Gives each vertex whose normal has no direction (it is zero, or not a
///        number) one from the triangles that use it: flat for a vertex of one
///        triangle, smooth for a shared one. The shaders divide by its length.
static void fillMissingNormals(std::vector<Vertex>& vertices,
                                 const std::vector<uint32_t>& indices)
{
    std::vector<bool> missing(vertices.size(), false);
    bool anyMissing = false;
    for (size_t i = 0; i < vertices.size(); ++i)
    {
        const float lengthSquared = glm::dot(vertices[i].normal, vertices[i].normal);
        // Written so that NaN counts as missing.
        if (!(lengthSquared >= 1e-12f && lengthSquared <= std::numeric_limits<float>::max()))
        {
            vertices[i].normal = glm::vec3(0.0f);
            missing[i] = true;
            anyMissing = true;
        }
    }
    if (!anyMissing)
    {
        return;
    }

    // Accumulate face normals
    for (size_t i = 0; i + 2 < indices.size(); i += 3)
    {
        // Bounds check — skip triangles with out-of-range indices
        if (indices[i] >= vertices.size()
            || indices[i + 1] >= vertices.size()
            || indices[i + 2] >= vertices.size())
        {
            continue;
        }

        const glm::vec3& p0 = vertices[indices[i]].position;
        const glm::vec3& p1 = vertices[indices[i + 1]].position;
        const glm::vec3& p2 = vertices[indices[i + 2]].position;

        glm::vec3 edge1 = p1 - p0;
        glm::vec3 edge2 = p2 - p0;
        glm::vec3 faceNormal = glm::cross(edge1, edge2);

        // Any length at all: a detailed model's triangles are tiny.
        float len = glm::length(faceNormal);
        if (len > 0.0f)
        {
            faceNormal /= len;
        }

        for (size_t corner = i; corner < i + 3; ++corner)
        {
            if (missing[indices[corner]])
            {
                vertices[indices[corner]].normal += faceNormal;
            }
        }
    }

    // Normalize
    for (size_t i = 0; i < vertices.size(); ++i)
    {
        if (!missing[i])
        {
            continue;
        }
        Vertex& v = vertices[i];
        float len = glm::length(v.normal);
        if (len > 1e-8f)
        {
            v.normal /= len;
        }
        else
        {
            v.normal = glm::vec3(0.0f, 1.0f, 0.0f);
        }
    }
}

/// @brief Where @a count tightly packed elements of @a elementSize start, at
///        @a byteOffset into a buffer view, or nullptr when they do not fit.
static const unsigned char* sparseData(const tinygltf::Model& model, int bufferViewIndex,
                                       size_t byteOffset, size_t count, size_t elementSize)
{
    if (bufferViewIndex < 0
        || static_cast<size_t>(bufferViewIndex) >= model.bufferViews.size())
    {
        return nullptr;
    }
    const auto& view = model.bufferViews[static_cast<size_t>(bufferViewIndex)];
    if (view.buffer < 0 || static_cast<size_t>(view.buffer) >= model.buffers.size())
    {
        return nullptr;
    }
    // Subtract and divide: every value is the file's, so a sum could wrap.
    const auto& data = model.buffers[static_cast<size_t>(view.buffer)].data;
    if (view.byteOffset > data.size() || byteOffset > data.size() - view.byteOffset
        || count > (data.size() - view.byteOffset - byteOffset) / elementSize)
    {
        return nullptr;
    }
    return data.data() + view.byteOffset + byteOffset;
}

/// @brief Applies a glTF sparse accessor's (index, vec3) pairs over @a values.
/// @return False when the sparse part is malformed; @a values may be part written.
static bool applySparseVec3(const tinygltf::Model& model, const tinygltf::Accessor& accessor,
                            std::vector<glm::vec3>& values)
{
    const auto& sparse = accessor.sparse;
    if (sparse.count < 0 || static_cast<size_t>(sparse.count) > values.size())
    {
        return false;
    }
    const size_t count = static_cast<size_t>(sparse.count);
    size_t indexSize = 0;
    switch (sparse.indices.componentType)
    {
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:  indexSize = 1; break;
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT: indexSize = 2; break;
        case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT:   indexSize = 4; break;
        default: return false;  // glTF allows no other type for an index
    }
    const unsigned char* indices = sparseData(model, sparse.indices.bufferView,
        static_cast<size_t>(sparse.indices.byteOffset), count, indexSize);
    const unsigned char* data = sparseData(model, sparse.values.bufferView,
        static_cast<size_t>(sparse.values.byteOffset), count, sizeof(float) * 3);
    if (!indices || !data)
    {
        return false;
    }
    for (size_t i = 0; i < count; ++i)
    {
        uint32_t index = 0;
        std::memcpy(&index, indices + i * indexSize, indexSize);  // glTF is little-endian
        if (index >= values.size())
        {
            return false;
        }
        std::memcpy(&values[index], data + i * sizeof(float) * 3, sizeof(float) * 3);
    }
    return true;
}

/// @brief Reads one attribute's vec3 deltas of a morph target.
///
/// Blender writes shape keys as sparse accessors by default (only the moved
/// vertices, over an all-zero base), so those are read too.
/// @return One delta per vertex, or empty when the target has no usable data.
static std::vector<glm::vec3> readMorphDeltas(const tinygltf::Model& model,
                                              const std::map<std::string, int>& attributes,
                                              const char* attribute, size_t vertexCount)
{
    const auto it = attributes.find(attribute);
    if (it == attributes.end() || it->second < 0
        || static_cast<size_t>(it->second) >= model.accessors.size())
    {
        return {};
    }
    const auto& accessor = model.accessors[static_cast<size_t>(it->second)];
    const std::string label = std::string("morph ") + attribute;
    if (accessor.componentType != TINYGLTF_COMPONENT_TYPE_FLOAT
        || accessor.type != TINYGLTF_TYPE_VEC3 || accessor.count != vertexCount)
    {
        Logger::warning("glTF: unsupported layout for " + label);
        return {};
    }

    std::vector<glm::vec3> deltas(vertexCount, glm::vec3(0.0f));
    if (accessor.bufferView >= 0 || !accessor.sparse.isSparse)
    {
        const AccessorData data = validateAccessorData(model, it->second, sizeof(float) * 3,
                                                       label.c_str());
        if (!data)
        {
            return {};
        }
        for (size_t i = 0; i < vertexCount; ++i)
        {
            // memcpy: a glTF stride need not keep the floats 4-byte aligned.
            std::memcpy(&deltas[i], data.at(i), sizeof(float) * 3);
        }
    }
    if (accessor.sparse.isSparse && !applySparseVec3(model, accessor, deltas))
    {
        Logger::warning("glTF: malformed sparse data for " + label);
        return {};
    }
    return deltas;
}

/// @brief A morph target's name from the mesh's `extras.targetNames`, where
///        exporters put it, or "target_N" when the file gives none.
static std::string morphTargetName(const tinygltf::Mesh& mesh, size_t index)
{
    if (mesh.extras.IsObject() && mesh.extras.Has("targetNames"))
    {
        const tinygltf::Value& names = mesh.extras.Get("targetNames");
        if (names.IsArray() && index < names.ArrayLen()
            && names.Get(index).IsString())
        {
            return names.Get(index).Get<std::string>();
        }
    }
    return "target_" + std::to_string(index);
}

/// @brief Reads a primitive's morph targets, up to what a mesh keeps.
/// @param totalMorphDeltas Morph vertices the model has read so far; updated.
/// @return Empty when the primitive has none, or when they would take the
///         model past its budget: the mesh is then kept without them.
static MorphTargetData readMorphTargets(const tinygltf::Model& model, const tinygltf::Mesh& mesh,
                                        const tinygltf::Primitive& primitive, size_t vertexCount,
                                        const GltfLoadLimits& limits, size_t& totalMorphDeltas)
{
    MorphTargetData morphData;
    const size_t targetCount = std::min(primitive.targets.size(),
                                        static_cast<size_t>(Mesh::MAX_MORPH_TARGETS));
    if (targetCount == 0 || vertexCount == 0)
    {
        return morphData;
    }
    if (primitive.targets.size() > targetCount)
    {
        Logger::warning("glTF: mesh '" + mesh.name + "' has "
            + std::to_string(primitive.targets.size()) + " morph targets; only the first "
            + std::to_string(targetCount) + " are read");
    }
    // A sparse accessor may name millions of vertices in a few bytes, so the
    // file's own size does not bound this. Divide: a product could wrap.
    if (vertexCount > (limits.maxTotalMorphDeltas - totalMorphDeltas) / targetCount)
    {
        Logger::warning("glTF: model has more than " + std::to_string(limits.maxTotalMorphDeltas)
            + " morph target vertices; mesh '" + mesh.name + "' loads without its morph targets");
        return morphData;
    }
    totalMorphDeltas += vertexCount * targetCount;

    morphData.vertexCount = vertexCount;
    for (size_t i = 0; i < targetCount; ++i)
    {
        const auto& attributes = primitive.targets[i];
        MorphTarget target;
        target.name = morphTargetName(mesh, i);
        target.positionDeltas = readMorphDeltas(model, attributes, "POSITION", vertexCount);
        target.normalDeltas = readMorphDeltas(model, attributes, "NORMAL", vertexCount);
        target.tangentDeltas = readMorphDeltas(model, attributes, "TANGENT", vertexCount);
        morphData.targets.push_back(std::move(target));
        // Zero where the file gives fewer weights than targets.
        morphData.defaultWeights.push_back(
            i < mesh.weights.size() ? static_cast<float>(mesh.weights[i]) : 0.0f);
    }
    Logger::info("glTF: loaded " + std::to_string(targetCount)
        + " morph target(s) for mesh '" + mesh.name + "'");
    return morphData;
}

/// @brief Per-glTF-mesh primitive range in `outModel.m_primitives`.
///
/// Slice 5 D10: returned from `loadMeshes` so `buildNodeHierarchy` can
/// map mesh→primitive offsets without rerunning a separate pre-scan.
/// The pre-scan was a drift hazard — its skip predicate (`mode != TRIANGLES
/// && mode != -1` plus POSITION presence) had to stay in lockstep with
/// every `continue` inside the real loader, which it didn't.
struct MeshPrimRange
{
    int startIdx;
    int count;
};

/// @brief The id of the blend shape weights of each glTF mesh (Mesh::getMorphSet).
///        It comes from the file and the mesh's place in it, so meshes of two
///        files never share one, and loading a file again gives the same.
static std::vector<std::uint64_t> morphSetsOfMeshes(const tinygltf::Model& gltfModel,
                                                    const std::string& filePath)
{
    std::vector<std::uint64_t> sets;
    sets.reserve(gltfModel.meshes.size());
    for (size_t i = 0; i < gltfModel.meshes.size(); ++i)
    {
        // Never 0, which is for meshes built in code.
        sets.push_back(std::hash<std::string>{}(filePath + '#' + std::to_string(i)) | 1u);
    }
    return sets;
}

/// @brief Loads all mesh primitives from a glTF model.
/// @param morphSets morphSetsOfMeshes()'s answer.
/// @return Per-glTF-mesh `{startIdx, count}` ranges into `outModel.m_primitives`.
static std::vector<MeshPrimRange> loadMeshes(const tinygltf::Model& gltfModel,
                                             Model& outModel,
                                             const GltfLoadLimits& limits,
                                             const std::vector<std::uint64_t>& morphSets,
                                             bool& overBudget)
{
    std::vector<MeshPrimRange> ranges;
    ranges.reserve(gltfModel.meshes.size());
    overBudget = false;

    // Primitives may share one large accessor, so each primitive's own bounds
    // checks do not bound the model (3D_E-1037).
    std::size_t totalVertices = 0;
    std::size_t totalIndices = 0;
    std::size_t totalMorphDeltas = 0;
    // Counted before the memory is taken, and for a primitive that is then
    // skipped as well: reading its indices has cost as much.
    const auto takeIndices = [&](size_t count)
    {
        if (count > limits.maxTotalIndices - totalIndices)
        {
            Logger::error("glTF: model has more than "
                + std::to_string(limits.maxTotalIndices) + " indices, refusing it");
            overBudget = true;
            return false;
        }
        totalIndices += count;
        return true;
    };

    const int jointLimit = gltfModel.skins.empty() ? 0
        : std::min(static_cast<int>(gltfModel.skins[0].joints.size()), Skeleton::MAX_JOINTS);

    for (const auto& gltfMesh : gltfModel.meshes)
    {
        const int rangeStart = static_cast<int>(outModel.m_primitives.size());

        for (const auto& primitive : gltfMesh.primitives)
        {
            // Only support triangles
            if (primitive.mode != TINYGLTF_MODE_TRIANGLES && primitive.mode != -1)
            {
                Logger::warning("glTF: skipping non-triangle primitive (mode "
                    + std::to_string(primitive.mode) + ") in mesh '" + gltfMesh.name + "'");
                continue;
            }

            std::vector<Vertex> vertices;
            std::vector<uint32_t> indices;

            // --- Read POSITION ---
            // Every path that doesn't populate `vertices` continue's; no separate
            // `hasPositions` flag needed post-block.
            AABB bounds;
            {
                auto it = primitive.attributes.find("POSITION");
                if (it == primitive.attributes.end())
                {
                    Logger::warning("glTF: primitive has no POSITION attribute, skipping");
                    continue;
                }

                const AccessorData data = validateAccessorData(
                    gltfModel, it->second, sizeof(float) * 3, "POSITION");
                if (!data)
                {
                    continue;
                }

                if (data.count > limits.maxTotalVertices - totalVertices)
                {
                    Logger::error("glTF: model has more than "
                        + std::to_string(limits.maxTotalVertices) + " vertices, refusing it");
                    overBudget = true;
                    return ranges;
                }
                totalVertices += data.count;
                vertices.resize(data.count);
                glm::vec3 minPos(std::numeric_limits<float>::max());
                glm::vec3 maxPos(std::numeric_limits<float>::lowest());

                for (size_t i = 0; i < data.count; i++)
                {
                    vertices[i].position = readVec3(data.at(i));
                    vertices[i].color = glm::vec3(1.0f);  // Default white
                    minPos = glm::min(minPos, vertices[i].position);
                    maxPos = glm::max(maxPos, vertices[i].position);
                }

                bounds = {minPos, maxPos};
            }

            // --- Read NORMAL ---
            bool hasNormals = false;
            {
                auto it = primitive.attributes.find("NORMAL");
                if (it != primitive.attributes.end())
                {
                    const AccessorData data = validateAccessorData(
                        gltfModel, it->second, sizeof(float) * 3, "NORMAL");
                    if (data)
                    {
                        for (size_t i = 0; i < std::min(data.count, vertices.size()); i++)
                        {
                            vertices[i].normal = readVec3(data.at(i));
                        }
                        hasNormals = true;
                    }
                }
            }

            // --- Read TEXCOORD_0 ---
            {
                auto it = primitive.attributes.find("TEXCOORD_0");
                if (it != primitive.attributes.end())
                {
                    const std::vector<float> uvs = readFloatAccessor(
                        gltfModel, it->second, 2, "TEXCOORD_0", vertices.size());
                    // glTF's UV origin is the image's top-left; Texture
                    // flips images on load, so the engine's is the
                    // bottom-left. Without 1 - v every glTF texture is
                    // sampled upside down (3D_E-0803).
                    for (size_t i = 0; i * 2 < uvs.size(); i++)
                    {
                        vertices[i].texCoord = glm::vec2(uvs[i * 2], 1.0f - uvs[i * 2 + 1]);
                    }
                }
            }

            // --- Read TANGENT ---
            // glTF: without normals, a file's tangents are not used either.
            // The bitangent is worked out below, once every normal is settled,
            // so only the handedness is kept here.
            bool hasTangents = false;
            std::vector<float> tangentHandedness;
            {
                auto it = primitive.attributes.find("TANGENT");
                if (hasNormals && it != primitive.attributes.end())
                {
                    // glTF tangent is vec4 (w = handedness)
                    const AccessorData data = validateAccessorData(
                        gltfModel, it->second, sizeof(float) * 4, "TANGENT");
                    if (data)
                    {
                        tangentHandedness.resize(std::min(data.count, vertices.size()));
                        for (size_t i = 0; i < tangentHandedness.size(); i++)
                        {
                            glm::vec4 t = readVec4(data.at(i));
                            vertices[i].tangent = glm::vec3(t.x, t.y, t.z);
                            tangentHandedness[i] = t.w;
                        }
                        hasTangents = true;
                    }
                }
            }

            // --- Read COLOR_0 ---
            {
                auto it = primitive.attributes.find("COLOR_0");
                if (it != primitive.attributes.end())
                {
                    size_t elemSize = sizeof(float) * 3;  // Default for float vec3
                    if (static_cast<size_t>(it->second) < gltfModel.accessors.size())
                    {
                        const auto& acc = gltfModel.accessors[static_cast<size_t>(it->second)];
                        if (acc.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE)
                        {
                            elemSize = acc.type == TINYGLTF_TYPE_VEC4 ? 4 : 3;
                        }
                        else if (acc.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT)
                        {
                            elemSize = sizeof(uint16_t)
                                     * (acc.type == TINYGLTF_TYPE_VEC4 ? 4 : 3);
                        }
                        else
                        {
                            elemSize = sizeof(float) * (acc.type == TINYGLTF_TYPE_VEC4 ? 4 : 3);
                        }
                    }

                    const AccessorData data = validateAccessorData(
                        gltfModel, it->second, elemSize, "COLOR_0");
                    if (data)
                    {
                        const auto& accessor = gltfModel.accessors[static_cast<size_t>(it->second)];
                        const size_t colorCount = std::min(data.count, vertices.size());

                        if (accessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT)
                        {
                            for (size_t i = 0; i < colorCount; i++)
                            {
                                vertices[i].color = readVec3(data.at(i));
                            }
                        }
                        else if (accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE)
                        {
                            for (size_t i = 0; i < colorCount; i++)
                            {
                                const unsigned char* c = data.at(i);
                                vertices[i].color = glm::vec3(
                                    c[0] / 255.0f, c[1] / 255.0f, c[2] / 255.0f);
                            }
                        }
                        else if (accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT)
                        {
                            for (size_t i = 0; i < colorCount; i++)
                            {
                                // memcpy: the buffer need not be 2-byte aligned.
                                uint16_t c[3];
                                std::memcpy(c, data.at(i), sizeof(c));
                                vertices[i].color = glm::vec3(
                                    c[0] / 65535.0f, c[1] / 65535.0f, c[2] / 65535.0f);
                            }
                        }
                    }
                }
            }

            // --- Read JOINTS_0 (bone indices per vertex) ---
            {
                auto it = primitive.attributes.find("JOINTS_0");
                if (it != primitive.attributes.end()
                    && it->second >= 0
                    && static_cast<size_t>(it->second) < gltfModel.accessors.size())
                {
                    const auto& accessor = gltfModel.accessors[static_cast<size_t>(it->second)];

                    // Determine element size based on component type
                    size_t elemSize = 4;  // UNSIGNED_BYTE vec4
                    if (accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT)
                    {
                        elemSize = sizeof(uint16_t) * 4;
                    }

                    const AccessorData data = validateAccessorData(
                        gltfModel, it->second, elemSize, "JOINTS_0");
                    if (data)
                    {
                        for (size_t i = 0; i < std::min(data.count, vertices.size()); i++)
                        {
                            const unsigned char* ptr = data.at(i);
                            if (accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE)
                            {
                                vertices[i].boneIds = glm::ivec4(
                                    ptr[0], ptr[1], ptr[2], ptr[3]);
                            }
                            else if (accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT)
                            {
                                uint16_t joints[4];
                                std::memcpy(joints, ptr, sizeof(joints));
                                vertices[i].boneIds = glm::ivec4(
                                    joints[0], joints[1], joints[2], joints[3]);
                            }
                        }
                    }
                }
            }

            // --- Read WEIGHTS_0 (bone weights per vertex) ---
            {
                auto it = primitive.attributes.find("WEIGHTS_0");
                if (it != primitive.attributes.end()
                    && it->second >= 0
                    && static_cast<size_t>(it->second) < gltfModel.accessors.size())
                {
                    const auto& accessor = gltfModel.accessors[static_cast<size_t>(it->second)];

                    size_t elemSize = sizeof(float) * 4;  // Default float vec4
                    if (accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE)
                    {
                        elemSize = 4;
                    }
                    else if (accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT)
                    {
                        elemSize = sizeof(uint16_t) * 4;
                    }

                    const AccessorData data = validateAccessorData(
                        gltfModel, it->second, elemSize, "WEIGHTS_0");
                    if (data)
                    {
                        for (size_t i = 0; i < std::min(data.count, vertices.size()); i++)
                        {
                            const unsigned char* ptr = data.at(i);
                            glm::vec4 w(0.0f);
                            if (accessor.componentType == TINYGLTF_COMPONENT_TYPE_FLOAT)
                            {
                                std::memcpy(&w, ptr, sizeof(float) * 4);
                            }
                            else if (accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE)
                            {
                                w = glm::vec4(ptr[0], ptr[1], ptr[2], ptr[3]) / 255.0f;
                            }
                            else if (accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT)
                            {
                                uint16_t raw[4];
                                std::memcpy(raw, ptr, sizeof(raw));
                                w = glm::vec4(raw[0], raw[1], raw[2], raw[3]) / 65535.0f;
                            }

                            // Normalize weights so they sum to 1.0
                            float sum = w.x + w.y + w.z + w.w;
                            if (sum > 0.0f)
                            {
                                w /= sum;
                            }
                            vertices[i].boneWeights = w;
                        }
                    }
                }
            }

            // The skinning shaders index the bone buffer with JOINTS_0 values
            // unchecked; only the first skin is loaded (3D_E-1025).
            for (Vertex& v : vertices)
            {
                GltfLoader::sanitizeBoneInfluences(v.boneIds, v.boneWeights, jointLimit);
            }

            // --- Read morph targets (primitive.targets) ---
            MorphTargetData morphData = readMorphTargets(gltfModel, gltfMesh, primitive,
                                                         vertices.size(), limits, totalMorphDeltas);

            // --- Read indices ---
            if (primitive.indices >= 0)
            {
                // Determine element size for the index component type
                size_t indexElemSize = sizeof(uint32_t);
                if (static_cast<size_t>(primitive.indices) < gltfModel.accessors.size())
                {
                    int ct = gltfModel.accessors[static_cast<size_t>(primitive.indices)].componentType;
                    if (ct == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT)
                        indexElemSize = sizeof(uint16_t);
                    else if (ct == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE)
                        indexElemSize = 1;
                }

                const AccessorData data = validateAccessorData(
                    gltfModel, primitive.indices, indexElemSize, "INDICES");
                if (data)
                {
                    const auto& accessor = gltfModel.accessors[static_cast<size_t>(primitive.indices)];

                    if (!takeIndices(data.count))
                    {
                        return ranges;
                    }
                    indices.resize(data.count);

                    if (accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT)
                    {
                        for (size_t i = 0; i < data.count; i++)
                        {
                            indices[i] = readValue<uint32_t>(data.at(i));
                        }
                    }
                    else if (accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT)
                    {
                        for (size_t i = 0; i < data.count; i++)
                        {
                            indices[i] = static_cast<uint32_t>(readValue<uint16_t>(data.at(i)));
                        }
                    }
                    else if (accessor.componentType == TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE)
                    {
                        for (size_t i = 0; i < data.count; i++)
                        {
                            indices[i] = static_cast<uint32_t>(*data.at(i));
                        }
                    }
                }

                // An index past the last vertex would make the GPU read beyond
                // the vertex buffer.
                const auto badIndex = std::find_if(indices.begin(), indices.end(),
                    [&](uint32_t index) { return index >= vertices.size(); });
                if (badIndex != indices.end())
                {
                    Logger::warning("glTF: primitive index " + std::to_string(*badIndex)
                        + " is past its " + std::to_string(vertices.size())
                        + " vertices, skipping");
                    continue;
                }
            }
            else
            {
                // No indices — generate sequential indices
                if (!takeIndices(vertices.size()))
                {
                    return ranges;
                }
                indices.resize(vertices.size());
                for (size_t i = 0; i < vertices.size(); i++)
                {
                    indices[i] = static_cast<uint32_t>(i);
                }
            }

            // glTF shades a mesh without normals flat. That takes a vertex for
            // each corner, which must fit the limits like any other vertex.
            if (!hasNormals)
            {
                const size_t targets = morphData.targets.size();
                const size_t otherVertices = totalVertices - vertices.size();
                const size_t otherDeltas = totalMorphDeltas - vertices.size() * targets;
                if (indices.size() <= limits.maxTotalVertices - otherVertices
                    && (targets == 0
                        || indices.size() <= (limits.maxTotalMorphDeltas - otherDeltas) / targets))
                {
                    unshareVertices(vertices, indices, morphData);
                    totalVertices = otherVertices + vertices.size();
                    totalMorphDeltas = otherDeltas + vertices.size() * targets;
                }
                else
                {
                    Logger::warning("glTF: mesh '" + gltfMesh.name + "' has no normals and too "
                        "many triangles to shade flat; it is shaded smooth");
                }
            }
            fillMissingNormals(vertices, indices);

            // Bitangents of file-supplied tangents: cross(N, T.xyz) * T.w,
            // now that every vertex has its normal.
            for (size_t i = 0; i < tangentHandedness.size(); i++)
            {
                vertices[i].bitangent = glm::cross(vertices[i].normal,
                    vertices[i].tangent) * tangentHandedness[i];
            }

            // Compute tangents if missing
            if (!hasTangents && !indices.empty())
            {
                calculateTangents(vertices, indices);
            }

            // Upload to GPU
            auto mesh = std::make_shared<Mesh>();
            mesh->upload(vertices, indices);

            // Upload morph target deltas to GPU SSBO (if present), then free
            // them here: nothing reads them from the loaded model.
            if (!morphData.empty())
            {
                mesh->uploadMorphTargets(morphData);
                mesh->setMorphSet(morphSets[ranges.size()]);
                for (MorphTarget& target : morphData.targets)
                {
                    target = MorphTarget{std::move(target.name), {}, {}, {}};
                }
            }

            ModelPrimitive modelPrim;
            modelPrim.mesh = mesh;
            modelPrim.materialIndex = primitive.material;
            modelPrim.bounds = bounds;
            modelPrim.morphTargets = std::move(morphData);
            outModel.m_primitives.push_back(std::move(modelPrim));
        }

        const int rangeCount = static_cast<int>(outModel.m_primitives.size())
                             - rangeStart;
        ranges.push_back({rangeStart, rangeCount});
    }

    return ranges;
}

/// @brief Leaves out each root that is listed twice or that another root of the
///        scene reaches: its whole subtree would be placed once more for each
///        listing. glTF allows neither.
/// @param nodes Where a node and its children form a ring, the link back to the
///        ring's root is removed.
static std::vector<int> uniqueRoots(const std::vector<int>& roots, std::vector<ModelNode>& nodes)
{
    std::vector<bool> isRoot(nodes.size(), false);
    std::vector<bool> isBelow(nodes.size(), false);  // some root reaches it
    std::vector<int> kept;
    std::vector<int> open;
    for (const int root : roots)
    {
        if (isRoot[static_cast<size_t>(root)])
        {
            continue;
        }
        isRoot[static_cast<size_t>(root)] = true;
        kept.push_back(root);
        if (isBelow[static_cast<size_t>(root)])
        {
            continue;  // so is everything under it
        }
        open.assign(1, root);
        while (!open.empty())
        {
            std::vector<int>& children = nodes[static_cast<size_t>(open.back())].childIndices;
            open.pop_back();
            children.erase(std::remove(children.begin(), children.end(), root), children.end());
            for (const int child : children)
            {
                if (!isBelow[static_cast<size_t>(child)])
                {
                    isBelow[static_cast<size_t>(child)] = true;
                    open.push_back(child);
                }
            }
        }
    }
    // Only now is it known what the later roots reach.
    kept.erase(std::remove_if(kept.begin(), kept.end(),
                   [&isBelow](int root) { return isBelow[static_cast<size_t>(root)]; }),
               kept.end());
    return kept;
}

/// @brief Builds the node hierarchy from glTF nodes.
///
/// `meshRanges` is `loadMeshes`'s authoritative `{startIdx, count}` per
/// `gltfModel.meshes[i]` — Slice 5 D10 removed the previous local pre-scan
/// that could drift from the actual loaded set.
static void buildNodeHierarchy(const tinygltf::Model& gltfModel,
                                const std::vector<MeshPrimRange>& meshRanges,
                                Model& outModel)
{
    // Build ModelNode for each glTF node
    outModel.m_nodes.resize(gltfModel.nodes.size());
    std::vector<bool> claimed(gltfModel.nodes.size(), false);

    for (size_t i = 0; i < gltfModel.nodes.size(); i++)
    {
        const auto& gltfNode = gltfModel.nodes[i];
        ModelNode& node = outModel.m_nodes[i];

        node.name = gltfNode.name;

        // Transform — check for direct matrix first
        if (gltfNode.matrix.size() == 16)
        {
            node.hasMatrix = true;
            // glTF matrix is column-major, same as GLM
            for (int col = 0; col < 4; col++)
            {
                for (int row = 0; row < 4; row++)
                {
                    node.matrix[col][row] = static_cast<float>(
                        gltfNode.matrix[static_cast<size_t>(col * 4 + row)]);
                }
            }
        }
        else
        {
            node.hasMatrix = false;

            if (gltfNode.translation.size() == 3)
            {
                node.translation = glm::vec3(
                    static_cast<float>(gltfNode.translation[0]),
                    static_cast<float>(gltfNode.translation[1]),
                    static_cast<float>(gltfNode.translation[2]));
            }

            if (gltfNode.rotation.size() == 4)
            {
                // glTF quaternion: [x, y, z, w]
                // GLM quat constructor: (w, x, y, z)
                node.rotation = glm::quat(
                    static_cast<float>(gltfNode.rotation[3]),  // w
                    static_cast<float>(gltfNode.rotation[0]),  // x
                    static_cast<float>(gltfNode.rotation[1]),  // y
                    static_cast<float>(gltfNode.rotation[2])); // z
            }

            if (gltfNode.scale.size() == 3)
            {
                node.scale = glm::vec3(
                    static_cast<float>(gltfNode.scale[0]),
                    static_cast<float>(gltfNode.scale[1]),
                    static_cast<float>(gltfNode.scale[2]));
            }
        }

        // Map mesh → primitives
        if (gltfNode.mesh >= 0
            && static_cast<size_t>(gltfNode.mesh) < meshRanges.size())
        {
            const MeshPrimRange& r = meshRanges[static_cast<size_t>(gltfNode.mesh)];
            for (int p = r.startIdx; p < r.startIdx + r.count; p++)
            {
                node.primitiveIndices.push_back(p);
            }
        }

        // Children — D10 bounds-check: skip and warn on out-of-range indices
        // rather than storing them and letting downstream traversal blow up.
        // glTF requires a strict tree: a node listed by itself, twice, or by a
        // second parent would make instantiation fan out exponentially
        // (3D_E-1029), so only its first claim stands.
        for (int childIdx : gltfNode.children)
        {
            if (childIdx >= 0
                && childIdx < static_cast<int>(gltfModel.nodes.size()))
            {
                if (childIdx == static_cast<int>(i) || claimed[static_cast<size_t>(childIdx)])
                {
                    Logger::warning("glTF: node " + std::to_string(childIdx)
                        + " already has a parent; ignoring its listing in node "
                        + std::to_string(i));
                    continue;
                }
                claimed[static_cast<size_t>(childIdx)] = true;
                node.childIndices.push_back(childIdx);
            }
            else
            {
                Logger::warning("glTF: out-of-range child index "
                    + std::to_string(childIdx) + " in node "
                    + std::to_string(i) + " (skipping)");
            }
        }
    }

    // Root nodes from the default scene
    if (!gltfModel.scenes.empty())
    {
        int sceneIdx = gltfModel.defaultScene >= 0 ? gltfModel.defaultScene : 0;
        if (static_cast<size_t>(sceneIdx) >= gltfModel.scenes.size())
        {
            sceneIdx = 0;
        }
        const auto& scene = gltfModel.scenes[static_cast<size_t>(sceneIdx)];
        std::vector<int> roots;
        // D10 bounds-check: skip and warn on out-of-range root-node indices.
        for (int nodeIdx : scene.nodes)
        {
            if (nodeIdx >= 0
                && nodeIdx < static_cast<int>(gltfModel.nodes.size()))
            {
                roots.push_back(nodeIdx);
            }
            else
            {
                Logger::warning("glTF: out-of-range root-node index "
                    + std::to_string(nodeIdx) + " in scene "
                    + std::to_string(sceneIdx) + " (skipping)");
            }
        }
        outModel.m_rootNodes = uniqueRoots(roots, outModel.m_nodes);
        if (outModel.m_rootNodes.size() < roots.size())
        {
            Logger::warning("glTF: scene " + std::to_string(sceneIdx) + " lists "
                + std::to_string(roots.size() - outModel.m_rootNodes.size())
                + " node(s) already placed as a root or a child (skipping)");
        }
    }
    else
    {
        // No scenes defined — treat all top-level nodes as roots
        // (find nodes that aren't children of any other node)
        std::vector<bool> isChild(gltfModel.nodes.size(), false);
        for (const auto& node : gltfModel.nodes)
        {
            for (int child : node.children)
            {
                if (child >= 0 && child < static_cast<int>(gltfModel.nodes.size()))
                {
                    isChild[static_cast<size_t>(child)] = true;
                }
            }
        }
        for (size_t i = 0; i < gltfModel.nodes.size(); i++)
        {
            if (!isChild[i])
            {
                outModel.m_rootNodes.push_back(static_cast<int>(i));
            }
        }
    }
}

/// @brief Computes the local transform matrix for a glTF node (TRS or direct matrix).
static glm::mat4 computeGltfNodeMatrix(const tinygltf::Node& node)
{
    if (node.matrix.size() == 16)
    {
        glm::mat4 m;
        for (int col = 0; col < 4; col++)
        {
            for (int row = 0; row < 4; row++)
            {
                m[col][row] = static_cast<float>(
                    node.matrix[static_cast<size_t>(col * 4 + row)]);
            }
        }
        return m;
    }

    glm::vec3 t(0.0f);
    glm::quat r(1.0f, 0.0f, 0.0f, 0.0f);
    glm::vec3 s(1.0f);

    if (node.translation.size() == 3)
    {
        t = glm::vec3(static_cast<float>(node.translation[0]),
                      static_cast<float>(node.translation[1]),
                      static_cast<float>(node.translation[2]));
    }
    if (node.rotation.size() == 4)
    {
        r = glm::quat(static_cast<float>(node.rotation[3]),   // w
                       static_cast<float>(node.rotation[0]),   // x
                       static_cast<float>(node.rotation[1]),   // y
                       static_cast<float>(node.rotation[2]));  // z
    }
    if (node.scale.size() == 3)
    {
        s = glm::vec3(static_cast<float>(node.scale[0]),
                      static_cast<float>(node.scale[1]),
                      static_cast<float>(node.scale[2]));
    }

    return glm::translate(glm::mat4(1.0f), t)
         * glm::mat4_cast(r)
         * glm::scale(glm::mat4(1.0f), s);
}

/// @brief Whether two transforms are the same but for rounding.
static bool isNearly(const glm::mat4& a, const glm::mat4& b)
{
    constexpr float ROUNDING = 1e-5f;
    for (int column = 0; column < 4; ++column)
    {
        for (int row = 0; row < 4; ++row)
        {
            // Written so that NaN fails too.
            if (!(std::abs(a[column][row] - b[column][row]) <= ROUNDING))
            {
                return false;
            }
        }
    }
    return true;
}

/// @brief Warns when the nodes above a joint stretch it more one way than
///        another: a clip that turns the joint cannot be drawn exactly.
static void warnAboutUnevenScale(const glm::mat4& placeAbove, const std::string& joint)
{
    constexpr float EVEN = 1e-3f;
    const float x = glm::length(glm::vec3(placeAbove[0]));
    const float y = glm::length(glm::vec3(placeAbove[1]));
    const float z = glm::length(glm::vec3(placeAbove[2]));
    if (std::abs(x - y) > EVEN * x || std::abs(x - z) > EVEN * x)
    {
        Logger::warning("glTF: a node above joint \"" + joint + "\" is scaled unevenly; "
                        "the joint's animations may look sheared");
    }
}

/// @brief Warns when the model has a skin that the first one cannot stand in for.
///        Only the first becomes the skeleton, and every mesh's joint numbers
///        are read as that one's.
static void warnAboutOtherSkins(const tinygltf::Model& gltfModel)
{
    const auto bindMatrices = [&gltfModel](const tinygltf::Skin& skin)
    {
        return skin.inverseBindMatrices < 0 ? std::vector<float>{}
            : readFloatAccessor(gltfModel, skin.inverseBindMatrices, 16, "inverseBindMatrices",
                                skin.joints.size());
    };
    const auto& skins = gltfModel.skins;
    std::vector<float> firstMatrices;
    for (size_t i = 1; i < skins.size(); ++i)
    {
        if (i == 1)
        {
            firstMatrices = bindMatrices(skins[0]);
        }
        if (skins[i].joints != skins[0].joints || bindMatrices(skins[i]) != firstMatrices)
        {
            Logger::warning("glTF: only the first of the model's " + std::to_string(skins.size())
                + " skins is used, and another differs from it; a mesh of that one deforms wrongly");
            return;
        }
    }
}

/// @brief The mesh a node shows, or null.
static const tinygltf::Mesh* meshOfNode(const tinygltf::Model& gltfModel, int node)
{
    if (node < 0 || static_cast<size_t>(node) >= gltfModel.nodes.size())
    {
        return nullptr;
    }
    const int mesh = gltfModel.nodes[static_cast<size_t>(node)].mesh;
    if (mesh < 0 || static_cast<size_t>(mesh) >= gltfModel.meshes.size())
    {
        return nullptr;
    }
    return &gltfModel.meshes[static_cast<size_t>(mesh)];
}

/// @brief Each node's parent, or -1.
static std::vector<int> nodeParents(const tinygltf::Model& gltfModel)
{
    std::vector<int> parents(gltfModel.nodes.size(), -1);
    for (size_t i = 0; i < gltfModel.nodes.size(); ++i)
    {
        for (const int child : gltfModel.nodes[i].children)
        {
            // Only a node's first listing counts, as in buildNodeHierarchy.
            if (child >= 0 && static_cast<size_t>(child) < parents.size()
                && child != static_cast<int>(i) && parents[static_cast<size_t>(child)] < 0)
            {
                parents[static_cast<size_t>(child)] = static_cast<int>(i);
            }
        }
    }
    return parents;
}

/// @brief Goes up from @a node to the nearest node above it that @a stopsAt.
/// @param between Set to the transform of the nodes passed on the way.
/// @return That node, or -1 when there is none.
template <typename StopsAt>
static int climb(const tinygltf::Model& gltfModel, const std::vector<int>& parents, int node,
                 const StopsAt& stopsAt, glm::mat4& between)
{
    between = glm::mat4(1.0f);
    int above = parents[static_cast<size_t>(node)];
    // A ring of parents in a malformed file ends after as many steps as nodes.
    for (size_t step = 0; above >= 0 && step < parents.size(); ++step)
    {
        if (stopsAt(above))
        {
            return above;
        }
        between = computeGltfNodeMatrix(gltfModel.nodes[static_cast<size_t>(above)]) * between;
        above = parents[static_cast<size_t>(above)];
    }
    return -1;
}

/// @brief Where the file places a node.
static glm::mat4 nodePlace(const tinygltf::Model& gltfModel, const std::vector<int>& parents,
                           int node)
{
    glm::mat4 above;
    climb(gltfModel, parents, node, [](int) { return false; }, above);
    return above * computeGltfNodeMatrix(gltfModel.nodes[static_cast<size_t>(node)]);
}

/// @brief Whether a place has a way back: nothing is squashed flat there.
static bool isInvertible(const glm::mat4& place)
{
    return std::abs(glm::determinant(glm::mat3(place))) > std::numeric_limits<float>::min();
}

/// @brief Where the file places the mesh of its first skin, or else its first
///        skinned mesh. The skeleton is made for a mesh there: our entity for
///        that node has the same place, and glTF says a skinned mesh does not
///        follow its node, so the joints take the place out again.
static glm::mat4 skinnedMeshPlace(const tinygltf::Model& gltfModel, const std::vector<int>& parents)
{
    std::optional<glm::mat4> ofAnotherSkin;
    for (size_t i = 0; i < gltfModel.nodes.size(); ++i)
    {
        const int skin = gltfModel.nodes[i].skin;
        if (skin < 0 || !meshOfNode(gltfModel, static_cast<int>(i)))
        {
            continue;
        }
        const glm::mat4 place = nodePlace(gltfModel, parents, static_cast<int>(i));
        if (!isInvertible(place))
        {
            continue;
        }
        if (skin == 0)
        {
            return place;
        }
        if (!ofAnotherSkin)
        {
            ofAnotherSkin = place;
        }
    }
    return ofAnotherSkin.value_or(glm::mat4(1.0f));
}

/// @brief Puts every skinned mesh where the skeleton was made for, whatever node
///        it hangs from.
static void placeSkinnedMeshes(const tinygltf::Model& gltfModel, Model& outModel)
{
    if (!outModel.m_skeleton)
    {
        return;
    }
    const std::vector<int> parents = nodeParents(gltfModel);
    const glm::mat4 rightPlace = skinnedMeshPlace(gltfModel, parents);
    for (size_t i = 0; i < gltfModel.nodes.size(); ++i)
    {
        if (gltfModel.nodes[i].skin < 0 || !meshOfNode(gltfModel, static_cast<int>(i)))
        {
            continue;
        }
        const glm::mat4 place = nodePlace(gltfModel, parents, static_cast<int>(i));
        if (!isInvertible(place))
        {
            Logger::warning("glTF: skinned mesh node \"" + gltfModel.nodes[i].name
                + "\" is scaled to nothing; it is not drawn");
            continue;
        }
        const glm::mat4 toRightPlace = glm::inverse(place) * rightPlace;
        if (place != rightPlace && !isNearly(toRightPlace, glm::mat4(1.0f)))
        {
            outModel.m_nodes[i].primitiveTransform = toRightPlace;
        }
    }
}

/// @brief Loads skeletal data from the first glTF skin.
/// @return For each joint, the transform of the nodes between it and its parent
///         joint, or between it and the mesh's space for a joint without one. It
///         is part of the joint's bind transform, and its clips need it too.
static std::vector<glm::mat4> loadSkin(const tinygltf::Model& gltfModel, Model& outModel)
{
    if (gltfModel.skins.empty())
    {
        return {};
    }

    warnAboutOtherSkins(gltfModel);

    const auto& skin = gltfModel.skins[0];
    auto skeleton = std::make_shared<Skeleton>();

    int jointCount = static_cast<int>(skin.joints.size());
    if (jointCount > Skeleton::MAX_JOINTS)
    {
        Logger::warning("glTF: skin has " + std::to_string(jointCount)
            + " joints, clamping to " + std::to_string(Skeleton::MAX_JOINTS));
        jointCount = Skeleton::MAX_JOINTS;
    }

    skeleton->m_joints.resize(static_cast<size_t>(jointCount));

    // Read inverse bind matrices
    std::vector<glm::mat4> inverseBindMatrices(static_cast<size_t>(jointCount), glm::mat4(1.0f));
    if (skin.inverseBindMatrices >= 0)
    {
        const AccessorData data = validateAccessorData(
            gltfModel, skin.inverseBindMatrices, sizeof(float) * 16, "inverseBindMatrices");
        for (size_t i = 0; i < std::min(data.count, static_cast<size_t>(jointCount)); i++)
        {
            std::memcpy(&inverseBindMatrices[i], data.at(i), sizeof(glm::mat4));
        }
    }

    // Build a lookup: glTF node index → joint index in our skeleton
    std::unordered_map<int, int> nodeToJoint;
    for (int i = 0; i < jointCount; i++)
    {
        nodeToJoint[skin.joints[static_cast<size_t>(i)]] = i;
    }

    const std::vector<int> parents = nodeParents(gltfModel);
    const glm::mat4 toMeshSpace = glm::inverse(skinnedMeshPlace(gltfModel, parents));
    std::vector<glm::mat4> placesAbove(static_cast<size_t>(jointCount), glm::mat4(1.0f));

    // Populate joints
    for (int i = 0; i < jointCount; i++)
    {
        int gltfNodeIndex = skin.joints[static_cast<size_t>(i)];
        // skin.joints holds unvalidated ints from the file; buildNodeHierarchy
        // bounds-checks the same value, this path did not.
        if (gltfNodeIndex < 0 ||
            static_cast<size_t>(gltfNodeIndex) >= gltfModel.nodes.size())
        {
            Logger::warning("glTF: skin joint node index out of range — skipping joint");
            continue;
        }
        const auto& gltfNode = gltfModel.nodes[static_cast<size_t>(gltfNodeIndex)];

        Joint& joint = skeleton->m_joints[static_cast<size_t>(i)];
        joint.name = gltfNode.name;
        joint.inverseBindMatrix = inverseBindMatrices[static_cast<size_t>(i)];
        joint.localBindTransform = computeGltfNodeMatrix(gltfNode);

        glm::mat4& placeAbove = placesAbove[static_cast<size_t>(i)];
        const int parentNode = climb(gltfModel, parents, gltfNodeIndex,
            [&nodeToJoint](int node) { return nodeToJoint.count(node) != 0; }, placeAbove);
        joint.parentIndex = parentNode >= 0 ? nodeToJoint[parentNode] : -1;
        if (joint.parentIndex < 0)
        {
            skeleton->m_rootJoints.push_back(i);
            placeAbove = toMeshSpace * placeAbove;
        }
        if (isNearly(placeAbove, glm::mat4(1.0f)))
        {
            placeAbove = glm::mat4(1.0f);
        }
        else
        {
            joint.localBindTransform = placeAbove * joint.localBindTransform;
            warnAboutUnevenScale(placeAbove, joint.name);
        }
    }

    // AUDIT A1 — DFS pre-order index list so SkeletonAnimator can walk the
    // joints parent-before-child regardless of the storage order produced
    // by the exporter.
    skeleton->buildUpdateOrder();

    outModel.m_skeleton = skeleton;

    Logger::info("glTF skin loaded: " + std::to_string(jointCount) + " joints");
    return placesAbove;
}

/// @brief Puts a joint's keys under the transform of the nodes above it, as its
///        bind transform is.
/// @param place That transform: a move, a turn and an even scale.
static void moveKeys(AnimationChannel& channel, const glm::mat4& place)
{
    if (place == glm::mat4(1.0f))
    {
        return;
    }
    glm::vec3 position;
    glm::quat turn;
    glm::vec3 scale;
    decomposeJointTransform(place, position, turn, scale);
    const size_t components = channel.targetPath == AnimTargetPath::ROTATION ? 4 : 3;
    const bool cubic = channel.interpolation == AnimInterpolation::CUBICSPLINE;
    for (size_t i = 0; (i + 1) * components <= channel.values.size(); ++i)
    {
        float* key = &channel.values[i * components];
        if (channel.targetPath == AnimTargetPath::ROTATION)
        {
            glm::quat rotation(key[3], key[0], key[1], key[2]);
            if (scale.x < 0.0f)
            {
                rotation = glm::quat(rotation.w, rotation.x, -rotation.y, -rotation.z);
            }
            rotation = turn * rotation;
            key[0] = rotation.x;
            key[1] = rotation.y;
            key[2] = rotation.z;
            key[3] = rotation.w;
            continue;
        }
        glm::vec3 value(key[0], key[1], key[2]);
        if (channel.targetPath == AnimTargetPath::SCALE)
        {
            value *= scale;
        }
        else
        {
            // A cubic key is in-tangent, value, out-tangent; a tangent is a
            // direction, which the move leaves alone.
            const bool isTangent = cubic && i % 3 != 1;
            value = glm::vec3(place * glm::vec4(value, isTangent ? 0.0f : 1.0f));
        }
        key[0] = value.x;
        key[1] = value.y;
        key[2] = value.z;
    }
}

/// @brief Reads the moments a clip marks, from `extras.bonedry.events`: a list
///        of {name, time, value}. An entry that makes no sense is left out.
static std::vector<ClipEvent> readClipEvents(const tinygltf::Value& extras, float duration)
{
    constexpr size_t MAX_EVENTS = 256;
    constexpr size_t MAX_TEXT = 64;
    std::vector<ClipEvent> events;
    if (!extras.IsObject() || !extras.Get("bonedry").IsObject())
    {
        return events;
    }
    const tinygltf::Value& list = extras.Get("bonedry").Get("events");
    if (!list.IsArray())
    {
        return events;
    }
    size_t unusable = 0;
    size_t tooMany = 0;
    size_t longValues = 0;
    for (size_t i = 0; i < list.ArrayLen(); ++i)
    {
        if (events.size() >= MAX_EVENTS)
        {
            tooMany = list.ArrayLen() - i;
            break;
        }
        const tinygltf::Value& entry = list.Get(i);
        if (!entry.IsObject())
        {
            ++unusable;
            continue;
        }
        const tinygltf::Value& name = entry.Get("name");
        const tinygltf::Value& time = entry.Get("time");
        const tinygltf::Value& value = entry.Get("value");
        if (!name.IsString() || !time.IsNumber())
        {
            ++unusable;
            continue;
        }
        ClipEvent event;
        event.name = name.Get<std::string>();
        event.time = static_cast<float>(time.GetNumberAsDouble());
        // Written so that NaN fails too.
        if (event.name.empty() || event.name.size() > MAX_TEXT
            || !(event.time >= 0.0f && event.time <= duration))
        {
            ++unusable;
            continue;
        }
        if (value.IsString())
        {
            event.value = value.Get<std::string>();
            if (event.value.size() > MAX_TEXT)
            {
                event.value.clear();
                ++longValues;
            }
        }
        event.mirroredName = MirrorGenerator::mirroredName(event.name);
        if (event.mirroredName.empty())
        {
            event.mirroredName = event.name;  // it has no side
        }
        events.push_back(std::move(event));
    }
    const auto warn = [](size_t count, const std::string& what)
    {
        if (count > 0)
        {
            Logger::warning("glTF: " + std::to_string(count) + " event(s) of an animation " + what);
        }
    };
    const std::string mostText = std::to_string(MAX_TEXT);
    warn(unusable, "were left out: no name, one longer than " + mostText
                       + " letters, or a time outside the animation");
    warn(tooMany, "were left out: more than " + std::to_string(MAX_EVENTS) + " in one animation");
    warn(longValues, "lost their value: it is longer than " + mostText + " letters");
    std::stable_sort(events.begin(), events.end(),
                     [](const ClipEvent& a, const ClipEvent& b) { return a.time < b.time; });
    return events;
}

/// @brief The blend shape weights a node's mesh has while nothing animates it.
static std::vector<float> meshRestWeights(const tinygltf::Model& gltfModel, int node)
{
    std::vector<float> rest;
    if (const tinygltf::Mesh* mesh = meshOfNode(gltfModel, node))
    {
        rest.reserve(mesh->weights.size());
        for (const double weight : mesh->weights)
        {
            rest.push_back(static_cast<float>(weight));
        }
    }
    return rest;
}

/// @brief How many blend shapes a node's mesh has, or 0. glTF gives every
///        primitive of a mesh the same number.
static size_t morphTargetCount(const tinygltf::Model& gltfModel, int node)
{
    const tinygltf::Mesh* mesh = meshOfNode(gltfModel, node);
    return mesh && !mesh->primitives.empty() ? mesh->primitives[0].targets.size() : 0;
}

/// @brief Makes a channel's blend shape weights share out evenly over its keys.
///
/// Playback works out the number of targets by dividing, so a leftover weight
/// would shift every later key. Leftovers are dropped, with a warning, when the
/// rest is enough for @a targetCount targets (0: not known).
/// @return False, with a warning, when the weights cannot be used.
static bool dropLeftoverWeights(AnimationChannel& channel, size_t targetCount,
                                const std::string& clipName)
{
    const bool cubic = channel.interpolation == AnimInterpolation::CUBICSPLINE;
    const size_t weightsPerTarget = channel.timestamps.size() * (cubic ? 3 : 1);
    if (weightsPerTarget == 0 || channel.values.size() % weightsPerTarget == 0)
    {
        return true;
    }
    std::string found = std::to_string(channel.values.size()) + " blend shape weights for "
        + std::to_string(channel.timestamps.size()) + " keys";
    if (targetCount > 0)
    {
        found += " and " + std::to_string(targetCount) + " target(s)";
    }
    if (cubic)
    {
        found += "; a cubic key needs three numbers per target";
    }
    if (targetCount > 0 && channel.values.size() / targetCount >= weightsPerTarget)
    {
        Logger::warning("glTF: animation \"" + clipName + "\" has leftover weights, ignored: "
            + found);
        channel.values.resize(weightsPerTarget * targetCount);
        return true;
    }
    Logger::warning("glTF: animation \"" + clipName + "\" does not move the blend shapes: "
        + found);
    return false;
}

/// @brief How many numbers reading one animation channel takes: its key times,
///        its values and the rest weights of its mesh.
/// @param components Numbers in one value.
static size_t channelNumberCount(const tinygltf::Model& gltfModel,
                                 const tinygltf::AnimationChannel& channel,
                                 const tinygltf::AnimationSampler& sampler, size_t components)
{
    const auto elements = [&gltfModel](int accessor)
    {
        // Kept small enough that the sum below cannot wrap.
        return accessor >= 0 && static_cast<size_t>(accessor) < gltfModel.accessors.size()
            ? std::min(gltfModel.accessors[static_cast<size_t>(accessor)].count, SIZE_MAX / 16)
            : size_t{0};
    };
    const tinygltf::Mesh* mesh =
        channel.target_path == "weights" ? meshOfNode(gltfModel, channel.target_node) : nullptr;
    return elements(sampler.input) + elements(sampler.output) * components
        + (mesh ? mesh->weights.size() : 0);
}

/// @brief How many numbers one value of an animation channel has.
static int animationComponents(const std::string& targetPath)
{
    if (targetPath == "rotation")
    {
        return 4;  // quaternion xyzw
    }
    // Blend shape weights are single numbers, one for each key and target.
    return targetPath == "weights" ? 1 : 3;
}

/// @brief How many numbers reading one animation takes. Stops counting once
///        there are more than @a most.
/// @param nodeToJoint The nodes that are joints: a channel of another node is
///        read only when it moves blend shapes.
static size_t animationNumberCount(const tinygltf::Model& gltfModel,
                                   const tinygltf::Animation& animation,
                                   const std::unordered_map<int, int>& nodeToJoint, size_t most)
{
    size_t numbers = 0;
    for (const tinygltf::AnimationChannel& channel : animation.channels)
    {
        const bool isRead = channel.target_path == "weights"
            || nodeToJoint.count(channel.target_node) != 0;
        if (isRead && channel.sampler >= 0
            && static_cast<size_t>(channel.sampler) < animation.samplers.size() && numbers <= most)
        {
            numbers += channelNumberCount(gltfModel, channel,
                animation.samplers[static_cast<size_t>(channel.sampler)],
                static_cast<size_t>(animationComponents(channel.target_path)));
        }
    }
    return numbers;
}

/// @brief Loads animation clips from glTF: those of joints and of blend shapes.
/// @param placesAbove loadSkin()'s answer.
/// @param morphSets morphSetsOfMeshes()'s answer.
static void loadAnimations(const tinygltf::Model& gltfModel, Model& outModel,
                           const GltfLoadLimits& limits,
                           const std::vector<glm::mat4>& placesAbove,
                           const std::vector<std::uint64_t>& morphSets)
{
    // Build node → joint lookup from the first skin, if there is one
    std::unordered_map<int, int> nodeToJoint;
    for (size_t i = 0; i < placesAbove.size(); i++)
    {
        nodeToJoint[gltfModel.skins[0].joints[i]] = static_cast<int>(i);
    }

    // Channels may share one large accessor, so the file's size does not bound
    // what they hold together.
    size_t numbersLeft = limits.maxTotalAnimationNumbers;
    size_t overLimit = 0;
    size_t notJoints = 0;
    for (size_t animIdx = 0; animIdx < gltfModel.animations.size(); animIdx++)
    {
        const auto& gltfAnim = gltfModel.animations[animIdx];
        const size_t numbers =
            animationNumberCount(gltfModel, gltfAnim, nodeToJoint, numbersLeft);
        if (numbers > numbersLeft)
        {
            ++overLimit;
            continue;
        }
        numbersLeft -= numbers;

        auto clip = std::make_shared<AnimationClip>();
        clip->m_name = gltfAnim.name.empty()
            ? "Animation_" + std::to_string(animIdx) : gltfAnim.name;

        for (const auto& channel : gltfAnim.channels)
        {
            // Map glTF target node to skeleton joint index.
            // WEIGHTS channels target the mesh node, not necessarily a joint.
            auto it = nodeToJoint.find(channel.target_node);
            bool isWeightsChannel = (channel.target_path == "weights");
            if (it == nodeToJoint.end() && !isWeightsChannel)
            {
                ++notJoints;  // not a skeleton joint and not WEIGHTS
                continue;
            }

            // Bounds check on animation sampler index
            if (channel.sampler < 0
                || static_cast<size_t>(channel.sampler) >= gltfAnim.samplers.size())
            {
                Logger::warning("glTF: animation '" + gltfAnim.name
                    + "' has out-of-range sampler index " + std::to_string(channel.sampler));
                continue;
            }
            const auto& sampler = gltfAnim.samplers[static_cast<size_t>(channel.sampler)];

            const int components = animationComponents(channel.target_path);

            AnimationChannel animChannel;
            animChannel.jointIndex = (it != nodeToJoint.end()) ? it->second : -1;

            // Target path
            if (channel.target_path == "translation")
            {
                animChannel.targetPath = AnimTargetPath::TRANSLATION;
            }
            else if (channel.target_path == "rotation")
            {
                animChannel.targetPath = AnimTargetPath::ROTATION;
            }
            else if (channel.target_path == "scale")
            {
                animChannel.targetPath = AnimTargetPath::SCALE;
            }
            else if (channel.target_path == "weights")
            {
                animChannel.targetPath = AnimTargetPath::WEIGHTS;
                animChannel.restWeights = meshRestWeights(gltfModel, channel.target_node);
                if (meshOfNode(gltfModel, channel.target_node))
                {
                    animChannel.morphSet = morphSets[static_cast<size_t>(
                        gltfModel.nodes[static_cast<size_t>(channel.target_node)].mesh)];
                }
            }
            else
            {
                continue;  // Unknown target path
            }

            // Interpolation
            if (sampler.interpolation == "STEP")
            {
                animChannel.interpolation = AnimInterpolation::STEP;
            }
            else if (sampler.interpolation == "CUBICSPLINE")
            {
                animChannel.interpolation = AnimInterpolation::CUBICSPLINE;
            }
            else
            {
                animChannel.interpolation = AnimInterpolation::LINEAR;
            }

            // Read timestamps (input accessor — always float scalars)
            animChannel.timestamps = readFloatAccessor(
                gltfModel, sampler.input, 1, "animation timestamps");

            // Read values (output accessor).
            animChannel.values = readFloatAccessor(
                gltfModel, sampler.output, components, "animation values");

            if (isWeightsChannel
                && !dropLeftoverWeights(animChannel,
                                        morphTargetCount(gltfModel, channel.target_node),
                                        clip->m_name))
            {
                continue;
            }

            if (!animChannel.hasUsableKeys())
            {
                const std::string what = isWeightsChannel ? "the blend shapes"
                    : "joint \"" + outModel.m_skeleton->m_joints[
                          static_cast<size_t>(animChannel.jointIndex)].name + "\"";
                Logger::warning("glTF: animation \"" + clip->m_name + "\" does not move "
                    + what + " (" + channel.target_path
                    + "): a key holds a number that no pose can have");
                continue;
            }

            if (!animChannel.timestamps.empty() && !animChannel.values.empty())
            {
                if (!isWeightsChannel)
                {
                    moveKeys(animChannel, placesAbove[static_cast<size_t>(animChannel.jointIndex)]);
                }
                clip->m_channels.push_back(std::move(animChannel));
            }
        }

        if (!clip->m_channels.empty())
        {
            clip->computeDuration();
            clip->m_events = readClipEvents(gltfAnim.extras, clip->getDuration());
            outModel.m_animationClips.push_back(clip);

            Logger::info("glTF animation loaded: '" + clip->getName()
                + "' (" + std::to_string(clip->m_channels.size()) + " channels, "
                + std::to_string(clip->getDuration()) + "s)");
        }
    }
    if (overLimit > 0)
    {
        Logger::warning("glTF: the model's animations hold more than "
            + std::to_string(limits.maxTotalAnimationNumbers) + " numbers; "
            + std::to_string(overLimit) + " animation(s) do not play");
    }
    if (notJoints > 0)
    {
        Logger::warning("glTF: " + std::to_string(notJoints)
            + " animation channel(s) move a node that is no joint of a skeleton; "
              "they do not play");
    }
}

void GltfLoader::sanitizeBoneInfluences(glm::ivec4& ids, glm::vec4& weights, int jointLimit)
{
    bool lostWeight = false;
    for (int k = 0; k < 4; ++k)
    {
        if (ids[k] < 0 || ids[k] >= jointLimit)
        {
            lostWeight = lostWeight || weights[k] != 0.0f;
            ids[k] = 0;
            weights[k] = 0.0f;
        }
    }
    if (!lostWeight || jointLimit <= 0)
    {
        return;
    }
    const float sum = weights.x + weights.y + weights.z + weights.w;
    if (sum > 0.0f)
    {
        weights /= sum;
    }
    else
    {
        ids = glm::ivec4(0);
        weights = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
    }
}

/// @brief A model file in memory, and where its JSON text lies in it.
struct GltfFile
{
    std::vector<unsigned char> bytes;
    size_t jsonOffset = 0;
    size_t jsonSize = 0;

    /// @brief Finds the JSON: the whole file, or the first chunk of a .glb.
    void findJson(bool binary)
    {
        jsonOffset = 0;
        jsonSize = bytes.size();
        if (!binary)
        {
            return;
        }
        // A 12-byte header, then the chunk's length and type. tinygltf refuses
        // a file too short for them.
        constexpr size_t LENGTH_OFFSET = 12;
        jsonOffset = std::min<size_t>(20, bytes.size());
        jsonSize = bytes.size() - jsonOffset;
        if (jsonSize > 0)
        {
            jsonSize = std::min<size_t>(jsonSize,
                                        readValue<uint32_t>(bytes.data() + LENGTH_OFFSET));
        }
    }
};

/// @brief The arrays and objects of a JSON text: how deep they nest, which
///        tinygltf walks recursively, and how many there are. The commas
///        between values stand for how many values they hold.
struct JsonShape
{
    size_t depth = 0;
    size_t lists = 0;
    size_t commas = 0;
};

static JsonShape measureJson(const GltfFile& file)
{
    JsonShape shape;
    size_t depth = 0;
    bool inString = false;
    for (size_t i = file.jsonOffset; i < file.jsonOffset + file.jsonSize; ++i)
    {
        const unsigned char c = file.bytes[i];
        if (inString)
        {
            if (c == '\\')
            {
                ++i;  // the escaped character does not end the string
            }
            else if (c == '"')
            {
                inString = false;
            }
        }
        else if (c == '"')
        {
            inString = true;
        }
        else if (c == '{' || c == '[')
        {
            ++shape.lists;
            shape.depth = std::max(shape.depth, ++depth);
        }
        else if (c == ',')
        {
            ++shape.commas;
        }
        else if ((c == '}' || c == ']') && depth > 0)
        {
            --depth;
        }
    }
    return shape;
}

/// @brief Whether a model's nodes place more parts than GltfLoadLimits allows,
///        or its meshes have more.
static bool hasTooManyParts(const tinygltf::Model& gltfModel, const GltfLoadLimits& limits)
{
    size_t parts = 0;
    for (const tinygltf::Mesh& mesh : gltfModel.meshes)
    {
        parts += mesh.primitives.size();
    }
    if (parts > limits.maxPlacedParts)
    {
        return true;
    }
    size_t placed = 0;
    for (const tinygltf::Node& node : gltfModel.nodes)
    {
        ++placed;
        if (node.mesh >= 0 && static_cast<size_t>(node.mesh) < gltfModel.meshes.size())
        {
            placed += gltfModel.meshes[static_cast<size_t>(node.mesh)].primitives.size();
        }
        if (placed > limits.maxPlacedParts)
        {
            return true;
        }
    }
    return false;
}

/// @brief How many buffers of a .glb name no file. Each takes a copy of the
///        whole binary part, so a list of them would multiply it.
static size_t buffersWithoutUri(const GltfFile& file)
{
    const char* const json = reinterpret_cast<const char*>(file.bytes.data() + file.jsonOffset);
    // Keep only the "buffers" of the outermost object. A text that is no JSON
    // gives a value with no buffers, and tinygltf reports it.
    const nlohmann::json model = nlohmann::json::parse(json, json + file.jsonSize,
        [](int depth, nlohmann::json::parse_event_t event, const nlohmann::json& parsed)
        {
            return event != nlohmann::json::parse_event_t::key || depth != 1
                || parsed == "buffers";
        },
        false);
    const auto buffers = model.find("buffers");
    if (buffers == model.end() || !buffers->is_array())
    {
        return 0;
    }
    return static_cast<size_t>(std::count_if(buffers->begin(), buffers->end(),
        [](const nlohmann::json& buffer)
        {
            const auto uri = buffer.find("uri");
            return uri == buffer.end() || !uri->is_string()
                || uri->get_ref<const std::string&>().empty();
        }));
}

/// @brief Reads one JSON string a character at a time, as JSON means it: a
///        slash, for one, may be written with a backslash before it.
class JsonStringReader
{
public:
    /// @param at Where the string's first character is, after its quote.
    JsonStringReader(std::string_view json, size_t at) : m_json(json), m_at(at) {}

    /// @brief Gives the next character; false at the end of the string. One
    ///        that has no place in a URI comes out as a space.
    bool next(char& c)
    {
        if (m_at >= m_json.size() || m_json[m_at] == '"')
        {
            return false;
        }
        c = m_json[m_at++];
        if (c != '\\' || m_at >= m_json.size())
        {
            return true;
        }
        c = m_json[m_at++];
        if (c == 'u')
        {
            c = readCode();
        }
        else if (c != '/' && c != '"' && c != '\\')
        {
            c = ' ';  // a tab, a new line and the like
        }
        return true;
    }

private:
    /// @brief The character a four-digit code stands for.
    char readCode()
    {
        const std::string_view digits = m_json.substr(m_at, 4);
        m_at += digits.size();
        unsigned int code = 0;
        const char* const end = digits.data() + digits.size();
        const auto result = std::from_chars(digits.data(), end, code, 16);
        return result.ec == std::errc() && result.ptr == end && code < 128
            ? static_cast<char>(code) : ' ';
    }

    std::string_view m_json;
    size_t m_at;
};

/// @brief Whether a string is a data URI in base64 that holds no bytes.
static bool isEmptyDataUri(JsonStringReader string)
{
    static constexpr std::string_view START = "data:";
    static constexpr std::string_view MARKER = ";base64,";
    std::string uri;
    char c = 0;
    while (uri.size() < START.size() && string.next(c))
    {
        uri += c;
    }
    if (uri != START)
    {
        return false;
    }
    while (uri.size() < MARKER.size()
           || uri.compare(uri.size() - MARKER.size(), MARKER.size(), MARKER) != 0)
    {
        if (!string.next(c))
        {
            return false;  // tinygltf already takes this one for a file name
        }
        uri += c;
    }
    const auto isBase64 = [](char d)
    {
        return (d >= 'A' && d <= 'Z') || (d >= 'a' && d <= 'z') || (d >= '0' && d <= '9')
            || d == '+' || d == '/';
    };
    // One byte takes two characters.
    return !string.next(c) || !isBase64(c) || !string.next(c) || !isBase64(c);
}

/// @brief Rewrites "data:" as "Data:" for each data URI that holds no bytes.
///
/// tinygltf refuses the whole file for such an image. It takes "Data:" for the
/// name of a file: an image keeps it, for loadTextures to report, and a buffer
/// is still refused.
static void hideEmptyDataUris(GltfFile& file)
{
    char* const json = reinterpret_cast<char*>(file.bytes.data() + file.jsonOffset);
    const std::string_view text(json, file.jsonSize);
    for (size_t at = text.find('"'); at < text.size(); at = text.find('"', at + 1))
    {
        const size_t first = at + 1;
        if (isEmptyDataUri(JsonStringReader(text, first)))
        {
            if (text[first] == '\\')
            {
                // The code of a 'd' is 64 and that of a 'D' is 44, after the
                // backslash, the u and two zeros.
                json[first + 4] = '4';
            }
            else
            {
                json[first] = 'D';
            }
        }
        // On to the closing quote.
        for (at = first; at < text.size() && text[at] != '"'; ++at)
        {
            if (text[at] == '\\')
            {
                ++at;  // the escaped character does not end the string
            }
        }
    }
}

/// @brief Reads a model file; null when it is refused. May throw: tinygltf does
///        on some damaged files.
static std::unique_ptr<Model> loadModelFile(const std::string& filePath,
                                            ResourceManager& resourceManager,
                                            const GltfLoadLimits& limits)
{
    // File size limit (256 MB) — reject before handing to tinygltf
    constexpr std::uintmax_t MAX_GLTF_SIZE = 256ULL * 1024ULL * 1024ULL;
    {
        std::error_code ec;
        auto fileSize = std::filesystem::file_size(filePath, ec);
        if (ec)
        {
            Logger::error("glTF: cannot stat file: " + filePath
                + " — " + ec.message());
            return nullptr;
        }
        if (fileSize > MAX_GLTF_SIZE)
        {
            Logger::error("glTF: file exceeds 256 MB limit ("
                + std::to_string(fileSize / (1024 * 1024)) + " MB): " + filePath);
            return nullptr;
        }
    }

    tinygltf::Model gltfModel;
    tinygltf::TinyGLTF loader;

    // tinygltf calls this only for an image written into the JSON as a data
    // URI. Keep the bytes as they are: loadTextures decodes every image, so one
    // that cannot be read costs its texture and not the model.
    loader.SetImageLoader(
        [](tinygltf::Image* image, const int /*imageIdx*/, std::string* /*err*/,
           std::string* /*warn*/, int /*reqWidth*/, int /*reqHeight*/,
           const unsigned char* bytes, int size, void* /*userData*/) -> bool
        {
            image->image.assign(bytes, bytes + size);
            return true;
        },
        nullptr);

    // tinygltf's own decoder turns a + in a buffer's file name into a space,
    // which is a rule of web forms and not of file names.
    loader.SetURICallbacks(tinygltf::URICallbacks{nullptr,
        [](const std::string& uri, std::string* decoded, void* /*userData*/) -> bool
        {
            *decoded = decodeUri(uri);
            return true;
        },
        nullptr});

    // Phase 10.9 Slice 5 D2: install sandboxed FsCallbacks so tinygltf
    // cannot read external buffers / images from outside the .gltf
    // file's parent directory. Closes the confused-deputy / TOCTOU
    // window where the default callbacks would open() bytes off disk
    // before our resolveUri saw the URI. Wraps tinygltf's default
    // implementations with a PathSandbox::validateInsideRoots check
    // against the gltfDir.
    std::filesystem::path gltfFilePath(filePath);
    std::filesystem::path gltfDirPath = gltfFilePath.parent_path();
    if (gltfDirPath.empty())
    {
        // Bare filename — resolve relative to CWD (matches tinygltf's
        // own default base-dir behaviour).
        std::error_code cwdEc;
        gltfDirPath = std::filesystem::current_path(cwdEc);
        if (cwdEc)
        {
            gltfDirPath = ".";
        }
    }

    const std::vector<std::filesystem::path> kFsRoots { gltfDirPath };
    ExternalFileBudget externalFiles(limits.maxTotalExternalBytes);
    bool readingModelFile = true;  // measured above, so not counted as external
    tinygltf::FsCallbacks fsCallbacks {
        // FileExists — tinygltf calls this first when probing where an
        // external URI lives. Returning false on sandbox-escape causes
        // the search to fall through to "File not found" without ever
        // calling ReadWholeFile, so this is where we log the rejection.
        // (A genuinely missing file inside the sandbox returns false
        // here too, but quietly — that path is a normal lookup miss,
        // not an attack.)
        [kFsRoots](const std::string& abs, void*) -> bool
        {
            if (PathSandbox::validateInsideRoots(abs, kFsRoots).empty())
            {
                Logger::warning("glTF FsCallbacks: rejected read outside "
                    "gltfDir: " + abs);
                return false;
            }
            return tinygltf::FileExists(abs, nullptr);
        },
        // ExpandFilePath — pass through (tinygltf's default is a no-op
        // for security; we keep that and let our validate step handle
        // the rest).
        &tinygltf::ExpandFilePath,
        // ReadWholeFile
        [kFsRoots, &externalFiles, &readingModelFile](
            std::vector<unsigned char>* out, std::string* readErr,
            const std::string& path, void*) -> bool
        {
            if (PathSandbox::validateInsideRoots(path, kFsRoots).empty())
            {
                if (readErr)
                {
                    *readErr = "Vestige sandbox: path outside gltf directory: "
                        + path;
                }
                Logger::warning("glTF FsCallbacks: rejected read outside "
                    "gltfDir: " + path);
                return false;
            }
            if (!readingModelFile && !externalFiles.take(path))
            {
                if (readErr)
                {
                    *readErr = "larger than the loader reads";
                }
                return false;
            }
            noteRunInput(path);
            return tinygltf::ReadWholeFile(out, readErr, path, nullptr);
        },
        // WriteWholeFile — not used during load, but SetFsCallbacks
        // requires every slot non-null. Pass through.
        &tinygltf::WriteWholeFile,
        // GetFileSizeInBytes
        [kFsRoots](size_t* sz, std::string* sizeErr,
                   const std::string& path, void*) -> bool
        {
            if (PathSandbox::validateInsideRoots(path, kFsRoots).empty())
            {
                if (sizeErr)
                {
                    *sizeErr = "Vestige sandbox: path outside gltf directory: "
                        + path;
                }
                return false;
            }
            return tinygltf::GetFileSizeInBytes(sz, sizeErr, path, nullptr);
        },
        nullptr,
    };
    {
        std::string fsErr;
        if (!loader.SetFsCallbacks(fsCallbacks, &fsErr))
        {
            Logger::error("glTF: SetFsCallbacks failed: " + fsErr);
            return nullptr;
        }
    }

    std::string err;
    std::string warn;

    // Determine file type
    std::string extension = filePath;
    std::transform(extension.begin(), extension.end(), extension.begin(), ::tolower);

    const bool binary = extension.size() >= 4
        && extension.substr(extension.size() - 4) == ".glb";

    GltfFile file;
    bool success = fsCallbacks.ReadWholeFile(&file.bytes, &err, filePath, nullptr);
    readingModelFile = false;
    if (success)
    {
        file.findJson(binary);
        const JsonShape shape = measureJson(file);
        if (shape.lists > limits.maxJsonLists || shape.commas > limits.maxJsonCommas)
        {
            Logger::error("glTF: more than " + std::to_string(limits.maxJsonLists)
                + " lists and objects or " + std::to_string(limits.maxJsonCommas)
                + " values in the file, refusing it: " + Logger::fileNameForLog(filePath));
            return nullptr;
        }
        if (shape.depth > static_cast<size_t>(JsonSizeCap::MAX_NESTING_DEPTH))
        {
            Logger::error("glTF: JSON nested deeper than "
                + std::to_string(JsonSizeCap::MAX_NESTING_DEPTH) + " levels: "
                + Logger::fileNameForLog(filePath));
            return nullptr;
        }
        if (binary && buffersWithoutUri(file) > 1)
        {
            Logger::error("glTF: more than one buffer names no file; only the first may stand "
                "for the file's own data: " + Logger::fileNameForLog(filePath));
            return nullptr;
        }
        hideEmptyDataUris(file);
        // The file is at most MAX_GLTF_SIZE long, so its size fits.
        const auto size = static_cast<unsigned int>(file.bytes.size());
        success = binary
            ? loader.LoadBinaryFromMemory(&gltfModel, &err, &warn, file.bytes.data(), size,
                                          gltfDirPath.string())
            : loader.LoadASCIIFromString(&gltfModel, &err, &warn,
                                         reinterpret_cast<const char*>(file.bytes.data()), size,
                                         gltfDirPath.string());
    }

    if (!warn.empty())
    {
        Logger::warning("glTF warning: " + warn);
    }

    if (!success)
    {
        Logger::error("Failed to load glTF file: " + filePath
            + (err.empty() ? "" : " — " + err));
        return nullptr;
    }

    // Phase 10.9 Slice 5 D12: enforce extensionsRequired allowlist per
    // glTF 2.0 §3.12. Files declaring required extensions our loader
    // doesn't implement must be REJECTED, not silently rendered with
    // missing geometry / materials. The current Vestige loader does not
    // explicitly handle any glTF extension (tinygltf transparently
    // handles a few on the parse side, but our material / mesh paths
    // ignore extension data entirely), so the allowlist is deliberately
    // empty — every required extension is unknown to us. Add entries
    // here as specific extension support lands (KHR_materials_unlit,
    // KHR_lights_punctual, etc.).
    static const std::set<std::string> kSupportedRequiredExtensions = {
        // (intentionally empty — see comment above)
    };
    if (!gltfModel.extensionsRequired.empty())
    {
        std::string unsupported;
        for (const auto& ext : gltfModel.extensionsRequired)
        {
            if (kSupportedRequiredExtensions.count(ext) == 0)
            {
                if (!unsupported.empty()) unsupported += ", ";
                unsupported += ext;
            }
        }
        if (!unsupported.empty())
        {
            Logger::error("glTF: unsupported required extensions: "
                + unsupported + " in " + filePath
                + " — refusing to load (per glTF 2.0 §3.12)");
            return nullptr;
        }
    }

    if (hasTooManyParts(gltfModel, limits))
    {
        Logger::error("glTF: the model has or places more than "
            + std::to_string(limits.maxPlacedParts) + " parts, refusing it: "
            + Logger::fileNameForLog(filePath));
        return nullptr;
    }

    auto model = std::make_unique<Model>();

    // Extract filename for model name
    model->m_name = gltfFilePath.stem().string();

    // Use the same directory the FsCallbacks sandbox was rooted at — this
    // way `loadTextures`'s resolveUri check and tinygltf's read-time
    // sandbox agree on what counts as "inside" the asset directory.
    std::string gltfDir = gltfDirPath.string();

    // Pre-scan materials to determine sRGB vs linear images
    std::set<int> srgbImages = determineSrgbImages(gltfModel);

    // Load in dependency order: textures → materials → meshes → skins → animations → nodes
    loadTextures(gltfModel, gltfDir, resourceManager, *model, srgbImages, limits, externalFiles);
    warnAboutIgnoredTextureSettings(gltfModel, filePath);
    addDefaultMaterial(gltfModel);
    loadMaterials(gltfModel, *model);
    bool overBudget = false;
    const std::vector<std::uint64_t> morphSets = morphSetsOfMeshes(gltfModel, filePath);
    auto meshRanges = loadMeshes(gltfModel, *model, limits, morphSets, overBudget);
    if (overBudget)
    {
        return nullptr;
    }
    const std::vector<glm::mat4> placesAbove = loadSkin(gltfModel, *model);
    loadAnimations(gltfModel, *model, limits, placesAbove, morphSets);
    buildNodeHierarchy(gltfModel, meshRanges, *model);
    placeSkinnedMeshes(gltfModel, *model);

    Logger::info("glTF loaded: " + filePath + " ("
        + std::to_string(model->getMeshCount()) + " primitives, "
        + std::to_string(model->getMaterialCount()) + " materials, "
        + std::to_string(model->getTextureCount()) + " textures, "
        + std::to_string(model->getNodeCount()) + " nodes"
        + (model->m_skeleton ? ", " + std::to_string(model->m_skeleton->getJointCount()) + " joints" : "")
        + ", " + std::to_string(model->m_animationClips.size()) + " animations)");

    return model;
}

std::unique_ptr<Model> GltfLoader::load(const std::string& filePath,
                                         ResourceManager& resourceManager)
{
    return load(filePath, resourceManager, GltfLoadLimits{});
}

std::unique_ptr<Model> GltfLoader::load(const std::string& filePath,
                                         ResourceManager& resourceManager,
                                         const GltfLoadLimits& limits)
{
    return loadOrRefuse("Model", filePath,
                        [&] { return loadModelFile(filePath, resourceManager, limits); });
}

} // namespace Vestige
