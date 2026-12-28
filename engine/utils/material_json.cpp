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

/// Sets one number of @a mat from the file. The setter keeps it within its own
/// limits, so a number that comes back different was outside them.
void applyNumber(const json& j, const char* key, float fallback, Material& mat,
                 void (Material::*set)(float), float (Material::*get)() const)
{
    const float value = JsonField::readOr(j, key, fallback);
    (mat.*set)(value);
    if ((mat.*get)() != value)
    {
        JsonField::warnLimited(key);
    }
}

/// Gives @a texture the filter called @a name. Textures are shared, so an empty
/// name (a file saved before filters were kept) or, with a warning, an unknown
/// one leaves it be.
void applyFilter(const std::string& name, Texture& texture)
{
    for (size_t i = 0; i < std::size(FILTER_NAMES); ++i)
    {
        if (name == FILTER_NAMES[i])
        {
            texture.setFilterMode(static_cast<TextureFilterMode>(i));
            return;
        }
    }
    if (!name.empty())
    {
        JsonField::checkName("textureFilters", name,
                             FILTER_NAMES[static_cast<size_t>(texture.getFilterMode())]);
    }
}

bool pathAllowed(const std::string& path, const char* key, TexturePaths paths)
{
    if (paths == TexturePaths::Any || PathSandbox::isSafeRelativeAsset(path))
    {
        return true;
    }
    JsonField::warn(std::string("unsafe path rejected for ") + key + ": " + path);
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
    const std::string type = JsonField::readOr(j, "type", std::string("PBR"));
    if (type == "BLINN_PHONG")
    {
        mat.setType(MaterialType::BLINN_PHONG);
        mat.setDiffuseColor(JsonField::readVecOr(j, "diffuseColor", glm::vec3(0.8f)));
        mat.setSpecularColor(JsonField::readVecOr(j, "specularColor", glm::vec3(1.0f)));
        applyNumber(j, "shininess", 32.0f, mat, &Material::setShininess, &Material::getShininess);
    }
    else
    {
        JsonField::checkName("type", type, "PBR");
        mat.setType(MaterialType::PBR);
        mat.setAlbedo(JsonField::readVecOr(j, "albedo", glm::vec3(0.8f)));
        applyNumber(j, "metallic", 0.0f, mat, &Material::setMetallic, &Material::getMetallic);
        applyNumber(j, "roughness", 0.5f, mat, &Material::setRoughness, &Material::getRoughness);
        applyNumber(j, "ao", 1.0f, mat, &Material::setAo, &Material::getAo);
        mat.setEmissive(JsonField::readVecOr(j, "emissive", glm::vec3(0.0f)));
        applyNumber(j, "emissiveStrength", 1.0f, mat,
                    &Material::setEmissiveStrength, &Material::getEmissiveStrength);
        applyNumber(j, "clearcoat", 0.0f, mat, &Material::setClearcoat, &Material::getClearcoat);
        applyNumber(j, "clearcoatRoughness", 0.04f, mat,
                    &Material::setClearcoatRoughness, &Material::getClearcoatRoughness);
        applyNumber(j, "uvScale", 1.0f, mat, &Material::setUvScale, &Material::getUvScale);
        applyNumber(j, "subsurfaceStrength", 0.0f, mat,
                    &Material::setSubsurfaceStrength, &Material::getSubsurfaceStrength);
        mat.setSubsurfaceColor(JsonField::readVecOr(j, "subsurfaceColor", glm::vec3(1.0f)));
        applyNumber(j, "subsurfaceThickness", 0.5f, mat,
                    &Material::setSubsurfaceThickness, &Material::getSubsurfaceThickness);
    }

    json filters = json::object();
    if (const auto saved = j.find("textureFilters"); saved != j.end())
    {
        if (saved->is_object())
        {
            filters = *saved;
        }
        else
        {
            JsonField::warnUnusable("textureFilters");
        }
    }

    // Loads read every slot, PBR-only ones included.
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
            const std::string filter = JsonField::readOr(filters, slot.key, std::string());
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

    applyNumber(j, "heightScale", 0.05f, mat, &Material::setHeightScale, &Material::getHeightScale);
    mat.setPomEnabled(JsonField::readOr(j, "pomEnabled", false));
    mat.setStochasticTiling(JsonField::readOr(j, "stochasticTiling", false));

    const std::string alphaStr = JsonField::readOr(j, "alphaMode", std::string("OPAQUE"));
    if (alphaStr == "MASK")       mat.setAlphaMode(AlphaMode::MASK);
    else if (alphaStr == "BLEND") mat.setAlphaMode(AlphaMode::BLEND);
    else
    {
        JsonField::checkName("alphaMode", alphaStr, "OPAQUE");
        mat.setAlphaMode(AlphaMode::OPAQUE);
    }

    applyNumber(j, "alphaCutoff", 0.5f, mat, &Material::setAlphaCutoff, &Material::getAlphaCutoff);
    mat.setDoubleSided(JsonField::readOr(j, "doubleSided", false));
    applyNumber(j, "baseColorAlpha", 1.0f, mat,
                &Material::setBaseColorAlpha, &Material::getBaseColorAlpha);
}

} // namespace MaterialJson
} // namespace Vestige
