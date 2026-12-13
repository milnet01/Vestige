// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file acoustics_stale_tracker.h
/// @brief Decides when the loaded acoustic bake is checked against its scene,
///        and whether it is out of date (AX3 B5).
#pragma once

#include <string>

namespace Vestige
{

/// @brief The bookkeeping behind `ReverbSystem::bakedAcousticsStale`, kept
///        free of engine state so it can be tested on its own.
///
/// A check is owed whenever a scene's bake loads. It waits until no bake or
/// check is running and the editor is in edit mode (a shipped game never pays
/// for one), and is skipped for the sidecar a bake of this process just
/// wrote. Results are applied only to the scene they were made for.
class AcousticsStaleTracker
{
public:
    /// @brief The active scene's bake was (re)loaded. `hasBake`: its index
    ///        named probes. Clears the stale flag and owes a check, unless
    ///        `sidecarDir` is the folder this process's own bake just wrote.
    void onBakeLoaded(const std::string& scenePath, const std::string& sidecarDir, bool hasBake);

    /// @brief If a check is owed and may start now (`jobBusy` false, editor
    ///        in edit mode), returns true with the scene to check, and stops
    ///        owing it.
    bool takeCheckToStart(bool jobBusy, bool editorActive, std::string& scenePathOut);

    /// @brief A running check was cancelled before it answered (a bake took
    ///        over): owe it again, unless that bake answers it.
    void onCheckInterrupted(const std::string& scenePath, const std::string& sidecarDir);

    /// @brief A check of `checkedScenePath` ended; ignored unless that is
    ///        still the loaded scene.
    void onCheckFinished(const std::string& checkedScenePath, const std::string& loadedScenePath,
                         bool upToDate);

    /// @brief A background bake into `outputDir` ended. Only a successful bake
    ///        of the current scene's sidecar clears the stale flag and answers
    ///        an owed check. Returns true when the runtime should reload the
    ///        fresh bake (written, not merely found up to date); that reload
    ///        then needs no check.
    bool onBakeFinished(const std::string& outputDir, const std::string& currentSidecarDir,
                        bool ok, bool upToDate);

    bool isStale() const { return m_stale; }
    bool isCheckOwed() const { return m_checkOwed; }

private:
    bool m_stale = false;
    bool m_checkOwed = false;
    std::string m_owedScenePath;
    std::string m_owedSidecarDir;
    std::string m_freshSidecarDir;  ///< Written by this process's last bake; its reload needs no check.
};

} // namespace Vestige
