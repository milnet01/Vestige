// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file file_menu.h
/// @brief File menu for scene save/load, unsaved changes dialog, and dirty tracking.
#pragma once

#include "editor/recent_files.h"
#include "editor/scene_serializer.h"

#include <imgui.h>
#include <imfilebrowser.h>

#include <chrono>
#include <filesystem>
#include <functional>
#include <string>

struct GLFWwindow;

namespace Vestige
{

class AudioMusicPlayer;
class CommandHistory;
class FoliageManager;
class Renderer;
class ResourceManager;
class Scene;
class Selection;
class Terrain;

/// @brief Manages the File menu, save/load dialogs, and unsaved changes tracking.
///
/// Owns the scene file path, dirty flag, and file browser dialogs. The Editor
/// calls drawMenuItems() inside BeginMenu("File"), processShortcuts() once per
/// frame for global Ctrl+N/O/S/Q, and drawDialogs() for file browsers and the
/// unsaved changes modal.
class FileMenu
{
public:
    FileMenu();

    /// @brief Sets the GLFW window handle for title bar updates.
    void setWindow(GLFWwindow* window);

    /// @brief Sets the ResourceManager pointer for scene loading.
    void setResourceManager(ResourceManager* resources);

    /// @brief Sets the CommandHistory for dirty tracking and clear-on-load.
    void setCommandHistory(CommandHistory* history);

    /// @brief Sets the FoliageManager for environment save/load.
    void setFoliageManager(FoliageManager* manager);

    /// @brief Sets the Terrain for terrain save/load.
    void setTerrain(Terrain* terrain);

    /// @brief Sets the streaming-music player (W8) so scene Open / Recent /
    ///        autosave-recover drive per-scene music. Non-owning, nullable.
    void setMusicPlayer(AudioMusicPlayer* player);

    /// @brief Sets the renderer whose fog scenes save and load (3D_E-1063).
    ///        Non-owning, nullable (then scenes carry no fog).
    void setRenderer(Renderer* renderer);

    /// @brief Ticks the auto-save timer. Call once per frame.
    /// Writes an autosave file when the scene is dirty and the interval has elapsed.
    /// @param scene Active scene to serialize.
    void tickAutoSave(const Scene* scene);

    /// @brief Draws File menu items. Call inside ImGui::BeginMenu("File").
    /// @param scene Active scene (for save/load operations).
    /// @param selection Selection to clear on new/open.
    void drawMenuItems(Scene* scene, Selection& selection);

    /// @brief Processes global keyboard shortcuts (Ctrl+N/O/S/Shift+S/Q).
    /// Call once per frame in EDIT mode, before panel-specific shortcuts.
    /// @param scene Active scene.
    /// @param selection Selection to clear on new/open.
    void processShortcuts(Scene* scene, Selection& selection);

    /// @brief Draws file browser dialogs and the unsaved changes modal.
    /// Call once per frame, after all panels.
    /// @param scene Active scene.
    /// @param selection Selection to clear on new/open.
    void drawDialogs(Scene* scene, Selection& selection);

    /// @brief Requests a quit (from window close button or Ctrl+Q).
    /// Shows the unsaved changes modal if dirty; otherwise sets shouldQuit.
    void requestQuit();

    /// @brief Returns true if the application should quit.
    bool shouldQuit() const;

    /// @brief Runs @a action once unsaved changes are dealt with: at once if
    ///        the scene is clean, else after the user saves or discards in the
    ///        Unsaved Changes modal. Cancel drops it. Used by the self-updater
    ///        before it restarts the editor (3D_E-0729).
    void runAfterUnsavedCheck(std::function<void()> action);

    /// @brief Marks the scene as modified (title bar shows *).
    void markDirty();

    /// @brief Marks the scene as clean (after save).
    void markClean();

    /// @brief Returns true if the scene has unsaved changes.
    bool isDirty() const;

    /// @brief Writes an autosave at @a autoSavePath: scene, foliage, terrain
    ///        side files and music through the one scene save path (3D_E-0851).
    ///        Stale terrain side files for the same stem are removed after a
    ///        successful write; a failed write leaves the previous autosave
    ///        untouched.
    static SceneSerializerResult writeAutoSave(
        const Scene& scene,
        const std::filesystem::path& autoSavePath,
        const ResourceManager& resources,
        const FoliageManager* foliage,
        const Terrain* terrain,
        const MusicSceneSettings* music,
        const FogSceneSettings* fog = nullptr);

    /// @brief Removes the autosave file, its `.path` sidecar and its terrain
    ///        side files (`<stem>.heightmap.*.r32`, `<stem>.splatmap.*.splat`).
    static void removeAutoSaveFiles(const std::filesystem::path& autoSavePath);

    /// @brief Keeps an autosave that failed to recover, renamed to
    ///        `<stem>.failed.scene` beside it (replacing an older one), since
    ///        it may be the only copy of the unsaved work (3D_E-1107).
    /// @return The kept file, or empty when the rename failed.
    static std::filesystem::path keepFailedAutoSave(const std::filesystem::path& autoSavePath);

    /// @brief Gets the current scene file path (empty if untitled).
    const std::filesystem::path& getCurrentScenePath() const;

    /// @brief Records @p path as the open scene's file, as opening a scene by
    ///        another route does.
    void setCurrentScenePath(const std::filesystem::path& path);

    /// @brief Forgets the open scene's file and music block. Call it before a
    ///        scene is replaced by a new one (New, a template, the first-run
    ///        wizard), or the next Save writes the new scene over the old file
    ///        (3D_E-1067).
    void clearSceneIdentity();

    /// @brief Updates the GLFW window title to reflect scene name and dirty state.
    /// @param sceneName Scene name to display.
    void updateWindowTitle(const std::string& sceneName);

private:
    /// @brief Action that was pending when the unsaved changes dialog appeared.
    enum class PendingAction
    {
        NONE,
        NEW_SCENE,
        OPEN_SCENE,
        OPEN_RECENT,
        QUIT,
        CALLBACK
    };

    void newScene(Scene* scene, Selection& selection);
    void openScene();
    void openRecentScene(Scene* scene, Selection& selection);
    void saveScene(Scene* scene);
    void saveSceneAs(Scene* scene);
    void handleUnsavedChanges(PendingAction action, Scene* scene, Selection& selection);
    void proceedWithPendingAction(Scene* scene, Selection& selection);
    void handleOpenResult(Scene* scene, Selection& selection);
    void handleSaveResult(Scene* scene, Selection& selection);
    void drawRecentFilesMenu(Scene* scene, Selection& selection);
    void performAutoSave(const Scene& scene);
    void deleteAutoSave();
    void drawRecoveryModal(Scene* scene, Selection& selection);

    /// @brief Returns the autosave file path (~/.config/vestige/autosave.scene).
    static std::filesystem::path getAutoSavePath();

    GLFWwindow* m_window = nullptr;
    ResourceManager* m_resources = nullptr;
    CommandHistory* m_commandHistory = nullptr;
    FoliageManager* m_foliageManager = nullptr;
    Terrain* m_terrain = nullptr;
    AudioMusicPlayer* m_musicPlayer = nullptr;
    Renderer* m_renderer = nullptr;

    /// Captures the renderer's fog into @a storage and returns it, or null
    /// without a renderer.
    const FogSceneSettings* currentFogPtr(FogSceneSettings& storage) const;
    /// Replaces the renderer's fog with a loaded scene's.
    void applyLoadedFog(const FogSceneSettings& fog);

    /// The open scene's music block. Nothing edits it yet, so saving writes back
    /// what was loaded instead of dropping it.
    MusicSceneSettings m_sceneMusic;

    std::filesystem::path m_currentScenePath;
    std::filesystem::path m_pendingRecentPath;
    // Phase 10.9 Slice 12 Ed7: m_isDirty removed; isDirty() now
    // delegates entirely to m_commandHistory->isDirty(), eliminating
    // the dual source-of-truth bug where m_isDirty stuck forever
    // regardless of undo. The "scene loaded — sticky dirty" path is
    // now handled via CommandHistory::markUnsavedChange().
    bool m_shouldQuit = false;

    // File browser dialogs
    ImGui::FileBrowser m_openBrowser;
    ImGui::FileBrowser m_saveBrowser;

    // Unsaved changes modal
    bool m_showUnsavedModal = false;
    PendingAction m_pendingAction = PendingAction::NONE;
    std::function<void()> m_pendingCallback;  ///< For PendingAction::CALLBACK.

    // Recent files
    RecentFiles m_recentFiles;

    // Auto-save
    static constexpr float AUTO_SAVE_INTERVAL = 120.0f;
    std::chrono::steady_clock::time_point m_lastAutoSaveTime;

    // Crash recovery
    bool m_recoveryPending = false;
    bool m_showRecoveryModal = false;
    std::string m_recoveryTimeText;  ///< Autosave timestamp, read once when the dialog opens.
};

} // namespace Vestige
