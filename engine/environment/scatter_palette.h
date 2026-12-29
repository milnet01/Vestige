// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file scatter_palette.h
/// @brief The models painted scatter objects (rocks, debris) are drawn with.
#pragma once

#include "environment/foliage_instance.h"
#include "scene/scene.h"
#include "utils/aabb.h"

#include <glm/glm.hpp>

#include <array>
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

/// @brief The models of each scatter type, and the draw list of the painted objects.
///
/// Scatter objects join the scene's own opaque objects, so they are batched,
/// lit, shadowed and culled like any other, without a renderer of their own.
/// Every distance below is counted in sizes: how many times its own longest
/// side the object is from the camera, so equal steps look alike on screen.
/// TODO: revisit via Formula Workbench (the distances are picked by eye).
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

    /// @brief Sets the models of a type.
    /// @param models The full model first, then ever simpler ones for farther
    ///        away, in the same space. At least one.
    /// @param size The full model's longest side at scale 1, in meters.
    void setType(uint32_t meshIndex, const std::vector<std::shared_ptr<Model>>& models,
                 float size);

    /// @brief Releases the models. Call while the GL context is current.
    void clear();

    /// @brief Adds the scatter objects of @a chunks to a draw list: simpler models
    ///        with distance, no shadow from the far ones, and shrunk away to
    ///        nothing at the draw distance.
    void appendRenderItems(const std::vector<const FoliageChunk*>& chunks,
                           const glm::vec3& cameraPos,
                           std::vector<SceneRenderData::RenderItem>& out) const;

    /// How far the picture reaches. At a 60 degree view, 1080 pixels high, an
    /// object there would be about four pixels tall.
    static constexpr float DRAW_DISTANCE_IN_SIZES = 250.0f;
    /// The part of the draw distance over which an object shrinks away.
    static constexpr float FADE_SHARE = 0.25f;
    /// How far objects cast a shadow.
    static constexpr float SHADOW_DISTANCE_IN_SIZES = 125.0f;
    /// Where the second, third and fourth model take over.
    static constexpr std::array<float, 3> LEVEL_STARTS_IN_SIZES = {5.0f, 15.0f, 50.0f};
    /// Objects smaller than this, in meters, are left out of water reflections
    /// and light probes, whose small pictures cannot show them.
    static constexpr float SMALLEST_IN_REFLECTIONS = 0.5f;

private:
    /// One mesh of a model, placed at scale 1.
    struct Part
    {
        const Mesh* mesh;
        const Material* material;
        glm::mat4 transform;
        AABB bounds;  ///< In the mesh's own space.
    };

    /// One of a type's models.
    struct Level
    {
        std::shared_ptr<Model> model;  ///< Keeps the parts alive.
        std::vector<Part> parts;
    };

    struct Type
    {
        std::vector<Level> levels;  ///< The full model first; empty when not set.
        float size = 0.0f;
    };

    /// @brief A model's meshes with their materials, each placed by @a toSize.
    Level makeLevel(std::shared_ptr<Model> model, const glm::mat4& toSize);

    std::vector<Type> m_types;
    std::unique_ptr<Material> m_plainMaterial;  ///< For a mesh whose file names no material.
    bool m_isLoaded = false;
};

} // namespace Vestige
