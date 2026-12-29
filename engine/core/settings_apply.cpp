// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file settings_apply.cpp
/// @brief Apply layer between Settings and engine subsystems — display.
#include "core/settings_apply.h"
#include "core/accessibility_wire_strings.h"

#include "audio/audio_engine.h"
#include "core/first_person_controller.h"
#include "core/logger.h"
#include "core/settings.h"
#include "core/window.h"
#include "input/input_bindings.h"
#include "localization/localization_service.h"
#include "renderer/foliage_renderer.h"
#include "renderer/grass_renderer.h"
#include "renderer/renderer.h"
#include "renderer/terrain_renderer.h"
#include "renderer/tree_renderer.h"
#include "systems/ui_system.h"
#include "ui/subtitle.h"

#include <cstddef>

namespace Vestige
{

WindowDisplaySink::WindowDisplaySink(Window& window)
    : m_window(window)
{
}

void WindowDisplaySink::setVideoMode(int width, int height,
                                     bool fullscreen, bool vsync)
{
    m_window.setVideoMode(width, height, fullscreen, vsync);
}

void WindowDisplaySink::setVsync(bool enabled)
{
    m_window.setVsync(enabled);
}

void WindowDisplaySink::leaveFullscreen()
{
    m_window.leaveFullscreen();
}

void WindowDisplaySink::setWindowedSize(int width, int height)
{
    m_window.setWindowedSize(width, height);
}

bool WindowDisplaySink::isKeepingSavedSize(int width, int height) const
{
    return m_window.isKeepingSavedSize(width, height);
}

glm::ivec2 WindowDisplaySink::windowSize() const
{
    return m_window.getWindowSize();
}

void applyDisplay(const DisplaySettings& display, DisplayApplySink& sink)
{
    sink.setVideoMode(display.windowWidth,
                      display.windowHeight,
                      display.fullscreen,
                      display.vsync);
}

// ================================================================
// Tier 1 (Phase 10) — quality-preset apply
// ================================================================

RendererQualityApplySinkImpl::RendererQualityApplySinkImpl(Renderer& renderer,
                                                           TerrainRenderer& terrain,
                                                           FoliageRenderer& foliage,
                                                           GrassRenderer* grass,
                                                           TreeRenderer* tree)
    : m_renderer(renderer)
    , m_terrain(terrain)
    , m_foliage(foliage)
    , m_grass(grass)
    , m_tree(tree)
{
}

void RendererQualityApplySinkImpl::setAntiAliasMode(AntiAliasMode mode)
{
    m_renderer.setAntiAliasMode(mode);
}

void RendererQualityApplySinkImpl::setSsaoEnabled(bool enabled)
{
    m_renderer.setSsaoEnabled(enabled);
}

void RendererQualityApplySinkImpl::setBloomEnabled(bool enabled)
{
    m_renderer.setBloomEnabled(enabled);
}

void RendererQualityApplySinkImpl::setHeavyPostEnabled(bool enabled)
{
    m_renderer.setHeavyPostEnabled(enabled);
}

void RendererQualityApplySinkImpl::setTerrainGroundQuality(TerrainGroundQuality quality)
{
    m_terrain.setGroundQuality(quality);
}

void RendererQualityApplySinkImpl::setFoliageQuality(FoliageQuality quality)
{
    m_foliage.setQuality(quality);
}

void RendererQualityApplySinkImpl::setGrassQuality(GrassQuality quality)
{
    // Grass is an optional subsystem (a scene may have no GPU grass field).
    if (m_grass != nullptr)
    {
        m_grass->setQuality(quality);
    }
}

void RendererQualityApplySinkImpl::setTreeQuality(TreeQuality quality)
{
    // Trees are an optional subsystem (an indoor scene has no tree renderer).
    if (m_tree != nullptr)
    {
        m_tree->setQuality(quality);
    }
}

void applyGraphics(const DisplaySettings& display, RendererQualitySink& sink)
{
    // DetailTier and the four subsystem tier enums share Low / Medium / High.
    static_assert(static_cast<int>(DetailTier::Medium) == static_cast<int>(TerrainGroundQuality::Medium)
               && static_cast<int>(DetailTier::Medium) == static_cast<int>(FoliageQuality::Medium)
               && static_cast<int>(DetailTier::Medium) == static_cast<int>(GrassQuality::Medium)
               && static_cast<int>(DetailTier::Medium) == static_cast<int>(TreeQuality::Medium)
               && static_cast<int>(DetailTier::High)   == static_cast<int>(TerrainGroundQuality::High)
               && static_cast<int>(DetailTier::High)   == static_cast<int>(FoliageQuality::High)
               && static_cast<int>(DetailTier::High)   == static_cast<int>(GrassQuality::High)
               && static_cast<int>(DetailTier::High)   == static_cast<int>(TreeQuality::High),
                  "DetailTier must map onto every subsystem tier by value");
    auto tier = [](DetailTier t) { return static_cast<int>(t); };
    const GraphicsSettings& g = display.graphics;
    sink.setAntiAliasMode(g.antiAlias);
    sink.setSsaoEnabled(g.ambientOcclusion);
    sink.setBloomEnabled(g.bloom);
    sink.setHeavyPostEnabled(g.volumetrics);
    sink.setTerrainGroundQuality(static_cast<TerrainGroundQuality>(tier(g.terrainDetail)));
    sink.setFoliageQuality(static_cast<FoliageQuality>(tier(g.foliageDetail)));
    sink.setGrassQuality(static_cast<GrassQuality>(tier(g.grassDetail)));
    sink.setTreeQuality(static_cast<TreeQuality>(tier(g.treeDetail)));
}

// ================================================================
// Slice 13.3 — Audio apply
// ================================================================

AudioMixerApplySink::AudioMixerApplySink(AudioMixer& mixer)
    : m_mixer(mixer)
{
}

void AudioMixerApplySink::setBusGain(AudioBus bus, float gain)
{
    m_mixer.setBusGain(bus, gain);
}

void applyAudio(const AudioSettings& audio, AudioApplySink& sink)
{
    // AudioBus enum ordering matches AudioSettings::busGains indices:
    // 0 Master, 1 Music, 2 Voice, 3 Sfx, 4 Ambient, 5 Ui. The Settings
    // JSON layer already uses these index-to-name mappings; the apply
    // path just pushes in enum order.
    static_assert(AudioBusCount == 6,
        "AudioBus enum assumed to have exactly 6 entries");

    for (std::size_t i = 0; i < AudioBusCount; ++i)
    {
        sink.setBusGain(static_cast<AudioBus>(i),
                        audio.busGains[i]);
    }
}

// ================================================================
// Slice 13.3 — UI accessibility apply
// ================================================================

namespace
{

static_assert(kSettingsBusCount == AudioBusCount,
              "AudioSettings::busGains must hold one gain per mixer bus");

// Each list in core/accessibility_wire_strings.h is in its enum's order, so a
// string's index is its enum value. These catch a list and an enum that
// differ in length.
static_assert(kUiScaleWireStrings.size() == static_cast<std::size_t>(UIScalePreset::X2_0) + 1,
              "kUiScaleWireStrings must list every UIScalePreset, in order");
static_assert(kSubtitleSizeWireStrings.size() == static_cast<std::size_t>(SubtitleSizePreset::XL) + 1,
              "kSubtitleSizeWireStrings must list every SubtitleSizePreset, in order");
static_assert(kNarratorStyleWireStrings.size() == static_cast<std::size_t>(SubtitleNarratorStyle::Colour) + 1,
              "kNarratorStyleWireStrings must list every SubtitleNarratorStyle, in order");
static_assert(kColorVisionWireStrings.size() == static_cast<std::size_t>(ColorVisionMode::Tritanopia) + 1,
              "kColorVisionWireStrings must list every ColorVisionMode, in order");

/// @brief The enum value at @a s's index in @a list, or @a fallback for a
///        string not in the list (the same default Settings validation uses).
template <typename Enum, std::size_t N>
Enum enumFromWireString(const std::array<const char*, N>& list, const std::string& s, Enum fallback)
{
    const int i = wireStringIndex(list, s);
    return i < 0 ? fallback : static_cast<Enum>(i);
}

UIScalePreset uiScalePresetFromWireString(const std::string& s)
{
    return enumFromWireString(kUiScaleWireStrings, s, UIScalePreset::X1_0);
}

} // namespace

UISystemAccessibilityApplySink::UISystemAccessibilityApplySink(UISystem& ui)
    : m_ui(ui)
{
}

void UISystemAccessibilityApplySink::applyScaleContrastMotion(
    UIScalePreset scale, bool highContrast, bool reducedMotion)
{
    m_ui.applyAccessibilityBatch(scale, highContrast, reducedMotion);
}

void applyUIAccessibility(const AccessibilitySettings& access,
                           UIAccessibilityApplySink& sink)
{
    const UIScalePreset scale = uiScalePresetFromWireString(access.uiScalePreset);
    sink.applyScaleContrastMotion(scale,
                                   access.highContrast,
                                   access.reducedMotion);
}

// ================================================================
// Slice 13.3b — Renderer accessibility apply
// ================================================================

namespace
{

ColorVisionMode colorVisionModeFromWireString(const std::string& s)
{
    return enumFromWireString(kColorVisionWireStrings, s, ColorVisionMode::Normal);
}

PostProcessAccessibilitySettings postProcessFromWire(
    const PostProcessAccessibilityWire& w)
{
    PostProcessAccessibilitySettings pp;
    pp.depthOfFieldEnabled = w.depthOfFieldEnabled;
    pp.motionBlurEnabled   = w.motionBlurEnabled;
    pp.fogEnabled          = w.fogEnabled;
    pp.fogIntensityScale   = w.fogIntensityScale;
    pp.reduceMotionFog     = w.reduceMotionFog;
    pp.volumetricFogEnabled = w.volumetricFogEnabled;
    pp.godRaysEnabled      = w.godRaysEnabled;
    pp.dynamicGiEnabled    = w.dynamicGiEnabled;
    pp.reduceMotionGi      = w.reduceMotionGi;
    return pp;
}

} // namespace

RendererAccessibilityApplySinkImpl::RendererAccessibilityApplySinkImpl(
    Renderer& renderer)
    : m_renderer(renderer)
{
}

void RendererAccessibilityApplySinkImpl::setColorVisionMode(
    ColorVisionMode mode)
{
    m_renderer.setColorVisionMode(mode);
}

void RendererAccessibilityApplySinkImpl::setPostProcessAccessibility(
    const PostProcessAccessibilitySettings& pp)
{
    m_renderer.setPostProcessAccessibility(pp);
}

void applyRendererAccessibility(const AccessibilitySettings& access,
                                 RendererAccessibilityApplySink& sink)
{
    sink.setColorVisionMode(
        colorVisionModeFromWireString(access.colorVisionFilter));
    PostProcessAccessibilitySettings pp = postProcessFromWire(access.postProcess);
    // "Reduced motion" reaches the 3D view here: it freezes the fog's drifting
    // noise and turbulence, as the finer fog toggle does (3D_E-1060).
    pp.reduceMotionFog = pp.reduceMotionFog || access.reducedMotion;
    sink.setPostProcessAccessibility(pp);
}

// ================================================================
// Slice 13.3b — Subtitle apply
// ================================================================

namespace
{

SubtitleSizePreset subtitleSizeFromWireString(const std::string& s)
{
    return enumFromWireString(kSubtitleSizeWireStrings, s, SubtitleSizePreset::Medium);
}

SubtitleNarratorStyle narratorStyleFromWireString(const std::string& s)
{
    return enumFromWireString(kNarratorStyleWireStrings, s, SubtitleNarratorStyle::Colour);
}

} // namespace

SubtitleQueueApplySink::SubtitleQueueApplySink(SubtitleQueue& queue)
    : m_queue(queue)
{
}

void SubtitleQueueApplySink::setSubtitleSize(SubtitleSizePreset preset)
{
    m_queue.setSizePreset(preset);
}

void SubtitleQueueApplySink::setNarratorStyle(SubtitleNarratorStyle style)
{
    m_queue.setNarratorStyle(style);
}

void applySubtitleSettings(const AccessibilitySettings& access,
                            SubtitleApplySink& sink)
{
    sink.setSubtitlesEnabled(access.subtitlesEnabled);
    sink.setSubtitleSize(subtitleSizeFromWireString(access.subtitleSize));
    sink.setNarratorStyle(narratorStyleFromWireString(access.subtitleNarratorStyle));
}

// ================================================================
// Slice 13.3b — HRTF apply
// ================================================================

void applyAudioHrtf(const AudioSettings& audio, AudioHrtfApplySink& sink)
{
    // `Auto` defers to the driver's own heuristic (typically enables
    // when headphones are detected); matches the AudioEngine default
    // when the user hasn't opted in. `Disabled` forces it off.
    sink.setHrtfMode(audio.hrtfEnabled ? HrtfMode::Auto : HrtfMode::Disabled);
}

AudioEngineHrtfApplySink::AudioEngineHrtfApplySink(AudioEngine& engine)
    : m_engine(engine)
{
}

void AudioEngineHrtfApplySink::setHrtfMode(HrtfMode mode)
{
    m_engine.setHrtfMode(mode);
}

// ================================================================
// AX8 — speaker-layout apply
// ================================================================

void applyAudioOutput(const AudioSettings& audio, AudioOutputApplySink& sink)
{
    sink.setOutputLayout(audio.outputLayout);
}

AudioEngineOutputApplySink::AudioEngineOutputApplySink(AudioEngine& engine)
    : m_engine(engine)
{
}

void AudioEngineOutputApplySink::setOutputLayout(AudioOutputLayout layout)
{
    m_engine.setOutputLayout(layout);
}

// ================================================================
// AX6 — air-absorption toggle apply
// ================================================================

void applyAudioAirAbsorption(const AudioSettings& audio,
                             AudioAirAbsorptionApplySink& sink)
{
    sink.setAirAbsorptionEnabled(audio.airAbsorptionEnabled);
}

AudioEngineAirAbsorptionApplySink::AudioEngineAirAbsorptionApplySink(
    AudioEngine& engine)
    : m_engine(engine)
{
}

void AudioEngineAirAbsorptionApplySink::setAirAbsorptionEnabled(bool enabled)
{
    m_engine.setAirAbsorptionEnabled(enabled);
}

// ================================================================
// AX5 — audio LOD-ladder toggle apply
// ================================================================

void applyAudioLod(const AudioSettings& audio, AudioLodApplySink& sink)
{
    sink.setLodEnabled(audio.lodEnabled);
}

AudioEngineLodApplySink::AudioEngineLodApplySink(AudioEngine& engine)
    : m_engine(engine)
{
}

void AudioEngineLodApplySink::setLodEnabled(bool enabled)
{
    m_engine.setLodEnabled(enabled);
}

// ================================================================
// AX1 — geometric audio occlusion apply
// ================================================================

void applyAudioOcclusion(const AudioSettings& audio,
                         AudioOcclusionApplySink& sink)
{
    sink.setOcclusionEnabled(audio.occlusionEnabled);
    sink.setOcclusionRayCount(audio.occlusionRayCount);
    sink.setOcclusionMaxDistance(audio.occlusionMaxDistance);
    sink.setOcclusionSourceRadius(audio.occlusionSourceRadius);
}

AudioEngineOcclusionApplySink::AudioEngineOcclusionApplySink(AudioEngine& engine)
    : m_engine(engine)
{
}

void AudioEngineOcclusionApplySink::setOcclusionEnabled(bool enabled)
{
    m_engine.setOcclusionEnabled(enabled);
}

void AudioEngineOcclusionApplySink::setOcclusionRayCount(int count)
{
    m_engine.setOcclusionRayCount(count);
}

void AudioEngineOcclusionApplySink::setOcclusionMaxDistance(float metres)
{
    m_engine.setOcclusionMaxDistance(metres);
}

void AudioEngineOcclusionApplySink::setOcclusionSourceRadius(float metres)
{
    m_engine.setOcclusionSourceRadius(metres);
}

// ================================================================
// AX11 — audio device hot-swap policy apply
// ================================================================

void applyAudioDeviceHotSwap(const AudioSettings& audio,
                             AudioDeviceHotSwapApplySink& sink)
{
    sink.setDeviceHotSwapMode(audio.deviceHotSwap);
}

AudioEngineDeviceHotSwapApplySink::AudioEngineDeviceHotSwapApplySink(
    AudioEngine& engine)
    : m_engine(engine)
{
}

void AudioEngineDeviceHotSwapApplySink::setDeviceHotSwapMode(DeviceHotSwapMode mode)
{
    m_engine.setDeviceHotSwapMode(mode);
}

// ================================================================
// AX9 — audio loudness-normalisation apply
// ================================================================

void applyAudioLoudness(const AudioSettings& audio, AudioLoudnessApplySink& sink)
{
    sink.setLoudnessEnabled(audio.loudnessEnabled);
    sink.setLoudnessTargetLufs(audio.loudnessTargetLufs);
}

AudioEngineLoudnessApplySink::AudioEngineLoudnessApplySink(AudioEngine& engine)
    : m_engine(engine)
{
}

void AudioEngineLoudnessApplySink::setLoudnessEnabled(bool enabled)
{
    m_engine.setLoudnessEnabled(enabled);
}

void AudioEngineLoudnessApplySink::setLoudnessTargetLufs(float lufs)
{
    m_engine.setLoudnessTargetLufs(lufs);
}

// ================================================================
// AX2 R4 — reverb settings apply
// ================================================================

void applyAudioReverb(const AudioSettings& audio, AudioReverbApplySink& sink)
{
    sink.setReverbEnabled(audio.reverbEnabled);
    sink.setReverbWetCap(audio.reverbWetCap);
    sink.setReverbConvolutionEnabled(audio.reverbConvolutionEnabled);
}

AudioEngineReverbApplySink::AudioEngineReverbApplySink(AudioEngine& engine)
    : m_engine(engine)
{
}

void AudioEngineReverbApplySink::setReverbEnabled(bool enabled)
{
    m_engine.setReverbEnabled(enabled);
}

void AudioEngineReverbApplySink::setReverbWetCap(float cap)
{
    m_engine.setReverbWetCap(cap);
}

void AudioEngineReverbApplySink::setReverbConvolutionEnabled(bool enabled)
{
    m_engine.setReverbConvolutionAllowed(enabled);
}

// ================================================================
// AX4 S9 — procedural-audio apply
// ================================================================

void applyProceduralAudio(const AudioSettings& audio, ProceduralAudioApplySink& sink)
{
    sink.setProceduralAudioEnabled(audio.proceduralAudioEnabled);
    sink.setEmitUntaggedCollisions(audio.emitUntaggedCollisions);
}

AudioEngineProceduralAudioApplySink::AudioEngineProceduralAudioApplySink(AudioEngine& engine)
    : m_engine(engine)
{
}

void AudioEngineProceduralAudioApplySink::setProceduralAudioEnabled(bool enabled)
{
    m_engine.setProceduralAudioEnabled(enabled);
}

void AudioEngineProceduralAudioApplySink::setEmitUntaggedCollisions(bool enabled)
{
    m_engine.setEmitUntaggedCollisions(enabled);
}

// ================================================================
// Slice 13.3b — Photosensitive safety apply
// ================================================================

void applyPhotosensitiveSafety(const AccessibilitySettings& access,
                                PhotosensitiveApplySink& sink)
{
    const auto& w = access.photosensitiveSafety;
    sink.setPhotosensitiveEnabled(w.enabled);

    PhotosensitiveLimits limits;
    limits.maxFlashAlpha       = w.maxFlashAlpha;
    limits.shakeAmplitudeScale = w.shakeAmplitudeScale;
    limits.maxStrobeHz         = w.maxStrobeHz;
    limits.bloomIntensityScale = w.bloomIntensityScale;
    sink.setPhotosensitiveLimits(limits);
}

PhotosensitiveStoreApplySink::PhotosensitiveStoreApplySink(
    bool* enabled, PhotosensitiveLimits* limits)
    : m_enabled(enabled)
    , m_limits(limits)
{
}

void PhotosensitiveStoreApplySink::setPhotosensitiveEnabled(bool enabled)
{
    if (m_enabled)
    {
        *m_enabled = enabled;
    }
}

void PhotosensitiveStoreApplySink::setPhotosensitiveLimits(
    const PhotosensitiveLimits& limits)
{
    if (m_limits)
    {
        *m_limits = limits;
    }
}

// ================================================================
// Slice 13.4 — Input bindings extract + apply
// ================================================================

namespace
{

const char* inputDeviceToWireString(InputDevice d)
{
    switch (d)
    {
        case InputDevice::Keyboard:    return "keyboard";
        case InputDevice::Mouse:       return "mouse";
        case InputDevice::Gamepad:     return "gamepad";
        case InputDevice::GamepadAxis: return "gamepadaxis";
        case InputDevice::None:        return "none";
    }
    return "none";
}

InputDevice inputDeviceFromWireString(const std::string& s)
{
    if (s == "keyboard")    return InputDevice::Keyboard;
    if (s == "mouse")       return InputDevice::Mouse;
    if (s == "gamepad")     return InputDevice::Gamepad;
    if (s == "gamepadaxis") return InputDevice::GamepadAxis;
    return InputDevice::None;   // "none" + unknown strings
}

InputBindingWire bindingToWire(const InputBinding& b)
{
    InputBindingWire w;
    w.device   = inputDeviceToWireString(b.device);
    w.scancode = b.code;
    return w;
}

InputBinding bindingFromWire(const InputBindingWire& w)
{
    InputBinding b;
    b.device = inputDeviceFromWireString(w.device);
    b.code   = w.scancode;
    // Normalise an "unbound" wire entry: if either device or code
    // says "unbound", force both to their unbound sentinel so the
    // in-memory `isBound()` check returns false consistently.
    if (b.device == InputDevice::None || b.code < 0)
    {
        b = InputBinding::none();
    }
    return b;
}

} // namespace

std::vector<ActionBindingWire> extractInputBindings(
    const InputActionMap& map)
{
    std::vector<ActionBindingWire> out;
    out.reserve(map.actions().size());
    for (const InputAction& action : map.actions())
    {
        ActionBindingWire w;
        w.id        = action.id;
        w.primary   = bindingToWire(action.primary);
        w.secondary = bindingToWire(action.secondary);
        w.gamepad   = bindingToWire(action.gamepad);
        out.push_back(w);
    }
    return out;
}

void applyInputBindings(const std::vector<ActionBindingWire>& wires,
                         InputActionMap& map)
{
    for (const ActionBindingWire& w : wires)
    {
        InputAction* action = map.findAction(w.id);
        if (!action)
        {
            // Phantom id — logged at warning level so hand-edited
            // settings.json typos surface, but non-fatal. Protects
            // the map from accumulating ghost entries.
            Logger::warning(
                "Settings: input binding for unknown action id '"
                + w.id + "' dropped. Register the action before "
                "loading settings, or remove the entry from "
                "settings.json.");
            continue;
        }
        action->primary   = bindingFromWire(w.primary);
        action->secondary = bindingFromWire(w.secondary);
        action->gamepad   = bindingFromWire(w.gamepad);
    }
}

// ================================================================
// 3D_E-0628a — Controls apply
// ================================================================

void applyControls(const ControlsSettings& controls, ControlsApplySink& sink)
{
    sink.setMouseSensitivity(controls.mouseSensitivity);
    sink.setInvertY(controls.invertY);
    sink.setGamepadInvertY(controls.gamepadInvertY);
    sink.setGamepadDeadzones(controls.gamepadDeadzoneLeft,
                             controls.gamepadDeadzoneRight);
}

ControllerControlsApplySink::ControllerControlsApplySink(
    FirstPersonController& controller)
    : m_controller(controller)
{
}

void ControllerControlsApplySink::setMouseSensitivity(float sensitivity)
{
    m_controller.setMouseSensitivity(sensitivity);
}

void ControllerControlsApplySink::setInvertY(bool invert)
{
    m_controller.setInvertY(invert);
}

void ControllerControlsApplySink::setGamepadInvertY(bool invert)
{
    m_controller.setGamepadInvertY(invert);
}

void ControllerControlsApplySink::setGamepadDeadzones(float left, float right)
{
    m_controller.setGamepadDeadzones(left, right);
}

// ================================================================
// Slice L5 — Localization apply
// ================================================================

void applyLocalization(const LocalizationSettings& localization,
                        LocalizationApplySink& sink)
{
    sink.setLanguage(localization.language);
}

LocalizationServiceApplySink::LocalizationServiceApplySink(
    LocalizationService& service)
    : m_service(service)
{
}

void LocalizationServiceApplySink::setLanguage(const std::string& code)
{
    // No-op when unchanged — setLanguage() reloads the table and
    // republishes LanguageChangedEvent on every call, and the editor
    // re-pushes all sinks on every (often unrelated) mutation.
    if (m_service.languageCode() != code)
    {
        m_service.setLanguage(code);
    }
}

} // namespace Vestige
