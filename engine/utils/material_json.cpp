// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file material_json.cpp
/// @brief The one material <-> JSON mapping (3D_E-0871).
#include "utils/material_json.h"
#include "renderer/material.h"
#include "resource/resource_manager.h"
#include "core/logger.h"
#include "utils/json_field.h"
#include "utils/path_sandbox.h"

#include <iterator>
#include <memory>
#include <string>

using json = nlohmann::json;

namespace Vestige
{
namespace MaterialJson
{
namespace
{

json vec3ToJson(const glm::vec3& v)
{
    return {v.x, v.y, v.z};
}

using TexturePtr = std::shared_ptr<Texture>;

/// One texture slot: its JSON key, whether it holds linear data, and how the
/// material reads and sets it.
struct TextureSlot
{
    const char* key;
    bool linear;
    bool pbrOnly;
    bool (Material::*has)() const;
    const TexturePtr& (Material::*get)() const;
    void (Material::*set)(TexturePtr);
};

const TextureSlot TEXTURE_SLOTS[] = {
    {"diffuseTexture", false, false,
     &Material::hasDiffuseTexture, &Material::getDiffuseTexture, &Material::setDiffuseTexture},
    {"normalMap", true, false,
     &Material::hasNormalMap, &Material::getNormalMap, &Material::setNormalMap},
    {"heightMap", true, false,
     &Material::hasHeightMap, &Material::getHeightMap, &Material::setHeightMap},
    {"metallicRoughnessTexture", true, true,
     &Material::hasMetallicRoughnessTexture, &Material::getMetallicRoughnessTexture,
     &Material::setMetallicRoughnessTexture},
    {"emissiveTexture", false, true,
     &Material::hasEmissiveTexture, &Material::getEmissiveTexture, &Material::setEmissiveTexture},
    {"aoTexture", true, true,
     &Material::hasAoTexture, &Material::getAoTexture, &Material::setAoTexture},
};

/// A texture's filter choice as the file names it, in TextureFilterMode order.
const char* const FILTER_NAMES[] = {
    "NEAREST", "LINEAR", "TRILINEAR", "ANISOTROPIC_4X", "ANISOTROPIC_8X", "ANISOTROPIC_16X",
};
static_assert(std::size(FILTER_NAMES) == static_cast<size_t>(TextureFilterMode::ANISOTROPIC_16X) + 1,
              "FILTER_NAMES must list every TextureFilterMode");

/// The filter name @a filters gives the slot @a key; empty when it gives none.
std::string savedFilter(const json& filters, const char* key)
{
    if (!filters.is_object() || !filters.contains(key) || !filters[key].is_string())
    {
        return {};
    }
    return filters[key].get<std::string>();
}

/// Gives @a texture the filter called @a name. Textures are shared, so an empty
/// name (a file saved before filters were kept) or an unknown one leaves it be.
void applyFilter(const std::string& name, Texture& texture)
{
    for (size_t i = 0; i < std::size(FILTER_NAMES); ++i)
    {
        if (name == FILTER_NAMES[i])
        {
            texture.setFilterMode(static_cast<TextureFilterMode>(i));
        }
    }
}

bool pathAllowed(const std::string& path, const char* key, TexturePaths paths)
{
    if (paths == TexturePaths::Any || PathSandbox::isSafeRelativeAsset(path))
    {
        return true;
    }
    Logger::warning(std::string("scene: unsafe path rejected for ") + key + ": " + path);
    return false;
}

} // namespace

json toJson(const Material& mat, const ResourceManager& resources)
{
    json j;
    const bool pbr = mat.getType() != MaterialType::BLINN_PHONG;

    if (!pbr)
    {
        j["type"] = "BLINN_PHONG";
        j["diffuseColor"] = vec3ToJson(mat.getDiffuseColor());
        j["specularColor"] = vec3ToJson(mat.getSpecularColor());
        j["shininess"] = mat.getShininess();
    }
    else
    {
        j["type"] = "PBR";
        j["albedo"] = vec3ToJson(mat.getAlbedo());
        j["metallic"] = mat.getMetallic();
        j["roughness"] = mat.getRoughness();
        j["ao"] = mat.getAo();
        j["emissive"] = vec3ToJson(mat.getEmissive());
        j["emissiveStrength"] = mat.getEmissiveStrength();
        j["clearcoat"] = mat.getClearcoat();
        j["clearcoatRoughness"] = mat.getClearcoatRoughness();
        j["uvScale"] = mat.getUvScale();
        j["subsurfaceStrength"] = mat.getSubsurfaceStrength();
        j["subsurfaceColor"] = vec3ToJson(mat.getSubsurfaceColor());
        j["subsurfaceThickness"] = mat.getSubsurfaceThickness();
    }

    for (const auto& slot : TEXTURE_SLOTS)
    {
        if ((slot.pbrOnly && !pbr) || !(mat.*slot.has)())
        {
            continue;
        }
        const TexturePtr& texture = (mat.*slot.get)();
        const std::string path = resources.findTexturePath(texture);
        const auto missing = mat.missingTextures.find(slot.key);
        if (!path.empty())
        {
            j[slot.key] = path;
            j["textureFilters"][slot.key] = FILTER_NAMES[static_cast<size_t>(texture->getFilterMode())];
        }
        else if (missing != mat.missingTextures.end() && resources.isDefaultTexture(texture))
        {
            j[slot.key] = missing->second.key;
            if (!missing->second.filter.empty())
            {
                j["textureFilters"][slot.key] = missing->second.filter;
            }
        }
    }

    j["heightScale"] = mat.getHeightScale();
    j["pomEnabled"] = mat.isPomEnabled();
    j["stochasticTiling"] = mat.isStochasticTiling();

    switch (mat.getAlphaMode())
    {
        case AlphaMode::OPAQUE: j["alphaMode"] = "OPAQUE"; break;
        case AlphaMode::MASK:   j["alphaMode"] = "MASK"; break;
        case AlphaMode::BLEND:  j["alphaMode"] = "BLEND"; break;
    }
    j["alphaCutoff"] = mat.getAlphaCutoff();
    j["doubleSided"] = mat.isDoubleSided();
    j["baseColorAlpha"] = mat.getBaseColorAlpha();
    return j;
}

void apply(const json& j, Material& mat, ResourceManager& resources, TexturePaths paths)
{
    if (JsonField::readOr(j, "type", std::string("PBR")) == "BLINN_PHONG")
    {
        mat.setType(MaterialType::BLINN_PHONG);
        mat.setDiffuseColor(JsonField::readVecOr(j, "diffuseColor", glm::vec3(0.8f)));
        mat.setSpecularColor(JsonField::readVecOr(j, "specularColor", glm::vec3(1.0f)));
        mat.setShininess(JsonField::readOr(j, "shininess", 32.0f));
    }
    else
    {
        mat.setType(MaterialType::PBR);
        mat.setAlbedo(JsonField::readVecOr(j, "albedo", glm::vec3(0.8f)));
        mat.setMetallic(JsonField::readOr(j, "metallic", 0.0f));
        mat.setRoughness(JsonField::readOr(j, "roughness", 0.5f));
        mat.setAo(JsonField::readOr(j, "ao", 1.0f));
        mat.setEmissive(JsonField::readVecOr(j, "emissive", glm::vec3(0.0f)));
        mat.setEmissiveStrength(JsonField::readOr(j, "emissiveStrength", 1.0f));
        mat.setClearcoat(JsonField::readOr(j, "clearcoat", 0.0f));
        mat.setClearcoatRoughness(JsonField::readOr(j, "clearcoatRoughness", 0.04f));
        mat.setUvScale(JsonField::readOr(j, "uvScale", 1.0f));
        mat.setSubsurfaceStrength(JsonField::readOr(j, "subsurfaceStrength", 0.0f));
        mat.setSubsurfaceColor(JsonField::readVecOr(j, "subsurfaceColor", glm::vec3(1.0f)));
        mat.setSubsurfaceThickness(JsonField::readOr(j, "subsurfaceThickness", 0.5f));
    }

    const json filters = j.value("textureFilters", json::object());

    // Loads read every slot, PBR-only ones included, as both old copies did.
    for (const auto& slot : TEXTURE_SLOTS)
    {
        // A slot the file does not name is empty, not what was there before.
        mat.missingTextures.erase(slot.key);
        (mat.*slot.set)(nullptr);
        if (!j.contains(slot.key))
        {
            continue;
        }
        const std::string path = JsonField::readOr(j, slot.key, std::string());
        if (path.empty() || !pathAllowed(path, slot.key, paths))
        {
            continue;
        }
        if (auto tex = resources.getTextureByKey(path, slot.linear))
        {
            (mat.*slot.set)(tex);
            const std::string filter = savedFilter(filters, slot.key);
            if (resources.isDefaultTexture(tex))
            {
                mat.missingTextures[slot.key] = {path, filter};
            }
            else
            {
                applyFilter(filter, *tex);
            }
        }
    }

    mat.setHeightScale(JsonField::readOr(j, "heightScale", 0.05f));
    mat.setPomEnabled(JsonField::readOr(j, "pomEnabled", false));
    mat.setStochasticTiling(JsonField::readOr(j, "stochasticTiling", false));

    const std::string alphaStr = JsonField::readOr(j, "alphaMode", std::string("OPAQUE"));
    if (alphaStr == "MASK")       mat.setAlphaMode(AlphaMode::MASK);
    else if (alphaStr == "BLEND") mat.setAlphaMode(AlphaMode::BLEND);
    else                          mat.setAlphaMode(AlphaMode::OPAQUE);

    mat.setAlphaCutoff(JsonField::readOr(j, "alphaCutoff", 0.5f));
    mat.setDoubleSided(JsonField::readOr(j, "doubleSided", false));
    mat.setBaseColorAlpha(JsonField::readOr(j, "baseColorAlpha", 1.0f));
}

} // namespace MaterialJson
} // namespace Vestige
