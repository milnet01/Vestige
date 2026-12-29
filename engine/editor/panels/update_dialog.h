// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file update_dialog.h
/// @brief The editor's self-update UI (3D_E-0729, spec §4.7-§4.8): the
///        one-time "check automatically?" question, the offer with what
///        changed, download progress, and install.
#pragma once

#include "core/settings.h"
#include "update/notes_markup.h"
#include "update/update_installer.h"
#include "update/update_service.h"
#include "update/update_version.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <thread>

namespace Vestige
{

class UpdateDialog
{
public:
    /// @brief What the dialog needs from the rest of the editor.
    struct Hooks
    {
        /// Marshal work back to the main thread (JobSystem::runOnMainThread).
        std::function<void(std::function<void()>)> runOnMainThread;
        /// The preferences as saved now (SettingsEditor::applied().updates).
        /// Read before every change, so the Settings window's edits are kept.
        std::function<UpdateSettings()> loadPreferences;
        /// Persist the preferences (SettingsEditor::commitUpdatePreferences).
        std::function<void(const UpdateSettings&)> savePreferences;
        /// Run an action once unsaved scene changes are dealt with.
        std::function<void(std::function<void()>)> afterUnsavedCheck;
        /// Copy unsaved work, then run the restart into the new version; see
        /// FileMenu::giveUpWork().
        std::function<void(std::function<bool()>)> giveUpWork;
        /// Quit the editor (after the Windows swap helper has started).
        std::function<void()> requestExit;
        /// Open a web page in the user's browser.
        std::function<void(const std::string&)> openUrl;
    };

    UpdateDialog() = default;
    ~UpdateDialog();
    UpdateDialog(const UpdateDialog&) = delete;
    UpdateDialog& operator=(const UpdateDialog&) = delete;

    void initialize(Hooks hooks, Update::Version installed, Update::InstallKind kind);

    /// @brief Start a check. @a manual (Help menu) reports every outcome and
    ///        offers a skipped version; an automatic check is silent unless
    ///        there is something to offer.
    void startCheck(bool manual);

    /// @brief Show the one-time "check automatically?" question.
    void askAboutAutomaticChecks();

    /// @brief True while a check or download is running or a window is open.
    bool isBusy() const;

    /// @brief Shows what a check found. startCheck() ends here; public so that a
    ///        test can show the offer without asking GitHub.
    void onCheckDone(const Update::CheckResult& result);

    /// @brief Restarts into the version @a installer has just applied, or
    ///        shows @a error if it could not. A download ends here; public so
    ///        that a test can end one without GitHub.
    void onInstallDone(const std::string& error, Update::IInstaller* installer);

    /// @brief Draw whichever window is showing. Call once per frame.
    void draw();

    /// Width of one release-notes indent level, in pixels.
    static constexpr float kNotesIndentPx = 16.0f;

    /// @brief Indents a release-notes line by @a indent levels; level 0
    ///        leaves the cursor where it is. Pair with unindentNotesLine.
    static void indentNotesLine(int indent);
    static void unindentNotesLine(int indent);

    /// @brief The Update Failed window's first line: whether this try, or an
    ///        earlier one, put a new version in place.
    const char* failedHeadline() const;

private:
    enum class Stage
    {
        Idle,
        Asking,       ///< The one-time question.
        Checking,     ///< Background check running.
        Result,       ///< Manual check: "up to date" / "could not check".
        Offer,        ///< A newer release, with notes.
        Confirming,   ///< The File menu asks about unsaved work, before the download or the restart.
        Downloading,  ///< Download + verify + apply running.
        Failed,       ///< Download or install failed.
    };

    void beginUpdate();
    bool restartInto(Update::IInstaller& installer);
    void drawAsk();
    void drawResult();
    void drawOffer();
    void drawProgress();
    void drawFailed();
    /// Opens this dialog's window once no other editor dialog is up.
    void openWhenFree(const char* title);
    void joinWorker();
    UpdateSettings currentPreferences() const;
    void changePreferences(const std::function<void(UpdateSettings&)>& change);

    Hooks m_hooks;
    Update::Version m_installed;
    Update::InstallKind m_kind = Update::InstallKind::None;

    Stage m_stage = Stage::Idle;
    bool m_manual = false;
    bool m_openPopup = false;
    std::string m_message;
    /// An update has replaced this program's file. True until the program ends.
    bool m_isUpdateInPlace = false;
    /// This try put its version in place; only the restart into it failed.
    bool m_hasRestartFailed = false;
    Update::CheckResult m_offer;
    std::vector<Update::NotesLine> m_notes;
    std::unique_ptr<Update::IInstaller> m_installer;

    std::thread m_worker;
    std::shared_ptr<std::atomic<bool>> m_cancel = std::make_shared<std::atomic<bool>>(false);
    std::shared_ptr<std::atomic<float>> m_progress = std::make_shared<std::atomic<float>>(0.0f);
    /// Cleared on destruction so a late worker callback does nothing.
    std::shared_ptr<std::atomic<bool>> m_alive = std::make_shared<std::atomic<bool>>(true);
};

}  // namespace Vestige
