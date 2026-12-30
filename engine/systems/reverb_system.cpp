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
#include <tuple>
#include <utility>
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
    // The echo files are held to the same rule when they are read.
    if (PathSandbox::validateDirectlyInFolder(indexPath, sidecarDir).empty())
    {
        Logger::warning("[ReverbSystem] " + indexPath.string()
                        + " is not read: it, or its folder, is a link");
        return probes;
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
    if (const auto version = j.find("version"); version == j.end() || *version != kAcousticsIndexVersion)
    {
        Logger::warning("[ReverbSystem] " + indexPath.string() + " is from an earlier version: its "
                        "rooms play at a usual level but ring for the wrong time. Bake acoustics "
                        "again.");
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
            probe.wetGain         = std::clamp(p.value("wetGain", probe.wetGain), 0.0f, 1.0f);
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
    m_slots       = {};
    m_currentSlot = -1;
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
    if (!m_audioEngine->preloadReverbIr(m_irsToPreload[m_irPreloadNext], m_engine->getJobSystem()))
    {
        return;
    }
    ++m_irPreloadNext;
    if (m_audioEngine->reverbIrPoolBytes() >= m_audioEngine->reverbIrPoolLimitBytes())
    {
        m_irPreloadNext = m_irsToPreload.size();  // full: the rest load on demand
    }
}

float ReverbSystem::currentWetGain() const
{
    return m_currentSlot >= 0 ? m_slots[static_cast<std::size_t>(m_currentSlot)].wetGain : 0.0f;
}

int ReverbSystem::slotHolding(const std::string& irPath) const
{
    for (int slot = kPresetReverbSlot + 1; slot < kReverbSlots; ++slot)
    {
        if (!irPath.empty() && m_slots[static_cast<std::size_t>(slot)].irPath == irPath)
        {
            return slot;
        }
    }
    return -1;
}

void ReverbSystem::prepareIrs()
{
    // One a frame, and before the listener reaches it: the driver takes up to a
    // few milliseconds to prepare an IR. Workers read the files.
    if (!prepareNearestRooms())
    {
        preloadNextIr();
    }
}

bool ReverbSystem::prepareNearestRooms()
{
    // A room that holds a slot keeps it until another is clearly nearer, so a
    // listener between two rooms does not have them prepared in turn.
    constexpr float HELD_ROOM_LEAD_METRES = 2.0f;
    for (IrRoom& room : m_irRooms)
    {
        if (slotHolding(*room.irPath) >= 0)
        {
            room.distance -= HELD_ROOM_LEAD_METRES;
        }
    }
    std::sort(m_irRooms.begin(), m_irRooms.end(), [](const IrRoom& a, const IrRoom& b)
    {
        return std::tie(b.winner, a.distance, *a.irPath) < std::tie(a.winner, b.distance, *b.irPath);
    });
    // Several rooms may share one IR; the nearest of them stands for all.
    constexpr std::size_t IR_SLOTS = kReverbSlots - kPresetReverbSlot - 1;
    std::size_t rooms = 0;
    for (std::size_t i = 0; i < m_irRooms.size() && rooms < IR_SLOTS; ++i)
    {
        const auto kept = m_irRooms.begin() + static_cast<std::ptrdiff_t>(rooms);
        if (std::none_of(m_irRooms.begin(), kept, [&](const IrRoom& room)
                         { return *room.irPath == *m_irRooms[i].irPath; }))
        {
            m_irRooms[rooms++] = m_irRooms[i];
        }
    }
    m_irRooms.resize(rooms);

    int freeSlot = -1;
    for (int slot = kPresetReverbSlot + 1; slot < kReverbSlots; ++slot)
    {
        Slot& held = m_slots[static_cast<std::size_t>(slot)];
        const bool wanted = std::any_of(m_irRooms.begin(), m_irRooms.end(), [&held](const IrRoom& room)
                                        { return *room.irPath == held.irPath; });
        if (!held.irPath.empty() && !wanted && held.wetGain == 0.0f)
        {
            m_audioEngine->attachReverbIr(slot, 0);
            held.irPath.clear();
        }
        if (held.irPath.empty())
        {
            freeSlot = slot;
        }
    }
    m_winnersIrIsComing = false;
    for (const IrRoom& room : m_irRooms)
    {
        if (slotHolding(*room.irPath) >= 0)
        {
            continue;
        }
        // Asked for even while the rooms being left still hold every slot, so
        // that its file is read by the time one of them falls silent.
        const unsigned int buffer =
            m_audioEngine->requestReverbIr(*room.irPath, m_engine->getJobSystem());
        if (room.winner)
        {
            m_winnersIrIsComing = buffer != 0 || m_audioEngine->isReadingReverbIr(*room.irPath);
        }
        if (buffer != 0 && freeSlot >= 0)
        {
            m_audioEngine->attachReverbIr(freeSlot, buffer);
            m_slots[static_cast<std::size_t>(freeSlot)].irPath = *room.irPath;
            return true;
        }
    }
    return false;
}

void ReverbSystem::playRoom(float targetWetGain, const std::string& irPath,
                            const ReverbParams* preset, float deltaTime)
{
    int slot = slotHolding(irPath);
    // While a room's IR is on its way it stays silent, rather than start with
    // the preset and change its sound a moment later. A read takes some
    // milliseconds, but on a machine with few cores it can queue behind long
    // background work, a bake say: then the preset plays until it is there.
    // The wait for a slot is not counted; it ends with the last room's echo.
    constexpr float LONGEST_SILENT_READ_SECONDS = 0.5f;
    if (slot >= 0 || irPath != m_awaitedIr)
    {
        m_awaitedIr = irPath;
        m_irReadSeconds = 0.0f;
    }
    if (m_audioEngine->isReadingReverbIr(irPath))
    {
        m_irReadSeconds += deltaTime;
    }
    const bool waitsForIr = m_winnersIrIsComing && m_irReadSeconds < LONGEST_SILENT_READ_SECONDS;
    if (slot < 0 && preset != nullptr && !waitsForIr)
    {
        m_audioEngine->setReverbParams(*preset);
        slot = kPresetReverbSlot;
    }
    const bool nothingToPlay = slot < 0;
    const bool entered = !nothingToPlay && slot != m_currentSlot;
    if (entered)
    {
        m_currentSlot = slot;
    }

    const float slew = std::clamp(deltaTime * kReverbGainSlewPerSec, 0.0f, 1.0f);
    int fading = -1;
    for (int i = 0; i < kReverbSlots; ++i)
    {
        constexpr float SILENT = 1e-4f;  // -80 dB: done fading out
        float& gain = m_slots[static_cast<std::size_t>(i)].wetGain;
        const bool current = i == m_currentSlot;
        const float target =
            current && !nothingToPlay ? std::min(targetWetGain, m_audioEngine->reverbWetCap()) : 0.0f;
        if (!(current && entered))
        {
            gain = slewReverbWetGain(gain, target, slew);
        }
        if (target <= 0.0f && gain < SILENT)
        {
            gain = 0.0f;
        }
        m_audioEngine->setReverbWetGain(i, gain);
        if (!current && gain > 0.0f)
        {
            fading = i;
        }
    }

    // Sounds feed the room being left until it is silent, and otherwise the
    // next one along, so that one already rings when the listener enters it.
    int other = fading;
    for (const IrRoom& room : m_irRooms)
    {
        const int held = slotHolding(*room.irPath);
        if (other < 0 && held != m_currentSlot)
        {
            other = held;
        }
    }
    // A slot keeps its send while it has one: a sound moved to another send
    // would start in it anew.
    const bool swapped = m_currentSlot >= 0 && m_currentSlot == m_sends[1];
    const bool otherIsFirst = other >= 0 && other == m_sends[0];
    m_sends = {{m_currentSlot, other}};
    if ((swapped || otherIsFirst) && m_audioEngine->reverbSendCount() > 1)
    {
        std::swap(m_sends[0], m_sends[1]);
    }
    m_audioEngine->setReverbSends(m_sends[0], m_sends[1]);
}

void ReverbSystem::sendSoundsToReverb(Scene& scene)
{
    m_audioEngine->setReverbRegions(m_regions);
    scene.forEachEntity([this](Entity& entity)
    {
        if (auto* source = entity.getComponent<AudioSourceComponent>())
        {
            // Unity or nothing (v1 policy, audio_source_state.h). AudioSystem's
            // compose loop reads it the same frame.
            source->reverbSend =
                source->spatial && isInsideReverb(m_regions, entity.getWorldPosition()) ? 1.0f : 0.0f;
        }
    });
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
        m_bakedProbeRadii.clear();
        for (const LoadedAcousticProbe& p : m_bakedProbes)
        {
            m_bakedProbePositions.push_back(p.position);
            m_bakedProbeRadii.push_back(p.influenceRadius);
        }

        m_audioEngine->setSceneAcousticsDir(acousticsSidecarDir(m_bakedScenePath));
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

    if (m_preloadListStale)
    {
        listIrsToPreload(*scene);
    }

    // Both paths below list the rooms and regions of this frame anew.
    m_irRooms.clear();
    m_regions.clear();

    // A baked scene plays the IR of the probe the listener is at, in preference
    // to authored zones (§6.3). When it declines (the listener is in no probe's
    // room, reverb off, parametric backend, or no bake) the authored zones play;
    // it has then listed the probes' rooms and regions beside theirs.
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
    // set makes selectReverbZone report dry, so the slots slew to 0 and no source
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

    // --- Drive the slots: character (params or IR) + slewed wet gain. Outside
    // every zone the last room fades out as it was. The blended preset costs
    // nothing when unchanged, and setReverbParams itself no-ops when there is
    // no slot.
    const bool playsIrs = m_audioEngine->reverbBackend() == AudioEngine::ReverbBackend::Convolution;
    for (std::size_t i = 0; i < zones.size(); ++i)
    {
        const GatheredZone& z = zones[i];
        const float reach = z.coreRadius + std::max(z.falloffBand, 0.0f);
        m_regions.push_back({ z.center, reach });
        if (playsIrs && !z.irPath->empty())
        {
            m_irRooms.push_back({ z.irPath, evals[i].distance - reach,
                                  static_cast<int>(i) == sel.winner });
        }
    }
    prepareIrs();
    static const std::string NO_IR;
    const bool winnerHasIr = playsIrs && sel.winner >= 0;
    playRoom(sel.targetWetGain,
             winnerHasIr ? *zones[static_cast<std::size_t>(sel.winner)].irPath : NO_IR,
             sel.winner >= 0 ? &sel.blendedParams : nullptr, deltaTime);
    sendSoundsToReverb(*scene);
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

    // A probe whose file is missing or damaged has no room to play.
    const auto isUsable = [this](std::size_t i)
    {
        return !m_audioEngine->isReverbIrKnownToFail(m_bakedProbes[i].irPath);
    };
    // The index is of the probe nearest in proportion to its reach, so when
    // that one does not reach the listener, none does.
    const int nearest =
        acousticProbeIndexAt(m_bakedProbePositions, m_bakedProbeRadii, listenerPos, isUsable);
    const LoadedAcousticProbe* room = nullptr;  // the probe whose room the listener is in
    for (std::size_t i = 0; i < m_bakedProbes.size(); ++i)
    {
        const LoadedAcousticProbe& probe = m_bakedProbes[i];
        if (!isUsable(i))
        {
            continue;
        }
        const float toEdge = glm::distance(probe.position, listenerPos) - probe.influenceRadius;
        const bool holdsListener = static_cast<int>(i) == nearest && toEdge <= 0.0f;
        if (holdsListener)
        {
            room = &probe;
        }
        m_regions.push_back({ probe.position, probe.influenceRadius });
        m_irRooms.push_back({ &probe.irPath, toEdge, holdsListener });
    }
    if (room == nullptr)
    {
        return false;
    }
    prepareIrs();
    playRoom(room->wetGain, room->irPath, nullptr, deltaTime);
    m_winningZoneName = "probe #" + std::to_string(room->id);
    sendSoundsToReverb(scene);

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

const LoadedAcousticProbe* ReverbSystem::bakedProbeAt(const glm::vec3& position) const
{
    static constexpr float SAME_PLACE = 0.001f;  // metres
    const auto found = std::find_if(m_bakedProbes.begin(), m_bakedProbes.end(),
                                    [&position](const LoadedAcousticProbe& probe)
                                    { return glm::distance(probe.position, position) < SAME_PLACE; });
    return found != m_bakedProbes.end() ? &*found : nullptr;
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
