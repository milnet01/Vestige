// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file sprite_panel.h
/// @brief SpritePanel — editor UI for inspecting sprite atlases and
/// attaching them to entities (Phase 9F-6).
///
/// Scope is deliberately focused: load a TexturePacker JSON, list its
/// frames, and let the user assign the loaded atlas to the currently
/// selected entity's SpriteComponent. Full slicing / animation-clip
/// authoring is Phase 18 polish.
#pragma once

#include <memory>
#include <string>
#include <vector>

namespace Vestige
{

class CommandHistory;
class ResourceManager;
class Scene;
class Selection;
class SpriteAtlas;

class SpritePanel
{
public:
    SpritePanel() = default;

    /// @brief Toggles the panel's visibility.
    void toggleVisible() { m_visible = !m_visible; }
    bool isVisible() const { return m_visible; }
    void setVisible(bool v) { m_visible = v; }

    /// @brief Draws the panel. Call inside the ImGui frame.
    /// Null @p scene / @p selection are safe — the panel renders as
    /// "no scene" / "no selection" messaging.
    /// @param history Adding a SpriteComponent is an undo step in it; null
    ///        records nothing.
    /// @param resources Loads the atlases and their images; null reads the
    ///        frames only.
    void draw(Scene* scene, Selection* selection, CommandHistory* history = nullptr,
              ResourceManager* resources = nullptr);

    /// @brief Returns the atlas currently loaded in the panel, if any.
    std::shared_ptr<SpriteAtlas> getLoadedAtlas() const { return m_atlas; }

    /// @brief Programmatic load path — bypasses the file dialog so
    /// tests + scripted flows can reach the same post-load state.
    /// @param resources Loads the atlas with its image, from the asset
    ///        folders. Null reads the frames only, so nothing can draw them.
    bool loadAtlasFromPath(const std::string& jsonPath, ResourceManager* resources = nullptr);

private:
    bool m_visible = false;
    std::string m_lastLoadedPath;
    std::string m_lastLoadError;
    std::string m_selectedFrame;
    std::shared_ptr<SpriteAtlas> m_atlas;
    std::vector<std::string> m_frameNames;   ///< m_atlas's frame names, read once at load.
};

} // namespace Vestige
