// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file audio_panel.cpp
/// @brief AudioPanel — editor UI over the Phase 10 audio pipeline.
#include "editor/panels/audio_panel.h"

#include "editor/dialog_layout.h"
#include "audio/acoustic_baker.h"
#include "audio/acoustic_probe_component.h"
#include "audio/ambient_zone_component.h"
#include "audio/audio_attenuation.h"
#include "audio/audio_engine.h"
#include "audio/audio_mix_monitor.h"
#include "audio/audio_spectrum.h"
#include "audio/audio_hrtf.h"
#include "audio/audio_output_mode.h"
#include "audio/audio_source_component.h"
#include "audio/reverb_zone_component.h"
#include "core/settings.h"
#include "core/settings_editor.h"
#include "editor/command_history.h"
#include "editor/commands/component_property_command.h"
#include "editor/commands/create_entity_command.h"
#include "editor/commands/delete_entity_command.h"
#include "scene/component_limits.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "systems/ambient_system.h"
#include "systems/audio_system.h"
#include "systems/reverb_system.h"

#include <imgui.h>
#include <implot.h>

#include <algorithm>
#include <filesystem>
#include <cmath>
#include <cstdio>
#include <memory>
#include <tuple>
#include <utility>

namespace Vestige
{

namespace
{

/// The Zones tab lists reverb zones, acoustic probes and ambient zones in one
/// window, and one entity can be in several lists. Scoping each row by its
/// list keeps their ImGui IDs apart.
void pushZoneRowId(const char* list, std::uint32_t entityId)
{
    ImGui::PushID(list);
    ImGui::PushID(static_cast<int>(entityId));
}

void popZoneRowId()
{
    ImGui::PopID();
    ImGui::PopID();
}

// The fields of each component this panel edits. A probe's baked path is left
// out: the bake writes it, not the user.
auto editedFields(ReverbZoneComponent& c)
{
    return std::tie(c.coreRadius, c.falloffBand, c.preset, c.irPath, c.wetGain);
}

auto editedFields(AcousticProbeComponent& c)
{
    return std::tie(c.influenceRadius);
}

auto editedFields(AmbientZoneComponent& c)
{
    return std::tie(c.zone.clipPath, c.zone.coreRadius, c.zone.falloffBand, c.zone.maxVolume,
                    c.zone.priority, c.windows, c.oneShotClips, c.oneShotVolume,
                    c.minIntervalSeconds, c.maxIntervalSeconds);
}

auto editedFields(AudioSourceComponent& c)
{
    return std::tie(c.volume, c.pitch, c.minDistance, c.maxDistance);
}

template <typename... T>
std::tuple<T...> copyOf(const std::tuple<T&...>& fields)
{
    return fields;
}

/// An entity's name and the edited fields of its Comp, for undo.
template <typename Comp>
struct EditedState
{
    std::string name;
    decltype(copyOf(editedFields(std::declval<Comp&>()))) fields;

    static EditedState capture(const Entity& entity, Comp& component)
    {
        return {entity.getName(), copyOf(editedFields(component))};
    }
    bool operator==(const EditedState& o) const { return name == o.name && fields == o.fields; }
};

} // namespace

void AudioPanel::recordCreated(Scene& scene, const Entity& entity)
{
    if (m_history != nullptr)
    {
        m_history->execute(std::make_unique<CreateEntityCommand>(scene, entity.getId()));
    }
}

bool AudioPanel::removeEntity(Scene& scene, std::uint32_t entityId)
{
    if (m_history == nullptr)
    {
        return scene.removeEntity(entityId);
    }
    if (scene.findEntityById(entityId) == nullptr)
    {
        return false;
    }
    m_history->execute(std::make_unique<DeleteEntityCommand>(scene, entityId));
    return true;
}

template <typename Comp, typename DrawFn>
void AudioPanel::editEntity(Scene& scene, Entity& entity, Comp& component,
                            const char* description, DrawFn&& drawWidgets)
{
    using State = EditedState<Comp>;
    const std::uint32_t id = entity.getId();
    const State frameStart = State::capture(entity, component);

    ImGui::BeginGroup();
    drawWidgets();
    ImGui::EndGroup();
    const bool held = ImGui::IsItemActive();  // a widget inside the group

    const State* heldBefore =
        (m_heldEntity == id) ? std::any_cast<State>(&m_heldBefore) : nullptr;
    const State before = (heldBefore != nullptr) ? *heldBefore : frameStart;
    if (held)
    {
        m_heldBefore = before;
        m_heldEntity = id;
        return;
    }
    if (heldBefore != nullptr)
    {
        m_heldBefore.reset();
        m_heldEntity = 0;
    }

    const State after = State::capture(entity, component);
    if (m_history == nullptr || before == after)
    {
        return;
    }
    m_history->execute(std::make_unique<ComponentPropertyCommand<State>>(
        before, after, description,
        [&scene, id](const State& state)
        {
            Entity* target = scene.findEntityById(id);
            if (target == nullptr)
            {
                return;
            }
            target->setName(state.name);
            if (auto* comp = target->getComponent<Comp>())
            {
                editedFields(*comp) = state.fields;
            }
        }));
}

// ----- State mutators (ImGui-free, unit-testable) ----------------

Entity* AudioPanel::createReverbZone(Scene& scene)
{
    Entity* entity = scene.createEntity("Reverb Zone");
    entity->addComponent<ReverbZoneComponent>();
    m_selectedReverbZoneEntity = entity->getId();
    recordCreated(scene, *entity);
    return entity;
}

bool AudioPanel::removeReverbZone(Scene& scene, std::uint32_t entityId)
{
    const bool removed = removeEntity(scene, entityId);
    if (removed && m_selectedReverbZoneEntity == entityId)
    {
        m_selectedReverbZoneEntity = 0;
    }
    return removed;
}

Entity* AudioPanel::createAcousticProbe(Scene& scene)
{
    Entity* entity = scene.createEntity("Acoustic Probe");
    entity->addComponent<AcousticProbeComponent>();
    m_selectedAcousticProbeEntity = entity->getId();
    recordCreated(scene, *entity);
    return entity;
}

bool AudioPanel::removeAcousticProbe(Scene& scene, std::uint32_t entityId)
{
    const bool removed = removeEntity(scene, entityId);
    if (removed && m_selectedAcousticProbeEntity == entityId)
    {
        m_selectedAcousticProbeEntity = 0;
    }
    return removed;
}

Entity* AudioPanel::createSoundEmitter(Scene& scene)
{
    Entity* entity = scene.createEntity("Sound Emitter");
    entity->addComponent<AudioSourceComponent>();
    recordCreated(scene, *entity);
    return entity;
}

bool AudioPanel::startPreview(AudioEngine& engine, const AudioSourceComponent& source)
{
    stopPreview(engine);
    if (source.clipPath.empty())
    {
        return false;
    }
    m_previewSource = engine.playSound2D(source.clipPath, source.volume, source.bus);
    m_previewTicket = engine.playbackTicket(m_previewSource);
    return m_previewSource != 0;
}

void AudioPanel::stopPreview(AudioEngine& engine)
{
    if (engine.ownsPlayback(m_previewSource, m_previewTicket))
    {
        engine.stopSound(m_previewSource);
    }
    m_previewSource = 0;
    m_previewTicket = 0;
}

bool AudioPanel::isPreviewing(const AudioEngine& engine) const
{
    return engine.isOwnedPlaybackPlaying(m_previewSource, m_previewTicket);
}

Entity* AudioPanel::createAmbientZone(Scene& scene)
{
    Entity* entity = scene.createEntity("Ambient Zone");
    entity->addComponent<AmbientZoneComponent>();
    m_selectedAmbientZoneEntity = entity->getId();
    recordCreated(scene, *entity);
    return entity;
}

bool AudioPanel::removeAmbientZone(Scene& scene, std::uint32_t entityId)
{
    const bool removed = removeEntity(scene, entityId);
    if (removed && m_selectedAmbientZoneEntity == entityId)
    {
        m_selectedAmbientZoneEntity = 0;
    }
    return removed;
}

void AudioPanel::setSourceMuted(std::uint32_t entityId, bool muted)
{
    muteSolo().setMuted(entityId, muted);
}

bool AudioPanel::isSourceMuted(std::uint32_t entityId) const
{
    return muteSolo().isMuted(entityId);
}

void AudioPanel::setSourceSoloed(std::uint32_t entityId, bool soloed)
{
    muteSolo().setSoloed(entityId, soloed);
}

bool AudioPanel::isSourceSoloed(std::uint32_t entityId) const
{
    return muteSolo().isSoloed(entityId);
}

float AudioPanel::computeEffectiveSourceGain(std::uint32_t entityId, AudioBus bus) const
{
    if (muteSolo().gainMultiplier(entityId) == 0.0f)
    {
        return 0.0f;
    }
    // Read through mixer() so the effective gain follows the engine
    // mixer when wired, or the local fallback otherwise.
    const float bus_ = effectiveBusGain(mixer(), bus);
    const float duck = std::max(0.0f, std::min(1.0f, duckingState().currentGain));
    return std::max(0.0f, std::min(1.0f, bus_ * duck));
}

// ----- ImGui draw path -------------------------------------------

void AudioPanel::draw(AudioSystem* audioSystem, Scene* scene)
{
    // AX12: reset the Debug-tab activation flag before any early return, so the
    // editor's post-draw poll deactivates the mix monitor on every exit path
    // (window closed / collapsed / another tab selected).
    if (!m_debugTabActive)
    {
        m_hrtfDatasetsValid = false;  // re-query when the Debug tab is next shown
    }
    m_debugTabActive = false;

    if (!m_open) return;

    if (!beginPanel("Audio", &m_open, ImVec2(440.0f, 520.0f)))
    {
        ImGui::End();
        return;
    }

    if (ImGui::BeginTabBar("AudioTabs"))
    {
        if (ImGui::BeginTabItem("Mixer"))
        {
            drawMixerTab();
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Sources"))
        {
            drawSourcesTab(scene, audioSystem);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Zones"))
        {
            drawZonesTab(scene);
            ImGui::EndTabItem();
        }
        if (ImGui::BeginTabItem("Debug"))
        {
            m_debugTabActive = true;  // AX12 activation poll
            drawDebugTab(audioSystem);
            ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }

    ImGui::End();
}

void AudioPanel::drawMixerTab()
{
    ImGui::TextUnformatted("Bus gains");
    ImGui::Separator();

    static const std::pair<AudioBus, const char*> kBuses[] = {
        {AudioBus::Master,  "Master"},
        {AudioBus::Music,   "Music"},
        {AudioBus::Voice,   "Voice"},
        {AudioBus::Sfx,     "Sfx"},
        {AudioBus::Ambient, "Ambient"},
        {AudioBus::Ui,      "UI"},
    };

    // Phase 10.7 slice A3: when wired to SettingsEditor + engine
    // mixer, bus-gain edits flow through the Settings persistence
    // layer. SettingsEditor::mutate triggers AudioMixerApplySink,
    // which writes the engine-owned mixer; the panel's next frame
    // reads the updated value straight from the engine. In the
    // pre-wire fallback path (tests, standalone usage) the panel
    // mutates its own local mixer directly.
    AudioMixer& activeMixer = mixer();
    for (const auto& [bus, label] : kBuses)
    {
        // Phase 10 slice 13.3: route through setBusGain so the
        // [0, 1] clamp policy lives in exactly one place. ImGui's
        // SliderFloat clamps the UI input to the same range anyway,
        // but the pass-through is stylistically consistent with the
        // Settings apply layer.
        float g = activeMixer.getBusGain(bus);
        if (ImGui::SliderFloat(label, &g, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp))
        {
            if (m_settingsEditor != nullptr && m_engineMixer != nullptr)
            {
                const std::size_t idx = static_cast<std::size_t>(bus);
                m_settingsEditor->mutate([idx, g](Settings& s)
                {
                    s.audio.busGains[idx] = g;
                });
            }
            else
            {
                activeMixer.setBusGain(bus, g);
            }
        }
    }

    ImGui::Separator();
    ImGui::TextUnformatted("Dialogue ducking");
    ImGui::Checkbox("Ducked (trigger)", &duckingState().triggered);
    ImGui::SliderFloat("Attack (s)",    &duckingParams().attackSeconds,  0.0f, 1.0f, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("Release (s)",   &duckingParams().releaseSeconds, 0.0f, 1.0f, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::SliderFloat("Duck floor",    &duckingParams().duckFactor,     0.0f, 1.0f, "%.2f",
                       ImGuiSliderFlags_AlwaysClamp);
    ImGui::Text("Current gain: %.2f", static_cast<double>(duckingState().currentGain));
}

void AudioPanel::drawSourcesTab(Scene* scene, AudioSystem* audioSystem)
{
    if (!scene)
    {
        ImGui::TextDisabled("No scene — source list unavailable.");
        return;
    }

    if (ImGui::Button("Add sound emitter"))
    {
        createSoundEmitter(*scene);
    }
    AudioEngine* previewEngine =
        (audioSystem != nullptr && audioSystem->isAvailable())
            ? &audioSystem->getAudioEngine() : nullptr;
    if (previewEngine != nullptr && isPreviewing(*previewEngine))
    {
        ImGui::SameLine();
        if (ImGui::Button("Stop preview"))
        {
            stopPreview(*previewEngine);
        }
    }
    ImGui::TextUnformatted("Active audio sources:");
    ImGui::Separator();

    // One walk collects the sources; only the rows on screen are drawn.
    std::vector<Entity*> sources;
    scene->forEachEntity([&](Entity& entity)
    {
        if (entity.getComponent<AudioSourceComponent>() != nullptr)
        {
            sources.push_back(&entity);
        }
    });
    const bool any = !sources.empty();

    const auto drawSource = [&](Entity& entity)
    {
        auto* src = entity.getComponent<AudioSourceComponent>();

        const std::uint32_t id = entity.getId();

        ImGui::PushID(static_cast<int>(id));
        ImGui::Text("%s", entity.getName().c_str());
        ImGui::SameLine();
        bool muted = isSourceMuted(id);
        if (ImGui::Checkbox("Mute", &muted))
        {
            setSourceMuted(id, muted);
        }
        ImGui::SameLine();
        bool soloed = isSourceSoloed(id);
        if (ImGui::Checkbox("Solo", &soloed))
        {
            setSourceSoloed(id, soloed);
        }
        if (previewEngine != nullptr && !src->clipPath.empty())
        {
            ImGui::SameLine();
            if (ImGui::Button("Preview"))
            {
                startPreview(*previewEngine, *src);
            }
        }

        ImGui::Indent();
        editEntity(*scene, entity, *src, "Change sound emitter", [src]()
        {
            ImGui::SliderFloat("Volume", &src->volume, 0.0f, 1.0f, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            ImGui::SliderFloat("Pitch",  &src->pitch,  0.1f, 4.0f, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp);
            // As in the Inspector, where the same values are edited. A larger
            // value that the scene already holds stays.
            ImGui::DragFloat("Min distance", &src->minDistance, 0.1f, 0.0f,
                             std::max(ComponentLimits::MAX_EXTENT, src->minDistance), "%.2f m",
                             ImGuiSliderFlags_AlwaysClamp);
            ImGui::DragFloat("Max distance", &src->maxDistance, 0.1f, 0.0f,
                             std::max(ComponentLimits::MAX_EXTENT, src->maxDistance), "%.2f m",
                             ImGuiSliderFlags_AlwaysClamp);
        });
        ImGui::Text("Attenuation: %s",
                    attenuationModelLabel(src->attenuationModel));
        ImGui::Unindent();
        ImGui::Separator();
        ImGui::PopID();
    };

    ImGuiListClipper sourceClipper;
    sourceClipper.Begin(static_cast<int>(sources.size()));
    while (sourceClipper.Step())
    {
        for (int i = sourceClipper.DisplayStart; i < sourceClipper.DisplayEnd; ++i)
        {
            drawSource(*sources[static_cast<size_t>(i)]);
        }
    }
    if (!any)
    {
        ImGui::TextDisabled("No AudioSourceComponent in scene.");
    }
}

void AudioPanel::drawZonesTab(Scene* scene)
{
    // One scene walk fills all three zone lists.
    struct ZoneRow
    {
        std::uint32_t id;
        std::string name;
    };
    std::vector<ZoneRow> reverbRows;
    std::vector<ZoneRow> probeRows;
    std::vector<ZoneRow> ambientRows;
    if (scene)
    {
        scene->forEachEntity([&](Entity& entity)
        {
            if (entity.getComponent<ReverbZoneComponent>() != nullptr)
            {
                reverbRows.push_back({entity.getId(), entity.getName()});
            }
            if (entity.getComponent<AcousticProbeComponent>() != nullptr)
            {
                probeRows.push_back({entity.getId(), entity.getName()});
            }
            if (entity.getComponent<AmbientZoneComponent>() != nullptr)
            {
                ambientRows.push_back({entity.getId(), entity.getName()});
            }
        });
    }

    // --- Reverb (real scene ReverbZoneComponent entities, AX2 R4) ---
    ImGui::TextUnformatted("Reverb zones");
    if (!scene)
    {
        ImGui::TextDisabled("No scene — reverb zones unavailable.");
    }
    else
    {
        if (ImGui::Button("Add reverb zone"))
        {
            createReverbZone(*scene);
        }
        ImGui::Separator();

        // List every entity carrying a ReverbZoneComponent (mirrors the
        // Sources tab's scene walk). Selection is by entity id.
        for (const ZoneRow& row : reverbRows)
        {
            pushZoneRowId("reverb", row.id);
            const bool isSelected = (row.id == m_selectedReverbZoneEntity);
            if (ImGui::Selectable(row.name.c_str(), isSelected))
            {
                m_selectedReverbZoneEntity = row.id;
            }
            popZoneRowId();
        }

        Entity* selected = scene->findEntityById(m_selectedReverbZoneEntity);
        ReverbZoneComponent* z =
            selected ? selected->getComponent<ReverbZoneComponent>() : nullptr;
        if (z != nullptr)
        {
            ImGui::Separator();
            pushZoneRowId("reverb", m_selectedReverbZoneEntity);
            editEntity(*scene, *selected, *z, "Change reverb zone", [selected, z]()
            {
                char nameBuf[128];
                std::snprintf(nameBuf, sizeof(nameBuf), "%s",
                              selected->getName().c_str());
                if (ImGui::InputText("Name", nameBuf, sizeof(nameBuf)))
                {
                    selected->setName(nameBuf);
                }
                // Position is the entity transform — set it via the scene
                // hierarchy / gizmo like any entity, not here.
                ImGui::SliderFloat("Core radius",  &z->coreRadius,  0.1f, 100.0f, "%.1f",
                                   ImGuiSliderFlags_AlwaysClamp);
                ImGui::SliderFloat("Falloff band", &z->falloffBand, 0.0f, 100.0f, "%.1f",
                                   ImGuiSliderFlags_AlwaysClamp);
                const char* presets[] = {"Generic", "SmallRoom", "LargeHall",
                                          "Cave", "Outdoor", "Underwater"};
                static_assert(static_cast<int>(ReverbPreset::Underwater) + 1 == IM_ARRAYSIZE(presets),
                              "presets must list every ReverbPreset");
                int presetIdx = static_cast<int>(z->preset);
                if (ImGui::Combo("Preset", &presetIdx, presets, IM_ARRAYSIZE(presets)))
                {
                    z->preset = static_cast<ReverbPreset>(presetIdx);
                }
                char irBuf[256];
                std::snprintf(irBuf, sizeof(irBuf), "%s", z->irPath.c_str());
                if (ImGui::InputText("IR path (convolution)", irBuf, sizeof(irBuf)))
                {
                    z->irPath = irBuf;
                }
                ImGui::SliderFloat("Wet gain", &z->wetGain, 0.0f, 1.0f, "%.2f",
                                   ImGuiSliderFlags_AlwaysClamp);
            });
            if (ImGui::Button("Remove reverb zone"))
            {
                removeReverbZone(*scene, m_selectedReverbZoneEntity);
            }
            popZoneRowId();
        }
    }

    // --- Acoustic probes + offline bake (AX3 B5) ---
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextUnformatted("Acoustic probes (baked reverb)");
    if (!scene)
    {
        ImGui::TextDisabled("No scene — acoustic probes unavailable.");
    }
    else
    {
        if (ImGui::Button("Add acoustic probe"))
        {
            createAcousticProbe(*scene);
        }
        ImGui::Separator();

        for (const ZoneRow& row : probeRows)
        {
            pushZoneRowId("probe", row.id);
            const bool isSelected = (row.id == m_selectedAcousticProbeEntity);
            if (ImGui::Selectable(row.name.c_str(), isSelected))
            {
                m_selectedAcousticProbeEntity = row.id;
            }
            popZoneRowId();
        }

        Entity* selected = scene->findEntityById(m_selectedAcousticProbeEntity);
        AcousticProbeComponent* probe =
            selected ? selected->getComponent<AcousticProbeComponent>() : nullptr;
        if (probe != nullptr)
        {
            ImGui::Separator();
            pushZoneRowId("probe", m_selectedAcousticProbeEntity);
            editEntity(*scene, *selected, *probe, "Change acoustic probe", [selected, probe]()
            {
                char nameBuf[128];
                std::snprintf(nameBuf, sizeof(nameBuf), "%s", selected->getName().c_str());
                if (ImGui::InputText("Name", nameBuf, sizeof(nameBuf)))
                {
                    selected->setName(nameBuf);
                }
                // Position is the entity transform (gizmo), like a reverb zone.
                ImGui::SliderFloat("Influence radius", &probe->influenceRadius,
                                   0.1f, 100.0f, "%.1f", ImGuiSliderFlags_AlwaysClamp);
            });
            // A bake writes its index, not the scene, so the system that reads
            // the index knows. A probe moved since the bake is not in it.
            const LoadedAcousticProbe* baked = m_reverbSystem != nullptr
                ? m_reverbSystem->bakedProbeAt(selected->getWorldPosition()) : nullptr;
            const std::string irFile =
                baked != nullptr ? std::filesystem::path(baked->irPath).filename().string()
                                 : std::string("(not baked)");
            ImGui::Text("Baked IR: %s", irFile.c_str());
            if (ImGui::Button("Remove acoustic probe"))
            {
                removeAcousticProbe(*scene, m_selectedAcousticProbeEntity);
            }
            popZoneRowId();
        }

        ImGui::Separator();
        // The bake needs the live ReverbSystem (physics + job system + scene
        // path). Disabled in tests / standalone where it is not wired.
        if (m_reverbSystem == nullptr)
        {
            ImGui::TextDisabled("Bake Acoustics — unavailable (no reverb system).");
        }
        else
        {
            // The bake runs on a background job; one at a time.
            m_reverbSystem->pollAcousticsJobs();
            const bool baking = m_reverbSystem->isBakingAcoustics();
            if (baking)
            {
                const int done  = m_reverbSystem->bakeProbesDone();
                const int total = m_reverbSystem->bakeProbesTotal();
                char label[64];
                std::snprintf(label, sizeof(label), "%d / %d probe(s)", done, total);
                ImGui::TextUnformatted("Baking acoustics...");
                ImGui::ProgressBar(total > 0 ? static_cast<float>(done) / static_cast<float>(total)
                                             : 0.0f,
                                   ImVec2(-1.0f, 0.0f), label);
            }
            else if (ImGui::Button("Bake Acoustics"))
            {
                m_bakeStartFailed = !m_reverbSystem->startBakeAcoustics(*scene);
            }

            const AcousticBakeResult* r = m_reverbSystem->lastBakeResult();
            if (m_bakeStartFailed)
            {
                ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f),
                                   "Bake did not start — save the scene first (see log).");
            }
            else if (!baking && r != nullptr)
            {
                if (r->ok && r->upToDate)
                {
                    ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.4f, 1.0f),
                                       "Already up to date: %zu probe(s) — nothing re-baked.",
                                       r->probes.size());
                }
                else if (r->ok)
                {
                    ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.4f, 1.0f),
                                       "Baked %zu probe(s), %zu facet(s)",
                                       r->probes.size(), r->facets.size());
                }
                else
                {
                    ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f),
                                       "Bake produced nothing — add probes + static "
                                       "geometry (see log).");
                }
            }
            if (m_reverbSystem->bakedAcousticsStale())
            {
                ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f),
                                   "Baked acoustics are out of date — bake again.");
            }
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    ImGui::TextUnformatted("Ambient zones");
    if (m_ambientSystem != nullptr)
    {
        float hour = m_ambientSystem->hourOfDay();
        if (ImGui::SliderFloat("Hour of day", &hour, 0.0f, 24.0f, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp))
        {
            m_ambientSystem->setHourOfDay(hour);
        }
        float rate = m_ambientSystem->hoursPerMinute();
        if (ImGui::SliderFloat("Hours per minute", &rate, 0.0f, 60.0f, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp))
        {
            m_ambientSystem->setHoursPerMinute(rate);
        }
    }
    if (!scene)
    {
        ImGui::TextDisabled("No scene — ambient zones unavailable.");
        return;
    }
    if (ImGui::Button("Add ambient zone"))
    {
        createAmbientZone(*scene);
    }
    ImGui::Separator();
    for (const ZoneRow& row : ambientRows)
    {
        pushZoneRowId("ambient", row.id);
        const bool isSelected = (row.id == m_selectedAmbientZoneEntity);
        if (ImGui::Selectable(row.name.c_str(), isSelected))
        {
            m_selectedAmbientZoneEntity = row.id;
        }
        popZoneRowId();
    }

    Entity* selected = scene->findEntityById(m_selectedAmbientZoneEntity);
    AmbientZoneComponent* z =
        selected ? selected->getComponent<AmbientZoneComponent>() : nullptr;
    if (z == nullptr)
    {
        return;
    }
    ImGui::Separator();
    pushZoneRowId("ambient", m_selectedAmbientZoneEntity);
    editEntity(*scene, *selected, *z, "Change ambient zone", [selected, z]()
    {
        char nameBuf[128];
        std::snprintf(nameBuf, sizeof(nameBuf), "%s", selected->getName().c_str());
        if (ImGui::InputText("Name", nameBuf, sizeof(nameBuf)))
        {
            selected->setName(nameBuf);
        }
        // Position is the entity transform — set it via the scene hierarchy /
        // gizmo like any entity, not here.
        char clipBuf[256];
        std::snprintf(clipBuf, sizeof(clipBuf), "%s", z->zone.clipPath.c_str());
        if (ImGui::InputText("Bed clip", clipBuf, sizeof(clipBuf)))
        {
            z->zone.clipPath = clipBuf;
        }
        ImGui::SliderFloat("Core radius",  &z->zone.coreRadius,  0.1f, 100.0f, "%.1f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Falloff band", &z->zone.falloffBand, 0.0f, 100.0f, "%.1f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Max volume",   &z->zone.maxVolume,   0.0f, 1.0f,   "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::InputInt("Priority", &z->zone.priority);

        ImGui::TextUnformatted("Plays at");
        for (int n = 0; n < 4; ++n)
        {
            const auto bit = static_cast<std::uint8_t>(1u << static_cast<unsigned int>(n));
            bool on = (z->windows & bit) != 0;
            ImGui::SameLine();
            if (ImGui::Checkbox(timeOfDayWindowLabel(static_cast<TimeOfDayWindow>(n)), &on))
            {
                z->windows = static_cast<std::uint8_t>(on ? (z->windows | bit)
                                                          : (z->windows & ~bit));
            }
        }

        ImGui::TextUnformatted("One-shots");
        for (std::size_t i = 0; i < z->oneShotClips.size(); ++i)
        {
            ImGui::PushID(static_cast<int>(i));
            char shotBuf[256];
            std::snprintf(shotBuf, sizeof(shotBuf), "%s", z->oneShotClips[i].c_str());
            if (ImGui::InputText("Clip", shotBuf, sizeof(shotBuf)))
            {
                z->oneShotClips[i] = shotBuf;
            }
            ImGui::SameLine();
            const bool removeShot = ImGui::Button("Remove");
            ImGui::PopID();
            if (removeShot)
            {
                z->oneShotClips.erase(z->oneShotClips.begin()
                                      + static_cast<std::ptrdiff_t>(i));
                break;
            }
        }
        if (ImGui::Button("Add one-shot clip"))
        {
            z->oneShotClips.emplace_back();
        }
        ImGui::SliderFloat("One-shot volume", &z->oneShotVolume, 0.0f, 1.0f, "%.2f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Min interval (s)", &z->minIntervalSeconds, 0.5f, 300.0f, "%.1f",
                           ImGuiSliderFlags_AlwaysClamp);
        ImGui::SliderFloat("Max interval (s)", &z->maxIntervalSeconds, 0.5f, 300.0f, "%.1f",
                           ImGuiSliderFlags_AlwaysClamp);
    });

    if (ImGui::Button("Remove ambient zone"))
    {
        removeAmbientZone(*scene, m_selectedAmbientZoneEntity);
    }
    popZoneRowId();
}

void AudioPanel::drawSpectrumViewer(AudioSystem* audioSystem)
{
    AudioEngine& engine  = audioSystem->getAudioEngine();
    AudioMixMonitor& mon = engine.mixMonitor();
    mon.flushFrame();  // once per frame, after all producer systems have updated

    AudioMixer& mx = mixer();

    // Bus select / solo row. Only Music & Sfx carry an analysis signal (§1.2);
    // the rest are file-decoded (greyed). Clicking the active solo clears it.
    struct BusBtn { const char* label; AudioBus bus; };
    static const BusBtn kBuses[] = {
        {"Music", AudioBus::Music}, {"Voice", AudioBus::Voice},
        {"Sfx",   AudioBus::Sfx},   {"Ambient", AudioBus::Ambient},
        {"Ui",    AudioBus::Ui}};
    ImGui::TextUnformatted("Solo / view:");
    for (const BusBtn& b : kBuses)
    {
        sameLineIfFits(fittedButtonWidth(b.label));
        const bool graphed = isMixMonitorGraphedBus(b.bus);
        const bool soloed  = mx.soloBus == static_cast<int>(b.bus);
        if (!graphed) ImGui::BeginDisabled();
        if (soloed)
            ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0.20f, 0.55f, 0.90f, 1.0f));
        if (ImGui::Button(b.label))
            mx.soloBus = soloed ? -1 : static_cast<int>(b.bus);
        if (soloed) ImGui::PopStyleColor();
        if (!graphed)
        {
            ImGui::EndDisabled();
            if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("file-decoded — not graphed");
        }
    }
    sameLineIfFits(ImGui::GetFrameHeight() + ImGui::GetStyle().ItemInnerSpacing.x
                   + ImGui::CalcTextSize("Freeze waveform").x);
    ImGui::Checkbox("Freeze waveform", &m_freezeWaveform);

    // Displayed bus = the soloed bus when it's graphed, else Music.
    AudioBus shown = AudioBus::Music;
    if (mx.soloBus >= 0 && isMixMonitorGraphedBus(static_cast<AudioBus>(mx.soloBus)))
        shown = static_cast<AudioBus>(mx.soloBus);

    const MixMonitorRing ring = mon.ring(shown);
    const int  rate = std::max(1, mon.rateHz(shown));
    const bool live = mon.hadRecentSignal(shown);

    ImGui::TextDisabled("Analysis mix (CPU content, pre-spatialization) — %s%s",
                        audioBusLabel(shown),
                        shown == AudioBus::Music ? "; leads speakers by decode-ahead"
                                                 : " (procedural only)");

    // ---- Spectrum: last WINDOW samples (front-padded), dB + ballistics ----
    // The transform reruns only when the input window changed; an idle
    // signal reuses the last magnitudes (the bar ballistics below still run).
    m_specBlkNext.assign(kMixMonitorWindow, 0.0f);
    if (!ring.empty())
    {
        const std::size_t n = std::min(ring.size(), kMixMonitorWindow);
        std::copy(ring.end() - static_cast<std::ptrdiff_t>(n), ring.end(),
                  m_specBlkNext.end() - static_cast<std::ptrdiff_t>(n));
    }
    if (m_specMags.empty() || m_specBlkNext != m_specBlk)
    {
        m_specBlk.swap(m_specBlkNext);
        computeMagnitudeSpectrum(m_specBlk.data(), kMixMonitorWindow, m_specMags);
    }
    const std::vector<float>& mags = m_specMags;
    if (m_specDb.size() != mags.size())
        m_specDb.assign(mags.size(), -80.0f);
    std::vector<float> freq(mags.size());
    std::vector<float> db(mags.size());
    std::size_t peak = 0;
    for (std::size_t i = 0; i < mags.size(); ++i)
    {
        float d = 20.0f * std::log10(std::max(mags[i], 1e-9f));
        d = std::max(d, -80.0f);
        // Fast-attack / slow-release ballistics — UI-only, never fed back (INV-8).
        m_specDb[i] = (d > m_specDb[i]) ? d : (0.9f * m_specDb[i] + 0.1f * d);
        freq[i] = static_cast<float>(i) * static_cast<float>(rate) /
                  static_cast<float>(kMixMonitorWindow);
        db[i] = m_specDb[i];
        if (i > 0 && db[i] > db[peak]) peak = i;
    }
    if (ImPlot::BeginPlot("##ax12_spectrum", ImVec2(-1, scaledPx(140.0f)),
                          ImPlotFlags_NoLegend | ImPlotFlags_NoMouseText))
    {
        ImPlot::SetupAxes("Hz", "dB", ImPlotAxisFlags_NoGridLines, 0);
        ImPlot::SetupAxisScale(ImAxis_X1, ImPlotScale_Log10);
        ImPlot::SetupAxisLimits(ImAxis_X1, 20.0, 20000.0);
        ImPlot::SetupAxisLimits(ImAxis_Y1, -80.0, 0.0);
        if (!freq.empty())
        {
            ImPlotSpec spec;
            spec.FillAlpha = 0.4f;
            ImPlot::PlotShaded("spectrum", freq.data(), db.data(),
                               static_cast<int>(freq.size()), -80.0, spec);
            ImPlot::PlotLine("spectrum_top", freq.data(), db.data(),
                             static_cast<int>(freq.size()));
        }
        ImPlot::EndPlot();
    }
    if (!freq.empty())
        ImGui::Text("peak: %.0f Hz  %.1f dB%s", static_cast<double>(freq[peak]),
                    static_cast<double>(db[peak]), live ? "" : "   (idle)");

    // ---- Waveform: min/max envelope over the last HISTORY_SECONDS ----
    constexpr std::size_t kWavePoints = 512;
    if (!m_freezeWaveform)
    {
        const std::size_t want =
            static_cast<std::size_t>(kMixMonitorHistorySeconds *
                                     static_cast<float>(rate));
        const std::size_t have = std::min(ring.size(), want);
        m_waveT.assign(kWavePoints, 0.0f);
        m_waveMin.assign(kWavePoints, 0.0f);
        m_waveMax.assign(kWavePoints, 0.0f);
        if (have > 0)
        {
            const std::size_t start = ring.size() - have;
            for (std::size_t p = 0; p < kWavePoints; ++p)
            {
                const std::size_t a = start + (have * p) / kWavePoints;
                const std::size_t e = start + (have * (p + 1)) / kWavePoints;
                float mn = 0.0f, mxv = 0.0f;
                bool first = true;
                for (std::size_t k = a; k < e && k < ring.size(); ++k)
                {
                    const float v = ring[k];
                    if (first) { mn = mxv = v; first = false; }
                    else { mn = std::min(mn, v); mxv = std::max(mxv, v); }
                }
                m_waveT[p]   = static_cast<float>(p) / static_cast<float>(kWavePoints) *
                               kMixMonitorHistorySeconds;
                m_waveMin[p] = mn;
                m_waveMax[p] = mxv;
            }
        }
    }
    if (ImPlot::BeginPlot("##ax12_wave", ImVec2(-1, scaledPx(90.0f)), ImPlotFlags_CanvasOnly))
    {
        ImPlot::SetupAxes(nullptr, nullptr, ImPlotAxisFlags_NoDecorations,
                          ImPlotAxisFlags_NoDecorations);
        ImPlot::SetupAxisLimits(ImAxis_X1, 0.0,
                                static_cast<double>(kMixMonitorHistorySeconds),
                                ImPlotCond_Always);
        ImPlot::SetupAxisLimits(ImAxis_Y1, -1.0, 1.0, ImPlotCond_Always);
        if (!m_waveT.empty())
        {
            ImPlotSpec wspec;
            wspec.FillAlpha = 0.5f;
            ImPlot::PlotShaded("wave", m_waveT.data(), m_waveMin.data(),
                               m_waveMax.data(), static_cast<int>(m_waveT.size()),
                               wspec);
        }
        ImPlot::EndPlot();
    }

    // Clip indicator — scan the full-rate content ring (not the decimation).
    bool clip = false;
    for (float v : ring)
    {
        if (v > 1.0f || v < -1.0f) { clip = true; break; }
    }
    if (clip)
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.3f, 1.0f), "CLIP ( |sample| > 1.0 )");

    ImGui::Separator();
}

void AudioPanel::drawDebugTab(AudioSystem* audioSystem)
{
    ImGui::Checkbox("Show zone overlays in viewport", &m_showZoneOverlay);
    ImGui::Separator();

    if (!audioSystem)
    {
        ImGui::TextDisabled("AudioSystem not registered.");
        return;
    }

    const auto& engine = audioSystem->getAudioEngine();
    if (!engine.isAvailable())
    {
        ImGui::TextColored(ImVec4(1.0f, 0.7f, 0.3f, 1.0f),
                           "Audio hardware unavailable (silent mode).");
        return;
    }

    ImGui::TextColored(ImVec4(0.4f, 1.0f, 0.5f, 1.0f),
                       "Audio: available");

    // AX12 — live spectrum / waveform / per-bus solo (above the text status).
    drawSpectrumViewer(audioSystem);

    ImGui::Text("Distance model: %s",
                attenuationModelLabel(engine.getDistanceModel()));
    ImGui::Text("Doppler factor: %.2f",
                static_cast<double>(engine.getDopplerParams().dopplerFactor));
    ImGui::Text("Speed of sound: %.1f m/s",
                static_cast<double>(engine.getDopplerParams().speedOfSound));

    // AX8 — current speaker layout + whether the device can do surround.
    ImGui::Text("Speaker layout: %s", audioOutputLayoutLabel(engine.getOutputLayout()));
    if (engine.isSurroundOutputSupported())
    {
        ImGui::TextDisabled("ALC_SOFT_output_mode present (5.1/7.1 available)");
    }
    else
    {
        ImGui::TextDisabled("ALC_SOFT_output_mode absent (driver downmix only)");
    }

    // AX6 — air-absorption master toggle state.
    ImGui::Text("Air absorption: %s",
                engine.isAirAbsorptionEnabled() ? "on" : "off");
    // AX5 — audio LOD-ladder master toggle state.
    ImGui::Text("Audio LOD: %s", engine.isLodEnabled() ? "on" : "off");
    // AX4 S9 — procedural (synthesised) footstep / impact audio state.
    ImGui::Text("Procedural audio: %s",
                engine.isProceduralAudioEnabled() ? "on" : "off");
    ImGui::Text("Untagged-collision sound: %s",
                engine.emitUntaggedCollisions() ? "on" : "off");
    // AX13 — side-chain duck routes loaded from mix_graph.json (0 = the
    // global manual duck only).
    ImGui::Text("Side-chain duck routes: %zu",
                audioSystem->duckingRouter().routes().size());

    // AX2 R4 — reverb backend + live winning zone. Backend is "Dry" when the
    // slot is unavailable or the master toggle is off, else the init-chosen
    // backend. The winning zone + wet gain come from the live ReverbSystem
    // (null in standalone / test usage).
    const char* reverbBackend =
        !engine.isReverbAvailable()  ? "Dry (unavailable)" :
        !engine.isReverbEnabled()    ? "Dry (disabled)"    :
        engine.reverbBackend() == AudioEngine::ReverbBackend::Convolution
            ? "Convolution" : "Parametric";
    ImGui::Text("Reverb backend: %s", reverbBackend);
    if (m_reverbSystem != nullptr)
    {
        const std::string& zone = m_reverbSystem->winningZoneName();
        ImGui::Text("Active reverb zone: %s",
                    zone.empty() ? "<none>" : zone.c_str());
        ImGui::Text("Reverb wet gain: %.2f",
                    static_cast<double>(m_reverbSystem->currentWetGain()));
    }

    ImGui::Separator();
    ImGui::TextUnformatted("HRTF");
    const auto& hrtf = engine.getHrtfSettings();
    ImGui::Text("Mode: %s",     hrtfModeLabel(hrtf.mode));
    ImGui::Text("Status: %s",   hrtfStatusLabel(engine.getHrtfStatus()));
    ImGui::Text("Dataset: %s",
                hrtf.preferredDataset.empty() ? "<driver default>"
                                               : hrtf.preferredDataset.c_str());

    // The driver is asked when the tab is shown and when the HRTF status or the
    // preferred dataset changes (a device or HRTF reset), not every frame.
    const HrtfStatus hrtfStatus = engine.getHrtfStatus();
    if (!m_hrtfDatasetsValid || m_hrtfDatasetsStatus != hrtfStatus
        || m_hrtfDatasetsPreferred != hrtf.preferredDataset)
    {
        m_hrtfDatasets = engine.getAvailableHrtfDatasets();
        m_hrtfDatasetsStatus = hrtfStatus;
        m_hrtfDatasetsPreferred = hrtf.preferredDataset;
        m_hrtfDatasetsValid = true;
    }
    const std::vector<std::string>& datasets = m_hrtfDatasets;
    if (!datasets.empty())
    {
        ImGui::TextUnformatted("Available datasets:");
        for (const auto& name : datasets)
        {
            ImGui::BulletText("%s", name.c_str());
        }
    }
    else
    {
        ImGui::TextDisabled("No HRTF datasets enumerated by driver.");
    }
}

} // namespace Vestige
