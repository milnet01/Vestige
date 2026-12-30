// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file play_session.cpp
/// @brief PlaySession implementation.
#include "editor/play_session.h"

#include "core/logger.h"
#include "core/system_events.h"
#include "physics/physics_world.h"
#include "renderer/renderer.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"

#include <chrono>
#include <string>

namespace Vestige
{

namespace
{

/// Milliseconds since @p start, for the copy and restore log lines (the
/// figures 3D_E-1367's spec budgets).
std::string msSince(std::chrono::steady_clock::time_point start)
{
    const auto us = std::chrono::duration_cast<std::chrono::microseconds>(
        std::chrono::steady_clock::now() - start).count();
    return std::to_string(static_cast<double>(us) / 1000.0) + " ms";
}

} // namespace

PlaySession::PlaySession(SceneManager& scenes, ResourceManager& resources, PhysicsWorld& physics)
    : m_scenes(scenes)
    , m_resources(resources)
    , m_physics(physics)
{
}

PlaySession::~PlaySession()
{
    if (m_bus != nullptr && m_unloadSub != 0)
    {
        m_bus->unsubscribe(m_unloadSub);
    }
}

void PlaySession::attach(EventBus& bus)
{
    m_gate.attach(bus, [this](bool playing) { onPlaybackChanged(playing); });
    if (m_bus != nullptr && m_unloadSub != 0)
    {
        m_bus->unsubscribe(m_unloadSub);
    }
    m_bus = &bus;
    m_unloadSub = bus.subscribe<SceneUnloadedEvent>([this](const SceneUnloadedEvent& event)
    {
        if (!event.restoring && m_snapshot.hasSnapshot())
        {
            Logger::warning("Play: the scene was replaced during Play; leaving Play "
                            "will not restore the old one");
            m_snapshot.clear();
        }
    });
}

void PlaySession::captureIfPlaying()
{
    if (!m_gate.playing() || m_snapshot.hasSnapshot())
    {
        return;
    }
    if (const Scene* scene = m_scenes.getActiveScene())
    {
        const auto start = std::chrono::steady_clock::now();
        if (m_snapshot.capture(*scene, m_resources))
        {
            Logger::info("Play: copied the scene in " + msSince(start));
            if (m_renderer != nullptr && m_renderer->getColorGradingLut() != nullptr)
            {
                m_lookBeforePlay = m_renderer->getColorGradingLut()->getState();
            }
        }
    }
}

void PlaySession::onPlaybackChanged(bool playing)
{
    if (playing)
    {
        captureIfPlaying();
        m_physics.setPaused(false);
        m_scenes.setEditing(false);
        return;
    }

    // Pause first, so no step runs between the restore and the next frame.
    m_physics.setPaused(true);
    m_scenes.setEditing(true);
    Scene* scene = m_scenes.getActiveScene();
    const auto start = std::chrono::steady_clock::now();
    int skipped = 0;
    if (scene && m_snapshot.restore(*scene, m_resources, &skipped))
    {
        Logger::info("Play: restored the scene in " + msSince(start)
                     + (skipped > 0 ? ", " + std::to_string(skipped) + " entities skipped" : ""));
        if (m_renderer != nullptr && m_renderer->getColorGradingLut() != nullptr)
        {
            m_renderer->getColorGradingLut()->restoreState(m_lookBeforePlay);
        }
        if (m_onRestored)
        {
            m_onRestored();
        }
    }
    m_snapshot.clear();
}

} // namespace Vestige
