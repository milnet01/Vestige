// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file demo_material.h
/// @brief Plain materials for the material demo.
#pragma once

#include "renderer/material.h"
#include "resource/resource_manager.h"

#include <glm/glm.hpp>

#include <memory>
#include <string>

namespace Vestige
{

/// @brief A material of one colour, without textures.
inline std::shared_ptr<Material> makePlainMaterial(ResourceManager& resources,
                                                   const std::string& name,
                                                   const glm::vec3& albedo, float metallic,
                                                   float roughness)
{
    auto material = resources.createMaterial(name);
    material->setType(MaterialType::PBR);
    material->setAlbedo(albedo);
    material->setMetallic(metallic);
    material->setRoughness(roughness);
    return material;
}

} // namespace Vestige
