// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file material_sound_bank.cpp
/// @brief Material sound bank: JSON load + curve/jitter-driven synthesis (AX4 S5).
#include "audio/procedural/material_sound_bank.h"
#include "utils/json_number.h"

#include "audio/procedural/audio_curves.h"
#include "core/logger.h"
#include "utils/json_size_cap.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <optional>

namespace Vestige::Procedural
{

namespace
{

/// @brief Maps a lowercase bank-key to a SurfaceMaterial. Returns false for an
///        unknown name (the entry is skipped, bank otherwise unchanged).
bool parseMaterialName(const std::string& name, SurfaceMaterial& out)
{
    // Ordered to match the enum; the bank keys are the lowercased labels.
    static const std::array<std::pair<const char*, SurfaceMaterial>, kSurfaceMaterialCount>
        kNames{{{"default", SurfaceMaterial::Default},
                {"stone", SurfaceMaterial::Stone},
                {"wood", SurfaceMaterial::Wood},
                {"metal", SurfaceMaterial::Metal},
                {"cloth", SurfaceMaterial::Cloth},
                {"sand", SurfaceMaterial::Sand},
                {"water", SurfaceMaterial::Water},
                {"grass", SurfaceMaterial::Grass},
                {"dirt", SurfaceMaterial::Dirt},
                {"glass", SurfaceMaterial::Glass}}};
    for (const auto& [key, mat] : kNames)
    {
        if (name == key)
        {
            out = mat;
            return true;
        }
    }
    return false;
}

/// @brief Parses one material entry. Unknown keys (e.g. `pitchGlide`, not yet
///        consumed by the §5b synth core) are ignored.
MaterialSoundDef parseEntry(const nlohmann::json& j)
{
    MaterialSoundDef d;
    const std::string model = j.value("model", std::string("modal"));
    d.model = (model == "phisem") ? SynthModel::Phisem : SynthModel::Modal;
    d.durSec = JsonNumber::valueOr(j, "durSec", 0.12f);

    if (d.model == SynthModel::Modal)
    {
        if (auto it = j.find("modes"); it != j.end() && it->is_array())
        {
            for (const auto& m : *it)
            {
                Mode mode;
                mode.freqHz = JsonNumber::valueOr(m, "f", 0.0f);
                mode.decay  = JsonNumber::valueOr(m, "d", 0.0f);
                // Bounded: the §5a brightness tilt multiplies a gain by up to
                // 10, so a gain near FLT_MAX would overflow to infinity.
                constexpr float kMaxModeGain = 1.0e3f;
                mode.gain   = std::clamp(JsonNumber::valueOr(m, "g", 0.0f),
                                         -kMaxModeGain, kMaxModeGain);
                d.modes.push_back(mode);
            }
        }
        d.pitchJitterCents = JsonNumber::valueOr(j, "pitchJitterCents", 0.0f);
        d.gainJitterDb     = JsonNumber::valueOr(j, "gainJitterDb", 0.0f);
    }
    else
    {
        d.centreHz    = JsonNumber::valueOr(j, "centreHz", 1500.0f);
        d.qual        = JsonNumber::valueOr(j, "qual", 2.0f);
        // A file's rate is bounded: 1e39 reads as an infinite float (3D_E-1026).
        constexpr float kMaxEventRateHz = 1.0e5f;
        d.eventRateHz = std::clamp(JsonNumber::valueOr(j, "eventRateHz", 1000.0f), 0.0f, kMaxEventRateHz);
        d.energyDecay = JsonNumber::valueOr(j, "energyDecay", 18.0f);
    }
    return d;
}

/// @brief Applies a parsed `materials` object onto @a defs. Shared by the file
///        and string load paths. All or nothing: entries are parsed into a copy,
///        which replaces @a defs only when every entry parsed. A value of the
///        wrong type (nlohmann throws `type_error`) rejects the whole document.
bool applyDoc(const nlohmann::json& doc,
              std::array<MaterialSoundDef, kSurfaceMaterialCount>& defs)
{
    if (!doc.is_object())
    {
        return false;
    }
    auto materials = doc.find("materials");
    if (materials == doc.end() || !materials->is_object())
    {
        return false;
    }
    std::array<MaterialSoundDef, kSurfaceMaterialCount> parsed = defs;
    try
    {
        for (const auto& [name, entry] : materials->items())
        {
            SurfaceMaterial mat;
            if (parseMaterialName(name, mat) && entry.is_object())
            {
                parsed[static_cast<std::size_t>(mat)] = parseEntry(entry);
            }
        }
    }
    catch (const nlohmann::json::exception& e)
    {
        Logger::warning(std::string("MaterialSoundBank: bank rejected, keeping the current one: ")
                        + e.what());
        return false;
    }
    defs = std::move(parsed);
    return true;
}

/// @brief The modes one modal strike plays (§5a): the bank's first kMaxModes
///        modes, tilted toward the higher modes by impact @a energy (in [0, 1])
///        and each varied a little. Draws two uniforms per mode, in bank order:
///        the mode's gain factor, then its decay factor.
std::vector<Mode> shapeModes(const std::vector<Mode>& bankModes, float energy,
                             const std::function<float()>& sample)
{
    // Per-strike spread of each mode's gain and decay: §5a's "±few %".
    // TODO: revisit via Formula Workbench
    constexpr float kModeJitterFraction = 0.05f;
    // Brightness tilt: g_i *= (f_i / f_lowest)^(kBrightnessTilt * energy), so at
    // full energy a mode an octave above the lowest gains x2^0.5.
    // TODO: revisit via Formula Workbench
    constexpr float kBrightnessTilt = 0.5f;
    // Caps the frequency ratio so a file's extreme mode frequency cannot make
    // the tilt factor infinite.
    constexpr float kMaxTiltRatio = 100.0f;

    const std::size_t used = std::min(bankModes.size(), static_cast<std::size_t>(kMaxModes));
    std::vector<Mode> modes(bankModes.begin(), bankModes.begin() + static_cast<std::ptrdiff_t>(used));

    float lowestHz = 0.0f;
    for (const Mode& m : modes)
    {
        if (m.freqHz > 0.0f && (lowestHz == 0.0f || m.freqHz < lowestHz))
        {
            lowestHz = m.freqHz;
        }
    }

    const float tilt = kBrightnessTilt * energy;
    for (Mode& m : modes)
    {
        if (lowestHz > 0.0f && m.freqHz > 0.0f)
        {
            m.gain *= std::pow(std::min(m.freqHz / lowestHz, kMaxTiltRatio), tilt);
        }
        m.gain  *= 1.0f + (sample() * 2.0f - 1.0f) * kModeJitterFraction;
        m.decay *= 1.0f + (sample() * 2.0f - 1.0f) * kModeJitterFraction;
    }
    return modes;
}

}  // namespace

MaterialSoundBank::MaterialSoundBank()
{
    // Built-in fallback for every material: the §6 `default` generic dull thud,
    // so synthesise() is usable before (or instead of) a loaded bank. Authored
    // entries overwrite their slot on load; omitted materials keep this thud.
    MaterialSoundDef thud;
    thud.model           = SynthModel::Modal;
    thud.modes           = {{300.0f, 40.0f, 1.0f}};
    thud.durSec          = 0.12f;
    thud.pitchJitterCents = 40.0f;
    thud.gainJitterDb    = 2.0f;
    m_defs.fill(thud);
}

bool MaterialSoundBank::loadFromFile(const std::string& path)
{
    std::optional<nlohmann::json> doc =
        JsonSizeCap::loadJsonWithSizeCap(path, "MaterialSoundBank");
    if (!doc)
    {
        return false;  // missing / oversized / malformed — bank unchanged.
    }
    return applyDoc(*doc, m_defs);
}

bool MaterialSoundBank::loadFromString(const std::string& json)
{
    nlohmann::json doc = nlohmann::json::parse(json, nullptr, /*allow_exceptions=*/false);
    if (doc.is_discarded())
    {
        return false;
    }
    return applyDoc(doc, m_defs);
}

const MaterialSoundDef& MaterialSoundBank::defFor(SurfaceMaterial material) const
{
    const auto idx = static_cast<std::size_t>(material);
    return m_defs[idx < kSurfaceMaterialCount ? idx : static_cast<std::size_t>(SurfaceMaterial::Default)];
}

std::size_t MaterialSoundBank::synthesize(SurfaceMaterial material, float approachSpeed,
                                          float envelopeScale,
                                          const std::function<float()>& sample,
                                          std::vector<std::int16_t>& out) const
{
    const MaterialSoundDef& d = defFor(material);
    const float durSec = std::clamp(d.durSec * envelopeScale, 0.0f, kMaxDurationSec);

    if (d.model == SynthModel::Modal)
    {
        ModalStrike s;
        s.durSec     = durSec;
        // Draw order is fixed so a seeded emitter replays identically: pitch,
        // then gain, then two per used mode (see shapeModes).
        const float energy = impactLoudnessGain(approachSpeed);
        s.pitchScale = jitterPitch(impactPitchScale(approachSpeed), d.pitchJitterCents, sample);
        s.energyGain = std::clamp(jitterGain(energy, d.gainJitterDb, sample), 0.0f, 1.0f);
        s.modes      = shapeModes(d.modes, energy, sample);
        return synthesizeModal(s, out);
    }

    // PhISEM: grain rate scales with contact speed via the FW curve, anchored
    // so the bank's eventRateHz is the rate at the curve's nominal speed.
    // Variation is intrinsic to the Poisson RNG (§5b) — no explicit jitter.
    PhisemStrike s;
    s.centreHz    = d.centreHz;
    s.qual        = d.qual;
    s.eventRateHz = d.eventRateHz
                  * (aggregateEventRate(approachSpeed) / aggregateEventRate(kAggregateRefSpeedMps));
    s.durSec      = durSec;
    s.energyDecay = d.energyDecay;
    s.energyGain  = impactLoudnessGain(approachSpeed);
    return synthesizePhisem(s, out, sample);
}

float jitterPitch(float base, float spreadCents, const std::function<float()>& sample)
{
    const float cents = (sample() * 2.0f - 1.0f) * spreadCents;  // [-spread, +spread)
    return base * std::pow(2.0f, cents / 1200.0f);
}

float jitterGain(float base, float spreadDb, const std::function<float()>& sample)
{
    const float db = (sample() * 2.0f - 1.0f) * spreadDb;  // [-spread, +spread)
    return base * std::pow(10.0f, db / 20.0f);
}

} // namespace Vestige::Procedural
