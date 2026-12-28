// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file older_2d_scene.cpp
/// @brief older2DSceneWarning implementation.
#include "editor/older_2d_scene.h"

#include "scene/character_controller_2d_component.h"
#include "scene/collider_2d_component.h"
#include "scene/entity.h"
#include "scene/rigid_body_2d_component.h"
#include "scene/scene.h"
#include "scene/sprite_component.h"
#include "scene/tilemap_component.h"
#include "update/update_version.h"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace Vestige
{

namespace
{

using DrawPlace = std::pair<int, int>;  ///< Sorting layer, then order in it.

bool wasSavedBeforeTheChange(std::string_view savedBy)
{
    const Update::Version lastWithout{{0, 1, 78}, ""};
    const std::optional<Update::Version> version = Update::parseVersion(savedBy);
    return !version || !Update::isNewer(*version, lastWithout);
}

/// @brief What the engine now takes into account for a 2D body.
void addBodyChanges(const Entity& entity, std::vector<std::string>& changes)
{
    const auto* rb = entity.getComponent<RigidBody2DComponent>();
    const auto* cc = entity.getComponent<Collider2DComponent>();
    if (!rb || !cc)
    {
        return;
    }
    glm::vec2 scale(1.0f);
    for (const Entity* e = &entity; e != nullptr; e = e->getParent())
    {
        scale *= glm::vec2(e->transform.scale);
    }
    const bool showsMirroring =
        cc->shape == ColliderShape2D::Polygon || cc->shape == ColliderShape2D::EdgeChain;
    if ((showsMirroring ? scale : glm::abs(scale)) != glm::vec2(1.0f))
    {
        changes.emplace_back("scale");
    }
    const RigidBody2DComponent defaults;
    if (rb->categoryBits != defaults.categoryBits || rb->maskBits != defaults.maskBits)
    {
        changes.emplace_back("collision mask");
    }
    if (!rb->isEnabled() || !cc->isEnabled() || !entity.isActiveInScene())
    {
        changes.emplace_back("switched off");
    }
    if (cc->shape == ColliderShape2D::EdgeChain)
    {
        changes.emplace_back("solid from both sides");
    }
    if (entity.hasComponent<CharacterController2DComponent>())
    {
        changes.emplace_back("falls where there is no floor");
    }
}

} // namespace

std::string older2DSceneWarning(const Scene& scene, std::string_view savedBy)
{
    if (!wasSavedBeforeTheChange(savedBy))
    {
        return {};
    }

    std::optional<DrawPlace> frontTilemap;
    scene.forEachEntity([&frontTilemap](const Entity& e)
    {
        if (const auto* map = e.getComponent<TilemapComponent>())
        {
            const DrawPlace place(map->sortingLayer, map->orderInLayer);
            frontTilemap = frontTilemap ? std::max(*frontTilemap, place) : place;
        }
    });

    constexpr std::size_t MOST_NAMES = 20;
    std::size_t found = 0;
    std::string names;
    scene.forEachEntity([&](const Entity& e)
    {
        std::vector<std::string> changes;
        addBodyChanges(e, changes);
        const auto* sprite = e.getComponent<SpriteComponent>();
        if (sprite && frontTilemap
            && DrawPlace(sprite->sortingLayer, sprite->orderInLayer) < *frontTilemap)
        {
            changes.emplace_back("behind a tilemap");
        }
        if (changes.empty() || ++found > MOST_NAMES)
        {
            return;
        }
        names += (names.empty() ? "'" : ", '") + e.getName() + "' (";
        for (std::size_t i = 0; i < changes.size(); ++i)
        {
            names += (i == 0 ? "" : ", ") + changes[i];
        }
        names += ")";
    });
    if (found == 0)
    {
        return {};
    }
    if (found > MOST_NAMES)
    {
        names += " and " + std::to_string(found - MOST_NAMES) + " more";
    }
    return "This 2D scene was saved by an earlier version. The scale, the collision masks and "
           "the switches of an object now count for its body, nothing lies under the floors "
           "you made, and a tilemap draws in its layer. Check: " + names
        + ". Save the scene to stop this message.";
}

} // namespace Vestige
