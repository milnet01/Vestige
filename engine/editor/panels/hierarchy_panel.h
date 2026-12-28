// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file hierarchy_panel.h
/// @brief Scene hierarchy tree panel for the editor.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace Vestige
{

class CommandHistory;
class Scene;
class Entity;
class Selection;

/// @brief Draws a tree view of all entities in the active scene.
class HierarchyPanel
{
public:
    /// @brief Sets the command history for undo support.
    void setCommandHistory(CommandHistory* history);

    /// @brief Draws the hierarchy panel contents (inside an existing ImGui window).
    /// @param scene Active scene (may be nullptr).
    /// @param selection Editor selection state.
    void draw(Scene* scene, Selection& selection);

    /// @brief Returns true if the user confirmed a "Save as Prefab" action.
    bool hasPendingSavePrefab() const { return m_prefabSaveConfirmed; }

    /// @brief Gets the entity ID to save as prefab.
    uint32_t getPendingSavePrefabEntityId() const { return m_pendingSavePrefabId; }

    /// @brief Gets the user-entered prefab name.
    const char* getPendingSavePrefabName() const { return m_prefabNameBuffer; }

    /// @brief Text tag for an entity's state, so state is never shown by colour alone.
    /// Highest-priority state wins: inactive, hidden, light, emissive, mesh.
    /// Returns "" for a plain entity.
    static const char* entityStateTag(bool active, bool visible, bool light,
                                      bool emissive, bool mesh);

    /// @brief Tooltip for the visibility toggle button, given the current state.
    static const char* visibilityTooltip(bool visible);

    /// @brief Tooltip for the lock toggle button, given the current state.
    static const char* lockTooltip(bool locked);

    /// @brief Clears the pending save-as-prefab state (called after processing).
    void clearPendingSavePrefab()
    {
        m_prefabSaveConfirmed = false;
        m_pendingSavePrefabId = 0;
    }

private:
    /// @brief A click in the tree, kept until the next frame.
    struct TreeClick
    {
        uint32_t entityId = 0;  ///< 0 is a click on the empty area.
        bool shift = false;
        bool ctrl = false;
    };

    void applyTreeClick(Scene& scene, Selection& selection);
    void drawEntityNode(Entity& entity, Scene& scene, Selection& selection);
    bool matchesFilter(const Entity& entity) const;
    void collectDescendantIds(const Entity& entity, std::vector<uint32_t>& ids) const;

    // Search filter
    char m_searchBuffer[256] = {};
    /// Lower-cased filter and per-entity match results, rebuilt every frame so
    /// each entity is matched once (a subtree is not re-walked at every level).
    std::string m_filterLower;
    mutable std::unordered_map<uint32_t, bool> m_filterMemo;

    /// Changes the selection at the start of the next frame. The click also
    /// ends any number being typed in another panel, and that panel, drawn
    /// after this one, stores the number this frame in whatever is selected:
    /// selecting at once would store it in the entity just clicked.
    std::optional<TreeClick> m_treeClick;

    // Rename state
    uint32_t m_renamingEntityId = 0;
    char m_renameBuffer[256] = {};
    bool m_renameFocusSet = false;
    bool m_wantOpenRename = false;

    // Deferred actions (processed after tree iteration to avoid modifying during traversal)
    uint32_t m_pendingDeleteId = 0;
    bool m_pendingDeleteSelected = false;
    uint32_t m_pendingDuplicateId = 0;
    uint32_t m_pendingReparentEntityId = 0;
    uint32_t m_pendingReparentTargetId = 0;
    bool m_wantCreateEntity = false;
    uint32_t m_createParentId = 0;
    bool m_wantGroupSelected = false;
    CommandHistory* m_commandHistory = nullptr;

    // Save-as-prefab state (persists across frames while popup is open)
    uint32_t m_pendingSavePrefabId = 0;
    bool m_prefabSaveConfirmed = false;
    char m_prefabNameBuffer[256] = {};
    bool m_wantOpenPrefabSave = false;
    bool m_prefabNameFocusSet = false;

    float m_widestNameEnd = 0.0f;  ///< Where the longest name drawn this frame ends.
    float m_buttonsMinX = 0.0f;    ///< The same of the last frame; the buttons start after it.
};

} // namespace Vestige