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
#include <cstdint>
#include <filesystem>
#include <functional>
#include <future>
#include <memory>
#include <optional>
#include <string>
#include <vector>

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
/// Owns the scene file path and file browser dialogs; the dirty state comes
/// from CommandHistory (isDirty() asks it). The Editor
/// calls drawMenuItems() inside BeginMenu("File"), processShortcuts() once per
/// frame for global Ctrl+N/O/S/Q, and drawDialogs() for file browsers and the
/// unsaved changes modal.
class FileMenu
{
public:
    /// @brief One editor's claim on an autosave file in the config folder.
    ///
    /// Each running editor holds an OS lock on its own `<stem>.lock` file
    /// (slot 0 is `autosave`, then `autosave-1`, ...), so two editors never
    /// write or recover the same autosave. The OS drops the lock when the
    /// process ends, crash included, so the next editor to claim that slot
    /// offers its autosave for recovery.
    class AutoSaveSlot
    {
    public:
        /// @brief Claims the first free slot in @a dir (created if missing).
        ///        With every slot held, the result has an empty path and
        ///        auto-save is off for this editor.
        static AutoSaveSlot claim(const std::filesystem::path& dir);

        AutoSaveSlot() = default;
        ~AutoSaveSlot();
        AutoSaveSlot(AutoSaveSlot&& other) noexcept;
        AutoSaveSlot& operator=(AutoSaveSlot&& other) noexcept;
        AutoSaveSlot(const AutoSaveSlot&) = delete;
        AutoSaveSlot& operator=(const AutoSaveSlot&) = delete;

        /// @brief This slot's autosave scene file; empty when none was free.
        const std::filesystem::path& scenePath() const { return m_scenePath; }

        static constexpr int MAX_SLOTS = 16;

        /// @brief Claims the slot of the autosave file @a scenePath; nothing
        ///        while another editor holds it.
        static std::optional<AutoSaveSlot> tryClaim(const std::filesystem::path& scenePath);

        /// @brief False when no slot is held, or its lock file cannot be made.
        bool isLocked() const { return m_lockHandle != -1; }

    private:
        void release();

        std::filesystem::path m_scenePath;
        std::intptr_t m_lockHandle = -1;  ///< fd (POSIX) or HANDLE (Windows); -1 = none.
    };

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

    /// @brief Starts an autosave of the scene as it is now. The files are
    ///        written in the background; saving, quitting or replacing the
    ///        scene waits for them. Does nothing when auto-save is off.
    void performAutoSave(const Scene& scene);

    /// @brief True while an autosave is being written.
    bool isAutoSaving() const;

    /// @brief Draws File menu items. Call inside ImGui::BeginMenu("File").
    /// @param scene Active scene (for save/load operations).
    /// @param selection Selection to clear on new/open.
    void drawMenuItems(Scene* scene, Selection& selection);

    /// @brief Processes global keyboard shortcuts (Ctrl+N/O/S/Shift+S/Q).
    /// Call once per frame in EDIT mode, before panel-specific shortcuts.
    /// Pressed while text is being typed, a shortcut ends the typing and runs
    /// in the next frame: a field stores its value when it is next drawn, and
    /// the scene must hold it by then.
    /// @param scene Active scene.
    /// @param selection Selection to clear on new/open.
    void processShortcuts(Scene* scene, Selection& selection);

    /// @brief True in the frame Ctrl+Q is pressed. Call inside an ImGui frame.
    static bool isQuitShortcutPressed();

    /// @brief Draws file browser dialogs and the unsaved changes modal.
    /// Call once per frame, after all panels.
    /// @param scene Active scene.
    /// @param selection Selection to clear on new/open.
    void drawDialogs(Scene* scene, Selection& selection);

    /// @brief Requests a quit (from window close button or Ctrl+Q).
    /// Shows the unsaved changes modal if dirty; otherwise sets shouldQuit.
    /// While text is being typed, processShortcuts() asks once it is stored.
    void requestQuit();

    /// @brief Returns true if the application should quit.
    bool shouldQuit() const;

    /// @brief Runs @a action once unsaved changes are dealt with: at once if
    ///        the scene is clean, else after the user saves or discards in the
    ///        Unsaved Changes modal. Cancel drops it. Used by the self-updater
    ///        before it restarts the editor (3D_E-0729).
    void runAfterUnsavedCheck(std::function<void()> action);

    // What the menu, shortcuts and dialogs do.

    /// @brief Runs @a replace, which throws the work in @a scene away: it loads
    ///        another scene over it, empties it or ends the program. Every way
    ///        to do so goes through here.
    ///
    /// Unsaved work is copied first, for File > Open Last Discarded Work. The
    /// copy takes the place of the older one if @a replace returns true, and
    /// is removed if it returns false because the scene is still there. When
    /// the work cannot be copied, the user is asked first, and @a replace runs
    /// later or not at all.
    void giveUpWork(const Scene* scene, std::function<bool()> replace);

    /// @brief Replaces @a scene with an empty, untitled one.
    void newScene(Scene* scene, Selection& selection);

    /// @brief Loads @a path over @a scene, as File > Open does.
    void openSceneFile(Scene* scene, Selection& selection, const std::filesystem::path& path);

    /// @brief Records that @a scene was just loaded from @a path with @a music:
    ///        its file, its music block, a clean history and the recent list.
    ///        Every route that opens a scene file ends here.
    void sceneOpened(Scene& scene, const std::filesystem::path& path,
                     const MusicSceneSettings& music);

    /// @brief Saves to the scene's own file, or asks for one when it has none.
    void saveScene(Scene* scene);

    /// @brief Saves as @a path (".scene" is added), which becomes the scene's file.
    void saveSceneTo(Scene* scene, Selection& selection, std::filesystem::path path);

    /// @brief The name picked in Save As: saves there, or asks first when it is
    ///        another scene's file (3D_E-1530).
    void chooseSavePath(Scene* scene, Selection& selection, const std::filesystem::path& chosen);

    /// @brief The file that awaits Replace / Cancel; empty when none does.
    const std::filesystem::path& getReplacePath() const { return m_replacePath; }

    /// @brief The "Replace" button.
    void confirmReplace(Scene* scene, Selection& selection);

    /// @brief The "Cancel" button of the same dialog.
    void cancelReplace();

    /// @brief The "Don't Save" button: runs the action that was waiting.
    void discardUnsavedChanges(Scene* scene, Selection& selection);

    /// @brief True when File > Open Last Discarded Work has something to open.
    bool hasDiscardedWork() const;

    /// @brief Opens the newest copy as an unsaved scene with no file of its
    ///        own, so Save asks for a name and the user's own file stays as it
    ///        was. Saving the scene removes the copy.
    void openDiscardedWork(Scene* scene, Selection& selection);

    /// @brief True while an autosave found at start awaits Recover / Discard.
    ///        Until then nothing writes, moves or deletes it.
    bool hasRecoveryOffer() const { return m_recoveryUnanswered; }

    /// @brief What the recovery dialog says of the autosave: when it and the
    ///        scene it belongs to were saved, and which is older.
    const std::string& getRecoveryText() const { return m_recoveryText; }

    /// @brief The "Recover" button.
    void recoverAutoSave(Scene* scene, Selection& selection);

    /// @brief The "Discard" button.
    void discardAutoSave();

    /// @brief Quits after an installed update. The unsaved changes were dealt
    ///        with before the download, so it does not ask again.
    void quitForUpdate();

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
        const FogSceneSettings* fog = nullptr,
        const ColorLookSceneSettings* look = nullptr);

    /// @brief Removes the autosave file, its `.path` sidecar and its terrain
    ///        side files (`<stem>.heightmap.*.r32`, `<stem>.splatmap.*.splat`).
    static void removeAutoSaveFiles(const std::filesystem::path& autoSavePath);

    /// @brief Copies an autosave that could not be read in full, with its
    ///        terrain side files and `.path` file, into a new `<stem>.failed`
    ///        folder beside it (then `.failed-2`, ...), since it may be the only
    ///        copy of the unsaved work (3D_E-1107).
    /// @return The copied scene file, or empty when any file could not be
    ///         copied. The autosave itself is never touched.
    static std::filesystem::path keepAutoSaveCopy(const std::filesystem::path& autoSavePath);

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

    /// @brief What to tell the user about a finished scene load: that it
    ///        failed, or that damaged parts were left out. Empty when it went
    ///        well.
    /// @param whereKept For a recovery: a sentence saying where the unread
    ///        parts are, in place of the warning about saving over the file.
    static std::string describeLoadProblem(const std::filesystem::path& path,
                                           const SceneSerializerResult& result,
                                           const std::string& whereKept = {});

    /// @brief Shows describeLoadProblem() in a dialog on the next frame, if
    ///        there is anything to tell. Call it after every scene load.
    void reportLoad(const std::filesystem::path& path, const SceneSerializerResult& result,
                    const std::string& whereKept = {});

    /// @brief Marks the scene changed when what it saves of the colour look is no
    ///        longer @p before. Call it after a change made in Edit mode.
    void markIfColorLookChanged(const ColorLookSceneSettings& before);

    /// @brief Adds @a problem to what reportLoad() shows; nothing for an empty one.
    void addLoadProblem(const std::string& problem);

    /// @brief True from reportLoad() until the dialog opens.
    bool hasLoadProblemToShow() const { return m_showLoadProblem; }

    /// @brief The text of that dialog.
    const std::string& getLoadProblem() const { return m_loadProblem; }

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
        OPEN_DISCARDED,
        QUIT,
        RUN_CALLBACK  // not CALLBACK: windows.h defines that as a macro
    };

    /// The file shortcut pressed this frame, or 0.
    static ImGuiKeyChord pressedShortcut();
    void runShortcut(ImGuiKeyChord chord, Scene* scene, Selection& selection);
    void openScene();
    void openRecentScene(Scene* scene, Selection& selection);
    void saveSceneAs(Scene* scene);
    void handleUnsavedChanges(PendingAction action, Scene* scene, Selection& selection);
    void proceedWithPendingAction(Scene* scene, Selection& selection);

    /// Forgets the action a cancelled or failed dialog was opened for, unless
    /// Unsaved Changes is still to ask about it.
    void dropPendingAction();

    void handleOpenResult(Scene* scene, Selection& selection);
    void handleSaveResult(Scene* scene, Selection& selection);
    void drawRecentFilesMenu(Scene* scene, Selection& selection);
    void deleteAutoSave();
    /// After a save: removes the autosave and the discarded copy the scene was
    /// opened from. Keeps both when the save is not durable.
    void dropCopiesOfSavedWork(const SceneSerializerResult& saved);
    void startNewScene(Scene& scene, Selection& selection);
    bool loadSceneFile(Scene& scene, Selection& selection, const std::filesystem::path& path);
    std::shared_ptr<SceneSerializer::Snapshot> takeSnapshot(const Scene& scene) const;

    /// A kept copy of work the user did not save, as it was when found.
    struct DiscardedCopy
    {
        std::filesystem::path path;
        std::filesystem::file_time_type time;
    };
    /// The copies in the config folder, the newest first.
    static std::vector<DiscardedCopy> listDiscardedCopies();
    /// The autosave file of the slot whose editor wrote @a copy.
    static std::filesystem::path slotOf(const DiscardedCopy& copy);
    /// The newest copy in this editor's slot or in one no running editor holds.
    std::optional<DiscardedCopy> findDiscardedCopy() const;
    /// True when no other running editor holds the slot @a copy is in.
    bool isSlotFree(const DiscardedCopy& copy) const;
    /// @param isDurable Set as SceneSerializerResult::isDurable when a copy is written.
    /// @return The new copy, or empty with the reason in @a problem.
    std::filesystem::path writeDiscardedCopy(const Scene& scene, std::string& problem,
                                             bool& isDurable) const;
    bool loadDiscardedCopy(Scene& scene, Selection& selection, const DiscardedCopy& copy);
    /// Removes the copy, unless another editor holds or has changed it.
    void removeDiscardedCopy(const DiscardedCopy& copy);
    void drawUnkeptWorkModal();
    void waitForAutoSave();

    /// Writes a snapshot over the autosave at @a autoSavePath, removing terrain
    /// side files the scene no longer has.
    static SceneSerializerResult writeAutoSaveSnapshot(
        SceneSerializer::Snapshot& snapshot, const std::filesystem::path& autoSavePath);

    /// The background half of performAutoSave(): the autosave, then the
    /// sidecar naming the scene file it belongs to. Logs a failure.
    static void writeAutoSaveFiles(SceneSerializer::Snapshot& snapshot,
                                   const std::filesystem::path& autoSavePath,
                                   const std::filesystem::path& scenePath);
    /// Names the scene file that the autosave belongs to, beside the autosave.
    static void writeScenePathOf(const std::filesystem::path& autoSavePath,
                                 const std::filesystem::path& scenePath);
    /// The scene file writeScenePathOf() named; empty when none was.
    static std::filesystem::path readScenePathOf(const std::filesystem::path& autoSavePath);
    /// The recent scene file with this name that is still there, or empty.
    std::filesystem::path findRecentScene(const std::string& name) const;
    /// Fills m_recoveryText for the autosave found at start.
    /// @return False when the scene file it belongs to was saved after it.
    bool isAutoSaveToOffer();
    /// After a save that keeps the autosave: the work in it is now that scene
    /// file's, also when it had no file or another before.
    void nameSceneOfAutoSave();
    void drawRecoveryModal(Scene* scene, Selection& selection);
    void drawReplaceModal(Scene* scene, Selection& selection);
    void drawLoadProblemModal();

    /// @brief Sets shouldQuit and removes this editor's autosave, so a quit
    ///        on purpose is not offered as a crash next start.
    void quitNow();

    /// @brief Returns this editor's autosave file path (see AutoSaveSlot);
    ///        empty when auto-save is off.
    const std::filesystem::path& getAutoSavePath() const;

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
    /// The same two steps for the loaded colour look. One that cannot be loaded
    /// joins the dialog of reportLoad().
    const ColorLookSceneSettings* currentLookPtr(ColorLookSceneSettings& storage) const;
    void applyLoadedLook(const ColorLookSceneSettings& look);

    /// The open scene's music block. Nothing edits it yet, so saving writes back
    /// what was loaded instead of dropping it.
    MusicSceneSettings m_sceneMusic;

    std::filesystem::path m_currentScenePath;
    std::filesystem::path m_pendingRecentPath;
    bool m_shouldQuit = false;
    ImGuiKeyChord m_waitingShortcut = 0;  ///< Runs once no text is being typed; 0 = none.

    // File browser dialogs
    ImGui::FileBrowser m_openBrowser;
    ImGui::FileBrowser m_saveBrowser;

    // Unsaved changes modal
    bool m_showUnsavedModal = false;
    PendingAction m_pendingAction = PendingAction::NONE;
    std::function<void()> m_pendingCallback;  ///< For PendingAction::RUN_CALLBACK.

    // Recent files
    RecentFiles m_recentFiles;

    // Auto-save
    static constexpr float AUTO_SAVE_INTERVAL = 120.0f;
    std::chrono::steady_clock::time_point m_lastAutoSaveTime;
    AutoSaveSlot m_autoSaveSlot;
    /// The autosave being written. Declared after the slot, so destruction
    /// waits for the write before giving the slot to another editor.
    std::future<void> m_autoSaveJob;

    // Discarded work
    DiscardedCopy m_openedCopy;  ///< What the open scene was loaded from, if from a copy.
    /// A copy that was not read in full and could not be set aside: nothing may
    /// delete it.
    std::filesystem::path m_heldCopy;
    bool m_canOpenDiscarded = false;  ///< Looked up as the File menu opens.
    std::function<bool()> m_replaceWithoutCopy;  ///< Awaits Discard Anyway / Cancel.
    std::string m_unkeptReason;
    bool m_showUnkeptModal = false;  ///< Open the dialog on the next frame.

    // Window title last set, so an unchanged title is not sent every frame.
    std::string m_lastWindowTitle;

    // The last scene load's problem, shown in a dialog
    std::string m_loadProblem;
    bool m_showLoadProblem = false;  ///< Open the dialog on the next frame.

    // Save As onto another scene's file
    std::filesystem::path m_replacePath;  ///< Awaits Replace / Cancel.
    bool m_showReplaceModal = false;      ///< Open the dialog on the next frame.

    // Crash recovery
    /// The last save or discarded copy was not durable: until a save is, the
    /// autosave stays, also after New, Open and Quit.
    bool m_savedWorkAtRisk = false;
    bool m_autoSaveHeld = false;  ///< The autosave holds work no copy has: leave it this session.
    bool m_recoveryUnanswered = false;  ///< An autosave found at start awaits Recover / Discard.
    std::string m_recoveryText;  ///< When the autosave and its scene were saved; read at start.
};

} // namespace Vestige
