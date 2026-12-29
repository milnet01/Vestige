// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file settings.cpp
/// @brief Phase 10 — persistent, user-editable engine settings.
#include "core/settings.h"
#include "utils/json_number.h"
#include "audio/audio_occlusion.h"
#include "core/accessibility_wire_strings.h"
#include "localization/supported_languages.h"

#include "core/logger.h"
#include "core/settings_migration.h"
#include "utils/atomic_write.h"
#include "utils/config_path.h"
#include "utils/json_size_cap.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <system_error>

namespace fs = std::filesystem;
using json = nlohmann::json;

namespace Vestige
{

// ====== QualityPreset helpers =================================

const char* qualityPresetLabel(QualityPreset q)
{
    switch (q)
    {
        case QualityPreset::Low:    return "Low";
        case QualityPreset::Medium: return "Medium";
        case QualityPreset::High:   return "High";
        case QualityPreset::Ultra:  return "Ultra";
        case QualityPreset::Custom: return "Custom";
    }
    return "Unknown";
}

QualityPreset qualityPresetFromString(const std::string& s, QualityPreset fallback)
{
    if (s == "low")    return QualityPreset::Low;
    if (s == "medium") return QualityPreset::Medium;
    if (s == "high")   return QualityPreset::High;
    if (s == "ultra")  return QualityPreset::Ultra;
    if (s == "custom") return QualityPreset::Custom;
    return fallback;
}

std::string qualityPresetToString(QualityPreset q)
{
    switch (q)
    {
        case QualityPreset::Low:    return "low";
        case QualityPreset::Medium: return "medium";
        case QualityPreset::High:   return "high";
        case QualityPreset::Ultra:  return "ultra";
        case QualityPreset::Custom: return "custom";
    }
    return "medium";
}

// ====== Graphics option strings (3D_E-0035) ====================

namespace
{

const char* antiAliasToString(AntiAliasMode m)
{
    switch (m)
    {
        case AntiAliasMode::NONE:    return "off";
        case AntiAliasMode::MSAA_4X: return "msaa4x";
        case AntiAliasMode::TAA:     return "taa";
        case AntiAliasMode::SMAA:    return "smaa";
        case AntiAliasMode::FXAA:    return "fxaa";
    }
    return "taa";
}

AntiAliasMode antiAliasFromString(const std::string& s, AntiAliasMode fallback)
{
    if (s == "off")    return AntiAliasMode::NONE;
    if (s == "msaa4x") return AntiAliasMode::MSAA_4X;
    if (s == "taa")    return AntiAliasMode::TAA;
    if (s == "smaa")   return AntiAliasMode::SMAA;
    if (s == "fxaa")   return AntiAliasMode::FXAA;
    return fallback;
}

const char* detailTierToString(DetailTier t)
{
    switch (t)
    {
        case DetailTier::Low:    return "low";
        case DetailTier::Medium: return "medium";
        case DetailTier::High:   return "high";
    }
    return "high";
}

DetailTier detailTierFromString(const std::string& s, DetailTier fallback)
{
    if (s == "low")    return DetailTier::Low;
    if (s == "medium") return DetailTier::Medium;
    if (s == "high")   return DetailTier::High;
    return fallback;
}

} // namespace

// ====== Quality rows (3D_E-0035) ===============================

QualityRow qualityRowFor(QualityPreset preset)
{
    // The phase-10 Tier-1 preset table. Ultra keeps High's options and
    // renders at 1.25x native resolution (3D_E-1061), a dial for cards
    // faster than the default-quality target; Custom has no row and reads
    // as High.
    auto row = [](float scale, AntiAliasMode aa, bool ao, bool bloom,
                  bool volumetrics, DetailTier tier)
    {
        QualityRow r{scale, {}};
        r.graphics.antiAlias        = aa;
        r.graphics.ambientOcclusion = ao;
        r.graphics.bloom            = bloom;
        r.graphics.volumetrics      = volumetrics;
        r.graphics.terrainDetail    = tier;
        r.graphics.foliageDetail    = tier;
        r.graphics.grassDetail      = tier;
        r.graphics.treeDetail       = tier;
        return r;
    };
    switch (preset)
    {
        case QualityPreset::Low:
            return row(0.66f, AntiAliasMode::FXAA, false, false, false, DetailTier::Low);
        case QualityPreset::Medium:
            return row(0.75f, AntiAliasMode::FXAA, true, true, false, DetailTier::Medium);
        case QualityPreset::Ultra:
            return row(1.25f, AntiAliasMode::TAA, true, true, true, DetailTier::High);
        case QualityPreset::High:
        case QualityPreset::Custom:
            break;
    }
    return row(1.0f, AntiAliasMode::TAA, true, true, true, DetailTier::High);
}

void selectQualityPreset(DisplaySettings& display, QualityPreset preset)
{
    display.qualityPreset = preset;
    if (preset == QualityPreset::Custom)
    {
        return;
    }
    const QualityRow row = qualityRowFor(preset);
    display.renderScale = row.renderScale;
    display.graphics    = row.graphics;
}

// ====== Section equality operators ============================

bool GraphicsSettings::operator==(const GraphicsSettings& o) const
{
    return antiAlias        == o.antiAlias
        && ambientOcclusion == o.ambientOcclusion
        && bloom            == o.bloom
        && volumetrics      == o.volumetrics
        && terrainDetail    == o.terrainDetail
        && foliageDetail    == o.foliageDetail
        && grassDetail      == o.grassDetail
        && treeDetail       == o.treeDetail;
}

void graphicsToJson(const GraphicsSettings& g, json& out)
{
    out = json{
        {"antiAlias",        antiAliasToString(g.antiAlias)},
        {"ambientOcclusion", g.ambientOcclusion},
        {"bloom",            g.bloom},
        {"volumetrics",      g.volumetrics},
        {"terrainDetail",    detailTierToString(g.terrainDetail)},
        {"foliageDetail",    detailTierToString(g.foliageDetail)},
        {"grassDetail",      detailTierToString(g.grassDetail)},
        {"treeDetail",       detailTierToString(g.treeDetail)},
    };
}

bool DisplaySettings::operator==(const DisplaySettings& o) const
{
    return windowWidth   == o.windowWidth
        && windowHeight  == o.windowHeight
        && fullscreen    == o.fullscreen
        && vsync         == o.vsync
        && qualityPreset == o.qualityPreset
        && renderScale   == o.renderScale
        && graphics      == o.graphics;
}

bool AudioSettings::operator==(const AudioSettings& o) const
{
    return busGains == o.busGains && hrtfEnabled == o.hrtfEnabled
        && outputLayout == o.outputLayout
        && airAbsorptionEnabled == o.airAbsorptionEnabled
        && lodEnabled == o.lodEnabled
        && deviceHotSwap == o.deviceHotSwap
        && loudnessEnabled == o.loudnessEnabled
        && loudnessTargetLufs == o.loudnessTargetLufs
        && proceduralAudioEnabled == o.proceduralAudioEnabled
        && emitUntaggedCollisions == o.emitUntaggedCollisions
        && occlusionEnabled == o.occlusionEnabled
        && occlusionRayCount == o.occlusionRayCount
        && occlusionMaxDistance == o.occlusionMaxDistance
        && occlusionSourceRadius == o.occlusionSourceRadius
        && reverbEnabled == o.reverbEnabled
        && reverbWetCap == o.reverbWetCap
        && reverbConvolutionEnabled == o.reverbConvolutionEnabled;
}

bool ControlsSettings::operator==(const ControlsSettings& o) const
{
    return mouseSensitivity     == o.mouseSensitivity
        && invertY              == o.invertY
        && gamepadInvertY       == o.gamepadInvertY
        && gamepadDeadzoneLeft  == o.gamepadDeadzoneLeft
        && gamepadDeadzoneRight == o.gamepadDeadzoneRight
        && bindings             == o.bindings;
}

bool PostProcessAccessibilityWire::operator==(const PostProcessAccessibilityWire& o) const
{
    return depthOfFieldEnabled == o.depthOfFieldEnabled
        && motionBlurEnabled   == o.motionBlurEnabled
        && fogEnabled          == o.fogEnabled
        && fogIntensityScale   == o.fogIntensityScale
        && reduceMotionFog     == o.reduceMotionFog
        && volumetricFogEnabled == o.volumetricFogEnabled
        && godRaysEnabled      == o.godRaysEnabled
        && dynamicGiEnabled    == o.dynamicGiEnabled
        && reduceMotionGi      == o.reduceMotionGi;
}

bool PhotosensitiveSafetyWire::operator==(const PhotosensitiveSafetyWire& o) const
{
    return enabled             == o.enabled
        && maxFlashAlpha       == o.maxFlashAlpha
        && shakeAmplitudeScale == o.shakeAmplitudeScale
        && maxStrobeHz         == o.maxStrobeHz
        && bloomIntensityScale == o.bloomIntensityScale;
}

bool AccessibilitySettings::operator==(const AccessibilitySettings& o) const
{
    return uiScalePreset        == o.uiScalePreset
        && highContrast         == o.highContrast
        && reducedMotion        == o.reducedMotion
        && subtitlesEnabled     == o.subtitlesEnabled
        && subtitleSize         == o.subtitleSize
        && subtitleNarratorStyle == o.subtitleNarratorStyle
        && colorVisionFilter    == o.colorVisionFilter
        && photosensitiveSafety == o.photosensitiveSafety
        && postProcess          == o.postProcess;
}

// ====== GameplaySettings pimpl ================================

struct GameplaySettings::Impl
{
    json values = json::object();
};

GameplaySettings::GameplaySettings()
    : m_impl(std::make_unique<Impl>())
{
}

GameplaySettings::GameplaySettings(const GameplaySettings& other)
    : m_impl(std::make_unique<Impl>(*other.m_impl))
{
}

GameplaySettings::GameplaySettings(GameplaySettings&&) noexcept = default;

GameplaySettings& GameplaySettings::operator=(const GameplaySettings& other)
{
    if (this != &other)
    {
        m_impl = std::make_unique<Impl>(*other.m_impl);
    }
    return *this;
}

GameplaySettings& GameplaySettings::operator=(GameplaySettings&&) noexcept = default;

GameplaySettings::~GameplaySettings() = default;

json& GameplaySettings::values()
{
    return m_impl->values;
}

const json& GameplaySettings::values() const
{
    return m_impl->values;
}

bool GameplaySettings::operator==(const GameplaySettings& o) const
{
    return m_impl->values == o.m_impl->values;
}

bool OnboardingSettings::operator==(const OnboardingSettings& o) const
{
    return hasCompletedFirstRun == o.hasCompletedFirstRun
        && completedAt          == o.completedAt
        && skipCount            == o.skipCount;
}

bool LocalizationSettings::operator==(const LocalizationSettings& o) const
{
    return language == o.language;
}

bool UpdateSettings::operator==(const UpdateSettings& o) const
{
    return mode == o.mode && skippedVersion == o.skippedVersion;
}

bool shouldAutoCheckForUpdates(const UpdateSettings& updates)
{
    return updates.mode == UpdateCheckMode::On;
}

bool shouldAskAboutUpdateChecks(const UpdateSettings& updates, bool firstRunComplete)
{
    return updates.mode == UpdateCheckMode::Ask && firstRunComplete;
}

// ====== Settings root equality ================================

bool Settings::operator==(const Settings& o) const
{
    return schemaVersion == o.schemaVersion
        && display       == o.display
        && audio         == o.audio
        && controls      == o.controls
        && gameplay      == o.gameplay
        && accessibility == o.accessibility
        && onboarding    == o.onboarding
        && localization  == o.localization
        && updates       == o.updates;
}

// ====== JSON serialisation ====================================

namespace
{

/// `obj[key]` as a T, as JsonNumber::valueOr reads it, except that a value
/// of the wrong type keeps @a fallback instead of throwing: one hand-edited
/// field must not throw away every other setting (3D_E-1104).
template <typename T>
T readOr(const json& obj, const char* key, T fallback)
{
    try
    {
        return JsonNumber::valueOr(obj, key, fallback);
    }
    catch (const nlohmann::json::type_error&)
    {
        Logger::warning(std::string("Settings: \"") + key
            + "\" has a value of the wrong type; keeping its default.");
        return fallback;
    }
}

// --- Display ---

void graphicsFromJson(const json& j, GraphicsSettings& g)
{
    // An unknown string keeps the field's current value, as qualityPreset does.
    g.antiAlias = antiAliasFromString(
        readOr(j, "antiAlias", std::string(antiAliasToString(g.antiAlias))), g.antiAlias);
    g.ambientOcclusion = readOr(j, "ambientOcclusion", g.ambientOcclusion);
    g.bloom            = readOr(j, "bloom",            g.bloom);
    g.volumetrics      = readOr(j, "volumetrics",      g.volumetrics);
    auto tier = [&j](const char* key, DetailTier& t)
    {
        t = detailTierFromString(readOr(j, key, std::string(detailTierToString(t))), t);
    };
    tier("terrainDetail", g.terrainDetail);
    tier("foliageDetail", g.foliageDetail);
    tier("grassDetail",   g.grassDetail);
    tier("treeDetail",    g.treeDetail);
}

json displayToJson(const DisplaySettings& d)
{
    json graphics;
    graphicsToJson(d.graphics, graphics);
    return json{
        {"windowWidth",   d.windowWidth},
        {"windowHeight",  d.windowHeight},
        {"fullscreen",    d.fullscreen},
        {"vsync",         d.vsync},
        {"qualityPreset", qualityPresetToString(d.qualityPreset)},
        {"renderScale",   d.renderScale},
        {"graphics",      graphics},
    };
}

void displayFromJson(const json& j, DisplaySettings& d)
{
    // Read raw values. Validation (clamping) happens in validate().
    d.windowWidth   = readOr(j, "windowWidth",   d.windowWidth);
    d.windowHeight  = readOr(j, "windowHeight",  d.windowHeight);
    d.fullscreen    = readOr(j, "fullscreen",    d.fullscreen);
    d.vsync         = readOr(j, "vsync",         d.vsync);
    d.qualityPreset = qualityPresetFromString(
        readOr(j, "qualityPreset", qualityPresetToString(d.qualityPreset)),
        d.qualityPreset);
    d.renderScale   = readOr(j, "renderScale", d.renderScale);
    if (j.contains("graphics") && j["graphics"].is_object())
    {
        graphicsFromJson(j["graphics"], d.graphics);
    }
}

// --- Audio ---

json audioToJson(const AudioSettings& a)
{
    json busGains = json::object();
    busGains["master"]  = a.busGains[0];
    busGains["music"]   = a.busGains[1];
    busGains["voice"]   = a.busGains[2];
    busGains["sfx"]     = a.busGains[3];
    busGains["ambient"] = a.busGains[4];
    busGains["ui"]      = a.busGains[5];
    return json{
        {"busGains",     busGains},
        {"hrtfEnabled",          a.hrtfEnabled},
        {"outputLayout",         audioOutputLayoutToString(a.outputLayout)},
        {"airAbsorptionEnabled", a.airAbsorptionEnabled},
        {"lodEnabled",           a.lodEnabled},
        {"deviceHotSwap",        deviceHotSwapModeToString(a.deviceHotSwap)},
        {"loudnessEnabled",      a.loudnessEnabled},
        {"loudnessTargetLufs",   a.loudnessTargetLufs},
        {"proceduralAudioEnabled",  a.proceduralAudioEnabled},
        {"emitUntaggedCollisions",  a.emitUntaggedCollisions},
        {"occlusionEnabled",        a.occlusionEnabled},
        {"occlusionRayCount",       a.occlusionRayCount},
        {"occlusionMaxDistance",    a.occlusionMaxDistance},
        {"occlusionSourceRadius",   a.occlusionSourceRadius},
        {"reverbEnabled",           a.reverbEnabled},
        {"reverbWetCap",            a.reverbWetCap},
        {"reverbConvolutionEnabled", a.reverbConvolutionEnabled},
    };
}

void audioFromJson(const json& j, AudioSettings& a)
{
    if (j.contains("busGains") && j["busGains"].is_object())
    {
        const json& g = j["busGains"];
        a.busGains[0] = readOr(g, "master",  a.busGains[0]);
        a.busGains[1] = readOr(g, "music",   a.busGains[1]);
        a.busGains[2] = readOr(g, "voice",   a.busGains[2]);
        a.busGains[3] = readOr(g, "sfx",     a.busGains[3]);
        a.busGains[4] = readOr(g, "ambient", a.busGains[4]);
        a.busGains[5] = readOr(g, "ui",      a.busGains[5]);
    }
    a.hrtfEnabled = readOr(j, "hrtfEnabled", a.hrtfEnabled);
    // AX8 — unknown / missing token falls back to the current value
    // (Auto by default), mirroring qualityPresetFromString's policy.
    a.outputLayout = audioOutputLayoutFromString(
        readOr(j, "outputLayout", audioOutputLayoutToString(a.outputLayout)),
        a.outputLayout);
    // AX6 — missing key keeps the current value (on by default).
    a.airAbsorptionEnabled =
        readOr(j, "airAbsorptionEnabled", a.airAbsorptionEnabled);
    // AX5 — missing key keeps the current value.
    a.lodEnabled = readOr(j, "lodEnabled", a.lodEnabled);
    // AX11 — unknown / missing token falls back to the current value,
    // mirroring the outputLayout token policy.
    a.deviceHotSwap = deviceHotSwapModeFromString(
        readOr(j, "deviceHotSwap", deviceHotSwapModeToString(a.deviceHotSwap)),
        a.deviceHotSwap);
    // AX9 — missing keys keep the current values.
    a.loudnessEnabled    = readOr(j, "loudnessEnabled", a.loudnessEnabled);
    a.loudnessTargetLufs = readOr(j, "loudnessTargetLufs", a.loudnessTargetLufs);
    // AX4 S9 — missing keys keep the current values.
    a.proceduralAudioEnabled = readOr(j, "proceduralAudioEnabled", a.proceduralAudioEnabled);
    a.emitUntaggedCollisions = readOr(j, "emitUntaggedCollisions", a.emitUntaggedCollisions);
    // AX1 — missing keys keep the current values; validate() enforces ranges.
    a.occlusionEnabled      = readOr(j, "occlusionEnabled", a.occlusionEnabled);
    a.occlusionRayCount     = readOr(j, "occlusionRayCount", a.occlusionRayCount);
    a.occlusionMaxDistance  = readOr(j, "occlusionMaxDistance", a.occlusionMaxDistance);
    a.occlusionSourceRadius = readOr(j, "occlusionSourceRadius", a.occlusionSourceRadius);

    // AX2 R4 — missing keys keep the current values.
    a.reverbEnabled             = readOr(j, "reverbEnabled", a.reverbEnabled);
    a.reverbWetCap              = readOr(j, "reverbWetCap", a.reverbWetCap);
    a.reverbConvolutionEnabled  = readOr(j, "reverbConvolutionEnabled", a.reverbConvolutionEnabled);
}

// --- Controls ---

// Per-binding JSON helpers (`bindingToJson`, `bindingFromJson`,
// `actionBindingToJson`, `actionBindingFromJson`) live in
// `engine/input/input_bindings_wire.cpp` since Phase 10.9 Slice 9 I2.
// `controlsToJson` / `controlsFromJson` below stay here as the
// settings-domain orchestrator that wraps action bindings in the
// surrounding mouse-sensitivity / deadzone fields.

json controlsToJson(const ControlsSettings& c)
{
    json bindings = json::array();
    for (const auto& ab : c.bindings)
    {
        bindings.push_back(actionBindingToJson(ab));
    }
    return json{
        {"mouseSensitivity",     c.mouseSensitivity},
        {"invertY",              c.invertY},
        {"gamepadInvertY",       c.gamepadInvertY},
        {"gamepadDeadzoneLeft",  c.gamepadDeadzoneLeft},
        {"gamepadDeadzoneRight", c.gamepadDeadzoneRight},
        {"bindings",             bindings},
    };
}

void controlsFromJson(const json& j, ControlsSettings& c)
{
    c.mouseSensitivity     = readOr(j, "mouseSensitivity",     c.mouseSensitivity);
    c.invertY              = readOr(j, "invertY",              c.invertY);
    c.gamepadInvertY       = readOr(j, "gamepadInvertY",       c.gamepadInvertY);
    c.gamepadDeadzoneLeft  = readOr(j, "gamepadDeadzoneLeft",  c.gamepadDeadzoneLeft);
    c.gamepadDeadzoneRight = readOr(j, "gamepadDeadzoneRight", c.gamepadDeadzoneRight);

    c.bindings.clear();
    if (j.contains("bindings") && j["bindings"].is_array())
    {
        for (const auto& entry : j["bindings"])
        {
            if (!entry.is_object() || !entry.contains("id")
                || !entry["id"].is_string())
            {
                continue;
            }
            c.bindings.push_back(actionBindingFromJson(entry));
        }
    }
}

// --- Accessibility ---

json postProcessAccessToJson(const PostProcessAccessibilityWire& p)
{
    return json{
        {"depthOfFieldEnabled", p.depthOfFieldEnabled},
        {"motionBlurEnabled",   p.motionBlurEnabled},
        {"fogEnabled",          p.fogEnabled},
        {"fogIntensityScale",   p.fogIntensityScale},
        {"reduceMotionFog",     p.reduceMotionFog},
        {"volumetricFogEnabled", p.volumetricFogEnabled},
        {"godRaysEnabled",      p.godRaysEnabled},
        {"dynamicGiEnabled",    p.dynamicGiEnabled},
        {"reduceMotionGi",      p.reduceMotionGi},
    };
}

void postProcessAccessFromJson(const json& j, PostProcessAccessibilityWire& p)
{
    p.depthOfFieldEnabled = readOr(j, "depthOfFieldEnabled", p.depthOfFieldEnabled);
    p.motionBlurEnabled   = readOr(j, "motionBlurEnabled",   p.motionBlurEnabled);
    p.fogEnabled          = readOr(j, "fogEnabled",          p.fogEnabled);
    p.fogIntensityScale   = readOr(j, "fogIntensityScale",   p.fogIntensityScale);
    p.reduceMotionFog     = readOr(j, "reduceMotionFog",     p.reduceMotionFog);
    p.volumetricFogEnabled = readOr(j, "volumetricFogEnabled", p.volumetricFogEnabled);
    p.godRaysEnabled      = readOr(j, "godRaysEnabled",      p.godRaysEnabled);
    p.dynamicGiEnabled    = readOr(j, "dynamicGiEnabled",    p.dynamicGiEnabled);
    p.reduceMotionGi      = readOr(j, "reduceMotionGi",      p.reduceMotionGi);
}

json photosensitiveToJson(const PhotosensitiveSafetyWire& p)
{
    return json{
        {"enabled",             p.enabled},
        {"maxFlashAlpha",       p.maxFlashAlpha},
        {"shakeAmplitudeScale", p.shakeAmplitudeScale},
        {"maxStrobeHz",         p.maxStrobeHz},
        {"bloomIntensityScale", p.bloomIntensityScale},
    };
}

void photosensitiveFromJson(const json& j, PhotosensitiveSafetyWire& p)
{
    p.enabled             = readOr(j, "enabled",             p.enabled);
    p.maxFlashAlpha       = readOr(j, "maxFlashAlpha",       p.maxFlashAlpha);
    p.shakeAmplitudeScale = readOr(j, "shakeAmplitudeScale", p.shakeAmplitudeScale);
    p.maxStrobeHz         = readOr(j, "maxStrobeHz",         p.maxStrobeHz);
    p.bloomIntensityScale = readOr(j, "bloomIntensityScale", p.bloomIntensityScale);
}

json accessibilityToJson(const AccessibilitySettings& a)
{
    return json{
        {"uiScalePreset",        a.uiScalePreset},
        {"highContrast",         a.highContrast},
        {"reducedMotion",        a.reducedMotion},
        {"subtitlesEnabled",     a.subtitlesEnabled},
        {"subtitleSize",         a.subtitleSize},
        {"subtitleNarratorStyle", a.subtitleNarratorStyle},
        {"colorVisionFilter",    a.colorVisionFilter},
        {"photosensitiveSafety", photosensitiveToJson(a.photosensitiveSafety)},
        {"postProcess",          postProcessAccessToJson(a.postProcess)},
    };
}

void accessibilityFromJson(const json& j, AccessibilitySettings& a)
{
    a.uiScalePreset     = readOr(j, "uiScalePreset",     a.uiScalePreset);
    a.highContrast      = readOr(j, "highContrast",      a.highContrast);
    a.reducedMotion     = readOr(j, "reducedMotion",     a.reducedMotion);
    a.subtitlesEnabled  = readOr(j, "subtitlesEnabled",  a.subtitlesEnabled);
    a.subtitleSize      = readOr(j, "subtitleSize",      a.subtitleSize);
    a.subtitleNarratorStyle = readOr(j, "subtitleNarratorStyle", a.subtitleNarratorStyle);
    a.colorVisionFilter = readOr(j, "colorVisionFilter", a.colorVisionFilter);

    if (j.contains("photosensitiveSafety") && j["photosensitiveSafety"].is_object())
    {
        photosensitiveFromJson(j["photosensitiveSafety"], a.photosensitiveSafety);
    }
    if (j.contains("postProcess") && j["postProcess"].is_object())
    {
        postProcessAccessFromJson(j["postProcess"], a.postProcess);
    }
}

// --- Onboarding ---

json onboardingToJson(const OnboardingSettings& o)
{
    return json{
        {"hasCompletedFirstRun", o.hasCompletedFirstRun},
        {"completedAt",          o.completedAt},
        {"skipCount",            o.skipCount},
    };
}

void onboardingFromJson(const json& j, OnboardingSettings& o)
{
    o.hasCompletedFirstRun = readOr(j, "hasCompletedFirstRun", o.hasCompletedFirstRun);
    o.completedAt          = readOr(j, "completedAt",          o.completedAt);
    o.skipCount            = readOr(j, "skipCount",            o.skipCount);
}

// --- Localization ---

json localizationToJson(const LocalizationSettings& l)
{
    return json{
        {"language", l.language},
    };
}

void localizationFromJson(const json& j, LocalizationSettings& l)
{
    l.language = readOr(j, "language", l.language);
}

// --- Updates ---

const char* updateModeName(UpdateCheckMode m)
{
    switch (m)
    {
        case UpdateCheckMode::On:  return "on";
        case UpdateCheckMode::Off: return "off";
        case UpdateCheckMode::Ask: break;
    }
    return "ask";
}

json updatesToJson(const UpdateSettings& u)
{
    return json{
        {"mode", updateModeName(u.mode)},
        {"skippedVersion", u.skippedVersion},
    };
}

void updatesFromJson(const json& j, UpdateSettings& u)
{
    // An unknown mode string reads as "ask": the user is asked again rather
    // than checked (or not) against a choice they never made.
    const std::string mode = readOr(j, "mode", std::string("ask"));
    u.mode = mode == "on" ? UpdateCheckMode::On
           : mode == "off" ? UpdateCheckMode::Off
           : UpdateCheckMode::Ask;
    u.skippedVersion = readOr(j, "skippedVersion", std::string{});
}

// --- Validation helpers ---

float clamp01(float v)          { return std::clamp(v, 0.0f, 1.0f); }

/// Largest window width or height accepted from a settings file: GL's usual
/// framebuffer limit on desktop cards. A hand-edited 100000 would otherwise
/// reach Window::setVideoMode and every render target.
constexpr int kMaxWindowDimension = 16384;

} // namespace  (close anon — validate() is public, declared in settings.h)

// Clamps / normalises any section fields that can come back
// out-of-range. Returns whether any clamping was applied so
// tests + logs can tell the caller the file had bad data.
bool validate(Settings& s)
{
    bool clamped = false;

    // --- Display ---

    // Reject non-positive resolutions (zero or negative). Don't try
    // to match against glfwGetVideoModes here — that needs a GL
    // context and belongs to slice 13.2. Bogus values fall back to
    // a safe 1280x720.
    if (s.display.windowWidth <= 0 || s.display.windowHeight <= 0)
    {
        s.display.windowWidth  = 1280;
        s.display.windowHeight = 720;
        clamped = true;
    }
    if (s.display.windowWidth > kMaxWindowDimension
        || s.display.windowHeight > kMaxWindowDimension)
    {
        s.display.windowWidth  = std::min(s.display.windowWidth, kMaxWindowDimension);
        s.display.windowHeight = std::min(s.display.windowHeight, kMaxWindowDimension);
        clamped = true;
    }

    // Fallbacks below are the struct defaults, so changing a default in
    // settings.h cannot leave a stale copy here.
    const AudioSettings audioDefaults;
    const AccessibilitySettings accessDefaults;
    const LocalizationSettings localizationDefaults;

    const float rsOriginal = s.display.renderScale;
    s.display.renderScale = std::clamp(s.display.renderScale, 0.25f, 2.0f);
    if (s.display.renderScale != rsOriginal)
    {
        clamped = true;
    }

    // --- Audio ---

    for (auto& g : s.audio.busGains)
    {
        const float orig = g;
        g = clamp01(g);
        if (g != orig)
        {
            clamped = true;
        }
    }

    // AX1 — occlusion ranges. Ray count in [1, kMaxOcclusionRayCount]; a
    // hand-edited settings.json out of range is clamped, not trusted. Distances
    // are non-negative (0 disables casting / collapses the sample sphere).
    const int rcOrig = s.audio.occlusionRayCount;
    s.audio.occlusionRayCount = std::clamp(s.audio.occlusionRayCount, 1, kMaxOcclusionRayCount);
    if (s.audio.occlusionRayCount != rcOrig)
    {
        clamped = true;
    }
    const float mdOrig = s.audio.occlusionMaxDistance;
    s.audio.occlusionMaxDistance = std::max(0.0f, s.audio.occlusionMaxDistance);
    if (s.audio.occlusionMaxDistance != mdOrig)
    {
        clamped = true;
    }
    const float srOrig = s.audio.occlusionSourceRadius;
    s.audio.occlusionSourceRadius = std::max(0.0f, s.audio.occlusionSourceRadius);
    if (s.audio.occlusionSourceRadius != srOrig)
    {
        clamped = true;
    }

    // Loudness target is a LUFS value: 0 LUFS is full scale and -70 LUFS is
    // the silence gate, so anything outside is a hand-edit. NaN falls back
    // to the default.
    const float ltOrig = s.audio.loudnessTargetLufs;
    s.audio.loudnessTargetLufs = std::isfinite(ltOrig)
        ? std::clamp(ltOrig, -70.0f, 0.0f)
        : audioDefaults.loudnessTargetLufs;
    if (s.audio.loudnessTargetLufs != ltOrig)
    {
        clamped = true;
    }

    // AX2 R4 — reverb wet-gain ceiling is a [0, 1] fraction; a hand-edited
    // settings.json out of range is clamped, not trusted.
    const float wcOrig = s.audio.reverbWetCap;
    s.audio.reverbWetCap = clamp01(s.audio.reverbWetCap);
    if (s.audio.reverbWetCap != wcOrig)
    {
        clamped = true;
    }

    // --- Controls ---

    const float msOrig = s.controls.mouseSensitivity;
    s.controls.mouseSensitivity = std::clamp(s.controls.mouseSensitivity,
                                             kMinMouseSensitivity, kMaxMouseSensitivity);
    if (s.controls.mouseSensitivity != msOrig)
    {
        clamped = true;
    }

    const float dzlOrig = s.controls.gamepadDeadzoneLeft;
    s.controls.gamepadDeadzoneLeft = std::clamp(s.controls.gamepadDeadzoneLeft,
                                                0.0f, kMaxGamepadDeadzone);
    if (s.controls.gamepadDeadzoneLeft != dzlOrig)
    {
        clamped = true;
    }

    const float dzrOrig = s.controls.gamepadDeadzoneRight;
    s.controls.gamepadDeadzoneRight = std::clamp(s.controls.gamepadDeadzoneRight,
                                                 0.0f, kMaxGamepadDeadzone);
    if (s.controls.gamepadDeadzoneRight != dzrOrig)
    {
        clamped = true;
    }

    // --- Accessibility ---

    if (s.accessibility.uiScalePreset != UI_SCALE_AUTO
        && wireStringIndex(kUiScaleWireStrings, s.accessibility.uiScalePreset) < 0)
    {
        Logger::warning("Settings: unknown uiScalePreset '" + s.accessibility.uiScalePreset
                        + "' — falling back to " + accessDefaults.uiScalePreset + ".");
        s.accessibility.uiScalePreset = accessDefaults.uiScalePreset;
        clamped = true;
    }

    if (wireStringIndex(kSubtitleSizeWireStrings, s.accessibility.subtitleSize) < 0)
    {
        Logger::warning("Settings: unknown subtitleSize '" + s.accessibility.subtitleSize
                        + "' — falling back to " + accessDefaults.subtitleSize + ".");
        s.accessibility.subtitleSize = accessDefaults.subtitleSize;
        clamped = true;
    }

    if (wireStringIndex(kNarratorStyleWireStrings, s.accessibility.subtitleNarratorStyle) < 0)
    {
        Logger::warning("Settings: unknown subtitleNarratorStyle '"
                        + s.accessibility.subtitleNarratorStyle + "' — falling back to "
                        + accessDefaults.subtitleNarratorStyle + ".");
        s.accessibility.subtitleNarratorStyle = accessDefaults.subtitleNarratorStyle;
        clamped = true;
    }

    if (wireStringIndex(kColorVisionWireStrings, s.accessibility.colorVisionFilter) < 0)
    {
        Logger::warning("Settings: unknown colorVisionFilter '" + s.accessibility.colorVisionFilter
                        + "' — falling back to " + accessDefaults.colorVisionFilter + ".");
        s.accessibility.colorVisionFilter = accessDefaults.colorVisionFilter;
        clamped = true;
    }

    const float fogScaleOrig = s.accessibility.postProcess.fogIntensityScale;
    s.accessibility.postProcess.fogIntensityScale =
        std::clamp(s.accessibility.postProcess.fogIntensityScale, 0.0f, 1.0f);
    if (s.accessibility.postProcess.fogIntensityScale != fogScaleOrig)
    {
        clamped = true;
    }

    auto& ps = s.accessibility.photosensitiveSafety;
    const float flashOrig = ps.maxFlashAlpha;
    ps.maxFlashAlpha = clamp01(ps.maxFlashAlpha);
    if (ps.maxFlashAlpha != flashOrig)
    {
        clamped = true;
    }
    const float shakeOrig = ps.shakeAmplitudeScale;
    ps.shakeAmplitudeScale = clamp01(ps.shakeAmplitudeScale);
    if (ps.shakeAmplitudeScale != shakeOrig)
    {
        clamped = true;
    }
    const float bloomOrig = ps.bloomIntensityScale;
    ps.bloomIntensityScale = clamp01(ps.bloomIntensityScale);
    if (ps.bloomIntensityScale != bloomOrig)
    {
        clamped = true;
    }
    // Strobe Hz: cap at 30 Hz (well above any reasonable game setting;
    // WCAG flags >3 Hz as the safety boundary but users may still want
    // to dial above the default 2.0 for testing).
    if (ps.maxStrobeHz < 0.0f)
    {
        ps.maxStrobeHz = 0.0f;
        clamped = true;
    }
    if (ps.maxStrobeHz > 30.0f)
    {
        ps.maxStrobeHz = 30.0f;
        clamped = true;
    }

    // --- Localization ---

    // Only the languages bundled in assets/localization/ (3D_E-0024) are
    // accepted, so the LocalizationService never opens a missing table.
    if (!isSupportedLanguage(s.localization.language))
    {
        Logger::warning("Settings: unknown language '" + s.localization.language
                        + "' — falling back to " + localizationDefaults.language + ".");
        s.localization.language = localizationDefaults.language;
        clamped = true;
    }

    return !clamped;
}

// ====== Settings::toJson / fromJson ===========================

json Settings::toJson() const
{
    json j;
    j["schemaVersion"] = schemaVersion;
    j["display"]       = displayToJson(display);
    j["audio"]         = audioToJson(audio);
    j["controls"]      = controlsToJson(controls);
    j["gameplay"]      = json{{"values", gameplay.values()}};
    j["accessibility"] = accessibilityToJson(accessibility);
    j["onboarding"]    = onboardingToJson(onboarding);
    j["localization"]  = localizationToJson(localization);
    j["updates"]       = updatesToJson(updates);
    return j;
}

bool Settings::fromJson(const json& jIn)
{
    // Parse into a copy and swap it in at the end, so a throw part-way
    // leaves *this as it was (C-415).
    Settings parsed = *this;
    if (!parsed.fromJsonInto(jIn))
    {
        return false;
    }
    *this = std::move(parsed);
    return true;
}

bool Settings::fromJsonInto(const json& jIn)
{
    // Migrate a copy so the caller's input isn't mutated and so a
    // failed migration doesn't leave a half-upgraded object behind.
    json j = jIn;
    if (!migrate(j))
    {
        return false;
    }
    schemaVersion = readOr(j, "schemaVersion", kCurrentSchemaVersion);

    if (j.contains("display") && j["display"].is_object())
    {
        displayFromJson(j["display"], display);
    }
    if (j.contains("audio") && j["audio"].is_object())
    {
        audioFromJson(j["audio"], audio);
    }
    if (j.contains("controls") && j["controls"].is_object())
    {
        controlsFromJson(j["controls"], controls);
    }
    if (j.contains("gameplay") && j["gameplay"].is_object()
        && j["gameplay"].contains("values")
        && j["gameplay"]["values"].is_object())
    {
        gameplay.values() = j["gameplay"]["values"];
    }
    if (j.contains("accessibility") && j["accessibility"].is_object())
    {
        accessibilityFromJson(j["accessibility"], accessibility);
    }
    if (j.contains("onboarding") && j["onboarding"].is_object())
    {
        onboardingFromJson(j["onboarding"], onboarding);
    }
    if (j.contains("localization") && j["localization"].is_object())
    {
        localizationFromJson(j["localization"], localization);
    }
    if (j.contains("updates") && j["updates"].is_object())
    {
        updatesFromJson(j["updates"], updates);
    }

    // Validate always runs — clamps out-of-range values silently.
    validate(*this);

    // 3D_E-0035: a named preset is a label for its row, so its values come
    // from the row, never from what the file stored.
    if (display.qualityPreset != QualityPreset::Custom)
    {
        selectQualityPreset(display, display.qualityPreset);
    }
    return true;
}

// ====== Settings::loadFromDisk / saveAtomic ===================

namespace
{

/// @brief Where builds before settings schema v2 marked the welcome as seen.
fs::path legacyOnboardingFlagPath(const fs::path& settingsPath)
{
    return settingsPath.parent_path() / "welcome_shown";
}

/// @brief Detect and promote the pre-v2 `welcome_shown` flag file.
///
/// Phase 10.5 slice 14.1 moves the first-run-completion signal from
/// an ad-hoc flag file (`<configDir>/welcome_shown`, written by
/// `WelcomePanel::markAsShown`) into `OnboardingSettings` inside
/// settings.json. Users who upgrade without ever having hit Apply
/// still have the legacy file sitting next to settings.json; without
/// promotion they would be ambushed with the wizard on first launch
/// post-upgrade.
///
/// The promotion is:
///   1. If `onboarding.hasCompletedFirstRun == true`, do nothing —
///      the struct already says we're done, trust it.
///   2. If `<path.parent>/welcome_shown` exists, set
///      `onboarding.hasCompletedFirstRun = true`.
///
/// The flag file stays until `saveAtomic` has written the promoted
/// value (`removeLegacyOnboardingFlag`), so a run that never saves
/// leaves it for the next launch to promote again.
void promoteLegacyOnboardingFlag(Settings& s, const fs::path& settingsPath)
{
    if (s.onboarding.hasCompletedFirstRun)
    {
        return;
    }

    std::error_code ec;
    if (!fs::exists(legacyOnboardingFlagPath(settingsPath), ec) || ec)
    {
        return;
    }

    s.onboarding.hasCompletedFirstRun = true;
    // completedAt is left empty on purpose — we genuinely do not know
    // when the user saw the legacy welcome panel. A future UI can
    // display "completed previously" when the field is empty but the
    // flag is true.
    Logger::info("Settings: promoted legacy welcome_shown flag to "
                 "onboarding.hasCompletedFirstRun.");
}

/// @brief Deletes the pre-v2 flag file once a settings file on disk records
///        what it said. A file that cannot be deleted is harmless: the
///        settings file is read first.
void removeLegacyOnboardingFlag(const fs::path& settingsPath)
{
    const fs::path flagPath = legacyOnboardingFlagPath(settingsPath);
    std::error_code ec;
    fs::remove(flagPath, ec);
    if (ec)
    {
        Logger::warning("Settings: could not delete " + flagPath.string() + ": " + ec.message());
    }
}

/// @brief Copies a settings file the loader could not use to
///        `<path><suffix>`, because the next save overwrites `path`.
void keepUnreadCopy(const fs::path& path, const std::string& suffix)
{
    fs::path copyPath = path;
    copyPath += suffix;
    std::error_code ec;
    fs::copy_file(path, copyPath, fs::copy_options::overwrite_existing, ec);
    if (ec)
    {
        Logger::warning("Settings: could not keep a copy of the unread file as "
            + copyPath.string() + ": " + ec.message());
    }
    else
    {
        Logger::warning("Settings: the unread file is kept as " + copyPath.string());
    }
}

} // namespace

std::pair<Settings, LoadStatus> Settings::loadFromDisk(const fs::path& path)
{
    Settings result;  // starts at defaults

    std::error_code ec;
    if (!fs::exists(path, ec) || ec)
    {
        // No settings.json yet. Still honour the legacy flag — an
        // upgrader whose first post-upgrade launch predates any
        // Apply click has only the legacy signal to go on.
        promoteLegacyOnboardingFlag(result, path);
        return {result, LoadStatus::FileMissing};
    }

    // Cap at 1 MB — settings are tiny and a larger blob suggests a
    // corrupt or adversarial file.
    constexpr size_t kCapBytes = 1ULL * 1024ULL * 1024ULL;
    auto parsed = JsonSizeCap::loadJsonWithSizeCap(
        path.string(), "Settings", kCapBytes);
    if (!parsed)
    {
        // Move the corrupt file aside so the user can recover it
        // manually, then continue with defaults.
        fs::path corruptPath = path;
        corruptPath += ".corrupt";
        std::error_code rnec;
        fs::rename(path, corruptPath, rnec);
        if (rnec)
        {
            Logger::warning(
                "Settings: parse failed; could not move corrupt file to "
                + corruptPath.string() + ": " + rnec.message());
        }
        else
        {
            Logger::warning(
                "Settings: parse failed; corrupt file saved as "
                + corruptPath.string());
        }
        promoteLegacyOnboardingFlag(result, path);
        return {result, LoadStatus::ParseError};
    }

    bool migrated = false;
    try
    {
        migrated = result.fromJson(*parsed);
    }
    catch (const nlohmann::json::exception& e)
    {
        // A wrongly typed field keeps its default (readOr); what still throws
        // is a root or schemaVersion of the wrong type. Fall back to defaults
        // and keep the file, as for a corrupt one (3D_E-1104).
        Logger::warning(
            std::string("Settings: file has a value of the wrong type (")
            + e.what() + "); using defaults.");
        keepUnreadCopy(path, ".corrupt");
        Settings defaults;
        promoteLegacyOnboardingFlag(defaults, path);
        return {defaults, LoadStatus::MigrationError};
    }
    if (!migrated)
    {
        // Migration failed (a file from a newer build, or an unknown step).
        // Keep the file under its version, so going back to the newer build
        // can still find it after this build saves (C-211).
        Logger::warning("Settings: migration failed; using defaults.");
        const int version = readOr(*parsed, "schemaVersion", 0);
        keepUnreadCopy(path, version > kCurrentSchemaVersion
            ? ".v" + std::to_string(version) : std::string(".corrupt"));
        Settings defaults;
        promoteLegacyOnboardingFlag(defaults, path);
        return {defaults, LoadStatus::MigrationError};
    }

    promoteLegacyOnboardingFlag(result, path);
    return {std::move(result), LoadStatus::Ok};
}

SaveStatus Settings::saveAtomic(const fs::path& path) const
{
    std::string serialised;
    try
    {
        serialised = toJson().dump(2);
    }
    catch (const std::exception& e)
    {
        Logger::warning(std::string("Settings: serialisation failed: ") + e.what());
        return SaveStatus::SerializationError;
    }

    AtomicWrite::Status s = AtomicWrite::writeFile(path, serialised);
    if (!AtomicWrite::wasWritten(s))
    {
        Logger::warning(std::string("Settings: atomic write to ") + path.string()
                        + " failed: " + AtomicWrite::describe(s));
        return SaveStatus::WriteError;
    }
    if (onboarding.hasCompletedFirstRun)
    {
        removeLegacyOnboardingFlag(path);
    }
    return SaveStatus::Ok;
}

fs::path Settings::defaultPath()
{
    return ConfigPath::getConfigFile("settings.json");
}

} // namespace Vestige
