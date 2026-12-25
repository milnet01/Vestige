// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file play_snapshot.h
/// @brief An in-memory copy of a scene's entities, taken on entering Play and
///        put back on leaving it (3D_E-1367).
#pragma once

#include <nlohmann/json.hpp>

#include <cstdint>
#include <memory>
#include <vector>

namespace Vestige
{

class ResourceManager;
class Scene;
class SpriteAtlas;

/// @brief Copies every entity of a scene, with its id, and puts the copy back.
///
/// The copy is what a scene save writes for entities, plus each entity's id,
/// so undo history and selection, which hold ids, still name the right
/// entities after a restore. Nothing is written to disk.
class PlaySnapshot
{
public:
    /// @brief Copies every entity of @p scene. Replaces an earlier copy.
    /// @return False when serialising fails; then no copy is kept.
    bool capture(const Scene& scene, const ResourceManager& resources);

    /// @brief Empties @p scene and refills it from the copy, then drops the
    ///        copy. Does nothing but drop the copy when @p scene is not the
    ///        scene it was taken from. An entity that fails to load is
    ///        logged and skipped; the rest still come back.
    /// @param[out] skipped Entities (with their children) that failed.
    /// @return True when the copy was put back.
    bool restore(Scene& scene, ResourceManager& resources, int* skipped = nullptr);

    bool hasSnapshot() const { return m_scene != nullptr; }

    void clear();

private:
    /// Compared, never dereferenced: a restore needs the same scene object.
    /// Holding the pointer cannot tell that scene's contents were replaced
    /// meanwhile; PlaySession drops the copy when that happens.
    const Scene* m_scene = nullptr;
    uint32_t m_rootId = 0;
    nlohmann::json m_entities;
    uint32_t m_activeCameraEntityId = 0;
    /// Emptying the scene would unload these; the copy names them by path only.
    std::vector<std::shared_ptr<SpriteAtlas>> m_atlases;
};

} // namespace Vestige
