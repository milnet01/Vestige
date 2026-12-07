// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file file_menu.cpp
/// @brief File menu implementation — save/load, unsaved changes dialog, auto-save, recent files.
#include "editor/file_menu.h"
#include "editor/command_history.h"
#include "editor/scene_serializer.h"
#include "environment/foliage_manager.h"
#include "environment/terrain.h"
#include "editor/selection.h"
#include "core/logger.h"
#include "resource/resource_manager.h"
#include "scene/scene.h"
#include "utils/atomic_write.h"

#include <imgui.h>
#include <GLFW/glfw3.h>

#include <fstream>
#include <optional>
#include <utility>

#ifdef _WIN32
  #ifndef NOMINMAX
  #define NOMINMAX  // windows.h must not define min and max over std's
  #endif
  #include <windows.h>
#else
  #include <fcntl.h>
  #include <sys/file.h>
  #include <unistd.h>
#endif

namespace Vestige
{

namespace fs = std::filesystem;

FileMenu::FileMenu()
    : m_openBrowser(0)
    , m_saveBrowser(ImGuiFileBrowserFlags_EnterNewFilename
                    | ImGuiFileBrowserFlags_CreateNewDir)
    , m_lastAutoSaveTime(std::chrono::steady_clock::now())
    , m_autoSaveSlot(AutoSaveSlot::claim(RecentFiles::getConfigDir()))
{
    m_openBrowser.SetTitle("Open Scene");
    m_openBrowser.SetTypeFilters({".scene"});

    m_saveBrowser.SetTitle("Save Scene As");
    m_saveBrowser.SetTypeFilters({".scene"});

    // Load recent files from disk
    m_recentFiles.load();

    // Check if a crash recovery file exists
    std::error_code ec;
    if (!getAutoSavePath().empty() && fs::exists(getAutoSavePath(), ec))
    {
        m_recoveryPending = true;
        m_recoveryUnanswered = true;
    }
}

void FileMenu::setWindow(GLFWwindow* window)
{
    m_window = window;
    m_lastWindowTitle.clear();
}

void FileMenu::setResourceManager(ResourceManager* resources)
{
    m_resources = resources;
}

void FileMenu::setCommandHistory(CommandHistory* history)
{
    m_commandHistory = history;
}

void FileMenu::setFoliageManager(FoliageManager* manager)
{
    m_foliageManager = manager;
}

void FileMenu::setTerrain(Terrain* terrain)
{
    m_terrain = terrain;
}

void FileMenu::setMusicPlayer(AudioMusicPlayer* player)
{
    m_musicPlayer = player;
}

// ---------------------------------------------------------------------------
// Menu items
// ---------------------------------------------------------------------------

void FileMenu::drawMenuItems(Scene* scene, Selection& selection)
{
    if (ImGui::MenuItem("New Scene", "Ctrl+N"))
    {
        handleUnsavedChanges(PendingAction::NEW_SCENE, scene, selection);
    }
    if (ImGui::MenuItem("Open Scene...", "Ctrl+O"))
    {
        handleUnsavedChanges(PendingAction::OPEN_SCENE, scene, selection);
    }
    drawRecentFilesMenu(scene, selection);
    ImGui::Separator();
    if (ImGui::MenuItem("Save Scene", "Ctrl+S"))
    {
        saveScene(scene);
    }
    if (ImGui::MenuItem("Save Scene As...", "Ctrl+Shift+S"))
    {
        saveSceneAs(scene);
    }
}

// ---------------------------------------------------------------------------
// Global keyboard shortcuts
// ---------------------------------------------------------------------------

void FileMenu::processShortcuts(Scene* scene, Selection& selection)
{
    // File shortcuts work globally in editor mode (even during text input).
    // Guard against double-trigger from menu items by checking that no popup
    // is open (the unsaved changes modal blocks further shortcut processing).
    if (ImGui::IsPopupOpen("Unsaved Changes"))
    {
        return;
    }

    // Global routes: a focused panel that claims the same keys (the script
    // editor's Ctrl+N/O/S) takes them instead, so they act on its document.
    const ImGuiInputFlags global = ImGuiInputFlags_RouteGlobal;
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_N, global))
    {
        handleUnsavedChanges(PendingAction::NEW_SCENE, scene, selection);
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_O, global))
    {
        handleUnsavedChanges(PendingAction::OPEN_SCENE, scene, selection);
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_S, global))
    {
        saveScene(scene);
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S, global))
    {
        saveSceneAs(scene);
    }
    if (ImGui::Shortcut(ImGuiMod_Ctrl | ImGuiKey_Q, global))
    {
        handleUnsavedChanges(PendingAction::QUIT, scene, selection);
    }
}

// ---------------------------------------------------------------------------
// Dialogs (file browsers + unsaved changes modal)
// ---------------------------------------------------------------------------

void FileMenu::drawDialogs(Scene* scene, Selection& selection)
{
    // --- Crash recovery dialog (shown once on startup if autosave exists) ---
    if (m_recoveryPending && scene && m_resources)
    {
        m_showRecoveryModal = true;
        m_recoveryPending = false;
    }
    drawRecoveryModal(scene, selection);

    // --- File browser: Open ---
    bool openBrowserWasOpen = m_openBrowser.IsOpened();
    m_openBrowser.Display();
    if (m_openBrowser.HasSelected())
    {
        handleOpenResult(scene, selection);
    }
    else if (openBrowserWasOpen && !m_openBrowser.IsOpened())
    {
        // User cancelled the Open dialog — clear pending action
        m_pendingAction = PendingAction::NONE;
    }

    // --- File browser: Save As ---
    bool saveBrowserWasOpen = m_saveBrowser.IsOpened();
    m_saveBrowser.Display();
    if (m_saveBrowser.HasSelected())
    {
        handleSaveResult(scene, selection);
    }
    else if (saveBrowserWasOpen && !m_saveBrowser.IsOpened())
    {
        // User cancelled the Save As dialog — clear pending action so the
        // app can respond to subsequent close/quit requests.
        m_pendingAction = PendingAction::NONE;
    }

    // --- Unsaved changes modal ---
    if (m_showUnsavedModal)
    {
        ImGui::OpenPopup("Unsaved Changes");
        m_showUnsavedModal = false;
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    // Ensure the modal is wide enough for three buttons with spacing
    ImGui::SetNextWindowSizeConstraints(ImVec2(420, 0), ImVec2(FLT_MAX, FLT_MAX));

    if (ImGui::BeginPopupModal("Unsaved Changes", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize
                                | ImGuiWindowFlags_NoMove))
    {
        std::string fileName = m_currentScenePath.empty()
            ? "Untitled Scene"
            : m_currentScenePath.filename().string();

        ImGui::Text("\"%s\" has been modified.", fileName.c_str());
        ImGui::Text("Save changes before closing?");
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        // Buttons: Don't Save | Cancel | [Save] | Save As
        // "Don't Save" left-aligned, rest right-aligned
        float buttonW = 120.0f;
        float spacing = ImGui::GetStyle().ItemSpacing.x;
        bool hasExistingPath = !m_currentScenePath.empty();

        if (ImGui::Button("Don't Save", ImVec2(buttonW, 0)))
        {
            ImGui::CloseCurrentPopup();
            // Stay dirty until the action really replaces the scene: a
            // cancelled Open browser or a failed load must not leave edited
            // work marked clean (3D_E-0853). New, Open and Open Recent each
            // mark clean on success. Quit and the callback path end in an
            // exit, which asks again while dirty, so they clear it here.
            if (m_pendingAction == PendingAction::QUIT
                || m_pendingAction == PendingAction::CALLBACK)
            {
                markClean();
            }
            proceedWithPendingAction(scene, selection);
        }

        ImGui::SameLine();

        // Right-align the remaining buttons
        float rightEdge = ImGui::GetWindowContentRegionMax().x;
        int rightButtonCount = hasExistingPath ? 3 : 2;  // Cancel + [Save] + Save As
        ImGui::SetCursorPosX(rightEdge - static_cast<float>(rightButtonCount) * buttonW
                             - static_cast<float>(rightButtonCount - 1) * spacing);

        if (ImGui::Button("Cancel", ImVec2(buttonW, 0)))
        {
            ImGui::CloseCurrentPopup();
            m_pendingAction = PendingAction::NONE;
        }

        ImGui::SameLine();

        // "Save" only shown when a file path exists (overwrites without prompting)
        if (hasExistingPath)
        {
            if (ImGui::Button("Save", ImVec2(buttonW, 0)))
            {
                ImGui::CloseCurrentPopup();
                saveScene(scene);
                if (!isDirty())
                {
                    proceedWithPendingAction(scene, selection);
                }
                else
                {
                    // The save failed. Drop the pending action, or a later
                    // quit request would be ignored for good.
                    m_pendingAction = PendingAction::NONE;
                }
            }
            ImGui::SameLine();
        }

        if (ImGui::Button("Save As...", ImVec2(buttonW, 0)))
        {
            ImGui::CloseCurrentPopup();
            saveSceneAs(scene);
            // Pending action is preserved — will be processed in
            // handleSaveResult after the file browser completes.
        }

        ImGui::EndPopup();
    }
}

// ---------------------------------------------------------------------------
// Quit
// ---------------------------------------------------------------------------

void FileMenu::requestQuit()
{
    // Avoid re-triggering if already handling a pending action
    if (m_pendingAction != PendingAction::NONE)
    {
        return;
    }

    if (isDirty())
    {
        m_pendingAction = PendingAction::QUIT;
        m_showUnsavedModal = true;

        // Cancel the GLFW close flag so the loop keeps running
        if (m_window)
        {
            glfwSetWindowShouldClose(m_window, GLFW_FALSE);
        }
    }
    else
    {
        quitNow();
    }
}

void FileMenu::quitNow()
{
    if (!m_recoveryUnanswered)
    {
        deleteAutoSave();
    }
    m_shouldQuit = true;
}

bool FileMenu::shouldQuit() const
{
    return m_shouldQuit;
}

// ---------------------------------------------------------------------------
// Dirty state
// ---------------------------------------------------------------------------

void FileMenu::markDirty()
{
    // Phase 10.9 Slice 12 Ed7: forward to CommandHistory's sticky-dirty
    // flag so isDirty() naturally clears on save; pre-Ed7 the
    // FileMenu::m_isDirty flag stuck forever regardless of undo.
    if (m_commandHistory)
    {
        m_commandHistory->markUnsavedChange();
    }
}

void FileMenu::markClean()
{
    if (m_commandHistory)
    {
        m_commandHistory->markSaved();
    }
    // Reset auto-save timer so the next autosave is a full interval after save
    m_lastAutoSaveTime = std::chrono::steady_clock::now();
}

bool FileMenu::isDirty() const
{
    // Phase 10.9 Slice 12 Ed7: single source of truth. CommandHistory
    // tracks both "version differs from save" (real mutations) and
    // "saved version lost" (sticky flag for non-undoable scene loads,
    // set via markUnsavedChange()).
    return m_commandHistory && m_commandHistory->isDirty();
}

// ---------------------------------------------------------------------------
// Scene path
// ---------------------------------------------------------------------------

const std::filesystem::path& FileMenu::getCurrentScenePath() const
{
    return m_currentScenePath;
}

void FileMenu::updateWindowTitle(const std::string& sceneName)
{
    if (!m_window)
    {
        return;
    }

    std::string title;
    if (isDirty())
    {
        title = "*";
    }

    if (m_currentScenePath.empty())
    {
        title += sceneName.empty() ? "Untitled Scene" : sceneName;
    }
    else
    {
        title += m_currentScenePath.filename().string();
    }

    title += " - Vestige";

    if (title == m_lastWindowTitle)
    {
        return;
    }
    m_lastWindowTitle = title;
    glfwSetWindowTitle(m_window, title.c_str());
}

// ---------------------------------------------------------------------------
// Private: action routing
// ---------------------------------------------------------------------------

void FileMenu::handleUnsavedChanges(PendingAction action,
                                     Scene* scene, Selection& selection)
{
    if (isDirty())
    {
        m_pendingAction = action;
        m_showUnsavedModal = true;
    }
    else
    {
        m_pendingAction = action;
        proceedWithPendingAction(scene, selection);
    }
}

void FileMenu::proceedWithPendingAction(Scene* scene, Selection& selection)
{
    PendingAction action = m_pendingAction;
    m_pendingAction = PendingAction::NONE;

    switch (action)
    {
        case PendingAction::NEW_SCENE:
            newScene(scene, selection);
            break;
        case PendingAction::OPEN_SCENE:
            openScene();
            break;
        case PendingAction::OPEN_RECENT:
            openRecentScene(scene, selection);
            break;
        case PendingAction::QUIT:
            quitNow();
            break;
        case PendingAction::CALLBACK:
        {
            auto callback = std::move(m_pendingCallback);
            m_pendingCallback = nullptr;
            if (callback)
            {
                callback();
            }
            break;
        }
        case PendingAction::NONE:
            break;
    }
}

void FileMenu::runAfterUnsavedCheck(std::function<void()> action)
{
    if (m_pendingAction != PendingAction::NONE)
    {
        return;  // another save/open/quit flow is already in progress
    }
    if (!isDirty())
    {
        if (action)
        {
            action();
        }
        return;
    }
    m_pendingCallback = std::move(action);
    m_pendingAction = PendingAction::CALLBACK;
    m_showUnsavedModal = true;
}

// ---------------------------------------------------------------------------
// Private: scene operations
// ---------------------------------------------------------------------------

void FileMenu::setCurrentScenePath(const fs::path& path)
{
    m_currentScenePath = path;
}

void FileMenu::setRenderer(Renderer* renderer)
{
    m_renderer = renderer;
}

const FogSceneSettings* FileMenu::currentFogPtr(FogSceneSettings& storage) const
{
    if (!m_renderer)
    {
        return nullptr;
    }
    storage = captureFogSettings(*m_renderer);
    return &storage;
}

void FileMenu::applyLoadedFog(const FogSceneSettings& fog)
{
    if (m_renderer)
    {
        applyFogSettings(fog, *m_renderer);
    }
}

void FileMenu::clearSceneIdentity()
{
    m_currentScenePath.clear();
    // The replacement brings its own foliage and terrain, or none
    // (3D_E-1108).
    if (m_foliageManager)
    {
        m_foliageManager->clear();
    }
    if (m_terrain && m_terrain->isInitialized())
    {
        m_terrain->shutdown();
    }
    m_sceneMusic = MusicSceneSettings{};
    applyLoadedFog(FogSceneSettings{});  // a new scene starts without fog (3D_E-1063)
    if (m_musicPlayer)
    {
        applyMusicSceneSettings(*m_musicPlayer, m_sceneMusic);  // stops all layers
    }
}

void FileMenu::newScene(Scene* scene, Selection& selection)
{
    if (!scene)
    {
        return;
    }

    Scene::Replacement replacement(*scene);
    scene->setName("Untitled Scene");
    selection.clearSelection();
    // Nothing of the previous scene may survive into the new one, or the
    // next Save would write it out as the new scene's own.
    clearSceneIdentity();
    if (m_commandHistory)
    {
        m_commandHistory->clear();
    }
    markClean();
    deleteAutoSave();
    updateWindowTitle("Untitled Scene");
    Logger::info("New scene created");
}

void FileMenu::openScene()
{
    m_openBrowser.Open();
}

void FileMenu::saveScene(Scene* scene)
{
    if (!scene || !m_resources)
    {
        return;
    }

    if (m_currentScenePath.empty())
    {
        // No path yet — redirect to Save As
        saveSceneAs(scene);
        return;
    }

    FogSceneSettings fogStorage;
    SceneSerializerResult result = SceneSerializer::saveScene(
        *scene, m_currentScenePath, *m_resources, m_foliageManager, m_terrain,
        &m_sceneMusic, currentFogPtr(fogStorage));

    if (result.success)
    {
        markClean();
        deleteAutoSave();
        m_recentFiles.addPath(m_currentScenePath);
        updateWindowTitle(scene->getName());
    }
    else
    {
        Logger::error("Failed to save scene: " + result.errorMessage);
    }
}

void FileMenu::saveSceneAs(Scene* scene)
{
    if (!scene)
    {
        return;
    }

    // Set initial directory from current path
    if (!m_currentScenePath.empty())
    {
        m_saveBrowser.SetPwd(m_currentScenePath.parent_path());
    }

    m_saveBrowser.Open();
}

void FileMenu::handleOpenResult(Scene* scene, Selection& selection)
{
    std::filesystem::path selectedPath = m_openBrowser.GetSelected();
    m_openBrowser.ClearSelected();

    if (!scene || !m_resources || selectedPath.empty())
    {
        return;
    }

    MusicSceneSettings music;
    FogSceneSettings fog;
    SceneSerializerResult result = SceneSerializer::loadScene(
        *scene, selectedPath, *m_resources, m_foliageManager, m_terrain, &music, &fog);

    if (result.success)
    {
        m_sceneMusic = music;
        applyLoadedFog(fog);
        if (m_musicPlayer)
        {
            applyMusicSceneSettings(*m_musicPlayer, music);
        }
        m_currentScenePath = selectedPath;
        selection.clearSelection();
        if (m_commandHistory)
        {
            m_commandHistory->clear();
        }
        markClean();
        deleteAutoSave();
        m_recentFiles.addPath(selectedPath);
        updateWindowTitle(scene->getName());
        Logger::info("Scene loaded: " + selectedPath.string()
                     + " (" + std::to_string(result.entityCount) + " entities)");
    }
    else
    {
        Logger::error("Failed to load scene: " + result.errorMessage);
    }
}

void FileMenu::handleSaveResult(Scene* scene, Selection& selection)
{
    fs::path selectedPath = m_saveBrowser.GetSelected();
    m_saveBrowser.ClearSelected();

    if (!scene || !m_resources || selectedPath.empty())
    {
        return;
    }

    // Ensure .scene extension
    if (selectedPath.extension() != ".scene")
    {
        selectedPath += ".scene";
    }

    const fs::path previousPath = m_currentScenePath;
    const std::string previousName = scene->getName();
    m_currentScenePath = selectedPath;
    scene->setName(selectedPath.stem().u8string());

    FogSceneSettings fogStorage;
    SceneSerializerResult result = SceneSerializer::saveScene(
        *scene, m_currentScenePath, *m_resources, m_foliageManager, m_terrain,
        &m_sceneMusic, currentFogPtr(fogStorage));

    if (result.success)
    {
        markClean();
        deleteAutoSave();
        m_recentFiles.addPath(selectedPath);
        updateWindowTitle(scene->getName());

        // If there was a pending action (e.g. QUIT) that triggered the save,
        // proceed with it now that the save completed.
        if (m_pendingAction != PendingAction::NONE)
        {
            proceedWithPendingAction(scene, selection);
        }
    }
    else
    {
        Logger::error("Failed to save scene: " + result.errorMessage);
        // Keep the old path and name, and drop any pending action so a later
        // quit request is not ignored.
        m_currentScenePath = previousPath;
        scene->setName(previousName);
        m_pendingAction = PendingAction::NONE;
    }
}

// ---------------------------------------------------------------------------
// Recent files submenu
// ---------------------------------------------------------------------------

void FileMenu::drawRecentFilesMenu(Scene* scene, Selection& selection)
{
    const auto& paths = m_recentFiles.getPaths();
    // Opening a scene edits the recent list (it moves or drops the entry), so
    // act on a click only after the loop over that list has finished.
    std::optional<fs::path> clicked;

    if (ImGui::BeginMenu("Recent Scenes", !paths.empty()))
    {
        for (const auto& path : paths)
        {
            std::string displayName = path.filename().string();
            if (ImGui::MenuItem(displayName.c_str()))
            {
                clicked = path;
            }
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("%s", path.string().c_str());
            }
        }
        ImGui::Separator();
        if (ImGui::MenuItem("Clear Recent Files"))
        {
            m_recentFiles.clear();
        }
        ImGui::EndMenu();
    }

    if (clicked)
    {
        m_pendingRecentPath = *clicked;
        handleUnsavedChanges(PendingAction::OPEN_RECENT, scene, selection);
    }
}

void FileMenu::openRecentScene(Scene* scene, Selection& selection)
{
    if (!scene || !m_resources || m_pendingRecentPath.empty())
    {
        return;
    }

    if (!fs::exists(m_pendingRecentPath))
    {
        Logger::warning("Recent file no longer exists: " + m_pendingRecentPath.string());
        m_recentFiles.removePath(m_pendingRecentPath);
        m_pendingRecentPath.clear();
        return;
    }

    MusicSceneSettings music;
    FogSceneSettings fog;
    SceneSerializerResult result = SceneSerializer::loadScene(
        *scene, m_pendingRecentPath, *m_resources, m_foliageManager, m_terrain,
        &music, &fog);

    if (result.success)
    {
        m_sceneMusic = music;
        applyLoadedFog(fog);
        if (m_musicPlayer)
        {
            applyMusicSceneSettings(*m_musicPlayer, music);
        }
        m_currentScenePath = m_pendingRecentPath;
        selection.clearSelection();
        if (m_commandHistory)
        {
            m_commandHistory->clear();
        }
        markClean();
        deleteAutoSave();
        m_recentFiles.addPath(m_pendingRecentPath);
        updateWindowTitle(scene->getName());
        Logger::info("Loaded recent scene: " + m_pendingRecentPath.string()
                     + " (" + std::to_string(result.entityCount) + " entities)");
    }
    else
    {
        Logger::error("Failed to load recent scene: " + result.errorMessage);
    }

    m_pendingRecentPath.clear();
}

// ---------------------------------------------------------------------------
// Auto-save
// ---------------------------------------------------------------------------

void FileMenu::tickAutoSave(const Scene* scene)
{
    auto now = std::chrono::steady_clock::now();

    if (!scene || !m_resources || !isDirty())
    {
        return;
    }

    float elapsed = std::chrono::duration<float>(now - m_lastAutoSaveTime).count();

    if (elapsed >= AUTO_SAVE_INTERVAL)
    {
        performAutoSave(*scene);
        m_lastAutoSaveTime = now;
    }
}

SceneSerializerResult FileMenu::writeAutoSave(
    const Scene& scene,
    const fs::path& autoSavePath,
    const ResourceManager& resources,
    const FoliageManager* foliage,
    const Terrain* terrain,
    const MusicSceneSettings* music,
    const FogSceneSettings* fog)
{
    // The one scene save path: it stages terrain side files first, commits
    // the scene file atomically, then removes the older side files. A failure
    // before the commit leaves the previous autosave as it was.
    SceneSerializerResult result = SceneSerializer::saveScene(
        scene, autoSavePath, resources, foliage, terrain, music, fog);

    // With no terrain, saveScene sweeps nothing; clear any left by an earlier
    // autosave that had terrain.
    if (result.success && !(terrain && terrain->isInitialized()))
    {
        SceneSerializer::garbageCollectEpochFiles(
            autoSavePath.parent_path(), autoSavePath.stem().string(), {}, {});
    }
    return result;
}

fs::path FileMenu::keepFailedAutoSave(const fs::path& autoSavePath)
{
    fs::path kept = autoSavePath;
    kept.replace_extension(".failed.scene");
    std::error_code ec;
    fs::rename(autoSavePath, kept, ec);
    if (ec)
    {
        Logger::warning("Auto-save: could not keep " + autoSavePath.string() + ": " + ec.message());
        return {};
    }
    return kept;
}

void FileMenu::removeAutoSaveFiles(const fs::path& autoSavePath)
{
    std::error_code ec;
    if (fs::exists(autoSavePath))
    {
        fs::remove(autoSavePath, ec);
    }

    // Also remove the sidecar path file
    fs::path pathFile = autoSavePath;
    pathFile.replace_extension(".path");
    if (fs::exists(pathFile))
    {
        fs::remove(pathFile, ec);
    }

    // And the terrain side files the scene file named.
    SceneSerializer::garbageCollectEpochFiles(
        autoSavePath.parent_path(), autoSavePath.stem().string(), {}, {});
}

void FileMenu::performAutoSave(const Scene& scene)
{
    const fs::path autoSavePath = getAutoSavePath();
    if (autoSavePath.empty())
    {
        return;  // Every slot is held by another editor: auto-save is off.
    }

    FogSceneSettings fogStorage;
    SceneSerializerResult saved = writeAutoSave(
        scene, autoSavePath, *m_resources, m_foliageManager, m_terrain, &m_sceneMusic,
        currentFogPtr(fogStorage));
    if (!saved.success)
    {
        Logger::warning("Auto-save: " + saved.errorMessage + " for " + autoSavePath.string());
        return;
    }

    Logger::info("Auto-saved to " + autoSavePath.string());

    // Save the original scene path alongside the autosave so recovery
    // can restore it.
    fs::path pathFile = autoSavePath;
    pathFile.replace_extension(".path");
    const std::string pathPayload = m_currentScenePath.string();
    AtomicWrite::Status ps = AtomicWrite::writeFile(pathFile, pathPayload);
    if (ps != AtomicWrite::Status::Ok)
    {
        Logger::warning(std::string("Auto-save: .path sidecar ")
                        + AtomicWrite::describe(ps) + " for " + pathFile.string());
    }
}

void FileMenu::deleteAutoSave()
{
    const fs::path autoSavePath = getAutoSavePath();
    if (autoSavePath.empty())
    {
        return;
    }
    const bool existed = fs::exists(autoSavePath);
    removeAutoSaveFiles(autoSavePath);
    if (existed && !fs::exists(autoSavePath))
    {
        Logger::info("Deleted autosave file");
    }
}

const fs::path& FileMenu::getAutoSavePath() const
{
    return m_autoSaveSlot.scenePath();
}

// ---------------------------------------------------------------------------
// Auto-save slot (one per running editor)
// ---------------------------------------------------------------------------

namespace
{

enum class SlotLock
{
    TAKEN,        ///< This process now holds the lock.
    BUSY,         ///< Another editor holds it.
    UNAVAILABLE   ///< The lock file could not be opened at all.
};

SlotLock tryLockSlot(const fs::path& lockPath, std::intptr_t& handle)
{
#ifdef _WIN32
    // No sharing: a second open fails while this handle lives, and Windows
    // closes it when the process ends.
    HANDLE h = CreateFileW(lockPath.wstring().c_str(), GENERIC_READ | GENERIC_WRITE,
                           0, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE)
    {
        return GetLastError() == ERROR_SHARING_VIOLATION ? SlotLock::BUSY
                                                          : SlotLock::UNAVAILABLE;
    }
    handle = reinterpret_cast<std::intptr_t>(h);
    return SlotLock::TAKEN;
#else
    // flock locks belong to the open file description, so a second open in
    // the same process is refused too; the kernel drops it on exit.
    const int fd = ::open(lockPath.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
    if (fd < 0)
    {
        return SlotLock::UNAVAILABLE;
    }
    if (::flock(fd, LOCK_EX | LOCK_NB) != 0)
    {
        ::close(fd);
        return SlotLock::BUSY;
    }
    handle = fd;
    return SlotLock::TAKEN;
#endif
}

} // namespace

FileMenu::AutoSaveSlot FileMenu::AutoSaveSlot::claim(const fs::path& dir)
{
    AutoSaveSlot slot;
    std::error_code ec;
    fs::create_directories(dir, ec);
    for (int i = 0; i < MAX_SLOTS; ++i)
    {
        const std::string stem = (i == 0) ? std::string("autosave")
                                          : "autosave-" + std::to_string(i);
        std::intptr_t handle = -1;
        const SlotLock lock = tryLockSlot(dir / (stem + ".lock"), handle);
        if (lock == SlotLock::BUSY)
        {
            continue;
        }
        if (lock == SlotLock::UNAVAILABLE)
        {
            // No lock file possible (a read-only folder): keep the slot
            // unlocked rather than lose auto-save and recovery.
            Logger::warning("Auto-save: could not lock " + (dir / (stem + ".lock")).string()
                            + "; another editor could share this autosave");
        }
        slot.m_lockHandle = handle;
        slot.m_scenePath = dir / (stem + ".scene");
        return slot;
    }
    Logger::warning("Auto-save: every autosave slot in " + dir.string()
                    + " is held by another editor; auto-save is off");
    return slot;
}

FileMenu::AutoSaveSlot::~AutoSaveSlot()
{
    release();
}

FileMenu::AutoSaveSlot::AutoSaveSlot(AutoSaveSlot&& other) noexcept
    : m_scenePath(std::move(other.m_scenePath))
    , m_lockHandle(std::exchange(other.m_lockHandle, -1))
{
    other.m_scenePath.clear();
}

FileMenu::AutoSaveSlot& FileMenu::AutoSaveSlot::operator=(AutoSaveSlot&& other) noexcept
{
    if (this != &other)
    {
        release();
        m_scenePath = std::move(other.m_scenePath);
        other.m_scenePath.clear();
        m_lockHandle = std::exchange(other.m_lockHandle, -1);
    }
    return *this;
}

void FileMenu::AutoSaveSlot::release()
{
    if (m_lockHandle == -1)
    {
        return;
    }
#ifdef _WIN32
    CloseHandle(reinterpret_cast<HANDLE>(m_lockHandle));
#else
    ::close(static_cast<int>(m_lockHandle));
#endif
    m_lockHandle = -1;
}

// ---------------------------------------------------------------------------
// Crash recovery dialog
// ---------------------------------------------------------------------------

void FileMenu::drawRecoveryModal(Scene* scene, Selection& selection)
{
    if (m_showRecoveryModal)
    {
        // Read the autosave's timestamp once, as the dialog opens, not on
        // every frame it stays up (3D_E-0856).
        SceneMetadata meta = SceneSerializer::readMetadata(getAutoSavePath());
        m_recoveryTimeText = meta.modified.empty() ? "unknown time" : meta.modified;
        ImGui::OpenPopup("Recover Auto-Save");
        m_showRecoveryModal = false;
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("Recover Auto-Save", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize
                                | ImGuiWindowFlags_NoMove))
    {
        fs::path autoSavePath = getAutoSavePath();

        ImGui::Text("An auto-save recovery file was found.");
        ImGui::Text("Last modified: %s", m_recoveryTimeText.c_str());
        ImGui::Spacing();
        ImGui::TextWrapped("This may indicate that the application crashed or was "
                           "terminated unexpectedly. Would you like to recover?");
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (ImGui::Button("Recover", ImVec2(120, 0)))
        {
            ImGui::CloseCurrentPopup();
            m_recoveryUnanswered = false;

            if (scene && m_resources)
            {
                MusicSceneSettings music;
                FogSceneSettings fog;
                SceneSerializerResult result = SceneSerializer::loadScene(
                    *scene, autoSavePath, *m_resources, m_foliageManager,
                    m_terrain, &music, &fog);

                if (result.success)
                {
                    m_sceneMusic = music;
                    applyLoadedFog(fog);
                    if (m_musicPlayer)
                    {
                        applyMusicSceneSettings(*m_musicPlayer, music);
                    }
                    // Restore the original scene path from sidecar file
                    m_currentScenePath.clear();
                    fs::path pathFile = autoSavePath;
                    pathFile.replace_extension(".path");
                    if (fs::exists(pathFile))
                    {
                        std::ifstream pathIn(pathFile);
                        std::string originalPath;
                        if (std::getline(pathIn, originalPath) && !originalPath.empty())
                        {
                            m_currentScenePath = originalPath;
                        }
                    }

                    // Fallback: match scene name against recent files
                    if (m_currentScenePath.empty())
                    {
                        std::string sceneName = scene->getName();
                        for (const auto& recentPath : m_recentFiles.getPaths())
                        {
                            if (recentPath.stem().string() == sceneName && fs::exists(recentPath))
                            {
                                m_currentScenePath = recentPath;
                                break;
                            }
                        }
                    }

                    selection.clearSelection();
                    if (m_commandHistory)
                    {
                        m_commandHistory->clear();
                        // Phase 10.9 Slice 12 Ed7: scene was wholesale-
                        // replaced by an autosave recovery; sticky-
                        // dirty so user is prompted to save before
                        // quit. Same path as wizard apply.
                        m_commandHistory->markUnsavedChange();
                    }
                    deleteAutoSave();
                    updateWindowTitle(scene->getName());
                    Logger::info("Recovered auto-save ("
                                 + std::to_string(result.entityCount) + " entities)");
                }
                else
                {
                    const fs::path kept = keepFailedAutoSave(autoSavePath);
                    Logger::error("Failed to recover auto-save: " + result.errorMessage
                                  + (kept.empty() ? std::string()
                                                  : "; the file is kept as " + kept.string()));
                }
            }
        }

        ImGui::SameLine();

        if (ImGui::Button("Discard", ImVec2(120, 0)))
        {
            ImGui::CloseCurrentPopup();
            m_recoveryUnanswered = false;
            deleteAutoSave();
            Logger::info("Discarded auto-save recovery file");
        }

        ImGui::EndPopup();
    }
}

} // namespace Vestige
