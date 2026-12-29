// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file scatter_palette.h
/// @brief The models painted scatter objects (rocks, debris) are drawn with.
#pragma once

#include "environment/foliage_instance.h"
#include "scene/scene.h"
#include "utils/aabb.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Vestige
{

class FoliageChunk;
class Material;
class Model;
class ResourceManager;

/// @brief One model per scatter type, and the draw list of the painted objects.
///
/// Scatter objects join the scene's own opaque objects, so they are batched,
/// lit, shadowed and culled like any other, without a renderer of their own.
class ScatterPalette
{
public:
    ScatterPalette();
    ~ScatterPalette();

    /// @brief Loads the models of the four types the Environment panel offers.
    ///        One that is missing is logged, and the first type stands in for it.
    void loadBuiltInTypes(ResourceManager& resources, const std::string& assetPath);

    /// @brief Whether loadBuiltInTypes ran, whatever it found.
    bool isLoaded() const { return m_isLoaded; }

    /// @brief Sets the model of a type.
    /// @param size Its longest side at scale 1, in meters.
    void setType(uint32_t meshIndex, std::shared_ptr<Model> model, float size);

    /// @brief Releases the models. Call while the GL context is current.
    void clear();

    /// @brief Adds the scatter objects of @a chunks to a draw list, leaving out
    ///        those too far away to cover two pixels.
    void appendRenderItems(const std::vector<const FoliageChunk*>& chunks,
                           const glm::vec3& cameraPos,
                           std::vector<SceneRenderData::RenderItem>& out) const;

    /// @brief An object is drawn up to this many times its size away. At a 60
    ///        degree view, 1080 pixels high, it is then about two pixels tall.
    static constexpr float DRAW_DISTANCE_IN_SIZES = 400.0f;

private:
    /// One mesh of a type's model, placed at scale 1.
    struct Part
    {
        const Mesh* mesh;
        const Material* material;
        glm::mat4 transform;
        AABB bounds;  ///< In the mesh's own space.
    };

    struct Type
    {
        std::shared_ptr<Model> model;  ///< Keeps the parts alive; null when not set.
        std::vector<Part> parts;
        float size = 0.0f;
    };

    std::vector<Type> m_types;
    std::unique_ptr<Material> m_plainMaterial;  ///< For a mesh whose file names no material.
    bool m_isLoaded = false;
};

} // namespace Vestige
