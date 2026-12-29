// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file settings.h
/// @brief Phase 10 — persistent, user-editable engine settings.
///
/// This is slice 13.1 of the Phase 10 Settings work: the
/// persistence primitive itself. It defines the in-memory struct,
/// the JSON wire format (schema v1), and the load / save / validate
/// / migrate lifecycle. It intentionally does **not** apply settings
/// to any subsystem — slices 13.2 – 13.5 add the per-subsystem
/// apply paths (video, audio + accessibility, input bindings, UI).
///
/// File location:
///  - Linux:   `$XDG_CONFIG_HOME/vestige/settings.json`
///             (fallback `$HOME/.config/vestige/settings.json`).
///  - Windows: `%LOCALAPPDATA%\Vestige\settings.json`.
///  - Resolved via `ConfigPath::getConfigDir()` (utils/config_path.h).
///
/// Schema evolution:
///  - `schemaVersion` is stored at the document root. Current value
///    is `kCurrentSchemaVersion` (see below).
///  - Older files migrate forward through a chain of
///    `settings_migration.h` functions on load; the struct then
///    receives the migrated values.
///  - Unknown fields are ignored on load; missing fields, and fields
///    of the wrong type, get defaults from the struct initialiser.
///    A file from a newer build (higher schemaVersion) is not read:
///    defaults are used and the file is kept as `settings.json.v<N>`.
///
/// Write durability:
///  - Saves go through `AtomicWrite::writeFile` so a crash mid-save
///    leaves either the previous file or the new one, never a
///    truncated hybrid.
///
/// See `docs/phases/phase_10_settings_design.md` for the full rationale
/// and the sign-off log.
#pragma once

#include <array>
#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "audio/audio_device_hotswap.h"
#include "audio/audio_output_mode.h"

#include <nlohmann/json_fwd.hpp>

#include "input/input_bindings_wire.h"
#include "renderer/anti_alias_mode.h"

namespace Vestige
{

/// @brief Current on-disk schema version. Bumped whenever the
///        shape of `Settings` changes in a way that requires a
///        migration function to read old files.
///
/// History:
///  - v1 (Phase 10 slice 13.1) — initial five sections:
///    display / audio / controls / gameplay / accessibility.
///  - v2 (Phase 10.5 slice 14.1) — adds `onboarding` section for
///    the first-run wizard completion flag + legacy `welcome_shown`
///    flag-file promotion.
///  - v3 (Phase 10 Localization slice L5) — adds `localization`
///    section carrying the active UI language code (default "en").
///  - v4 (Phase 10 Audio quick-wins bundle) — adds audio fields across
///    the bundle slices; the bundle takes a single version bump (not
///    one per slice). AX8 adds `audio.outputLayout` (default "auto").
///    Missing fields default to current behaviour on load, so a v3
///    file is unchanged in effect.
///  - v5 (AX2 R4) — adds the audio reverb settings.
///  - v6 (3D_E-0729) — adds `updates`: whether the editor checks for a new
///    release on startup, and a version the user chose to skip.
inline constexpr int kCurrentSchemaVersion = 9;

// --------------------------------------------------------------
// Display section — resolution, vsync, fullscreen, quality.
// --------------------------------------------------------------

/// @brief Engine-wide quality tier. Game code reads this to pick
///        shader variants, LOD bias, shadow resolution, etc.
enum class QualityPreset
{
    Low,
    Medium,
    High,
    Ultra,
    Custom,   ///< User has hand-tweaked knobs in an advanced panel.
};

const char* qualityPresetLabel(QualityPreset q);
QualityPreset qualityPresetFromString(const std::string& s, QualityPreset fallback = QualityPreset::Medium);
std::string qualityPresetToString(QualityPreset q);

/// @brief A subsystem's detail tier, as the graphics page sets it
///        (3D_E-0035). On disk "low" / "medium" / "high".
enum class DetailTier
{
    Low,
    Medium,
    High,
};

/// @brief The per-option graphics settings a quality preset sets
///        (3D_E-0035). Saved, so a Custom choice survives a restart.
///        Defaults equal the High preset's row.
struct GraphicsSettings
{
    AntiAliasMode antiAlias        = AntiAliasMode::TAA;  ///< "off" "fxaa" "smaa" "taa" "msaa4x"
    bool          ambientOcclusion = true;                ///< SSAO
    bool          bloom            = true;
    bool          volumetrics      = true;   ///< Volumetric fog + dynamic GI (heavy-post gate).
    DetailTier    terrainDetail    = DetailTier::High;
    DetailTier    foliageDetail    = DetailTier::High;
    DetailTier    grassDetail      = DetailTier::High;
    DetailTier    treeDetail       = DetailTier::High;

    bool operator==(const GraphicsSettings& o) const;
    bool operator!=(const GraphicsSettings& o) const { return !(*this == o); }
};

/// @brief Writes @a g as the `display.graphics` JSON object into @a out.
void graphicsToJson(const GraphicsSettings& g, nlohmann::json& out);

struct DisplaySettings
{
    int  windowWidth   = 1920;
    int  windowHeight  = 1080;
    bool fullscreen    = false;
    bool vsync         = true;
    QualityPreset qualityPreset = QualityPreset::High;

    /// Render-resolution scale factor applied before upscaling to the
    /// window size. 1.0 = native, 0.5 = half-res, 2.0 = DSR-style.
    /// Clamped to [0.25, 2.0] at load.
    float renderScale  = 1.0f;

    GraphicsSettings graphics;   ///< 3D_E-0035.

    bool operator==(const DisplaySettings& o) const;
    bool operator!=(const DisplaySettings& o) const { return !(*this == o); }
};

/// @brief One preset's values: its render scale and graphics options.
struct QualityRow
{
    float            renderScale;
    GraphicsSettings graphics;
};

/// @brief The Low / Medium / High / Ultra rows (3D_E-0035). Custom has no
///        row of its own and returns High's.
QualityRow qualityRowFor(QualityPreset preset);

/// @brief Sets the preset and, for a named preset, `renderScale` and every
///        `graphics` field from its row. Custom only sets the label.
void selectQualityPreset(DisplaySettings& display, QualityPreset preset);

// --------------------------------------------------------------
// Audio section — mixer bus gains + HRTF toggle.
// --------------------------------------------------------------

/// @brief How many mixer buses have a stored volume. Written out so this
///        header does not pull in the mixer; settings_apply.cpp checks it
///        against `AudioBusCount`.
inline constexpr std::size_t kSettingsBusCount = 6;

/// @brief Six-bus gain table mirroring `AudioMixer::busGain`.
///        Index order matches `enum class AudioBus`
///        (Master / Music / Voice / Sfx / Ambient / Ui).
struct AudioSettings
{
    std::array<float, kSettingsBusCount> busGains = {
        1.0f,  // Master
        0.8f,  // Music
        1.0f,  // Voice
        0.9f,  // Sfx
        0.7f,  // Ambient
        0.7f,  // Ui
    };

    bool hrtfEnabled = true;

    /// @brief AX8 — requested speaker layout. `Auto` (default) keeps
    ///        the driver's own downmix, matching pre-v4 behaviour.
    AudioOutputLayout outputLayout = AudioOutputLayout::Auto;

    /// @brief AX6 — distance-driven atmospheric high-frequency rolloff.
    ///        Default on; off restores the pre-AX6 gain-only attenuation
    ///        (rides the same v4 schema as `outputLayout`).
    bool airAbsorptionEnabled = true;

    /// @brief AX5 — per-source audio level-of-detail ladder. Default on;
    ///        off keeps every source at full spatialisation (pre-AX5).
    ///        Rides the same v4 schema.
    bool lodEnabled = true;

    /// @brief AX11 — what to do when the OS default playback device changes
    ///        mid-session. `Notify` (default) offers a toast + confirm;
    ///        `Auto` swaps silently; `Off` keeps the pre-AX11 behaviour.
    ///        Additive key on the v4 schema (tolerant default on load).
    DeviceHotSwapMode deviceHotSwap = DeviceHotSwapMode::Notify;

    /// @brief AX9 — EBU R128 / ITU-R BS.1770 per-clip loudness normalisation.
    ///        When on (the default), each decoded clip is trimmed toward
    ///        `loudnessTargetLufs` so perceived loudness is consistent across
    ///        clips. Additive key on the v4 schema (tolerant default on load).
    bool loudnessEnabled = true;

    /// @brief AX9 — reference loudness target in LUFS. −16 (the default) is
    ///        the modern game-loudness norm; −23 is the EBU R128 broadcast /
    ///        streamer preset. Quieter clips are boosted (capped at +12 dB),
    ///        louder clips attenuated, to meet this target.
    float loudnessTargetLufs = -16.0f;

    /// @brief AX4 S9 — master toggle for procedural (synthesised) audio:
    ///        footsteps + collision impacts. On by default; off mutes all
    ///        `playSynth` emission without touching sample playback or bus
    ///        gains. Additive key on the v4 schema (tolerant default on load).
    bool proceduralAudioEnabled = true;

    /// @brief AX4 S9 — force-enable impact audio for untagged (Default↔Default)
    ///        collisions, off by default (design §8: keep unauthored scenes
    ///        quiet). Additive key on the v4 schema (tolerant default on load).
    bool emitUntaggedCollisions = false;

    /// @brief AX1 — geometric audio occlusion master toggle. On by default; off
    ///        casts no rays and releases every source to unoccluded within the
    ///        slew time. Additive key (tolerant default on load).
    bool occlusionEnabled = true;

    /// @brief AX1 — rays cast per spatial source (volumetric source sampling).
    ///        Clamped to [1, kMaxOcclusionRayCount]; 1 = binary blocked/clear.
    int occlusionRayCount = 8;

    /// @brief AX1 — cull radius in metres: beyond it, occlusion is imperceptible
    ///        under distance attenuation, so no rays are cast.
    float occlusionMaxDistance = 40.0f;

    /// @brief AX1 — radius (metres) of the sphere the extra rays sample toward,
    ///        so a source near a doorway edge reads a partial fraction.
    float occlusionSourceRadius = 0.5f;

    /// @brief AX2 R4 — reverb master toggle. On by default; off keeps every
    ///        reverb zone dry (the ReverbSystem gathers no zones). v5 key.
    bool reverbEnabled = true;

    /// @brief AX2 R4 — accessibility ceiling in [0, 1] on any zone's wet gain,
    ///        clamped at load. Default 0.5 tames loud convolution IRs. v5 key.
    float reverbWetCap = 0.5f;

    /// @brief AX2 R4 — allow the experimental convolution reverb backend. On by
    ///        default; off forces the parametric backend at the next launch
    ///        (the backend is selected once at AudioEngine init). v5 key.
    bool reverbConvolutionEnabled = true;

    bool operator==(const AudioSettings& o) const;
    bool operator!=(const AudioSettings& o) const { return !(*this == o); }
};

// --------------------------------------------------------------
// Controls section — mouse sensitivity, deadzones, bindings.
// --------------------------------------------------------------
//
// `InputBindingWire` and `ActionBindingWire` (the per-binding wire types)
// plus their `bindingToJson` / `bindingFromJson` / `actionBindingToJson` /
// `actionBindingFromJson` helpers moved to `engine/input/input_bindings_wire.h`
// in Phase 10.9 Slice 9 I2 — input-domain types belong in the input subsystem;
// `ControlsSettings` is the only settings-layer wrapper that stays here.

/// @brief The ranges the controls settings are held to. Validation clamps to
///        them, and the sliders on the player's Controls page and the editor's
///        Controls tab run between them.
inline constexpr float kMinMouseSensitivity = 0.1f;
inline constexpr float kMaxMouseSensitivity = 10.0f;
inline constexpr float kMaxGamepadDeadzone  = 0.9f;

struct ControlsSettings
{
    float mouseSensitivity     = 1.0f;
    bool  invertY              = false;  ///< Vertical look with the mouse.
    bool  gamepadInvertY       = false;  ///< Vertical look with a stick.
    float gamepadDeadzoneLeft  = 0.15f;
    float gamepadDeadzoneRight = 0.10f;

    /// Empty by default — game code registers actions during
    /// initialisation and the first save captures them.
    std::vector<ActionBindingWire> bindings;

    bool operator==(const ControlsSettings& o) const;
    bool operator!=(const ControlsSettings& o) const { return !(*this == o); }
};

// --------------------------------------------------------------
// Gameplay section — opaque string→JsonValue map.
// --------------------------------------------------------------

/// @brief Untyped gameplay knobs. The engine does not dictate
///        gameplay settings; each game project reads what it wrote.
///
/// Stored as a nlohmann::json object on the heap so the header
/// doesn't drag the json include into every consumer. Ownership
/// is simple value semantics (deep copy on assign).
class GameplaySettings
{
public:
    GameplaySettings();
    GameplaySettings(const GameplaySettings& other);
    GameplaySettings(GameplaySettings&&) noexcept;
    GameplaySettings& operator=(const GameplaySettings& other);
    GameplaySettings& operator=(GameplaySettings&&) noexcept;
    ~GameplaySettings();

    /// @brief Access the underlying JSON object. Always an object
    ///        (never null, never array). Safe to call `operator[]`
    ///        on the result.
    nlohmann::json&       values();
    const nlohmann::json& values() const;

    bool operator==(const GameplaySettings& o) const;
    bool operator!=(const GameplaySettings& o) const { return !(*this == o); }

private:
    // Pimpl so we don't pull `<nlohmann/json.hpp>` into every TU
    // that includes `settings.h`. The Impl is a tiny wrapper around
    // nlohmann::json.
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

// --------------------------------------------------------------
// Accessibility section — all the a11y toggles in one place.
// --------------------------------------------------------------

/// @brief Subset of the six-bus-style post-process flags persisted
///        to settings. Mirrors `PostProcessAccessibilitySettings`
///        so it can serialise without pulling a renderer header.
struct PostProcessAccessibilityWire
{
    bool  depthOfFieldEnabled = true;
    bool  motionBlurEnabled   = true;
    bool  fogEnabled          = true;
    float fogIntensityScale   = 1.0f;
    bool  reduceMotionFog     = false;
    bool  volumetricFogEnabled = true;
    bool  godRaysEnabled       = true;
    bool  dynamicGiEnabled     = true;   // Slice R4: dynamic GI master toggle
    bool  reduceMotionGi       = false;  // Slice R4: freeze the GI cache (reduce-motion)

    bool operator==(const PostProcessAccessibilityWire& o) const;
    bool operator!=(const PostProcessAccessibilityWire& o) const { return !(*this == o); }
};

/// @brief Photosensitivity-safe-mode toggles persisted to settings.
///        Field names mirror `PhotosensitiveLimits` so the apply
///        step in slice 13.3 is a direct copy.
struct PhotosensitiveSafetyWire
{
    bool  enabled             = false;
    float maxFlashAlpha       = 0.25f;
    float shakeAmplitudeScale = 0.25f;
    float maxStrobeHz         = 2.0f;
    float bloomIntensityScale = 0.6f;

    bool operator==(const PhotosensitiveSafetyWire& o) const;
    bool operator!=(const PhotosensitiveSafetyWire& o) const { return !(*this == o); }
};

struct AccessibilitySettings
{
    /// UIScalePreset on disk: UI_SCALE_AUTO, no choice made, or one of
    /// kUiScaleWireStrings (core/accessibility_wire_strings.h, which has the
    /// allowed strings of the three below too).
    std::string uiScalePreset   = "auto";
    bool        highContrast    = false;
    bool        reducedMotion   = false;
    bool        subtitlesEnabled = true;
    /// SubtitleSizePreset on disk: kSubtitleSizeWireStrings.
    std::string subtitleSize   = "medium";
    /// SubtitleNarratorStyle on disk: kNarratorStyleWireStrings.
    std::string subtitleNarratorStyle = "colour";
    /// ColorVisionMode on disk: kColorVisionWireStrings.
    std::string colorVisionFilter = "none";

    PhotosensitiveSafetyWire     photosensitiveSafety;
    PostProcessAccessibilityWire postProcess;

    bool operator==(const AccessibilitySettings& o) const;
    bool operator!=(const AccessibilitySettings& o) const { return !(*this == o); }
};

// --------------------------------------------------------------
// Onboarding section — first-run wizard completion state.
// --------------------------------------------------------------

/// @brief Persistent state for the Phase 10.5 first-run wizard.
///
/// Three fields:
///  - `hasCompletedFirstRun` — terminal flag. True once the user
///    has reached Finish or Start Empty, or has Skipped twice.
///    Once true the wizard no longer auto-opens; re-opening is
///    always available via `Help → First-Run Wizard`.
///  - `completedAt` — ISO-8601 wall-clock timestamp recorded at
///    the moment `hasCompletedFirstRun` was set. Empty string
///    means never completed. Useful for "welcome back to Vestige"
///    messaging at upgrade boundaries.
///  - `skipCount` — bump every time the user clicks "Skip for now"
///    without reaching a terminal state. After two, `hasCompletedFirstRun`
///    flips automatically (Q7 resolution in docs/phases/phase_10_5_first_run_wizard_design.md).
///
/// Migration note: users on pre-v2 builds had their first-run
/// signal in an ad-hoc flag file `<configDir>/welcome_shown`
/// (written by `WelcomePanel::markAsShown`). `Settings::loadFromDisk`
/// detects that file after parsing (`promoteLegacyOnboardingFlag`) and
/// promotes it to `hasCompletedFirstRun = true`, so upgraders aren't
/// ambushed with an unexpected wizard; the next successful
/// `saveAtomic` deletes the file. The v1 → v2 migration only adds
/// the empty `onboarding` block.
struct OnboardingSettings
{
    bool        hasCompletedFirstRun = false;
    std::string completedAt;           ///< ISO-8601 UTC, or empty.
    int         skipCount             = 0;

    bool operator==(const OnboardingSettings& o) const;
    bool operator!=(const OnboardingSettings& o) const { return !(*this == o); }
};

// --------------------------------------------------------------
// Localization section — active UI language (Phase 10 L5).
// --------------------------------------------------------------

/// @brief Persistent UI-language selection (Phase 10 Localization L5).
///
/// One field: `language`, a BCP-47 short tag ("en", "he", "el", "la").
/// The default is the reference language "en". On load, `validate()`
/// falls an unrecognised code back to "en" so a hand-edited file can't
/// drive the LocalizationService into a missing-table state.
///
/// This is its own top-level Settings group rather than a field on
/// AccessibilitySettings (reviewer decision 2, locked 2026-06-06) —
/// language is a primary user choice, not an accessibility accommodation.
struct LocalizationSettings
{
    std::string language = "en";

    bool operator==(const LocalizationSettings& o) const;
    bool operator!=(const LocalizationSettings& o) const { return !(*this == o); }
};

/// @brief Self-update preferences (3D_E-0729, spec §4.7).
///
/// `Ask` until the user answers the one-time question shown after the
/// first-run wizard; then `On` or `Off`. Help > Check for Updates works in
/// every mode.
enum class UpdateCheckMode
{
    Ask,
    On,
    Off,
};

struct UpdateSettings
{
    UpdateCheckMode mode = UpdateCheckMode::Ask;
    std::string skippedVersion;  ///< "0.1.76", or empty for none.

    bool operator==(const UpdateSettings& o) const;
    bool operator!=(const UpdateSettings& o) const { return !(*this == o); }
};

/// @brief True when the editor should check on startup: only in `On`.
bool shouldAutoCheckForUpdates(const UpdateSettings& updates);

/// @brief True when the one-time "check automatically?" question is due:
///        the mode is still `Ask` and the first-run wizard is done.
bool shouldAskAboutUpdateChecks(const UpdateSettings& updates, bool firstRunComplete);

// --------------------------------------------------------------
// Settings root
// --------------------------------------------------------------

/// @brief Result of a load attempt. Logging policy lives with
///        the caller — `Settings::loadFromDisk` returns the code,
///        the engine's bootstrap logs + decides fallback.
enum class LoadStatus
{
    Ok,                  ///< Parsed, migrated, validated. Clamping is not reported.
    FileMissing,         ///< No file at the given path. Defaults returned.
    ParseError,          ///< JSON malformed — `.corrupt` sidecar written, defaults returned.
    MigrationError,      ///< Migration aborted, or the root had the wrong type — defaults returned; the file stays and a copy is kept (`.v<N>` for a newer schema, else `.corrupt`).
};

/// @brief Result of a save attempt.
enum class SaveStatus
{
    Ok,
    SerializationError,  ///< JSON serialisation threw — no file written.
    WriteError,          ///< Atomic-write utility failed — old file intact.
};

/// @brief Root settings aggregate.
struct Settings
{
    int                    schemaVersion = kCurrentSchemaVersion;
    DisplaySettings        display;
    AudioSettings          audio;
    ControlsSettings       controls;
    GameplaySettings       gameplay;
    AccessibilitySettings  accessibility;
    OnboardingSettings     onboarding;
    LocalizationSettings   localization;
    UpdateSettings         updates;

    /// @brief Loads settings from `path`. Returns the parsed
    ///        settings (or defaults on failure) plus a status code.
    ///
    /// On `ParseError` the corrupt file is moved to
    /// `<path>.corrupt` so the user can recover it manually. On
    /// `MigrationError` the file stays and a copy is kept beside it.
    static std::pair<Settings, LoadStatus> loadFromDisk(const std::filesystem::path& path);

    /// @brief Writes the settings to `path` atomically.
    SaveStatus saveAtomic(const std::filesystem::path& path) const;

    /// @brief Default on-disk location for settings.
    ///        Equivalent to `ConfigPath::getConfigFile("settings.json")`.
    static std::filesystem::path defaultPath();

    /// @brief Serialises the settings to a `nlohmann::json` tree.
    ///        Exposed so callers can embed the settings into a
    ///        larger document (e.g. a bug report). Round-trip with
    ///        `fromJson` is lossless.
    nlohmann::json toJson() const;

    /// @brief Parses from an already-loaded json tree. Runs the
    ///        migration + validation chain. Returns false only when
    ///        migration fails. Returns true otherwise; clamping done
    ///        by validation is not reported. A field of the wrong type
    ///        keeps its current value. A root or schemaVersion of the
    ///        wrong type throws nlohmann::json::type_error. On false or
    ///        a throw, *this is unchanged.
    bool fromJson(const nlohmann::json& j);

    bool operator==(const Settings& o) const;
    bool operator!=(const Settings& o) const { return !(*this == o); }

private:
    /// fromJson's body, writing straight into *this.
    bool fromJsonInto(const nlohmann::json& j);
};

/// @brief Clamp / normalise every Settings field that has a defined
///        range (render scale, bus gains, deadzones, strobe Hz, etc.)
///        and fall back to safe presets for enum-style strings.
///
/// Called unconditionally by `Settings::fromJson` so every loaded file
/// is valid before subsystems see it; re-exposed here so the runtime
/// editor (`SettingsEditor::mutate`) can apply the same policy to
/// live slider mutations before pushing to the apply sinks.
///
/// @return `true` iff no fields needed clamping. Callers who only
///         want the side-effect can ignore the return value.
bool validate(Settings& s);

} // namespace Vestige
