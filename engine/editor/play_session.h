// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file play_session.h
/// @brief Pauses physics and animation in Edit mode and restores the scene
///        after Play (3D_E-1367).
#pragma once

#include "core/scene_playback_gate.h"
#include "editor/play_snapshot.h"

#include "core/event_bus.h"

#include <functional>
#include <utility>

namespace Vestige
{

class EventBus;
class PhysicsWorld;
class ResourceManager;
class SceneManager;

/// @brief Follows ScenePlaybackChangedEvent: entering Play copies the active
///        scene and resumes physics and animation; leaving it pauses both and
///        puts the copy back. The engine makes one only when it has an editor.
class PlaySession
{
public:
    PlaySession(SceneManager& scenes, ResourceManager& resources, PhysicsWorld& physics);

    ~PlaySession();

    PlaySession(const PlaySession&) = delete;
    PlaySession& operator=(const PlaySession&) = delete;

    /// @brief Listens on @p bus. Attach before the editor announces its mode.
    ///        Another scene opened while the copy is held drops the copy, so
    ///        leaving Play never overwrites it.
    void attach(EventBus& bus);

    /// @brief Copies the active scene when Play is already on and no copy is
    ///        held: a start in Play announces no change.
    void captureIfPlaying();

    /// @brief Runs after each restore (the editor drops stale selection).
    void setOnRestored(std::function<void()> onRestored) { m_onRestored = std::move(onRestored); }

    const PlaySnapshot& getSnapshot() const { return m_snapshot; }

private:
    void onPlaybackChanged(bool playing);

    SceneManager& m_scenes;
    ResourceManager& m_resources;
    PhysicsWorld& m_physics;
    ScenePlaybackGate m_gate;
    EventBus* m_bus = nullptr;
    SubscriptionId m_unloadSub = 0;
    PlaySnapshot m_snapshot;
    std::function<void()> m_onRestored;
};

} // namespace Vestige
