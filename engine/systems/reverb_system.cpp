// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file reverb_system.cpp
/// @brief ReverbSystem implementation (AX2 R3 — zone selection + slot drive).
#include "systems/reverb_system.h"
#include "profiler/run_inputs.h"

#include "audio/acoustic_baker.h"
#include "audio/acoustic_probe_component.h"
#include "audio/audio_engine.h"
#include "audio/audio_reverb.h"
#include "audio/audio_source_component.h"
#include "audio/reverb_zone_component.h"
#include "core/engine.h"
#include "core/logger.h"
#include "core/system_registry.h"
#include "systems/audio_system.h"
#include "utils/json_size_cap.h"
#include "utils/path_sandbox.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/scene_manager.h"

#include <glm/glm.hpp>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

namespace Vestige
{

namespace
{
/// @brief Per-second slew rate for the slot wet gain — how fast the tail fades
///        in on entering a zone and out on leaving it. `clamp(dt*rate, 0, 1)`
///        makes the approach framerate-independent (mirrors AX1 occlusion's
///        `kOcclusionSlewPerSec`). ~8/s ⇒ ~63% of the way in ~125 ms:
///        inaudible-fast yet click-free.
constexpr float kReverbGainSlewPerSec = 8.0f;
} // namespace

std::string acousticsSidecarDir(const std::string& sceneSourcePath)
{
    if (sceneSourcePath.empty())
    {
        return {};  // In-memory scene — no directory to anchor a sidecar.
    }
    namespace fs = std::filesystem;
    const fs::path scenePath(sceneSourcePath);
    return (scenePath.parent_path() / (scenePath.stem().string() + "_acoustics")).string();
}

std::vector<LoadedAcousticProbe> loadAcousticsIndex(const std::string& sceneSourcePath)
{
    std::vector<LoadedAcousticProbe> probes;
    const std::string sidecarDirStr = acousticsSidecarDir(sceneSourcePath);
    if (sidecarDirStr.empty())
    {
        return probes;  // In-memory scene — no sidecar to read.
    }

    namespace fs = std::filesystem;
    const fs::path sidecarDir(sidecarDirStr);
    const fs::path indexPath = sidecarDir / "acoustics_index.json";

    std::error_code ec;
    if (!fs::exists(indexPath, ec))
    {
        return probes;  // Unbaked scene — caller falls back to authored zones.
    }

    // A bake of a large scene is well under these; more is not an index.
    constexpr std::uintmax_t MAX_INDEX_BYTES = 4ULL * 1024ULL * 1024ULL;
    constexpr std::size_t MAX_BAKED_PROBES = 4096;

    const std::optional<nlohmann::json> loaded =
        JsonSizeCap::loadJsonWithSizeCap(indexPath.string(), "[ReverbSystem]", MAX_INDEX_BYTES);
    if (!loaded)
    {
        return probes;
    }
    const nlohmann::json& j = *loaded;

    if (!j.contains("probes") || !j["probes"].is_array())
    {
        return probes;
    }

    for (const auto& p : j["probes"])
    {
        if (probes.size() >= MAX_BAKED_PROBES)
        {
            Logger::warning("[ReverbSystem] acoustics index has more than "
                            + std::to_string(MAX_BAKED_PROBES) + " probes; the rest are ignored");
            break;
        }
        if (!p.contains("position") || !p["position"].is_array() || p["position"].size() != 3 ||
            !p.contains("ir") || !p["ir"].is_string())
        {
            continue;  // Malformed entry — skip it, keep the rest.
        }

        const std::string irFile = p["ir"].get<std::string>();
        // The index stores a bare filename in the sidecar dir; anything else is
        // refused (loadReverbIr's sandbox is the second line of defence).
        if (irFile.empty() || irFile == "." || irFile == ".."
            || irFile.find('/') != std::string::npos || irFile.find('\\') != std::string::npos
            || !PathSandbox::isSafeRelativeAsset(irFile))
        {
            continue;
        }

        LoadedAcousticProbe probe;
        try
        {
            probe.position        = glm::vec3(p["position"][0].get<float>(),
                                              p["position"][1].get<float>(),
                                              p["position"][2].get<float>());
            probe.influenceRadius = p.value("influenceRadius", 10.0f);
            probe.id              = p.value("id", 0u);
        }
        catch (const nlohmann::json::exception&)
        {
            continue;  // Wrong-typed field — malformed like the cases above.
        }
        probe.irPath = (sidecarDir / irFile).string();
        probes.push_back(std::move(probe));
    }

    if (!probes.empty())
    {
        Logger::info("[ReverbSystem] loaded " + std::to_string(probes.size())
                     + " baked acoustic probe(s) from " + indexPath.string());
    }
    return probes;
}

bool ReverbSystem::initialize(Engine& engine)
{
    m_engine = &engine;

    // All systems are registered before initializeAll(), so AudioSystem
    // resolves here; borrow its AudioEngine (a stable member reference — the
    // device comes up later in AudioSystem::initialize). Null only in test
    // harnesses with no AudioSystem, where update() then no-ops.
    if (AudioSystem* audioSys = engine.getSystemRegistry().getSystem<AudioSystem>())
    {
        m_audioEngine = &audioSys->getAudioEngine();
    }
    return true;
}

void ReverbSystem::shutdown()
{
    // A running bake stops before its next probe and before it commits; the
    // worker holds its own copies, so it outlives this system safely.
    m_bakeJob.cancel();
    m_staleCheckJob.cancel();
    m_engine      = nullptr;
    m_audioEngine = nullptr;
}

void ReverbSystem::onSceneLoad(Scene& /*scene*/)
{
    m_preloadListStale = true;
}

void ReverbSystem::listIrsToPreload(Scene& scene)
{
    m_irsToPreload.clear();
    m_irPreloadNext    = 0;
    m_preloadListStale = false;
    for (const LoadedAcousticProbe& probe : m_bakedProbes)
    {
        m_irsToPreload.push_back(probe.irPath);
    }
    if (!m_bakedProbes.empty())
    {
        return;  // Probes drive the slot in preference to zones.
    }
    scene.forEachEntity([this](Entity& entity)
    {
        const auto* zone = entity.getComponent<ReverbZoneComponent>();
        if (zone != nullptr && !zone->irPath.empty())
        {
            m_irsToPreload.push_back(zone->irPath);
        }
    });
}

void ReverbSystem::preloadNextIr()
{
    if (m_irPreloadNext >= m_irsToPreload.size() || !m_audioEngine->isReverbEnabled()
        || m_audioEngine->reverbBackend() != AudioEngine::ReverbBackend::Convolution)
    {
        return;
    }
    m_audioEngine->preloadReverbIrs({m_irsToPreload[m_irPreloadNext]});
    ++m_irPreloadNext;
    if (m_audioEngine->reverbIrPoolBytes() >= m_audioEngine->reverbIrPoolLimitBytes())
    {
        m_irPreloadNext = m_irsToPreload.size();  // full: the rest load on demand
    }
}

bool ReverbSystem::playIr(const std::string& irPath)
{
    if (irPath == m_attachedIrPath)
    {
        return true;
    }
    const unsigned int buffer = m_audioEngine->loadReverbIr(irPath);
    if (buffer == 0)
    {
        return false;
    }
    m_audioEngine->attachReverbIr(buffer);
    m_attachedIrPath = irPath;
    m_slotWetGain    = 0.0f;
    return true;
}

void ReverbSystem::driveSlot(float targetWetGain, const std::string& irPath,
                             const ReverbParams* preset, float deltaTime)
{
    const float target = std::min(targetWetGain, m_audioEngine->reverbWetCap());
    const float slew   = std::clamp(deltaTime * kReverbGainSlewPerSec, 0.0f, 1.0f);
    m_slotWetGain      = slewReverbWetGain(m_slotWetGain, target, slew);

    const bool playsIr = !irPath.empty() && playIr(irPath);
    if (!playsIr && preset != nullptr)
    {
        if (!m_attachedIrPath.empty())
        {
            m_attachedIrPath.clear();
            m_slotWetGain = 0.0f;
        }
        m_audioEngine->setReverbParams(*preset);
    }
    m_audioEngine->setReverbWetGain(m_slotWetGain);
}

void ReverbSystem::update(float deltaTime)
{
    if (m_engine == nullptr)
    {
        return;
    }
    pollAcousticsJobs();
    startOwedStaleCheck();
    if (m_audioEngine == nullptr)
    {
        return;  // No slot to drive.
    }

    Scene* scene = m_engine->getSceneManager().getActiveScene();
    if (scene == nullptr)
    {
        return;
    }

    // The listener is the camera (single-listener engine). PostCamera phase
    // guarantees the camera has been stepped this frame.
    const glm::vec3 listenerPos = m_engine->getCamera().getPosition();

    // --- B4: (re)load the scene's baked acoustic probes when it changes.
    // Cheap identity check per frame; the file read happens only on a switch or
    // an explicit invalidate (a re-bake).
    if (scene != m_bakedScene || scene->getSourcePath() != m_bakedScenePath)
    {
        m_bakedScene     = scene;
        m_bakedScenePath = scene->getSourcePath();
        m_bakedProbes    = loadAcousticsIndex(m_bakedScenePath);
        m_bakedProbePositions.clear();
        m_bakedProbePositions.reserve(m_bakedProbes.size());
        for (const LoadedAcousticProbe& p : m_bakedProbes)
        {
            m_bakedProbePositions.push_back(p.position);
        }

        // A new scene or a re-bake may have written IRs that failed before.
        m_audioEngine->forgetFailedReverbIrLoads();
        m_preloadListStale = true;

        // Owe a check that the loaded bake still matches the scene (design
        // §6.3); it runs off the main thread, in the editor only.
        m_staleCheckJob.cancel();
        m_staleTracker.onBakeLoaded(m_bakedScenePath, acousticsSidecarDir(m_bakedScenePath),
                                    !m_bakedProbes.empty());
        startOwedStaleCheck();
    }

    // Pool the IRs ahead of the listener, one per frame: a read and decode
    // takes milliseconds, so loading them all at once, or on the frame the
    // listener first reaches one, would miss the frame budget.
    if (m_preloadListStale)
    {
        listIrsToPreload(*scene);
    }
    preloadNextIr();

    // A baked scene drives the slot from the nearest probe IR, in preference to
    // authored zones (§6.3). When it declines (reverb off, parametric backend,
    // or no bake) the authored-zone path below runs unchanged.
    if (driveFromBakedProbes(listenerPos, deltaTime, *scene))
    {
        return;
    }

    // --- Gather zones once; reused for listener selection and per-source send.
    struct GatheredZone
    {
        glm::vec3          center;
        float              coreRadius;
        float              falloffBand;
        ReverbParams       params;
        float              wetGain;
        const std::string* irPath;  // Borrows the component string; valid this
                                     // frame (the scene is not mutated below).
        const std::string* name;    // Borrows the entity name (Debug read-out).
    };
    std::vector<GatheredZone> zones;
    // AX2 R4 — the master toggle simply short-circuits the gather: an empty zone
    // set makes selectReverbZone report dry, so the slot slews to 0 and no source
    // gets a send. No separate "disabled" branch needed.
    if (m_audioEngine->isReverbEnabled())
    {
        scene->forEachEntity([&](Entity& entity)
        {
            auto* z = entity.getComponent<ReverbZoneComponent>();
            if (z == nullptr)
            {
                return;
            }
            zones.push_back({ entity.getWorldPosition(), z->coreRadius,
                              z->falloffBand, reverbPresetParams(z->preset),
                              z->wetGain, &z->irPath, &entity.getName() });
        });
    }

    // --- Pick the winning zone (+ neighbour) from the listener position.
    std::vector<ReverbZoneEval> evals;
    evals.reserve(zones.size());
    for (const GatheredZone& z : zones)
    {
        evals.push_back({ glm::length(z.center - listenerPos),
                          z.coreRadius, z.falloffBand, z.params, z.wetGain });
    }
    const ReverbSelection sel = selectReverbZone(evals);

    // Record the winner for the Debug tab (empty when dry / disabled). The
    // explicit size check both states the invariant (sel.winner indexes the
    // 1:1 `evals`/`zones` vectors) and satisfies cppcheck's value-flow, which
    // can't correlate `evals.size()` with `zones.size()` across the call.
    m_winningZoneName.clear();
    if (sel.winner >= 0 &&
        static_cast<std::size_t>(sel.winner) < zones.size())
    {
        m_winningZoneName = *zones[static_cast<std::size_t>(sel.winner)].name;
    }

    // --- Drive the slot: character (params or IR swap) + slewed wet gain.
    // Outside every zone the slot keeps its room, so the tail fades out as it
    // was. The blended preset costs nothing when unchanged, and setReverbParams
    // itself no-ops when there is no slot.
    static const std::string NO_IR;
    const std::string* winnerIr = &NO_IR;
    const ReverbParams* preset  = nullptr;
    if (sel.winner >= 0)
    {
        preset = &sel.blendedParams;
        if (m_audioEngine->reverbBackend() == AudioEngine::ReverbBackend::Convolution)
        {
            winnerIr = zones[static_cast<std::size_t>(sel.winner)].irPath;
        }
    }
    driveSlot(sel.targetWetGain, *winnerIr, preset, deltaTime);

    // --- Per-source send: unity for any spatial source inside any zone, else 0
    //     (v1 policy — audio_source_state.h). ReverbSystem writes reverbSend;
    //     AudioSystem's compose loop reads it the same frame (AX1 pattern).
    scene->forEachEntity([&](Entity& entity)
    {
        auto* s = entity.getComponent<AudioSourceComponent>();
        if (s == nullptr)
        {
            return;
        }
        float send = 0.0f;
        if (s->spatial)
        {
            const glm::vec3 sourcePos = entity.getWorldPosition();
            for (const GatheredZone& z : zones)
            {
                if (computeReverbZoneWeight(z.coreRadius, z.falloffBand,
                                            glm::length(z.center - sourcePos)) > 0.0f)
                {
                    send = 1.0f;
                    break;
                }
            }
        }
        s->reverbSend = send;
    });
}

bool ReverbSystem::driveFromBakedProbes(const glm::vec3& listenerPos, float deltaTime,
                                        Scene& scene)
{
    // Baked probes are IR-only, so they need the convolution backend; on a
    // parametric-only device (no AL_SOFTX_convolution_effect) fall back to the
    // authored-zone path. Reverb disabled or unbaked scene → defer too.
    if (!m_audioEngine->isReverbEnabled() ||
        m_audioEngine->reverbBackend() != AudioEngine::ReverbBackend::Convolution ||
        m_bakedProbes.empty())
    {
        return false;
    }

    // Nearest probe wins (the pure lookup shared with the placement/bake code).
    const int winner = nearestAcousticProbeIndex(m_bakedProbePositions, listenerPos);
    if (winner < 0)
    {
        return false;  // Defensive: non-empty above, so unreachable.
    }
    const LoadedAcousticProbe& probe = m_bakedProbes[static_cast<std::size_t>(winner)];
    const bool inside =
        glm::length(probe.position - listenerPos) <= probe.influenceRadius;

    // Inside the nearest probe's reach the slot is fully wet, beyond it dry.
    driveSlot(inside ? 1.0f : 0.0f, probe.irPath, nullptr, deltaTime);

    m_winningZoneName = inside ? ("probe #" + std::to_string(probe.id)) : std::string();

    // Per-source send: unity for any spatial source inside any probe's influence,
    // else 0 — the baked analogue of the zone send loop.
    scene.forEachEntity([&](Entity& entity)
    {
        auto* s = entity.getComponent<AudioSourceComponent>();
        if (s == nullptr)
        {
            return;
        }
        float send = 0.0f;
        if (s->spatial)
        {
            const glm::vec3 sourcePos = entity.getWorldPosition();
            for (const LoadedAcousticProbe& p : m_bakedProbes)
            {
                if (glm::length(p.position - sourcePos) <= p.influenceRadius)
                {
                    send = 1.0f;
                    break;
                }
            }
        }
        s->reverbSend = send;
    });

    return true;
}

AcousticBakeResult ReverbSystem::bakeAcoustics(Scene& scene)
{
    AcousticBakeResult result;  // ok == false by default (nothing written yet).

    if (m_engine == nullptr)
    {
        Logger::warning("[ReverbSystem] bakeAcoustics: system not initialised.");
        return result;
    }

    // The bake writes into the scene's sidecar dir; an unsaved (in-memory) scene
    // has no path to anchor it. Fail cleanly so the UI can say "save first".
    const std::string outputDir = acousticsSidecarDir(scene.getSourcePath());
    if (outputDir.empty())
    {
        Logger::warning("[ReverbSystem] bakeAcoustics: scene has no on-disk path — "
                        "save the scene before baking acoustics.");
        return result;
    }

    if (m_bakeJob.isActive())
    {
        Logger::warning("[ReverbSystem] bakeAcoustics: a background bake is still running.");
        return result;
    }

    result = bakeScene(scene, m_engine->getPhysicsWorld(), m_engine->getJobSystem(),
                       outputDir, BakeParams{});

    // A re-bake replaces the sidecar; drop the cached probes so `update()` reloads
    // the fresh IRs next frame without needing a scene reload.
    invalidateBakedProbes();
    return result;
}

bool ReverbSystem::startBakeAcoustics(Scene& scene)
{
    if (m_engine == nullptr)
    {
        Logger::warning("[ReverbSystem] startBakeAcoustics: system not initialised.");
        return false;
    }
    if (m_bakeJob.isActive())
    {
        Logger::warning("[ReverbSystem] startBakeAcoustics: a bake is already running.");
        return false;
    }
    const std::string outputDir = acousticsSidecarDir(scene.getSourcePath());
    if (outputDir.empty())
    {
        Logger::warning("[ReverbSystem] startBakeAcoustics: scene has no on-disk path — "
                        "save the scene before baking acoustics.");
        return false;
    }

    // The bake answers the staleness question for its own scene; a running
    // check is owed again, in case the bake fails.
    if (m_staleCheckJob.isActive())
    {
        m_staleCheckJob.cancel();
        m_staleTracker.onCheckInterrupted(m_staleCheckScenePath,
                                          acousticsSidecarDir(m_staleCheckScenePath));
    }
    return m_bakeJob.start(scene, m_engine->getPhysicsWorld(), m_engine->getJobSystem(),
                           outputDir, BakeParams{}, false);
}

void ReverbSystem::pollAcousticsJobs()
{
    if (std::shared_ptr<const AcousticBakeResult> result = m_bakeJob.takeResult())
    {
        m_lastBakeResult = result;
        Scene* current = m_engine != nullptr ? m_engine->getSceneManager().getActiveScene() : nullptr;
        const std::string currentSidecar =
            current != nullptr ? acousticsSidecarDir(current->getSourcePath()) : std::string();
        if (m_staleTracker.onBakeFinished(m_bakeJob.outputDir(), currentSidecar, result->ok,
                                          result->upToDate))
        {
            invalidateBakedProbes();  // Reload the fresh IRs next update, unchecked.
        }
        if (result->ok)
        {
            Logger::info("[ReverbSystem] acoustic bake finished: " +
                         std::to_string(result->probes.size()) + " probe IR(s)" +
                         (result->upToDate ? " already up to date." : " written."));
        }
    }

    if (std::shared_ptr<const AcousticBakeResult> check = m_staleCheckJob.takeResult())
    {
        const bool wasStale = m_staleTracker.isStale();
        m_staleTracker.onCheckFinished(m_staleCheckScenePath, m_bakedScenePath, check->upToDate);
        if (m_staleTracker.isStale() && !wasStale)
        {
            Logger::warning("[ReverbSystem] the baked acoustics of '" + m_bakedScenePath +
                            "' are out of date: its static geometry, acoustic probes or bake "
                            "settings changed since the bake. Bake acoustics again.");
        }
    }
}

void ReverbSystem::startOwedStaleCheck()
{
    if (m_engine == nullptr)
    {
        return;
    }
    std::string scenePath;
    if (!m_staleTracker.takeCheckToStart(m_bakeJob.isActive() || m_staleCheckJob.isActive(),
                                         m_engine->isEditorEditing(), scenePath))
    {
        return;
    }
    Scene* scene = m_engine->getSceneManager().getActiveScene();
    if (scene == nullptr || scene->getSourcePath() != scenePath)
    {
        return;  // Moved on; the next scene's load owes its own check.
    }
    m_staleCheckScenePath = scenePath;
    m_staleCheckJob.start(*scene, m_engine->getPhysicsWorld(), m_engine->getJobSystem(),
                          acousticsSidecarDir(scenePath), BakeParams{}, true);
}

} // namespace Vestige
