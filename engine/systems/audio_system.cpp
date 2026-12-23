// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file audio_system.cpp
/// @brief AudioSystem implementation.
#include "systems/audio_system.h"
#include "profiler/run_inputs.h"
#include "core/engine.h"
#include "core/logger.h"
#include "audio/audio_source_component.h"
#include "audio/audio_source_state.h"
#include "environment/environment_forces.h"

#include <nlohmann/json.hpp>

#include <filesystem>
#include <fstream>
#include <iterator>
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"

namespace Vestige
{

bool AudioSystem::initialize(Engine& engine)
{
    m_engine = &engine;
    m_playbackGate.attach(engine.getEventBus(),
        [this](bool playing)
        {
            if (!playing)
            {
                stopSceneSounds();
            }
        });

    if (!m_audioEngine.initialize())
    {
        Logger::warning("[AudioSystem] Audio engine initialization failed "
                        "— audio will be unavailable");
        // Non-fatal: engine continues without audio
    }

    // AX13 — load optional side-chain duck routes. Absent file ⟹ the
    // router stays empty and only the global manual duck applies (the
    // pre-AX13 default). Parse failures degrade the same way.
    noteRunInput(engine.getAssetPath() + "/audio/mix_graph.json");
    const std::string mixGraphPath = engine.getAssetPath() + "/audio/mix_graph.json";
    if (std::filesystem::exists(mixGraphPath))
    {
        auto routes = loadDuckingRoutesFile(mixGraphPath);
        if (routes)
        {
            const std::size_t count = routes->size();
            m_duckingRouter.setRoutes(std::move(*routes));
            Logger::info("[AudioSystem] Loaded " + std::to_string(count)
                         + " side-chain duck route(s) from mix_graph.json");
        }
        else
        {
            Logger::warning("[AudioSystem] mix_graph.json not loaded "
                            "— using manual duck only");
        }
    }

    Logger::info("[AudioSystem] Initialized");
    return true;
}

void AudioSystem::shutdown()
{
    m_playbackGate.detach();
    m_audioEngine.shutdown();
    m_engine = nullptr;
    Logger::info("[AudioSystem] Shut down");
}

std::optional<float> AudioSystem::playbackSeconds(std::uint32_t entityId) const
{
    const AudioSourceTracker::TrackedSource* tracked = m_sourceTracker.find(entityId);
    // The ticket check: another sound may have taken the source over.
    if (tracked == nullptr || tracked->ticket == 0
        || m_audioEngine.playbackTicket(tracked->source) != tracked->ticket)
    {
        return std::nullopt;
    }
    return m_audioEngine.playbackSeconds(tracked->source);
}

void AudioSystem::onSceneLoad(Scene& scene)
{
    if (m_engine != nullptr)
    {
        prefetchSceneClips(scene, m_engine->getJobSystem());
    }
}

void AudioSystem::prefetchSceneClips(Scene& scene, JobSystem& jobs)
{
    scene.forEachEntity([this, &jobs](Entity& entity)
    {
        const auto* comp = entity.getComponent<AudioSourceComponent>();
        if (comp != nullptr && !comp->clipPath.empty())
        {
            m_audioEngine.prefetchClip(comp->clipPath, jobs);
        }
    });
}

void AudioSystem::onSceneUnload(Scene& /*scene*/)
{
    // Every entity is leaving: stop what they started, so the next scene's
    // auto-play starts afresh.
    releaseSources([](std::uint32_t) { return true; });
    m_sourceMotion.forgetGone([](std::uint32_t) { return true; });

    m_audioEngine.flushBufferCache();
}

void AudioSystem::stopSceneSounds()
{
    releaseSources([](std::uint32_t) { return true; });
    m_sourceMotion.forgetGone([](std::uint32_t) { return true; });
    m_audioEngine.stopAll();
}

void AudioSystem::releaseSourcesGoneFrom(Scene& scene)
{
    // An entity that lost its AudioSourceComponent has no source any more:
    // update() no longer pushes its state, so its voice is stopped like a
    // deleted entity's instead of playing on at its last composed gain.
    releaseSources([&scene](std::uint32_t id)
    {
        const Entity* entity = scene.findEntityById(id);
        return entity == nullptr || entity->getComponent<AudioSourceComponent>() == nullptr;
    });
}

void AudioSystem::releaseSources(const std::function<bool(std::uint32_t)>& isGone)
{
    // 3D_E-0739 — a tracked playback is ours only while its source still
    // carries the ticket we stored: eviction hands the victim's source name
    // to the new sound.
    auto carriesOurPlayback = [this](const AudioSourceTracker::TrackedSource& t)
    {
        return t.ticket != 0
            && m_audioEngine.playbackTicket(t.source) == t.ticket;
    };

    for (const auto& [entityId, tracked] : m_sourceTracker.active())
    {
        if (isGone(entityId) && carriesOurPlayback(tracked))
        {
            m_audioEngine.stopSound(tracked.source);
        }
    }
    m_sourceTracker.reap(
        isGone,
        [this, &carriesOurPlayback](const AudioSourceTracker::TrackedSource& t)
        {
            return carriesOurPlayback(t)
                && m_audioEngine.isSourcePlaying(t.source);
        });

    // AX5 — keep the tier map in step with the tracked sources.
    for (auto it = m_lodTiers.begin(); it != m_lodTiers.end(); )
    {
        it = (m_sourceTracker.find(it->first) != nullptr)
            ? std::next(it) : m_lodTiers.erase(it);
    }
}

void AudioSystem::update(float deltaTime)
{
    // AX11 — poll for a lost device or a default-device change flagged by
    // OpenAL's event thread, and handle it on this (main) thread per the
    // hot-swap policy (Off / Notify / Auto). Polled before the availability
    // check, so a lost device can be reopened. When nothing is pending: one
    // ALC_CONNECTED query and one atomic exchange.
    m_audioEngine.pollAndHandleDeviceChange();

    if (!m_audioEngine.isAvailable() || !m_engine)
    {
        return;
    }

    // Sync listener to camera position
    Camera& camera = m_engine->getCamera();
    // 3D_E-1057 — Doppler needs the listener's motion; a first frame or a
    // teleport reads as standing still.
    m_audioEngine.setListenerVelocity(
        m_listenerMotion.update(0, camera.getPosition(), deltaTime));
    m_audioEngine.updateListener(
        camera.getPosition(),
        camera.getFront(),
        glm::vec3(0.0f, 1.0f, 0.0f));  // World up

    // Phase 10.9 P3 — advance the engine-owned DuckingState by the
    // frame delta and publish the resulting currentGain to the audio
    // engine so updateGains folds it into every AL_GAIN push. The
    // state lives on Engine (authoritative single source of truth);
    // editor / gameplay code mutates `.triggered` via
    // `engine.getDuckingState()`.
    updateDucking(m_engine->getDuckingState(),
                  m_engine->getDuckingParams(),
                  deltaTime);
    m_audioEngine.setDuckingSnapshot(
        m_engine->getDuckingState().currentGain);

    // AX13 — advance the side-chain router from LAST frame's bus activity
    // and publish the per-target-bus duck array. The engine multiplies it
    // on top of the global manual duck per source bus. Empty router ⟹ all
    // 1.0 ⟹ no change from the manual-only behaviour.
    const std::array<float, AudioBusCount> routerDuck =
        m_duckingRouter.advance(m_busActivePrev, deltaTime);
    m_audioEngine.setBusDuckSnapshot(routerDuck);

    // Phase 10.7 slice A2 — publish the latest mixer snapshot and
    // re-compose AL_GAIN for every live source so mid-play slider
    // moves are heard on the next frame rather than only on newly
    // acquired sources. Also reaps stopped sources from the
    // playback registry.
    // Phase 10.9 W7: pass the engine-owned mixer by pointer rather than
    // copying the whole struct each frame. Lifetime is fine — the Engine
    // outlives the AudioEngine in the destruction order.
    m_audioEngine.setMixerSnapshot(&m_engine->getAudioMixer());
    m_audioEngine.updateGains();

    // Phase 10.9 P2 — iterate every AudioSourceComponent in the active
    // scene, auto-acquire an AL source for any component tagged
    // `autoPlay=true` that we aren't already tracking, and push the
    // composed AudioSourceAlState so pitch / velocity / occlusion /
    // attenuation edits reach AL every frame instead of only at
    // source-acquire time. Nine component fields that were dead data
    // in shipping code (pitch, velocity, attenuationModel, min/max/
    // rolloff, occlusionMaterial/Fraction, spatial, autoPlay) now
    // drive the playing source live.
    // AX13 — a bus is "active" for next frame's router pass if a live
    // playback on it is above a small volume floor (read pre-duck to avoid
    // feedback). 3D_E-0742: read from the engine's live playbacks at the end
    // of this update, so sounds played by script nodes, stingers and
    // AmbientSystem count as well as scene audio sources.
    constexpr float kBusActiveVolume = 0.01f;

    // EDIT mode: the scene is silent. Sounds started elsewhere (the Audio
    // panel's preview) still feed the router.
    if (!m_playbackGate.playing())
    {
        m_busActivePrev = m_audioEngine.busesWithLivePlayback(kBusActiveVolume);
        return;
    }

    Scene* scene = m_engine->getSceneManager().getActiveScene();
    if (scene == nullptr)
    {
        // Sounds play with no scene too (a menu's dialogue, a stinger), so
        // their activity still feeds the router (3D_E-0874).
        m_busActivePrev = m_audioEngine.busesWithLivePlayback(kBusActiveVolume);
        return;
    }

    const AudioMixer& mixer = m_engine->getAudioMixer();
    const float duck        = m_engine->getDuckingState().currentGain;

    // AX6 — listener position + one global weather snapshot per frame.
    // Weather is global today, so we sample it once rather than
    // per-source; the master toggle lives on the AudioEngine.
    const glm::vec3 listenerPos = camera.getPosition();
    AirAbsorptionParams air;
    air.enabled = m_audioEngine.isAirAbsorptionEnabled();
    if (const EnvironmentForces* forces = m_engine->findEnvironmentForces())
    {
        const WeatherState& weather = forces->getWeather();
        air.temperatureC = weather.temperature;
        air.humidity01   = weather.humidity;
    }  // else default air: an engine that was never initialised (tests)

    // AX5 — LOD config for this frame (tuning at defaults; only the master
    // enable is user-facing, read from the engine).
    AudioLodConfig lod = m_lodConfig;
    lod.enabled        = m_audioEngine.isLodEnabled();

    // 3D_E-0739 — a tracked playback is ours only while it still plays and
    // its source still carries the ticket we stored: eviction hands the
    // victim's source name to the new sound.
    auto ownsPlayback = [this](const AudioSourceTracker::TrackedSource& t)
    {
        return t.ticket != 0
            && m_audioEngine.playbackTicket(t.source) == t.ticket
            && m_audioEngine.isSourcePlaying(t.source);
    };

    scene->forEachEntity([this, &mixer, duck, &listenerPos, &air, &lod,
                          &routerDuck, &ownsPlayback, deltaTime](Entity& entity)
    {
        auto* comp = entity.getComponent<AudioSourceComponent>();
        if (comp == nullptr)
        {
            return;
        }

        const std::uint32_t entityId = entity.getId();
        const glm::vec3 position = entity.getWorldPosition();
        // 3D_E-1057 — the emitter's own motion drives Doppler; the typed
        // Inspector velocity applies only while the emitter stands still.
        const glm::vec3 motion = m_sourceMotion.update(entityId, position, deltaTime);

        // AX5 — pick (and remember) this source's LOD tier. 2D sources
        // never LOD on distance. Reads the previous frame's tier for the
        // hysteresis dead-band.
        auto pickTier = [&]() -> AudioLodTier
        {
            AudioLodTier prev = AudioLodTier::Full;
            if (auto t = m_lodTiers.find(entityId); t != m_lodTiers.end())
            {
                prev = t->second;
            }
            AudioLodTier tier = AudioLodTier::Full;
            if (comp->spatial)
            {
                const float distance = glm::length(position - listenerPos);
                tier = audioLodTier(distance, comp->maxDistance,
                                    comp->occlusionFraction, comp->priority,
                                    prev, lod);
            }
            m_lodTiers[entityId] = tier;
            return tier;
        };

        // AX13 — effective per-source duck = global manual × router[bus].
        const std::size_t busIdx = static_cast<std::size_t>(comp->bus);
        const float effDuck = duck * routerDuck[busIdx];

        // The state pushed to this entity's source, with the editor's
        // per-source Mute / Solo folded into the output gain (3D_E-0874).
        auto composeState = [&]() -> AudioSourceAlState
        {
            AudioSourceAlState state =
                composeAudioSourceAlState(*comp, position, mixer, effDuck,
                                          listenerPos, air, pickTier(),
                                          m_audioEngine.loudnessMakeupForPath(comp->clipPath),
                                          comp->reverbSend);  // AX2 R3
            m_sourceMuteSolo.foldInto(entityId, state);
            if (glm::dot(motion, motion) > 0.0f)
            {
                state.velocity = motion;
            }
            return state;
        };

        m_sourceTracker.observe(entityId, comp->autoPlay);
        const AudioSourceTracker::TrackedSource* tracked =
            m_sourceTracker.find(entityId);
        if (tracked == nullptr)
        {
            // Not yet playing. Auto-acquire when authored. Explicit
            // triggers (script graphs, gameplay code) call playSound*
            // directly — those stay untracked-by-entity because the
            // caller owns the lifetime decision.
            if (!m_sourceTracker.shouldStart(entityId, comp->autoPlay,
                                             !comp->clipPath.empty()))
            {
                return;
            }
            unsigned int source = 0;
            if (comp->spatial)
            {
                AttenuationParams params;
                params.referenceDistance = comp->minDistance;
                params.maxDistance       = comp->maxDistance;
                params.rolloffFactor     = comp->rolloffFactor;
                source = m_audioEngine.playSoundSpatial(
                    comp->clipPath, position, comp->velocity, params,
                    comp->volume, comp->loop, comp->bus, comp->priority);
            }
            else
            {
                source = m_audioEngine.playSound2D(
                    comp->clipPath, comp->volume, comp->bus, comp->priority,
                    comp->loop);
            }
            // Record even a 0 source ID — it marks "we've attempted
            // autoplay for this entity so don't retry every frame".
            // A 0 entry is purged in the reap pass below, and the tracker
            // retries after a backoff wait. A source that stops is reaped too, but the
            // tracker remembers it fired, so a finished one-shot is not
            // restarted until autoPlay is unticked and ticked again.
            m_sourceTracker.started(entityId, source,
                                    m_audioEngine.playbackTicket(source),
                                    comp->loop);
            if (source != 0)
            {
                // Push the full composed state immediately so pitch
                // / occlusion overrides on the component are heard on
                // frame 1 rather than frame 2.
                m_audioEngine.applySourceState(source, composeState());
            }
            return;
        }

        // Tracked — push the per-frame state.
        const unsigned int source = tracked->source;
        if (source == 0 || !ownsPlayback(*tracked))
        {
            // Autoplay attempted but no source acquired (pool
            // exhausted, file missing, or no hardware), or the
            // playback ended or was evicted and its source now belongs
            // to another sound. Skip this frame; the reap pass below
            // prunes the entry.
            return;
        }
        m_audioEngine.applySourceState(source, composeState());
    });

    // Stop and forget the sounds of entities that have left the scene or lost
    // their audio component, and forget playbacks that have ended.
    const auto isGone = [scene](std::uint32_t id)
    {
        return scene->findEntityById(id) == nullptr;
    };
    releaseSourcesGoneFrom(*scene);
    m_sourceMuteSolo.forgetGone(isGone);
    m_sourceMotion.forgetGone(isGone);

    // AX13 — hand this frame's activity to next frame's router pass.
    m_busActivePrev = m_audioEngine.busesWithLivePlayback(kBusActiveVolume);
}

} // namespace Vestige
