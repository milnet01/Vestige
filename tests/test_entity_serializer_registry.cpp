// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_entity_serializer_registry.cpp
/// @brief Phase 10.9 Slice 1 F3 — `ComponentSerializerRegistry`
///        contract: components register their own JSON read/write
///        rather than being dropped by a fixed allowlist.
///
/// Contract (authored from ROADMAP Phase 10.9 Slice 1 F3 and from
/// the `AudioSourceComponent::bus` docstring at
/// engine/audio/audio_source_component.h:35-49, which references the
/// Phase 10.7 slice A1 mixer-bus design):
///
///   "Every source now belongs to exactly one non-Master bus... The
///    per-frame gain resolution in AudioSystem composes the effective
///    gain as `master × bus × volume × occlusion × ducking`, so a
///    user changing Music gain in Settings attenuates every source
///    tagged `AudioBus::Music`..."
///
/// Before F3 the entity serializer carried a fixed 7-entry allowlist
/// (MeshRenderer, DirectionalLight, PointLight, SpotLight,
/// EmissiveLight, ParticleEmitter, WaterSurface). Any `AudioSource`
/// placed on a scene entity was silently dropped on save — the Phase
/// 10.7 A1 bus assignment never survived a round-trip, so a scene
/// file's Music-bus ambient track came back as a Sfx-bus default.
///
/// These tests pin the round-trip: every field on
/// `AudioSourceComponent` that a user can set via the editor must
/// survive `serializeEntity` → `deserializeEntity`. The red commit
/// exists to prove the fixed allowlist's silent-drop; the green
/// commit introduces the registry and registers `AudioSource`.

#include <gtest/gtest.h>

#include "audio/acoustic_probe_component.h"
#include "audio/ambient_zone_component.h"
#include "audio/audio_source_component.h"
#include "audio/reverb_zone_component.h"
#include "core/logger.h"
#include "resource/resource_manager.h"
#include "scene/component.h"
#include "scene/entity.h"
#include "scene/particle_emitter.h"
#include "scene/scene.h"
#include "scene/water_surface.h"
#include "utils/component_serializer_registry.h"
#include "utils/entity_serializer.h"

#include <nlohmann/json.hpp>

#include <cmath>

using namespace Vestige;
using json = nlohmann::json;

namespace
{

// Build an AudioSourceComponent with distinctive, non-default values
// across every serialisable field, so a partial serializer (one that
// writes only a subset of fields) still fails the round-trip.
void populateDistinctive(AudioSourceComponent& asc)
{
    asc.clipPath          = "audio/music/theme.ogg";
    asc.volume            = 0.75f;
    asc.bus               = AudioBus::Music;
    asc.pitch             = 0.9f;
    asc.minDistance       = 2.0f;
    asc.maxDistance       = 30.0f;
    asc.rolloffFactor     = 1.5f;
    asc.attenuationModel  = AttenuationModel::Exponential;
    asc.velocity          = glm::vec3(1.0f, 2.0f, 3.0f);
    asc.occlusionMaterial = AudioOcclusionMaterialPreset::Stone;
    asc.occlusionFraction = 0.4f;
    asc.loop              = true;
    asc.autoPlay          = true;
    asc.spatial           = false;
    asc.priority          = SoundPriority::Critical;  // Phase 10.9 P7
}

} // namespace

// ---------------------------------------------------------------------------
// Serialisation emits an AudioSource entry at all
// ---------------------------------------------------------------------------

TEST(EntitySerializerRegistry, AudioSourceAppearsInSerializedJson)
{
    Scene scene("SerializeTest");
    Entity* host = scene.createEntity("AudioHost");
    auto* asc = host->addComponent<AudioSourceComponent>();
    populateDistinctive(*asc);

    ResourceManager resources;  // No GPU calls exercised by AudioSource path.
    json j = EntitySerializer::serializeEntity(*host, resources);

    // Fixed-allowlist serializer drops AudioSource: the `components`
    // dict either omits it or isn't created at all. After F3 the
    // registry-backed serializer must emit an `AudioSource` entry.
    ASSERT_TRUE(j.contains("components"))
        << "components dict missing — AudioSource never serialised";
    ASSERT_TRUE(j["components"].contains("AudioSource"))
        << "AudioSource silently dropped by fixed allowlist";
}

// ---------------------------------------------------------------------------
// Phase 10.7 A1 bus field survives the JSON round-trip
// ---------------------------------------------------------------------------

TEST(EntitySerializerRegistry, AudioSourceBusRoundTrips_Phase10_7_A1)
{
    Scene sceneOut("Out");
    Entity* src = sceneOut.createEntity("AudioHost");
    auto* ascOut = src->addComponent<AudioSourceComponent>();
    ascOut->clipPath = "audio/music/theme.ogg";
    ascOut->bus      = AudioBus::Music;  // Not the default Sfx.

    ResourceManager resources;
    json j = EntitySerializer::serializeEntity(*src, resources);

    Scene sceneIn("In");
    Entity* dst = EntitySerializer::deserializeEntity(j, sceneIn, resources);
    ASSERT_NE(dst, nullptr);

    auto* ascIn = dst->getComponent<AudioSourceComponent>();
    ASSERT_NE(ascIn, nullptr)
        << "AudioSource dropped on deserialisation — fixed-allowlist silent-drop";
    EXPECT_EQ(ascIn->bus, AudioBus::Music)
        << "Phase 10.7 A1 bus assignment did not survive round-trip; "
           "a Music-tagged scene source deserialised as Sfx default";
    EXPECT_EQ(ascIn->clipPath, "audio/music/theme.ogg");
}

// ---------------------------------------------------------------------------
// Every user-editable field survives the round-trip
// ---------------------------------------------------------------------------

TEST(EntitySerializerRegistry, AudioSourceAllFieldsRoundTrip)
{
    Scene sceneOut("Out");
    Entity* src = sceneOut.createEntity("AudioHost");
    auto* ascOut = src->addComponent<AudioSourceComponent>();
    populateDistinctive(*ascOut);

    ResourceManager resources;
    json j = EntitySerializer::serializeEntity(*src, resources);

    Scene sceneIn("In");
    Entity* dst = EntitySerializer::deserializeEntity(j, sceneIn, resources);
    ASSERT_NE(dst, nullptr);

    auto* ascIn = dst->getComponent<AudioSourceComponent>();
    ASSERT_NE(ascIn, nullptr);

    EXPECT_EQ(ascIn->clipPath,          "audio/music/theme.ogg");
    EXPECT_FLOAT_EQ(ascIn->volume,      0.75f);
    EXPECT_EQ(ascIn->bus,               AudioBus::Music);
    EXPECT_FLOAT_EQ(ascIn->pitch,       0.9f);
    EXPECT_FLOAT_EQ(ascIn->minDistance, 2.0f);
    EXPECT_FLOAT_EQ(ascIn->maxDistance, 30.0f);
    EXPECT_FLOAT_EQ(ascIn->rolloffFactor, 1.5f);
    EXPECT_EQ(ascIn->attenuationModel,  AttenuationModel::Exponential);
    EXPECT_FLOAT_EQ(ascIn->velocity.x,  1.0f);
    EXPECT_FLOAT_EQ(ascIn->velocity.y,  2.0f);
    EXPECT_FLOAT_EQ(ascIn->velocity.z,  3.0f);
    EXPECT_EQ(ascIn->occlusionMaterial, AudioOcclusionMaterialPreset::Stone);
    EXPECT_FLOAT_EQ(ascIn->occlusionFraction, 0.4f);
    EXPECT_TRUE(ascIn->loop);
    EXPECT_TRUE(ascIn->autoPlay);
    EXPECT_FALSE(ascIn->spatial);
    EXPECT_EQ(ascIn->priority, SoundPriority::Critical);
}

// ---------------------------------------------------------------------------
// Absent `bus` field defaults to Sfx (compatibility with pre-A1 scenes)
// ---------------------------------------------------------------------------

TEST(EntitySerializerRegistry, AudioSourceAbsentBusDefaultsToSfx)
{
    // Manually craft a pre-A1-shape JSON with AudioSource present but
    // no `bus` field — matches scenes authored before the mixer-bus
    // design landed. The deserializer must hydrate `bus = Sfx`, the
    // pre-A1 implicit routing, per the docstring at
    // audio_source_component.h:44-48.
    json entityJson;
    entityJson["name"] = "Host";
    entityJson["transform"]["position"] = {0.0f, 0.0f, 0.0f};
    entityJson["transform"]["rotation"] = {0.0f, 0.0f, 0.0f};
    entityJson["transform"]["scale"]    = {1.0f, 1.0f, 1.0f};
    entityJson["components"]["AudioSource"]["clipPath"] = "audio/sfx/click.wav";
    entityJson["components"]["AudioSource"]["volume"]   = 1.0f;
    // Intentionally no `bus` field.

    Scene scene("PreA1");
    ResourceManager resources;
    Entity* host = EntitySerializer::deserializeEntity(entityJson, scene, resources);
    ASSERT_NE(host, nullptr);

    auto* asc = host->getComponent<AudioSourceComponent>();
    ASSERT_NE(asc, nullptr);
    EXPECT_EQ(asc->bus, AudioBus::Sfx)
        << "pre-A1 scene without a `bus` field must default to Sfx "
           "(the implicit routing used before the mixer-bus design)";
    EXPECT_EQ(asc->clipPath, "audio/sfx/click.wav");
}

// ---------------------------------------------------------------------------
// AX2 R3 — ReverbZoneComponent survives the JSON round-trip
// ---------------------------------------------------------------------------

TEST(EntitySerializerRegistry, ReverbZoneAllFieldsRoundTrip)
{
    Scene sceneOut("Out");
    Entity* src = sceneOut.createEntity("ReverbHost");
    auto* zoneOut = src->addComponent<ReverbZoneComponent>();
    zoneOut->coreRadius  = 8.5f;                 // not the 5.0 default
    zoneOut->falloffBand = 3.25f;                // not the 2.0 default
    zoneOut->preset      = ReverbPreset::Cave;   // not the Generic default
    zoneOut->irPath      = "audio/ir/cathedral.wav";
    zoneOut->wetGain     = 0.72f;                // not the 0.30 default

    ResourceManager resources;
    json j = EntitySerializer::serializeEntity(*src, resources);
    ASSERT_TRUE(j.contains("components"));
    ASSERT_TRUE(j["components"].contains("ReverbZone"))
        << "ReverbZone not registered with the serializer";

    Scene sceneIn("In");
    Entity* dst = EntitySerializer::deserializeEntity(j, sceneIn, resources);
    ASSERT_NE(dst, nullptr);

    auto* zoneIn = dst->getComponent<ReverbZoneComponent>();
    ASSERT_NE(zoneIn, nullptr) << "ReverbZone dropped on deserialisation";
    EXPECT_FLOAT_EQ(zoneIn->coreRadius,  8.5f);
    EXPECT_FLOAT_EQ(zoneIn->falloffBand, 3.25f);
    EXPECT_EQ(zoneIn->preset,            ReverbPreset::Cave);
    EXPECT_EQ(zoneIn->irPath,            "audio/ir/cathedral.wav");
    EXPECT_FLOAT_EQ(zoneIn->wetGain,     0.72f);
}

TEST(EntitySerializerRegistry, ReverbZoneAbsentFieldsTakeDefaults)
{
    // A minimal ReverbZone entry with no fields must hydrate to the component
    // defaults (5 m core / 2 m band / Generic / no IR / 0.30 wet) — tolerant
    // deserialisation so a hand-authored or older scene still loads.
    json entityJson;
    entityJson["name"] = "Host";
    entityJson["transform"]["position"] = {0.0f, 0.0f, 0.0f};
    entityJson["transform"]["rotation"] = {0.0f, 0.0f, 0.0f};
    entityJson["transform"]["scale"]    = {1.0f, 1.0f, 1.0f};
    entityJson["components"]["ReverbZone"] = json::object();

    Scene scene("Defaults");
    ResourceManager resources;
    Entity* host = EntitySerializer::deserializeEntity(entityJson, scene, resources);
    ASSERT_NE(host, nullptr);

    auto* zone = host->getComponent<ReverbZoneComponent>();
    ASSERT_NE(zone, nullptr);
    EXPECT_FLOAT_EQ(zone->coreRadius,  5.0f);
    EXPECT_FLOAT_EQ(zone->falloffBand, 2.0f);
    EXPECT_EQ(zone->preset,            ReverbPreset::Generic);
    EXPECT_TRUE(zone->irPath.empty());
    EXPECT_FLOAT_EQ(zone->wetGain,     0.30f);
}

// ---------------------------------------------------------------------------
// 3D_E-S0016 INV-6 — AmbientZoneComponent survives the JSON round-trip
// ---------------------------------------------------------------------------

TEST(EntitySerializerRegistry, AmbientZoneAllFieldsRoundTrip)
{
    Scene sceneOut("Out");
    Entity* src = sceneOut.createEntity("AmbientHost");
    auto* out = src->addComponent<AmbientZoneComponent>();
    out->zone.clipPath    = "audio/ambience/wind.ogg";
    out->zone.coreRadius  = 12.5f;   // not the 10 default
    out->zone.falloffBand = 7.25f;   // not the 5 default
    out->zone.maxVolume   = 0.6f;
    out->zone.priority    = 3;
    out->windows          = 0x05;    // dawn + dusk, not all four
    out->oneShotClips     = {"audio/ambience/bird1.ogg", "audio/ambience/bird2.ogg"};
    out->oneShotVolume    = 0.4f;
    out->minIntervalSeconds = 8.0f;
    out->maxIntervalSeconds = 20.0f;

    ResourceManager resources;
    json j = EntitySerializer::serializeEntity(*src, resources);
    ASSERT_TRUE(j["components"].contains("AmbientZone"))
        << "AmbientZone not registered with the serializer";

    Scene sceneIn("In");
    Entity* dst = EntitySerializer::deserializeEntity(j, sceneIn, resources);
    ASSERT_NE(dst, nullptr);
    auto* in = dst->getComponent<AmbientZoneComponent>();
    ASSERT_NE(in, nullptr) << "AmbientZone dropped on deserialisation";
    EXPECT_EQ(in->zone.clipPath, "audio/ambience/wind.ogg");
    EXPECT_FLOAT_EQ(in->zone.coreRadius, 12.5f);
    EXPECT_FLOAT_EQ(in->zone.falloffBand, 7.25f);
    EXPECT_FLOAT_EQ(in->zone.maxVolume, 0.6f);
    EXPECT_EQ(in->zone.priority, 3);
    EXPECT_EQ(in->windows, 0x05);
    EXPECT_EQ(in->oneShotClips, out->oneShotClips);
    EXPECT_FLOAT_EQ(in->oneShotVolume, 0.4f);
    EXPECT_FLOAT_EQ(in->minIntervalSeconds, 8.0f);
    EXPECT_FLOAT_EQ(in->maxIntervalSeconds, 20.0f);
}

TEST(EntitySerializerRegistry, EntityWithoutAmbientZoneLoadsWithoutOne)
{
    Scene sceneOut("Out");
    Entity* src = sceneOut.createEntity("Plain");
    ResourceManager resources;
    json j = EntitySerializer::serializeEntity(*src, resources);
    if (j.contains("components"))
    {
        EXPECT_FALSE(j["components"].contains("AmbientZone"));
    }

    Scene sceneIn("In");
    Entity* dst = EntitySerializer::deserializeEntity(j, sceneIn, resources);
    ASSERT_NE(dst, nullptr);
    EXPECT_EQ(dst->getComponent<AmbientZoneComponent>(), nullptr);
}

// ---------------------------------------------------------------------------
// AX3 B1 — AcousticProbeComponent survives the JSON round-trip, and the pure
// nearest-probe helper selects the expected probe.
// ---------------------------------------------------------------------------

TEST(EntitySerializerRegistry, AcousticProbeAllFieldsRoundTrip)
{
    Scene sceneOut("Out");
    Entity* src = sceneOut.createEntity("ProbeHost");
    auto* probeOut = src->addComponent<AcousticProbeComponent>();
    probeOut->influenceRadius = 14.0f;                       // not the 10.0 default
    probeOut->bakedIrPath     = "scene_acoustics/probe_3.wav";

    ResourceManager resources;
    json j = EntitySerializer::serializeEntity(*src, resources);
    ASSERT_TRUE(j.contains("components"));
    ASSERT_TRUE(j["components"].contains("AcousticProbe"))
        << "AcousticProbe not registered with the serializer";

    Scene sceneIn("In");
    Entity* dst = EntitySerializer::deserializeEntity(j, sceneIn, resources);
    ASSERT_NE(dst, nullptr);

    auto* probeIn = dst->getComponent<AcousticProbeComponent>();
    ASSERT_NE(probeIn, nullptr) << "AcousticProbe dropped on deserialisation";
    EXPECT_FLOAT_EQ(probeIn->influenceRadius, 14.0f);
    EXPECT_EQ(probeIn->bakedIrPath,           "scene_acoustics/probe_3.wav");
}

TEST(EntitySerializerRegistry, AcousticProbeAbsentFieldsTakeDefaults)
{
    json entityJson;
    entityJson["name"] = "Host";
    entityJson["transform"]["position"] = {0.0f, 0.0f, 0.0f};
    entityJson["transform"]["rotation"] = {0.0f, 0.0f, 0.0f};
    entityJson["transform"]["scale"]    = {1.0f, 1.0f, 1.0f};
    entityJson["components"]["AcousticProbe"] = json::object();

    Scene scene("Defaults");
    ResourceManager resources;
    Entity* host = EntitySerializer::deserializeEntity(entityJson, scene, resources);
    ASSERT_NE(host, nullptr);

    auto* probe = host->getComponent<AcousticProbeComponent>();
    ASSERT_NE(probe, nullptr);
    EXPECT_FLOAT_EQ(probe->influenceRadius, 10.0f);
    EXPECT_TRUE(probe->bakedIrPath.empty());
}

TEST(AcousticProbe, ProbeIndexAtPicksTheRoomTheListenerIsInAndBreaksTiesLow)
{
    // Empty list ⇒ no probe.
    EXPECT_EQ(acousticProbeIndexAt({}, {}, glm::vec3(0.0f)), -1);

    const std::vector<glm::vec3> probes = {
        {0.0f, 0.0f, 0.0f},   // 0
        {10.0f, 0.0f, 0.0f},  // 1
        {0.0f, 3.0f, 0.0f},   // 2 — nearest to the listener below
    };
    const std::vector<float> alike = {10.0f, 10.0f, 10.0f};
    EXPECT_EQ(acousticProbeIndexAt(probes, alike, glm::vec3(0.0f, 2.0f, 0.0f)), 2);
    EXPECT_EQ(acousticProbeIndexAt(probes, alike, glm::vec3(9.0f, 0.0f, 0.0f)), 1);

    // Just inside the hall's reach, out of the chamber's though nearer to it.
    const std::vector<glm::vec3> rooms = {{0.0f, 0.0f, -2.5f}, {0.0f, 0.0f, -20.0f}};
    const std::vector<float> reaches = {2.5f, 15.0f};
    EXPECT_EQ(acousticProbeIndexAt(rooms, reaches, glm::vec3(0.0f, 0.0f, -4.5f)), 0);
    EXPECT_EQ(acousticProbeIndexAt(rooms, reaches, glm::vec3(0.0f, 0.0f, -6.0f)), 1)
        << "the hall is dry by its door";
    // A chamber within the hall's reach is its own room.
    EXPECT_EQ(acousticProbeIndexAt({{5.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}}, reaches,
                                   glm::vec3(5.0f, 0.0f, 0.0f)), 0);

    // Equidistant probes ⇒ the lower index wins (deterministic bake selection).
    const std::vector<glm::vec3> tie = {
        {-1.0f, 0.0f, 0.0f},  // 0
        {1.0f, 0.0f, 0.0f},   // 1 — same distance from the origin
    };
    EXPECT_EQ(acousticProbeIndexAt(tie, {5.0f, 5.0f}, glm::vec3(0.0f)), 0);
}

// ---------------------------------------------------------------------------
// Phase 10.9 Slice 1 F12 — loud save-time warning for components whose
// type is not registered with ComponentSerializerRegistry.
//
// F3 introduced the registry and migrated 7 built-in component types
// (plus AudioSource) off the old fixed allowlist. Reality ships ~26
// component types — ClothComponent, RigidBody, BreakableComponent,
// CameraComponent, TilemapComponent, 2D physics/sprite components,
// InteractableComponent, PressurePlateComponent, GPUParticleEmitter,
// FacialAnimator, LipSyncPlayer, NavAgentComponent, CameraMode, etc.
// — all still silently dropped on scene save because no one
// registered them.
//
// F12 closes the loop without forcing 18 new round-trip
// implementations in one slice: detect the drop and emit a warning
// so a user / developer sees the data loss instead of shipping
// saves that silently lost state. Individual component types then
// migrate into the registry in their own slice.
// ---------------------------------------------------------------------------

namespace
{

// Test-only component the registry will never know about. Nothing
// else in the engine ever uses it — its sole job is to be
// "unregistered" from the serialiser's point of view.
class UnregisteredTestComponent : public Component
{
public:
    std::unique_ptr<Component> clone() const override
    {
        return std::make_unique<UnregisteredTestComponent>();
    }
};

// A second unregistered type so we can test the "multiple dropped"
// reporting path without depending on two real-world components
// having been added together.
class OtherUnregisteredTestComponent : public Component
{
public:
    std::unique_ptr<Component> clone() const override
    {
        return std::make_unique<OtherUnregisteredTestComponent>();
    }
};

// Scans the Logger's entry snapshot (F9 API returns a copy) for any
// warning whose message contains the given substring. Returns the
// first match, or empty string if none.
std::string firstWarningContaining(const std::string& needle)
{
    const auto entries = Logger::getEntries();
    for (const auto& e : entries)
    {
        if (e.level == LogLevel::Warning &&
            e.message.find(needle) != std::string::npos)
        {
            return e.message;
        }
    }
    return {};
}

} // namespace

// The F12 drop-warning tests inspect the global Logger ring buffer, so each
// must start from a clean slate; resetting in SetUp() makes that independent
// of test execution order rather than relying on a per-body clearEntries().
class EntitySerializerUnregisteredComponentWarning : public ::testing::Test
{
protected:
    void SetUp() override { Logger::clearEntries(); }
};

TEST_F(EntitySerializerUnregisteredComponentWarning, WarnsWhenComponentTypeIsUnregistered_F12)
{
    Scene scene("UnregisteredTest");
    Entity* host = scene.createEntity("HostEntity");
    host->addComponent<UnregisteredTestComponent>();

    ResourceManager resources;
    const auto j = EntitySerializer::serializeEntity(*host, resources);

    // The JSON itself has no `components` entry (nothing registered
    // matched), which is the silent-drop. The warning is the loud
    // half of F12 — an operator reviewing saves immediately sees
    // which entity lost data.
    const std::string msg = firstWarningContaining("HostEntity");
    EXPECT_FALSE(msg.empty())
        << "expected a save-time warning mentioning the owning entity name; "
           "Logger::getEntries() produced none";
}

TEST_F(EntitySerializerUnregisteredComponentWarning, SilentWhenAllComponentsAreRegistered_F12)
{
    Scene scene("SilentTest");
    Entity* host = scene.createEntity("AllRegistered");
    // AudioSource is registered (F3); nothing else on the entity.
    auto* asc = host->addComponent<AudioSourceComponent>();
    asc->clipPath = "audio/sfx/blip.wav";

    ResourceManager resources;
    (void)EntitySerializer::serializeEntity(*host, resources);

    EXPECT_TRUE(firstWarningContaining("AllRegistered").empty())
        << "entity with only registered components must not trigger "
           "the F12 drop warning — false positives devalue the signal";
}

TEST_F(EntitySerializerUnregisteredComponentWarning, ReportsDropCountForMultipleUnregistered_F12)
{
    Scene scene("MultiDropTest");
    Entity* host = scene.createEntity("TwoUnregistered");
    host->addComponent<UnregisteredTestComponent>();
    host->addComponent<OtherUnregisteredTestComponent>();

    ResourceManager resources;
    (void)EntitySerializer::serializeEntity(*host, resources);

    const std::string msg = firstWarningContaining("TwoUnregistered");
    ASSERT_FALSE(msg.empty());
    // The warning must include the count so an operator can tell "1 dropped"
    // from "17 dropped" at a glance. Match the count in context
    // ("2 component(s)") rather than a bare "2", which could match a digit
    // anywhere in the entity name or the registry hint text.
    EXPECT_NE(msg.find("2 component"), std::string::npos)
        << "expected the warning to mention the drop count in context "
           "(\"2 component(s)\"); got: " << msg;
}

TEST_F(EntitySerializerUnregisteredComponentWarning, WarnsForEachAffectedEntityIndependently_F12)
{
    Scene scene("IndependentEntities");
    Entity* a = scene.createEntity("EntityAlpha");
    Entity* b = scene.createEntity("EntityBravo");
    a->addComponent<UnregisteredTestComponent>();
    b->addComponent<UnregisteredTestComponent>();

    ResourceManager resources;
    (void)EntitySerializer::serializeEntity(*a, resources);
    (void)EntitySerializer::serializeEntity(*b, resources);

    EXPECT_FALSE(firstWarningContaining("EntityAlpha").empty());
    EXPECT_FALSE(firstWarningContaining("EntityBravo").empty());
}

// ---------------------------------------------------------------------------
// A particle texture path comes from the scene file, and the particle renderer
// opens it directly, so the path has to be checked when it is read.
// ---------------------------------------------------------------------------

namespace
{

std::string particleTexturePathAfterLoading(const std::string& path)
{
    json entityJson;
    entityJson["name"] = "Sparks";
    entityJson["components"]["ParticleEmitter"]["texturePath"] = path;

    Scene scene("ParticlePath");
    ResourceManager resources;
    Entity* host = EntitySerializer::deserializeEntity(entityJson, scene, resources);
    EXPECT_NE(host, nullptr);
    auto* emitter = host ? host->getComponent<ParticleEmitterComponent>() : nullptr;
    EXPECT_NE(emitter, nullptr);
    return emitter ? emitter->getConfig().texturePath : std::string("<no emitter>");
}

} // namespace

TEST(EntitySerializerParticlePath, UnsafePathsAreDropped)
{
    EXPECT_EQ(particleTexturePathAfterLoading("/etc/passwd"), "");
    EXPECT_EQ(particleTexturePathAfterLoading("../../secret.png"), "");
    EXPECT_EQ(particleTexturePathAfterLoading("C:secret.png"), "");
    EXPECT_EQ(particleTexturePathAfterLoading("\\\\server\\share\\a.png"), "");
    EXPECT_EQ(particleTexturePathAfterLoading("..\\..\\secret.png"), "");
}

TEST(EntitySerializerParticlePath, AssetPathIsKept)
{
    EXPECT_EQ(particleTexturePathAfterLoading("textures/spark.png"), "textures/spark.png");
}

// ---------------------------------------------------------------------------
// Counts read from a scene file are clamped (3D_E-1028, 3D_E-1030)
// ---------------------------------------------------------------------------

namespace
{

/// The serialized component whose fields include @p field.
json* componentWithField(json& entity, const char* field)
{
    for (auto& item : entity["components"].items())
    {
        if (item.value().is_object() && item.value().contains(field))
        {
            return &item.value();
        }
    }
    return nullptr;
}

}  // namespace

TEST(EntitySerializerRegistry, ParticleCapacityFromTheFileIsClamped)
{
    for (int fromFile : {-5, 1'000'000})
    {
        Scene sceneOut("Out");
        Entity* src = sceneOut.createEntity("Emitter");
        src->addComponent<ParticleEmitterComponent>();
        ResourceManager resources;
        json j = EntitySerializer::serializeEntity(*src, resources);
        json* comp = componentWithField(j, "maxParticles");
        ASSERT_NE(comp, nullptr);
        (*comp)["maxParticles"] = fromFile;

        Scene sceneIn("In");
        Entity* dst = EntitySerializer::deserializeEntity(j, sceneIn, resources);
        ASSERT_NE(dst, nullptr);
        const int loaded = dst->getComponent<ParticleEmitterComponent>()->getConfig().maxParticles;
        EXPECT_GE(loaded, 1) << fromFile;
        EXPECT_LE(loaded, 100'000) << fromFile;
    }
}

TEST(EntitySerializerRegistry, WaveCountFromTheFileIsClamped)
{
    for (int fromFile : {-3, 100})
    {
        Scene sceneOut("Out");
        Entity* src = sceneOut.createEntity("Water");
        src->addComponent<WaterSurfaceComponent>();
        ResourceManager resources;
        json j = EntitySerializer::serializeEntity(*src, resources);
        json* comp = componentWithField(j, "numWaves");
        ASSERT_NE(comp, nullptr);
        (*comp)["numWaves"] = fromFile;

        Scene sceneIn("In");
        Entity* dst = EntitySerializer::deserializeEntity(j, sceneIn, resources);
        ASSERT_NE(dst, nullptr);
        const int loaded = dst->getComponent<WaterSurfaceComponent>()->getConfig().numWaves;
        EXPECT_GE(loaded, 0) << fromFile;
        EXPECT_LE(loaded, WaterSurfaceConfig::MAX_WAVES) << fromFile;
    }
}

// 3D_E-1586: both choices were left out of the scene file, so a saved lake was
// back to planar reflections with refraction when it was opened again.
TEST(EntitySerializerRegistry, WaterReflectionAndRefractionAreSaved_1586)
{
    ResourceManager resources;
    for (const WaterReflectionMode mode :
         {WaterReflectionMode::NONE, WaterReflectionMode::PLANAR, WaterReflectionMode::CUBEMAP})
    {
        for (const bool refraction : {false, true})
        {
            Scene sceneOut("Out");
            Entity* src = sceneOut.createEntity("Water");
            WaterSurfaceConfig& saved = src->addComponent<WaterSurfaceComponent>()->getConfig();
            saved.reflectionMode = mode;
            saved.refractionEnabled = refraction;
            const json j = EntitySerializer::serializeEntity(*src, resources);

            Scene sceneIn("In");
            Entity* dst = EntitySerializer::deserializeEntity(j, sceneIn, resources);
            ASSERT_NE(dst, nullptr);
            const WaterSurfaceConfig& loaded = dst->getComponent<WaterSurfaceComponent>()->getConfig();
            EXPECT_EQ(loaded.reflectionMode, mode);
            EXPECT_EQ(loaded.refractionEnabled, refraction);
        }
    }

    // A scene from before they were saved, and one with an unknown name, keep the defaults.
    Scene sceneOut("Out");
    Entity* src = sceneOut.createEntity("Water");
    src->addComponent<WaterSurfaceComponent>();
    json j = EntitySerializer::serializeEntity(*src, resources);
    json* water = componentWithField(j, "numWaves");
    ASSERT_NE(water, nullptr);
    const WaterSurfaceConfig defaults;
    const auto expectDefaults = [&]()
    {
        Scene sceneIn("In");
        Entity* dst = EntitySerializer::deserializeEntity(j, sceneIn, resources);
        ASSERT_NE(dst, nullptr);
        const WaterSurfaceConfig& loaded = dst->getComponent<WaterSurfaceComponent>()->getConfig();
        EXPECT_EQ(loaded.reflectionMode, defaults.reflectionMode);
        EXPECT_EQ(loaded.refractionEnabled, defaults.refractionEnabled);
    };
    (*water)["reflectionMode"] = "Mirror";
    expectDefaults();
    water->erase("reflectionMode");
    water->erase("refractionEnabled");
    expectDefaults();
}

// ---------------------------------------------------------------------------
// Audio file fields and the mesh key come from the scene file, so each is
// checked when it is read (C-350, C-195).
// ---------------------------------------------------------------------------

TEST(EntitySerializerAudioPaths, UnsafeAudioPathsAreDropped)
{
    json entityJson;
    entityJson["name"] = "Speaker";
    entityJson["components"]["AudioSource"]["clipPath"]       = "/etc/passwd";
    entityJson["components"]["ReverbZone"]["irPath"]         = "../../hall.wav";
    entityJson["components"]["AmbientZone"]["clipPath"]       = "C:wind.ogg";
    entityJson["components"]["AmbientZone"]["oneShotClips"]   =
        json::array({"audio/birds.wav", "/abs/crow.wav", "..\\..\\owl.wav"});
    entityJson["components"]["AcousticProbe"]["bakedIrPath"] = "\\\\server\\ir.wav";

    Scene scene("AudioPaths");
    ResourceManager resources;
    Entity* host = EntitySerializer::deserializeEntity(entityJson, scene, resources);
    ASSERT_NE(host, nullptr);

    auto* source = host->getComponent<AudioSourceComponent>();
    auto* reverb = host->getComponent<ReverbZoneComponent>();
    auto* ambient = host->getComponent<AmbientZoneComponent>();
    auto* probe = host->getComponent<AcousticProbeComponent>();
    ASSERT_NE(source, nullptr);
    ASSERT_NE(reverb, nullptr);
    ASSERT_NE(ambient, nullptr);
    ASSERT_NE(probe, nullptr);
    EXPECT_EQ(source->clipPath, "");
    EXPECT_EQ(reverb->irPath, "");
    EXPECT_EQ(ambient->zone.clipPath, "");
    EXPECT_EQ(ambient->oneShotClips, std::vector<std::string>{"audio/birds.wav"});
    EXPECT_EQ(probe->bakedIrPath, "");
}

TEST_F(EntitySerializerUnregisteredComponentWarning, UnsafeMeshKeyIsRefused)
{
    json entityJson;
    entityJson["name"] = "Shape";
    entityJson["components"]["MeshRenderer"]["mesh"] = "/vestige_no_such_dir/model.obj";

    Scene scene("MeshKey");
    ResourceManager resources;
    (void)EntitySerializer::deserializeEntity(entityJson, scene, resources);

    EXPECT_FALSE(firstWarningContaining("unsafe path rejected for mesh").empty())
        << "a mesh key that names a file outside the asset folder must be refused";
}

// ---------------------------------------------------------------------------
// Float fields of a particle emitter and a water surface are checked on load
// (C-345, C-707)
// ---------------------------------------------------------------------------

TEST(EntitySerializerRegistry, ParticleFloatsFromTheFileAreMadeUsable)
{
    json entityJson;
    entityJson["name"] = "Sparks";
    json& e = entityJson["components"]["ParticleEmitter"];
    e["emissionRate"] = 1.0e30;
    e["startLifetimeMin"] = 5.0;
    e["startLifetimeMax"] = 1.0;
    e["startSpeedMin"] = 9.0;
    e["startSpeedMax"] = 2.0;
    e["startSizeMin"] = 3.0;
    e["startSizeMax"] = 0.5;
    e["emitsLight"] = true;
    e["lightRange"] = 0.0;

    Scene scene("ParticleFloats");
    ResourceManager resources;
    Entity* host = EntitySerializer::deserializeEntity(entityJson, scene, resources);
    ASSERT_NE(host, nullptr);
    auto* emitter = host->getComponent<ParticleEmitterComponent>();
    ASSERT_NE(emitter, nullptr);
    const auto& cfg = emitter->getConfig();

    EXPECT_LE(cfg.emissionRate, 100000.0f);
    EXPECT_GE(cfg.emissionRate, 0.0f);
    EXPECT_LE(cfg.startLifetimeMin, cfg.startLifetimeMax);
    EXPECT_LE(cfg.startSpeedMin, cfg.startSpeedMax);
    EXPECT_LE(cfg.startSizeMin, cfg.startSizeMax);
    EXPECT_GT(cfg.lightRange, 0.0f);
}

TEST(EntitySerializerRegistry, ParticleNumbersTooLargeForAFloatAreNotUsed)
{
    json entityJson;
    entityJson["name"] = "Sparks";
    json& e = entityJson["components"]["ParticleEmitter"];
    e["lightRange"] = 1.0e300;
    e["shapeRadius"] = 1.0e300;
    e["duration"] = -1.0e300;

    Scene scene("ParticleHuge");
    ResourceManager resources;
    Entity* host = EntitySerializer::deserializeEntity(entityJson, scene, resources);
    ASSERT_NE(host, nullptr);
    auto* emitter = host->getComponent<ParticleEmitterComponent>();
    ASSERT_NE(emitter, nullptr);
    const auto& cfg = emitter->getConfig();

    EXPECT_TRUE(std::isfinite(cfg.lightRange));
    EXPECT_TRUE(std::isfinite(cfg.shapeRadius));
    EXPECT_TRUE(std::isfinite(cfg.duration));
}

// The attenuation model is written as attenuationModelLabel's text and read
// back against it. A missing or unknown label loads the component default.
class EntitySerializerAttenuationModel : public ::testing::Test
{
protected:
    void SetUp() override { Logger::clearEntries(); }

    static json audioSourceJson(const AudioSourceComponent& source)
    {
        Scene scene("AttenuationWrite");
        Entity* host = scene.createEntity("Host");
        *host->addComponent<AudioSourceComponent>() = source;
        ResourceManager resources;
        return EntitySerializer::serializeEntity(*host, resources)["components"]["AudioSource"];
    }

    static AudioSourceComponent* load(const json& audioSource, Scene& scene)
    {
        json entityJson;
        entityJson["name"] = "Host";
        entityJson["components"]["AudioSource"] = audioSource;
        ResourceManager resources;
        Entity* host = EntitySerializer::deserializeEntity(entityJson, scene, resources);
        return host != nullptr ? host->getComponent<AudioSourceComponent>() : nullptr;
    }
};

TEST_F(EntitySerializerAttenuationModel, EveryModelIsWrittenAsItsLabelAndReadBack)
{
    for (AttenuationModel model : {AttenuationModel::None, AttenuationModel::Linear,
                                   AttenuationModel::InverseDistance,
                                   AttenuationModel::Exponential})
    {
        AudioSourceComponent source;
        source.attenuationModel = model;
        const json written = audioSourceJson(source);
        EXPECT_EQ(written.value("attenuationModel", std::string()),
                  attenuationModelLabel(model));

        Scene scene("AttenuationRoundTrip");
        AudioSourceComponent* loaded = load(written, scene);
        ASSERT_NE(loaded, nullptr);
        EXPECT_EQ(loaded->attenuationModel, model) << attenuationModelLabel(model);
    }
    EXPECT_TRUE(firstWarningContaining("attenuationModel").empty());
}

TEST_F(EntitySerializerAttenuationModel, ModelOutsideTheEnumIsWrittenAsItsLabel)
{
    // The engine plays a model outside the enum unattenuated, as None, and the
    // label says so; the file must say the same.
    AudioSourceComponent source;
    source.attenuationModel = static_cast<AttenuationModel>(99);
    EXPECT_EQ(audioSourceJson(source).value("attenuationModel", std::string()),
              attenuationModelLabel(source.attenuationModel));
}

TEST_F(EntitySerializerAttenuationModel, MissingModelLoadsTheDefaultSilently)
{
    json audioSource;
    audioSource["volume"] = 1.0f;
    Scene scene("AttenuationMissing");
    AudioSourceComponent* loaded = load(audioSource, scene);
    ASSERT_NE(loaded, nullptr);
    EXPECT_EQ(loaded->attenuationModel, AudioSourceComponent{}.attenuationModel);
    EXPECT_TRUE(firstWarningContaining("attenuationModel").empty());
}

TEST_F(EntitySerializerAttenuationModel, UnknownModelWarnsAndLoadsTheDefault)
{
    json audioSource;
    audioSource["attenuationModel"] = "Logarithmic";
    Scene scene("AttenuationUnknown");
    AudioSourceComponent* loaded = load(audioSource, scene);
    ASSERT_NE(loaded, nullptr);
    EXPECT_EQ(loaded->attenuationModel, AudioSourceComponent{}.attenuationModel);
    EXPECT_FALSE(firstWarningContaining("Logarithmic").empty())
        << "a misspelt model loads silently";
}

TEST(EntitySerializerRegistry, WaterGridResolutionFromTheFileIsClamped)
{
    for (int fromFile : {-7, 1, 512})
    {
        json entityJson;
        entityJson["name"] = "Pond";
        entityJson["components"]["WaterSurface"]["gridResolution"] = fromFile;

        Scene scene("WaterGrid");
        ResourceManager resources;
        Entity* host = EntitySerializer::deserializeEntity(entityJson, scene, resources);
        ASSERT_NE(host, nullptr);
        auto* water = host->getComponent<WaterSurfaceComponent>();
        ASSERT_NE(water, nullptr);
        const int loaded = water->getConfig().gridResolution;
        EXPECT_GE(loaded, 2) << fromFile;
        EXPECT_LE(loaded, 256) << fromFile;
    }
}

// An imported model's node is posed by a matrix alone, so a file that kept only
// position, rotation and scale lost its pose.
TEST(EntitySerializerTransform, MatrixPoseSurvivesARoundTrip)
{
    const glm::mat4 pose(1.0f, 0.1f, 0.0f, 0.0f, 0.0f, 0.0f, -1.0f, 0.0f,
                         0.3f, 1.0f, 0.0f, 0.0f, 0.5f, 2.0f, 0.25f, 1.0f);
    Scene scene("Pose");
    ResourceManager resources;
    Entity* original = scene.createEntity("Z_UP");
    original->transform.position = glm::vec3(7.0f);
    original->transform.setLocalMatrix(pose);

    const json saved = EntitySerializer::serializeEntity(*original, resources);
    const Entity* back = EntitySerializer::deserializeEntity(json::parse(saved.dump()), scene, resources);
    ASSERT_NE(back, nullptr);
    ASSERT_TRUE(back->transform.hasMatrixOverride());
    EXPECT_EQ(back->transform.getLocalMatrix(), pose);
    EXPECT_EQ(back->transform.position, glm::vec3(7.0f)) << "shown again when the matrix is cleared";
}

TEST(EntitySerializerTransform, EntityWithoutAMatrixIsSavedAsBefore)
{
    Scene scene("Plain");
    ResourceManager resources;
    Entity* plain = scene.createEntity("Plain");
    plain->transform.position = glm::vec3(1.0f, 2.0f, 3.0f);
    const json saved = EntitySerializer::serializeEntity(*plain, resources);
    EXPECT_FALSE(saved["transform"].contains("matrix"));
    const Entity* back = EntitySerializer::deserializeEntity(saved, scene, resources);
    ASSERT_NE(back, nullptr);
    EXPECT_FALSE(back->transform.hasMatrixOverride());
}

TEST(EntitySerializerTransform, UnusableMatrixIsIgnoredWithAWarning)
{
    json tooBig = json::array();
    for (int i = 0; i < 16; ++i)
    {
        tooBig.push_back(1e300);  // finite as a double, not as a float
    }
    const json withText = json::array({1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, "1"});
    for (const json& bad : {json::array({1.0f, 2.0f}), json("matrix"), json(nullptr), tooBig, withText})
    {
        json entityJson;
        entityJson["name"] = "BadMatrix";
        entityJson["transform"]["position"] = {1.0f, 2.0f, 3.0f};
        entityJson["transform"]["matrix"] = bad;
        Logger::clearEntries();
        Scene scene("Bad");
        ResourceManager resources;
        const Entity* loaded = EntitySerializer::deserializeEntity(entityJson, scene, resources);
        ASSERT_NE(loaded, nullptr);
        EXPECT_FALSE(loaded->transform.hasMatrixOverride()) << bad.dump();
        EXPECT_EQ(loaded->transform.position, glm::vec3(1.0f, 2.0f, 3.0f));
        EXPECT_FALSE(firstWarningContaining("BadMatrix").empty()) << bad.dump();
    }
}

// 3D_E-1432: a component that is switched off is still off after a save and a
// load, whatever its type. An older file has no such key: everything is on.
TEST(EntitySerializerRegistry, ASwitchedOffComponentStaysOff_1432)
{
    EntitySerializer::ensureBuiltinsRegistered();
    ResourceManager resources;
    int checked = 0;
    for (const auto& entry : ComponentSerializerRegistry::instance().entries())
    {
        if (entry.typeName.rfind("Test", 0) == 0)
        {
            continue;  // another test's
        }
        ASSERT_TRUE(entry.componentType.has_value()) << entry.typeName;
        Scene scene("Switches");
        Entity* made = scene.createEntity("Made");
        entry.deserialize(json::object(), *made, resources);
        Component* component = made->findComponent(*entry.componentType);
        if (!component)
        {
            EXPECT_EQ(entry.typeName, "MeshRenderer") << "only this one needs more than defaults";
            continue;
        }
        const json on = EntitySerializer::serializeEntity(*made, resources);
        EXPECT_FALSE(on["components"][entry.typeName].contains("enabled")) << entry.typeName;
        component->setEnabled(false);
        const json off = EntitySerializer::serializeEntity(*made, resources);

        const Entity* backOff = EntitySerializer::deserializeEntity(off, scene, resources);
        const Entity* backOn = EntitySerializer::deserializeEntity(on, scene, resources);

        ASSERT_NE(backOff->findComponent(*entry.componentType), nullptr) << entry.typeName;
        EXPECT_FALSE(backOff->findComponent(*entry.componentType)->isEnabled()) << entry.typeName;
        EXPECT_TRUE(backOn->findComponent(*entry.componentType)->isEnabled()) << entry.typeName;
        ++checked;
    }
    EXPECT_GT(checked, 20);
}
