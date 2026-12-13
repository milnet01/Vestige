// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file acoustics_stale_tracker.cpp
/// @brief Decides when the loaded acoustic bake is checked against its scene.

#include "audio/acoustics_stale_tracker.h"

namespace Vestige
{

void AcousticsStaleTracker::onBakeLoaded(const std::string& scenePath,
                                         const std::string& sidecarDir, bool hasBake)
{
    m_stale = false;
    m_checkOwed = hasBake && sidecarDir != m_freshSidecarDir;
    m_owedScenePath = m_checkOwed ? scenePath : std::string();
    m_owedSidecarDir = m_checkOwed ? sidecarDir : std::string();
    m_freshSidecarDir.clear();
}

bool AcousticsStaleTracker::takeCheckToStart(bool jobBusy, bool editorActive,
                                             std::string& scenePathOut)
{
    if (!m_checkOwed || jobBusy || !editorActive)
    {
        return false;
    }
    m_checkOwed = false;
    scenePathOut = m_owedScenePath;
    return true;
}

void AcousticsStaleTracker::onCheckInterrupted(const std::string& scenePath,
                                               const std::string& sidecarDir)
{
    m_checkOwed = true;
    m_owedScenePath = scenePath;
    m_owedSidecarDir = sidecarDir;
}

void AcousticsStaleTracker::onCheckFinished(const std::string& checkedScenePath,
                                            const std::string& loadedScenePath, bool upToDate)
{
    if (checkedScenePath == loadedScenePath)
    {
        m_stale = !upToDate;
    }
}

bool AcousticsStaleTracker::onBakeFinished(const std::string& outputDir,
                                           const std::string& currentSidecarDir, bool ok,
                                           bool upToDate)
{
    if (!ok || outputDir.empty() || outputDir != currentSidecarDir)
    {
        return false;  // Failed, or another scene's sidecar: says nothing about this one.
    }
    m_stale = false;
    if (m_checkOwed && m_owedSidecarDir == outputDir)
    {
        m_checkOwed = false;  // The bake answered it.
    }
    if (upToDate)
    {
        return false;
    }
    m_freshSidecarDir = outputDir;
    return true;
}

} // namespace Vestige
