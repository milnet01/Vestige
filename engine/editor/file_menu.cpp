// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file file_menu.cpp
/// @brief File menu implementation — save/load, unsaved changes dialog, auto-save, recent files.
#include "editor/file_menu.h"
#include "editor/command_history.h"
#include "editor/dialog_layout.h"
#include "editor/root_popup.h"
#include "editor/scene_serializer.h"
#include "environment/foliage_manager.h"
#include "environment/terrain.h"
#include "editor/selection.h"
#include "core/logger.h"
#include "resource/resource_manager.h"
#include "scene/scene.h"
#include "utils/atomic_write.h"

#include <imgui.h>
#include <imgui_internal.h>  // GetTopMostPopupModal
#include <GLFW/glfw3.h>

#include <algorithm>
#include <chrono>
#include <exception>
#include <fstream>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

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

namespace
{

/// In the file name of a kept copy, between its slot's name and a number:
/// "autosave-1-discarded-2.scene".
constexpr const char* DISCARDED_MARK = "-discarded";

/// True for a time as scene files hold it, such as 2026-12-28T19:27:48Z. Two of
/// them compare as text.
bool isTimestamp(const std::string& text)
{
    constexpr std::string_view FORM = "0000-00-00T00:00:00Z";
    return text.size() == FORM.size()
        && std::equal(text.begin(), text.end(), FORM.begin(), [](char c, char form)
                      { return form == '0' ? c >= '0' && c <= '9' : c == form; });
}

}  // namespace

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
        m_recoveryUnanswered = isAutoSaveToOffer();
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
    if (ImGui::IsWindowAppearing())
    {
        m_canOpenDiscarded = hasDiscardedWork();  // reads the disk
    }
    if (ImGui::MenuItem("Open Last Discarded Work", nullptr, false, m_canOpenDiscarded))
    {
        handleUnsavedChanges(PendingAction::OPEN_DISCARDED, scene, selection);
    }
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

namespace
{
/// The window's X asks for the same thing as Ctrl+Q.
constexpr ImGuiKeyChord QUIT_SHORTCUT = ImGuiMod_Ctrl | ImGuiKey_Q;

bool isTextBeingTyped()
{
    return ImGui::GetCurrentContext()
        && ImGui::GetInputTextState(ImGui::GetActiveID()) != nullptr;
}

}  // namespace

bool FileMenu::isQuitShortcutPressed()
{
    return ImGui::Shortcut(QUIT_SHORTCUT, ImGuiInputFlags_RouteGlobal);
}

ImGuiKeyChord FileMenu::pressedShortcut()
{
    // Global routes: a focused panel that claims the same keys (the script
    // editor's Ctrl+N/O/S) takes them instead, so they act on its document.
    // Every route is claimed every frame, or its key does nothing in the next.
    ImGuiKeyChord pressed = 0;
    for (const ImGuiKeyChord chord : {ImGuiMod_Ctrl | ImGuiKey_N,
                                      ImGuiMod_Ctrl | ImGuiKey_O,
                                      ImGuiMod_Ctrl | ImGuiKey_S,
                                      ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S,
                                      QUIT_SHORTCUT})
    {
        if (ImGui::Shortcut(chord, ImGuiInputFlags_RouteGlobal))
        {
            pressed = chord;
        }
    }
    return pressed;
}

void FileMenu::runShortcut(ImGuiKeyChord chord, Scene* scene, Selection& selection)
{
    switch (chord)
    {
        case ImGuiMod_Ctrl | ImGuiKey_N:
            handleUnsavedChanges(PendingAction::NEW_SCENE, scene, selection);
            break;
        case ImGuiMod_Ctrl | ImGuiKey_O:
            handleUnsavedChanges(PendingAction::OPEN_SCENE, scene, selection);
            break;
        case ImGuiMod_Ctrl | ImGuiKey_S:
            saveScene(scene);
            break;
        case ImGuiMod_Ctrl | ImGuiMod_Shift | ImGuiKey_S:
            saveSceneAs(scene);
            break;
        case QUIT_SHORTCUT:
            requestQuit();
            break;
        default:
            break;
    }
}

void FileMenu::processShortcuts(Scene* scene, Selection& selection)
{
    // File shortcuts work globally in editor mode (even during text input).
    // Not while a modal is deciding, nor before the recovery offer is answered:
    // New, Open and Save would pull the scene out from under it. One already
    // waiting still runs: it was allowed when it was asked for.
    if (!m_recoveryUnanswered && !ImGui::GetTopMostPopupModal())
    {
        const ImGuiKeyChord pressed = pressedShortcut();
        if (m_waitingShortcut == 0)
        {
            m_waitingShortcut = pressed;
        }
    }
    if (m_waitingShortcut == 0)
    {
        return;
    }

    if (isTextBeingTyped())
    {
        ImGui::ClearActiveID();  // the field stores its value when drawn below
        return;
    }
    runShortcut(std::exchange(m_waitingShortcut, 0), scene, selection);
}

// ---------------------------------------------------------------------------
// Dialogs (file browsers + unsaved changes modal)
// ---------------------------------------------------------------------------

void FileMenu::drawDialogs(Scene* scene, Selection& selection)
{
    // --- Crash recovery dialog (until it is answered) ---
    drawRecoveryModal(scene, selection);
    drawLoadProblemModal();

    // --- File browser: Open ---
    bool openBrowserWasOpen = m_openBrowser.IsOpened();
    // The browser tells of its closing a frame late, when Unsaved Changes may
    // already be up for a window close and need the pending action.
    const bool isAskingUnsaved = ImGui::IsPopupOpen("Unsaved Changes");
    fitFileBrowser(m_openBrowser);
    closeFileBrowserOnEscape(m_openBrowser);
    m_openBrowser.Display();
    if (m_openBrowser.HasSelected())
    {
        handleOpenResult(scene, selection);
    }
    else if (openBrowserWasOpen && !m_openBrowser.IsOpened() && !isAskingUnsaved)
    {
        dropPendingAction();  // the user cancelled Open
    }

    // --- File browser: Save As ---
    bool saveBrowserWasOpen = m_saveBrowser.IsOpened();
    fitFileBrowser(m_saveBrowser);
    closeFileBrowserOnEscape(m_saveBrowser);
    m_saveBrowser.Display();
    if (m_saveBrowser.HasSelected())
    {
        handleSaveResult(scene, selection);
    }
    else if (saveBrowserWasOpen && !m_saveBrowser.IsOpened() && !isAskingUnsaved)
    {
        dropPendingAction();  // the user cancelled Save As
    }
    drawReplaceModal(scene, selection);

    // --- Unsaved changes modal ---
    openRootPopupWhenFree("Unsaved Changes", m_showUnsavedModal);

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    ImGui::SetNextWindowSizeConstraints(dialogSize(420.0f, 0.0f), ImVec2(FLT_MAX, FLT_MAX));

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

        // Buttons: Don't Save | Cancel | [Save] | Save As. Each follows the
        // last, so the box grows to hold them: a place worked out from the
        // box's own width put Cancel over Don't Save (3D_E-1795).
        const float buttonW = 120.0f;
        const bool hasExistingPath = !m_currentScenePath.empty();

        if (fittedButton("Don't Save", buttonW))
        {
            ImGui::CloseCurrentPopup();
            discardUnsavedChanges(scene, selection);
        }
        ImGui::SetItemTooltip("File > Open Last Discarded Work brings this work back,\n"
                              "until you save it there or discard other work.");

        // A wide gap keeps the one button that loses work apart from the rest.
        sameLineInBox(fittedButtonWidth("Cancel", buttonW), ImGui::GetFontSize() * 2.0f);

        if (cancelButton("Cancel", buttonW))
        {
            ImGui::CloseCurrentPopup();
            m_pendingAction = PendingAction::NONE;
        }

        // "Save" only shown when a file path exists (overwrites without prompting)
        if (hasExistingPath)
        {
            sameLineInBox(fittedButtonWidth("Save", buttonW));
            if (fittedButton("Save", buttonW))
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
        }

        sameLineInBox(fittedButtonWidth("Save As...", buttonW));
        if (fittedButton("Save As...", buttonW))
        {
            ImGui::CloseCurrentPopup();
            saveSceneAs(scene);
            // Pending action is preserved — will be processed in
            // handleSaveResult after the file browser completes.
        }

        ImGui::EndPopup();
    }
    drawUnkeptWorkModal();
}

// ---------------------------------------------------------------------------
// Quit
// ---------------------------------------------------------------------------

void FileMenu::requestQuit()
{
    // Avoid re-triggering if already handling a pending action
    if (m_pendingAction != PendingAction::NONE || m_replaceWithoutCopy)
    {
        return;
    }

    if (isTextBeingTyped())
    {
        // What is being typed may be the only unsaved change.
        m_waitingShortcut = QUIT_SHORTCUT;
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
    deleteAutoSave();
    m_shouldQuit = true;
}

void FileMenu::quitForUpdate()
{
    quitNow();
}

void FileMenu::discardUnsavedChanges(Scene* scene, Selection& selection)
{
    // Stay dirty until the action really replaces the scene: a cancelled Open
    // browser, a failed load or a failed update must not leave edited work
    // marked clean (3D_E-0853). Each marks clean itself on success.
    proceedWithPendingAction(scene, selection);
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

void FileMenu::dropPendingAction()
{
    // The window's X, pressed while the cancelled dialog was open, still waits
    // to ask about the unsaved work; its answer needs the action.
    if (!m_showUnsavedModal)
    {
        m_pendingAction = PendingAction::NONE;
    }
}

void FileMenu::proceedWithPendingAction(Scene* scene, Selection& selection)
{
    PendingAction action = m_pendingAction;
    m_pendingAction = PendingAction::NONE;
    m_showUnsavedModal = false;  // answered, or saved before it could be asked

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
        case PendingAction::OPEN_DISCARDED:
            openDiscardedWork(scene, selection);
            break;
        case PendingAction::QUIT:
            giveUpWork(scene, [this]()
            {
                markClean();  // or the exit would ask again
                quitNow();
                return true;
            });
            break;
        case PendingAction::RUN_CALLBACK:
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
    m_pendingAction = PendingAction::RUN_CALLBACK;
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

const ColorLookSceneSettings* FileMenu::currentLookPtr(ColorLookSceneSettings& storage) const
{
    if (!m_renderer)
    {
        return nullptr;
    }
    storage = captureColorLook(*m_renderer);
    return &storage;
}

void FileMenu::markIfColorLookChanged(const ColorLookSceneSettings& before)
{
    if (m_renderer && captureColorLook(*m_renderer) != before)
    {
        markDirty();
    }
}

void FileMenu::applyLoadedLook(const ColorLookSceneSettings& look)
{
    if (m_renderer)
    {
        addLoadProblem(applyColorLook(look, *m_renderer));
    }
}

void FileMenu::clearSceneIdentity()
{
    m_currentScenePath.clear();
    m_openedCopy = {};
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
    applyLoadedLook(ColorLookSceneSettings{});  // and without a loaded colour look
    if (m_musicPlayer)
    {
        applyMusicSceneSettings(*m_musicPlayer, m_sceneMusic);  // stops all layers
    }
}

void FileMenu::newScene(Scene* scene, Selection& selection)
{
    if (scene)
    {
        giveUpWork(scene, [this, scene, &selection]()
        {
            startNewScene(*scene, selection);
            return true;
        });
    }
}

void FileMenu::startNewScene(Scene& scene, Selection& selection)
{
    Scene::Replacement replacement(scene);
    scene.setName("Untitled Scene");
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
    ColorLookSceneSettings lookStorage;
    SceneSerializerResult result = SceneSerializer::saveScene(
        *scene, m_currentScenePath, *m_resources, m_foliageManager, m_terrain,
        &m_sceneMusic, currentFogPtr(fogStorage), currentLookPtr(lookStorage));

    if (result.success)
    {
        scene->setSourcePath(m_currentScenePath.string());
        markClean();
        dropCopiesOfSavedWork(result);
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
    const std::filesystem::path selectedPath = m_openBrowser.GetSelected();
    m_openBrowser.ClearSelected();
    openSceneFile(scene, selection, selectedPath);
}

void FileMenu::openSceneFile(Scene* scene, Selection& selection, const fs::path& path)
{
    if (scene && m_resources && !path.empty())
    {
        giveUpWork(scene, [this, scene, &selection, path]()
                   { return loadSceneFile(*scene, selection, path); });
    }
}

bool FileMenu::loadSceneFile(Scene& scene, Selection& selection, const fs::path& path)
{
    MusicSceneSettings music;
    FogSceneSettings fog;
    ColorLookSceneSettings look;
    SceneSerializerResult result = SceneSerializer::loadScene(
        scene, path, *m_resources, m_foliageManager, m_terrain, &music, &fog, &look);
    reportLoad(path, result);

    if (!result.success)
    {
        Logger::error("Failed to load scene: " + result.errorMessage);
        return false;
    }

    applyLoadedFog(fog);
    applyLoadedLook(look);
    if (m_musicPlayer)
    {
        applyMusicSceneSettings(*m_musicPlayer, music);
    }
    selection.clearSelection();
    sceneOpened(scene, path, music);
    deleteAutoSave();
    Logger::info("Scene loaded: " + path.string()
                 + " (" + std::to_string(result.entityCount) + " entities)");
    return true;
}

void FileMenu::sceneOpened(Scene& scene, const fs::path& path, const MusicSceneSettings& music)
{
    m_sceneMusic = music;
    m_currentScenePath = path;
    m_openedCopy = {};
    scene.setSourcePath(path.string());
    if (m_commandHistory)
    {
        m_commandHistory->clear();
    }
    markClean();
    m_recentFiles.addPath(path);
    updateWindowTitle(scene.getName());
}

void FileMenu::handleSaveResult(Scene* scene, Selection& selection)
{
    const fs::path selectedPath = m_saveBrowser.GetSelected();
    m_saveBrowser.ClearSelected();
    chooseSavePath(scene, selection, selectedPath);
}

static fs::path withSceneExtension(fs::path path)
{
    if (path.extension() != ".scene")
    {
        path += ".scene";
    }
    return path;
}

void FileMenu::chooseSavePath(Scene* scene, Selection& selection, const fs::path& chosen)
{
    if (chosen.empty())
    {
        return;
    }
    const fs::path path = withSceneExtension(chosen);
    std::error_code ec;
    if (fs::exists(path, ec) && !fs::equivalent(path, m_currentScenePath, ec))
    {
        m_replacePath = path;
        m_showReplaceModal = true;
        return;
    }
    saveSceneTo(scene, selection, path);
}

void FileMenu::confirmReplace(Scene* scene, Selection& selection)
{
    const fs::path path = std::move(m_replacePath);
    m_replacePath.clear();
    saveSceneTo(scene, selection, path);
}

void FileMenu::cancelReplace()
{
    m_replacePath.clear();
    dropPendingAction();  // as when the Save As browser is cancelled
}

void FileMenu::drawReplaceModal(Scene* scene, Selection& selection)
{
    openRootPopupWhenFree("Replace Scene", m_showReplaceModal);

    const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Replace Scene", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove))
    {
        ImGui::Text("\"%s\" already exists.", m_replacePath.filename().string().c_str());
        ImGui::Text("Replacing it removes the scene that is in it now.");
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        if (fittedButton("Replace", 120.0f))
        {
            ImGui::CloseCurrentPopup();
            confirmReplace(scene, selection);
        }
        sameLineInBox(fittedButtonWidth("Cancel", 120.0f));
        if (cancelButton("Cancel", 120.0f))
        {
            ImGui::CloseCurrentPopup();
            cancelReplace();
        }
        ImGui::EndPopup();
    }
}

void FileMenu::saveSceneTo(Scene* scene, Selection& selection, fs::path selectedPath)
{
    if (!scene || !m_resources || selectedPath.empty())
    {
        return;
    }

    selectedPath = withSceneExtension(std::move(selectedPath));

    const fs::path previousPath = m_currentScenePath;
    const std::string previousName = scene->getName();
    m_currentScenePath = selectedPath;
    scene->setName(selectedPath.stem().u8string());

    FogSceneSettings fogStorage;
    ColorLookSceneSettings lookStorage;
    SceneSerializerResult result = SceneSerializer::saveScene(
        *scene, m_currentScenePath, *m_resources, m_foliageManager, m_terrain,
        &m_sceneMusic, currentFogPtr(fogStorage), currentLookPtr(lookStorage));

    if (result.success)
    {
        scene->setSourcePath(m_currentScenePath.string());
        markClean();
        dropCopiesOfSavedWork(result);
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
        dropPendingAction();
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

    openSceneFile(scene, selection, m_pendingRecentPath);
    m_pendingRecentPath.clear();
}

// ---------------------------------------------------------------------------
// Auto-save
// ---------------------------------------------------------------------------

void FileMenu::tickAutoSave(const Scene* scene)
{
    auto now = std::chrono::steady_clock::now();

    // While one autosave is being written the next one waits, and then saves
    // the scene as it is at that time.
    if (!scene || !m_resources || !isDirty() || isAutoSaving())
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
    const FogSceneSettings* fog,
    const ColorLookSceneSettings* look)
{
    const auto snapshot =
        SceneSerializer::takeSnapshot(scene, resources, foliage, terrain, music, fog, look);
    return writeAutoSaveSnapshot(*snapshot, autoSavePath);
}

SceneSerializerResult FileMenu::writeAutoSaveSnapshot(SceneSerializer::Snapshot& snapshot,
                                                      const fs::path& autoSavePath)
{
    // The one scene save path: it stages terrain side files first, commits
    // the scene file atomically, then removes the older side files. A failure
    // before the commit leaves the previous autosave as it was.
    const SceneSerializerResult result = SceneSerializer::writeSnapshot(snapshot, autoSavePath);

    // Without terrain that sweeps nothing; clear any side files left by an
    // earlier autosave that had terrain.
    if (result.success && result.isDurable && !SceneSerializer::hasTerrain(snapshot))
    {
        SceneSerializer::garbageCollectEpochFiles(
            autoSavePath.parent_path(), autoSavePath.stem().string(), {}, {});
    }
    return result;
}

fs::path FileMenu::keepAutoSaveCopy(const fs::path& autoSavePath)
{
    const std::string stem = autoSavePath.stem().string();
    const fs::path parent = autoSavePath.parent_path();
    std::error_code ec;

    // A new folder each time: an older copy may still be the only one.
    fs::path folder;
    for (int number = 1; folder.empty() && !ec; ++number)
    {
        const fs::path candidate =
            parent / (stem + ".failed" + (number > 1 ? "-" + std::to_string(number) : ""));
        if (fs::create_directory(candidate, ec))
        {
            folder = candidate;
        }
    }

    // Every file under its own name, so the scene still finds its terrain side
    // files without having to be readable here. The autosave's clean-up does
    // not look inside the folder (3D_E-1478).
    std::vector<fs::path> files{autoSavePath};
    if (!ec)
    {
        for (fs::directory_iterator it(parent, ec), end; !ec && it != end; it.increment(ec))
        {
            const std::string name = it->path().filename().string();
            if (name == stem + ".path" || name.rfind(stem + ".heightmap.", 0) == 0
                || name.rfind(stem + ".splatmap.", 0) == 0)
            {
                files.push_back(it->path());
            }
        }
    }
    for (size_t i = 0; i < files.size() && !ec; ++i)
    {
        fs::copy_file(files[i], folder / files[i].filename(), ec);
    }
    if (ec)
    {
        Logger::warning("Auto-save: could not copy " + autoSavePath.string() + ": "
                        + ec.message());
        if (!folder.empty())
        {
            fs::remove_all(folder, ec);  // part of a copy, and the original stays
        }
        return {};
    }
    return folder / autoSavePath.filename();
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

std::shared_ptr<SceneSerializer::Snapshot> FileMenu::takeSnapshot(const Scene& scene) const
{
    if (!m_resources)
    {
        return nullptr;
    }
    FogSceneSettings fogStorage;
    ColorLookSceneSettings lookStorage;
    return SceneSerializer::takeSnapshot(scene, *m_resources, m_foliageManager, m_terrain,
                                         &m_sceneMusic, currentFogPtr(fogStorage),
                                         currentLookPtr(lookStorage));
}

void FileMenu::performAutoSave(const Scene& scene)
{
    const fs::path autoSavePath = getAutoSavePath();
    if (autoSavePath.empty() || !m_resources)
    {
        return;  // Every slot is held by another editor: auto-save is off.
    }
    if (m_recoveryUnanswered || m_autoSaveHeld)
    {
        return;  // It would write over the only copy of earlier work.
    }

    waitForAutoSave();
    Logger::debug("Auto-save: started");
    try
    {
        auto snapshot = takeSnapshot(scene);

        // Turning the snapshot into text and waiting for the disk take most of
        // the time, so they run beside the editor. The job holds copies only.
        m_autoSaveJob = std::async(std::launch::async,
            [snapshot = std::move(snapshot), autoSavePath,
             scenePath = m_currentScenePath]() mutable
            {
                // Out of the job, which m_autoSaveJob keeps until the next
                // autosave, so the copy of the scene is freed once written.
                const auto content = std::move(snapshot);
                try
                {
                    writeAutoSaveFiles(*content, autoSavePath, scenePath);
                }
                catch (const std::exception& e)
                {
                    Logger::warning(std::string("Auto-save failed: ") + e.what());
                }
            });
    }
    catch (const std::exception& e)
    {
        // No memory for the copy, or no thread: an optional save must not end
        // the editor. The next interval tries again.
        Logger::warning(std::string("Auto-save skipped: ") + e.what());
    }
}

void FileMenu::writeAutoSaveFiles(SceneSerializer::Snapshot& snapshot,
                                  const fs::path& autoSavePath, const fs::path& scenePath)
{
    const SceneSerializerResult saved = writeAutoSaveSnapshot(snapshot, autoSavePath);
    if (!saved.success)
    {
        Logger::warning("Auto-save: " + saved.errorMessage + " for " + autoSavePath.string());
        return;
    }

    Logger::info("Auto-saved to " + autoSavePath.string());

    writeScenePathOf(autoSavePath, scenePath);
}

void FileMenu::writeScenePathOf(const fs::path& autoSavePath, const fs::path& scenePath)
{
    fs::path pathFile = autoSavePath;
    pathFile.replace_extension(".path");
    const AtomicWrite::Status ps = AtomicWrite::writeFile(pathFile, scenePath.string());
    if (!AtomicWrite::wasWritten(ps))
    {
        Logger::warning(std::string("Auto-save: .path sidecar ")
                        + AtomicWrite::describe(ps) + " for " + pathFile.string());
    }
}

bool FileMenu::isAutoSaving() const
{
    return m_autoSaveJob.valid()
        && m_autoSaveJob.wait_for(std::chrono::seconds(0)) != std::future_status::ready;
}

void FileMenu::waitForAutoSave()
{
    if (m_autoSaveJob.valid())
    {
        m_autoSaveJob.wait();
    }
}

void FileMenu::dropCopiesOfSavedWork(const SceneSerializerResult& saved)
{
    const bool wasAtRisk = std::exchange(m_savedWorkAtRisk, !saved.isDurable);
    if (!saved.isDurable && !wasAtRisk)
    {
        nameSceneOfAutoSave();
    }
    if (saved.isDurable)
    {
        deleteAutoSave();
        removeDiscardedCopy(std::exchange(m_openedCopy, {}));
    }
}

void FileMenu::nameSceneOfAutoSave()
{
    waitForAutoSave();
    std::error_code ec;
    if (!getAutoSavePath().empty() && !m_recoveryUnanswered && !m_autoSaveHeld
        && fs::exists(getAutoSavePath(), ec))
    {
        writeScenePathOf(getAutoSavePath(), m_currentScenePath);
    }
}

void FileMenu::deleteAutoSave()
{
    waitForAutoSave();  // or it would write the file again after the delete
    const fs::path autoSavePath = getAutoSavePath();
    // Every delete goes through here: a file still on offer is kept, and so is
    // one that could not be copied, or that a power cut could make the only one.
    if (autoSavePath.empty() || m_recoveryUnanswered || m_autoSaveHeld || m_savedWorkAtRisk)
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

// ---------------------------------------------------------------------------
// The last discarded work
// ---------------------------------------------------------------------------

std::vector<FileMenu::DiscardedCopy> FileMenu::listDiscardedCopies()
{
    std::vector<DiscardedCopy> copies;
    std::error_code ec;
    for (fs::directory_iterator it(RecentFiles::getConfigDir(), ec), end; !ec && it != end;
         it.increment(ec))
    {
        const std::string name = it->path().filename().u8string();
        if (name.rfind("autosave", 0) != 0 || name.find(DISCARDED_MARK) == std::string::npos
            || it->path().extension() != ".scene")
        {
            continue;
        }
        std::error_code timeError;
        const fs::file_time_type time = fs::last_write_time(it->path(), timeError);
        if (!timeError)
        {
            copies.push_back({it->path(), time});
        }
    }
    std::sort(copies.begin(), copies.end(),
              [](const DiscardedCopy& a, const DiscardedCopy& b) { return a.time > b.time; });
    return copies;
}

fs::path FileMenu::slotOf(const DiscardedCopy& copy)
{
    const std::string name = copy.path.filename().u8string();
    return copy.path.parent_path() / (name.substr(0, name.find(DISCARDED_MARK)) + ".scene");
}

bool FileMenu::isSlotFree(const DiscardedCopy& copy) const
{
    // A slot claimed here is let go at once.
    return slotOf(copy) == getAutoSavePath() || AutoSaveSlot::tryClaim(slotOf(copy)).has_value();
}

std::optional<FileMenu::DiscardedCopy> FileMenu::findDiscardedCopy() const
{
    for (const DiscardedCopy& copy : listDiscardedCopies())
    {
        if (isSlotFree(copy))
        {
            return copy;
        }
    }
    return std::nullopt;
}

bool FileMenu::hasDiscardedWork() const
{
    return findDiscardedCopy().has_value();
}

fs::path FileMenu::writeDiscardedCopy(const Scene& scene, std::string& problem,
                                      bool& isDurable) const
{
    const fs::path& autoSavePath = getAutoSavePath();
    if (autoSavePath.empty())
    {
        problem = "Too many Vestige editors are running at once.";
        return {};
    }
    // Under a name of its own, so the older copy stays until this one counts.
    fs::path path;
    std::error_code ec;
    for (int number = 1; path.empty(); ++number)
    {
        const fs::path candidate = autoSavePath.parent_path()
            / (autoSavePath.stem().string() + DISCARDED_MARK
               + (number > 1 ? "-" + std::to_string(number) : "") + ".scene");
        if (!fs::exists(candidate, ec))
        {
            path = candidate;
        }
    }
    try
    {
        const auto snapshot = takeSnapshot(scene);
        if (!snapshot)
        {
            problem = "The editor is not ready to write scenes.";
            return {};
        }
        const SceneSerializerResult saved = writeAutoSaveSnapshot(*snapshot, path);
        if (saved.success)
        {
            isDurable = saved.isDurable;
            return path;
        }
        problem = saved.errorMessage;
    }
    catch (const std::exception& e)
    {
        problem = e.what();
    }
    problem = "Vestige could not write to this folder. The disk may be full.\n"
        + autoSavePath.parent_path().string() + "\n(" + problem + ")";
    return {};
}

void FileMenu::giveUpWork(const Scene* scene, std::function<bool()> replace)
{
    fs::path kept;
    bool isKeptDurable = false;
    if (scene && isDirty())
    {
        kept = writeDiscardedCopy(*scene, m_unkeptReason, isKeptDurable);
        if (kept.empty())
        {
            Logger::warning("The unsaved work could not be kept as a copy: " + m_unkeptReason);
            m_replaceWithoutCopy = std::move(replace);
            m_showUnkeptModal = true;
            return;
        }
    }

    const bool wasAtRisk = m_savedWorkAtRisk;
    if (!kept.empty() && !isKeptDurable)
    {
        m_savedWorkAtRisk = true;  // before replace(), which deletes the autosave
    }

    const DiscardedCopy givenUp = std::exchange(m_openedCopy, {});
    const bool isReplaced = replace();
    if (!isReplaced)
    {
        m_openedCopy = givenUp;
        m_savedWorkAtRisk = wasAtRisk;
    }
    if (kept.empty())
    {
        return;
    }
    if (!isReplaced)
    {
        removeAutoSaveFiles(kept);
        return;
    }
    Logger::info("Kept the discarded work as " + kept.string());
    // The new copy takes the place of the older ones: this editor's own, and
    // the one that the work given up began as. While a power cut could still
    // undo the new copy, that one and the newest of this editor's own stay.
    if (isKeptDurable && givenUp.path != m_openedCopy.path)
    {
        removeDiscardedCopy(givenUp);
    }
    bool isFallbackKept = isKeptDurable;
    for (const DiscardedCopy& older : listDiscardedCopies())  // newest first
    {
        if (slotOf(older) != getAutoSavePath() || older.path == kept
            || older.path == m_openedCopy.path)
        {
            continue;
        }
        if (isFallbackKept)
        {
            removeDiscardedCopy(older);
        }
        isFallbackKept = true;
    }
}

void FileMenu::removeDiscardedCopy(const DiscardedCopy& copy)
{
    std::error_code ec;
    if (!copy.path.empty() && copy.path != m_heldCopy && isSlotFree(copy)
        && fs::last_write_time(copy.path, ec) == copy.time && !ec)
    {
        removeAutoSaveFiles(copy.path);
    }
}

void FileMenu::openDiscardedWork(Scene* scene, Selection& selection)
{
    const std::optional<DiscardedCopy> copy = findDiscardedCopy();
    if (!scene || !m_resources || !copy)
    {
        return;
    }
    giveUpWork(scene, [this, scene, &selection, copy = *copy]()
               { return loadDiscardedCopy(*scene, selection, copy); });
}

bool FileMenu::loadDiscardedCopy(Scene& scene, Selection& selection, const DiscardedCopy& copy)
{
    MusicSceneSettings music;
    FogSceneSettings fog;
    ColorLookSceneSettings look;
    const SceneSerializerResult result = SceneSerializer::loadScene(
        scene, copy.path, *m_resources, m_foliageManager, m_terrain, &music, &fog, &look);

    // A later save or Don't Save removes the file, so one that was not read in
    // full is set aside first.
    std::string whereKept;
    if (!result.success || result.warningCount > 0)
    {
        const fs::path setAside = keepAutoSaveCopy(copy.path);
        if (setAside.empty())
        {
            m_heldCopy = copy.path;
            whereKept = "The whole copy stays as " + copy.path.string() + ".";
        }
        else
        {
            whereKept = "The whole copy is kept as " + setAside.string() + ".";
        }
    }
    reportLoad(copy.path, result, whereKept);
    if (!result.success)
    {
        removeDiscardedCopy(copy);  // or it would be offered, and set aside, again
        return false;               // the open scene was not touched
    }

    m_sceneMusic = music;
    applyLoadedFog(fog);
    applyLoadedLook(look);
    if (m_musicPlayer)
    {
        applyMusicSceneSettings(*m_musicPlayer, music);
    }
    // No file of its own, and a name that is not the old file's: crash recovery
    // would otherwise match that name to the file, and Save would write there.
    m_currentScenePath.clear();
    scene.setSourcePath("");
    const std::string mark = " (discarded copy)";
    const std::string name = scene.getName();
    if (name.size() < mark.size()
        || name.compare(name.size() - mark.size(), mark.size(), mark) != 0)
    {
        scene.setName(name + mark);
    }

    selection.clearSelection();
    if (m_commandHistory)
    {
        m_commandHistory->clear();
        m_commandHistory->markUnsavedChange();
    }
    deleteAutoSave();  // it held the scene that was open before
    m_openedCopy = copy;
    updateWindowTitle(scene.getName());
    Logger::info("Opened the last discarded work");
    return true;
}

void FileMenu::drawUnkeptWorkModal()
{
    openRootPopupWhenFree("Work Not Kept", m_showUnkeptModal);

    const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("Work Not Kept", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoMove))
    {
        ImGui::PushTextWrapPos(boxTextWrap(540.0f));
        ImGui::TextUnformatted("The unsaved work could not be kept as a copy, so going on loses "
                               "it for good.");
        ImGui::Spacing();
        ImGui::TextUnformatted(m_unkeptReason.c_str());
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        // Cancel comes first: this box opens under the mouse that has just
        // clicked Don't Save, perhaps twice.
        if (cancelButton("Cancel", 120.0f))
        {
            ImGui::CloseCurrentPopup();
            m_replaceWithoutCopy = nullptr;
        }
        sameLineInBox(fittedButtonWidth("Discard Anyway", 120.0f), ImGui::GetFontSize() * 2.0f);
        if (fittedButton("Discard Anyway", 120.0f))
        {
            ImGui::CloseCurrentPopup();
            const std::function<bool()> replace = std::exchange(m_replaceWithoutCopy, nullptr);
            replace();
        }
        ImGui::EndPopup();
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
    std::error_code ec;
    fs::create_directories(dir, ec);
    for (int i = 0; i < MAX_SLOTS; ++i)
    {
        const std::string stem = (i == 0) ? std::string("autosave")
                                          : "autosave-" + std::to_string(i);
        std::optional<AutoSaveSlot> slot = tryClaim(dir / (stem + ".scene"));
        if (!slot)
        {
            continue;
        }
        if (!slot->isLocked())
        {
            // No lock file possible (a read-only folder): keep the slot
            // unlocked rather than lose auto-save and recovery.
            Logger::warning("Auto-save: could not lock " + (dir / (stem + ".lock")).string()
                            + "; another editor could share this autosave");
        }
        return std::move(*slot);
    }
    Logger::warning("Auto-save: every autosave slot in " + dir.string()
                    + " is held by another editor; auto-save is off");
    return {};
}

std::optional<FileMenu::AutoSaveSlot> FileMenu::AutoSaveSlot::tryClaim(const fs::path& scenePath)
{
    fs::path lockPath = scenePath;
    lockPath.replace_extension(".lock");
    AutoSaveSlot slot;
    if (tryLockSlot(lockPath, slot.m_lockHandle) == SlotLock::BUSY)
    {
        return std::nullopt;
    }
    slot.m_scenePath = scenePath;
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

std::string FileMenu::describeLoadProblem(const fs::path& path,
                                          const SceneSerializerResult& result,
                                          const std::string& whereKept)
{
    const std::string name = path.filename().string();
    if (!result.success)
    {
        return "\"" + name + "\" could not be opened.\n\n" + result.errorMessage
             + (whereKept.empty() ? "" : "\n\n" + whereKept);
    }
    std::string problem;
    if (result.warningCount > 0)
    {
        problem = "\"" + name + "\" opened, but " + std::to_string(result.warningCount)
                + (result.warningCount == 1
                    ? " value or part of it could not be used. It was set to a default or left "
                      "out.\n\nThe Console names it. "
                    : " values or parts of it could not be used. They were set to a default or "
                      "left out.\n\nThe Console names them. ")
                + (whereKept.empty() ? "Saving over the file makes that permanent." : whereKept);
    }
    if (result.missingAssetCount > 0)
    {
        problem += problem.empty() ? "\"" + name + "\" opened, but " : std::string("\n\nAlso, ");
        problem += std::to_string(result.missingAssetCount)
                 + (result.missingAssetCount == 1 ? " model or texture" : " models or textures")
                 + " could not be found.\n\nThe Console names the files. Saving keeps their "
                   "names, so they return with the files.";
    }
    return problem;
}

void FileMenu::reportLoad(const fs::path& path, const SceneSerializerResult& result,
                          const std::string& whereKept)
{
    m_loadProblem = describeLoadProblem(path, result, whereKept);
    m_showLoadProblem = !m_loadProblem.empty();
}

void FileMenu::addLoadProblem(const std::string& problem)
{
    if (!problem.empty())
    {
        m_loadProblem += (m_loadProblem.empty() ? "" : "\n\n") + problem;
        m_showLoadProblem = true;
    }
}

void FileMenu::drawLoadProblemModal()
{
    openRootPopupWhenFree("Scene Problem", m_showLoadProblem);

    const ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(dialogSize(420.0f, 0.0f),
                                        ImVec2(dialogSize(640.0f, 0.0f).x, FLT_MAX));
    if (ImGui::BeginPopupModal("Scene Problem", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        ImGui::PushTextWrapPos(boxTextWrap(600.0f));
        ImGui::TextUnformatted(m_loadProblem.c_str());
        ImGui::PopTextWrapPos();
        ImGui::Spacing();
        if (cancelButton("OK", 120.0f))
        {
            ImGui::CloseCurrentPopup();
        }
        ImGui::EndPopup();
    }
}

fs::path FileMenu::readScenePathOf(const fs::path& autoSavePath)
{
    fs::path pathFile = autoSavePath;
    pathFile.replace_extension(".path");
    std::ifstream pathIn(pathFile);
    std::string scenePath;
    std::getline(pathIn, scenePath);
    try
    {
        return scenePath;
    }
    catch (const std::exception& e)
    {
        // Windows refuses a path that is not UTF-8. Version 0.1.77 and
        // earlier wrote an accented one in the computer's code page.
        Logger::warning(std::string("Recovery: the scene's own path could not be read: ")
                        + e.what());
        return {};
    }
}

fs::path FileMenu::findRecentScene(const std::string& name) const
{
    std::error_code ec;
    for (const fs::path& recentPath : m_recentFiles.getPaths())
    {
        if (recentPath.stem().string() == name && fs::exists(recentPath, ec))
        {
            return recentPath;
        }
    }
    return {};
}

bool FileMenu::isAutoSaveToOffer()
{
    // The times are those written inside the two files, by one clock. A file's
    // own time can be coarse, and copying or checking a file out changes it.
    const SceneMetadata autoSave = SceneSerializer::readMetadata(getAutoSavePath());
    const auto shown = [](const SceneMetadata& meta)
    { return meta.modified.empty() ? std::string("unknown time") : meta.modified; };
    m_recoveryText = "Auto-saved: " + shown(autoSave);

    fs::path scenePath = readScenePathOf(getAutoSavePath());
    const bool isSceneKnown = !scenePath.empty();
    if (!isSceneKnown)
    {
        scenePath = findRecentScene(autoSave.name);  // where Recover would save to
    }
    std::error_code ec;
    if (scenePath.empty() || !fs::is_regular_file(scenePath, ec))
    {
        return true;
    }

    const SceneMetadata saved = SceneSerializer::readMetadata(scenePath);
    const std::string file = scenePath.filename().string();
    m_recoveryText += "\nSaved scene: " + file + ", " + shown(saved);
    if (isTimestamp(autoSave.modified) && isTimestamp(saved.modified)
        && autoSave.modified != saved.modified)
    {
        if (autoSave.modified > saved.modified)
        {
            m_recoveryText += "\nThe auto-save is the newer one.";
            return true;
        }
        if (isSceneKnown)
        {
            Logger::info("The auto-save is not offered: " + scenePath.string()
                         + " was saved after it");
            return false;
        }
        m_recoveryText += "\nThe auto-save is OLDER.";
    }
    else
    {
        std::error_code autoSaveError;
        std::error_code savedError;
        const auto autoSaveTime = fs::last_write_time(getAutoSavePath(), autoSaveError);
        const auto savedTime = fs::last_write_time(scenePath, savedError);
        if (autoSaveError || savedError || autoSaveTime == savedTime)
        {
            m_recoveryText += "\nWhich is older cannot be told.";
        }
        else
        {
            m_recoveryText += autoSaveTime < savedTime ? "\nThe auto-save is probably OLDER"
                                                       : "\nThe saved scene is probably older";
            m_recoveryText += ", by the files' own times.";
        }
    }
    m_recoveryText += " Saving after Recover replaces " + file + ".";
    return true;
}

void FileMenu::drawRecoveryModal(Scene* scene, Selection& selection)
{
    // Opened whenever it is unanswered and no other popup is up, so another
    // dialog can delay the offer but never take its place.
    if (m_recoveryUnanswered && scene && m_resources
        && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId))
    {
        ImGui::OpenPopup("Recover Auto-Save");
    }

    ImVec2 center = ImGui::GetMainViewport()->GetCenter();
    ImGui::SetNextWindowPos(center, ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));

    if (ImGui::BeginPopupModal("Recover Auto-Save", nullptr,
                                ImGuiWindowFlags_AlwaysAutoResize
                                | ImGuiWindowFlags_NoMove))
    {
        ImGui::Text("An auto-save recovery file was found.");
        ImGui::TextWrapped("%s", m_recoveryText.c_str());
        ImGui::Spacing();
        ImGui::TextWrapped("This may indicate that the application crashed or was "
                           "terminated unexpectedly. Would you like to recover?");
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();

        if (fittedButton("Recover", 120.0f))
        {
            ImGui::CloseCurrentPopup();
            recoverAutoSave(scene, selection);
        }
        selectFromStart();  // no Escape: neither answer changes nothing

        sameLineInBox(fittedButtonWidth("Discard", 120.0f));
        if (fittedButton("Discard", 120.0f))
        {
            ImGui::CloseCurrentPopup();
            discardAutoSave();
        }

        ImGui::EndPopup();
    }
}

void FileMenu::discardAutoSave()
{
    m_recoveryUnanswered = false;
    m_savedWorkAtRisk = false;  // the file is not from this session
    deleteAutoSave();
    Logger::info("Discarded auto-save recovery file");
}

void FileMenu::recoverAutoSave(Scene* scene, Selection& selection)
{
    if (!scene || !m_resources)
    {
        return;
    }
    m_recoveryUnanswered = false;
    m_savedWorkAtRisk = false;  // the file is not from this session
    const fs::path autoSavePath = getAutoSavePath();
    waitForAutoSave();  // nothing may write the file while it is read or moved

    MusicSceneSettings music;
    FogSceneSettings fog;
    ColorLookSceneSettings look;
    SceneSerializerResult result = SceneSerializer::loadScene(
        *scene, autoSavePath, *m_resources, m_foliageManager,
        m_terrain, &music, &fog, &look);

    // The file holds what could not be read, so a copy is set aside before
    // anything may replace it.
    std::string whereKept;
    if (!result.success || result.warningCount > 0)
    {
        const fs::path kept = keepAutoSaveCopy(autoSavePath);
        m_autoSaveHeld = kept.empty();
        whereKept = m_autoSaveHeld
            ? "The auto-save could not be copied, so it stays as " + autoSavePath.string()
                  + ". Auto-save is off until the editor restarts, so that nothing replaces it."
            : "The whole auto-save is kept as " + kept.string() + ".";
    }
    reportLoad(autoSavePath, result, whereKept);

    if (!result.success)
    {
        Logger::error("Failed to recover auto-save: " + result.errorMessage + " " + whereKept);
        deleteAutoSave();  // the copy has it, and it would be offered at every start
        return;
    }

    m_sceneMusic = music;
    applyLoadedFog(fog);
    applyLoadedLook(look);
    if (m_musicPlayer)
    {
        applyMusicSceneSettings(*m_musicPlayer, music);
    }
    m_currentScenePath = readScenePathOf(autoSavePath);
    if (m_currentScenePath.empty())
    {
        m_currentScenePath = findRecentScene(scene->getName());
    }
    // Not the autosave's path, which the load recorded (3D_E-1461).
    scene->setSourcePath(m_currentScenePath.string());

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
    // The autosave stays: until the scene is saved it is the only copy on disk
    // (3D_E-1529).
    updateWindowTitle(scene->getName());
    Logger::info("Recovered auto-save ("
                 + std::to_string(result.entityCount) + " entities)");
}

} // namespace Vestige
