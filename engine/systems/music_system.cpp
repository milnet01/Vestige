// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file music_system.cpp
/// @brief MusicSystem ISystem wrapper implementation (W8 part 2/2).

#include "systems/music_system.h"

#include "audio/audio_music_player.h"
#include "core/engine.h"

namespace Vestige
{

MusicSystem::MusicSystem(AudioMusicPlayer& player)
    : m_player(player)
{
}

bool MusicSystem::initialize(Engine& engine)
{
    m_playbackGate.attach(engine.getEventBus(),
        [this](bool playing)
        {
            if (playing)
            {
                resumeLayers();
            }
            else
            {
                silenceLayers();
                resetMix();
                m_player.clearStingers();
            }
        });
    return true;
}

void MusicSystem::shutdown()
{
    // Player teardown is the owner's (Engine's) job — calling
    // clearAllLayers here would race the AudioEngine shutdown order.
    m_playbackGate.detach();
}

void MusicSystem::onSceneLoad(Scene& /*scene*/)
{
    resetMix();
}

void MusicSystem::resetMix()
{
    m_intensity = 0.0f;
    m_silence   = 0.0f;
}

void MusicSystem::silenceLayers()
{
    for (std::size_t i = 0; i < MusicLayerCount; ++i)
    {
        const MusicLayer layer = static_cast<MusicLayer>(i);
        if (m_player.isLayerPlaying(layer))
        {
            m_silenced[i] = true;
            m_player.stopLayer(layer);
        }
        else if (m_player.isLayerFinished(layer))
        {
            m_silenced[i] = true;  // a play-once track plays again on the next PLAY
        }
    }
}

void MusicSystem::resumeLayers()
{
    for (std::size_t i = 0; i < MusicLayerCount; ++i)
    {
        if (m_silenced[i])
        {
            m_silenced[i] = false;
            m_player.playLayer(static_cast<MusicLayer>(i));
        }
    }
}

void MusicSystem::update(float deltaSeconds)
{
    if (!m_playbackGate.playing())
    {
        // EDIT mode. A scene loaded now starts its layers; keep them quiet.
        silenceLayers();
        return;
    }
    m_player.applyIntensity(m_intensity, m_silence);
    m_player.update(deltaSeconds);
}

void MusicSystem::playStinger(const MusicStinger& stinger)
{
    m_player.enqueueStinger(stinger);
}

} // namespace Vestige
