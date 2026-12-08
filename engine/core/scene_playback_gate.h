// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file scene_playback_gate.h
/// @brief Tracks whether the scene is running, from ScenePlaybackChangedEvent.
#pragma once

#include "core/event_bus.h"
#include "core/system_events.h"

#include <functional>
#include <utility>

namespace Vestige
{

/// @brief Follows `ScenePlaybackChangedEvent` for one system.
///
/// Reads "playing" until the first event, so a game with no editor, a
/// `--play` start and a test that never makes an Editor behave as before.
/// `onChange` runs only when the value changes, with the new value.
class ScenePlaybackGate
{
public:
    using OnChange = std::function<void(bool playing)>;

    ScenePlaybackGate() = default;
    ~ScenePlaybackGate() { detach(); }
    ScenePlaybackGate(const ScenePlaybackGate&) = delete;
    ScenePlaybackGate& operator=(const ScenePlaybackGate&) = delete;

    /// @brief Subscribes to `bus`; replaces an earlier subscription.
    void attach(EventBus& bus, OnChange onChange = {})
    {
        detach();
        m_bus = &bus;
        m_onChange = std::move(onChange);
        m_sub = bus.subscribe<ScenePlaybackChangedEvent>(
            [this](const ScenePlaybackChangedEvent& event) { set(event.playing); });
    }

    /// @brief Unsubscribes and goes back to "playing".
    void detach()
    {
        if (m_bus != nullptr && m_sub != 0)
        {
            m_bus->unsubscribe(m_sub);
        }
        m_bus = nullptr;
        m_sub = 0;
        m_playing = true;
    }

    bool playing() const { return m_playing; }

private:
    void set(bool playing)
    {
        if (playing == m_playing)
        {
            return;
        }
        m_playing = playing;
        if (m_onChange)
        {
            m_onChange(playing);
        }
    }

    EventBus*      m_bus = nullptr;
    SubscriptionId m_sub = 0;
    bool           m_playing = true;
    OnChange       m_onChange;
};

} // namespace Vestige
