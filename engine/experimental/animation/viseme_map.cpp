// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file viseme_map.cpp
/// @brief Viseme-to-ARKit blend shape mapping.
///
/// Maps Rhubarb Lip Sync shapes (A-H, X) to ARKit 52 blend shape weights.
/// Mappings calibrated against Preston Blair reference charts and
/// OVR Lipsync viseme documentation.
#include "experimental/animation/viseme_map.h"

#include "experimental/animation/facial_presets.h"

#include <algorithm>
#include <array>
#include <cassert>
#include <cstring>
#include <iterator>

namespace Vestige
{

// ---------------------------------------------------------------------------
// Display names
// ---------------------------------------------------------------------------

static constexpr const char* s_visemeNames[] = {
    "X (Rest)",
    "A (P/B/M)",
    "B (K/S/T/EE)",
    "C (EH/AE)",
    "D (AA)",
    "E (AO/ER)",
    "F (UW/OW/W)",
    "G (F/V)",
    "H (L)",
};
static_assert(std::size(s_visemeNames) == static_cast<size_t>(Viseme::COUNT),
              "one display name per Viseme, in enum order");

const char* visemeName(Viseme viseme)
{
    auto idx = static_cast<size_t>(viseme);
    if (idx >= static_cast<size_t>(Viseme::COUNT))
    {
        return "Unknown";
    }
    return s_visemeNames[idx];
}

// ---------------------------------------------------------------------------
// Viseme shape database
// ---------------------------------------------------------------------------

static const std::array<VisemeShape, static_cast<size_t>(Viseme::COUNT)> s_shapes = {{
    // X — Rest / silence: relaxed closed mouth (all weights zero)
    {Viseme::X, "Rest", {}},

    // A — Closed, lip pressure: P, B, M (bilabial)
    {Viseme::A, "Closed", {
        {BlendShape::MOUTH_CLOSE,        0.8f},
        {BlendShape::MOUTH_PRESS_LEFT,   0.4f},
        {BlendShape::MOUTH_PRESS_RIGHT,  0.4f},
    }},

    // B — Slightly open, clenched teeth: K, S, T, EE
    {Viseme::B, "Teeth", {
        {BlendShape::JAW_OPEN,             0.1f},
        {BlendShape::MOUTH_CLOSE,          0.3f},
        {BlendShape::MOUTH_STRETCH_LEFT,   0.3f},
        {BlendShape::MOUTH_STRETCH_RIGHT,  0.3f},
    }},

    // C — Open mouth: EH, AE vowels
    {Viseme::C, "Open", {
        {BlendShape::JAW_OPEN,                0.35f},
        {BlendShape::MOUTH_LOWER_DOWN_LEFT,   0.3f},
        {BlendShape::MOUTH_LOWER_DOWN_RIGHT,  0.3f},
    }},

    // D — Wide open: AA (as in "father")
    {Viseme::D, "Wide", {
        {BlendShape::JAW_OPEN,                0.7f},
        {BlendShape::MOUTH_LOWER_DOWN_LEFT,   0.5f},
        {BlendShape::MOUTH_LOWER_DOWN_RIGHT,  0.5f},
    }},

    // E — Slightly rounded: AO (as in "off"), ER (as in "bird")
    {Viseme::E, "Rounded", {
        {BlendShape::JAW_OPEN,       0.3f},
        {BlendShape::MOUTH_FUNNEL,   0.4f},
        {BlendShape::MOUTH_PUCKER,   0.2f},
    }},

    // F — Puckered: UW (as in "you"), OW (as in "show"), W
    {Viseme::F, "Pucker", {
        {BlendShape::MOUTH_PUCKER,   0.7f},
        {BlendShape::MOUTH_FUNNEL,   0.5f},
        {BlendShape::JAW_OPEN,       0.15f},
    }},

    // G — Upper teeth on lower lip: F, V (labiodental)
    {Viseme::G, "F/V", {
        {BlendShape::MOUTH_UPPER_UP_LEFT,   0.3f},
        {BlendShape::MOUTH_UPPER_UP_RIGHT,  0.3f},
        {BlendShape::JAW_OPEN,              0.1f},
    }},

    // H — Tongue raised: long L sounds
    {Viseme::H, "L", {
        {BlendShape::JAW_OPEN,                0.25f},
        {BlendShape::TONGUE_OUT,              0.3f},
        {BlendShape::MOUTH_LOWER_DOWN_LEFT,   0.2f},
        {BlendShape::MOUTH_LOWER_DOWN_RIGHT,  0.2f},
    }},
}};

// ---------------------------------------------------------------------------
// Dense per-MouthShape weights
// ---------------------------------------------------------------------------

static constexpr const char* s_mouthShapeNames[] = {
    BlendShape::JAW_OPEN,
    BlendShape::MOUTH_CLOSE,
    BlendShape::MOUTH_PRESS_LEFT,
    BlendShape::MOUTH_PRESS_RIGHT,
    BlendShape::MOUTH_STRETCH_LEFT,
    BlendShape::MOUTH_STRETCH_RIGHT,
    BlendShape::MOUTH_LOWER_DOWN_LEFT,
    BlendShape::MOUTH_LOWER_DOWN_RIGHT,
    BlendShape::MOUTH_FUNNEL,
    BlendShape::MOUTH_PUCKER,
    BlendShape::MOUTH_UPPER_UP_LEFT,
    BlendShape::MOUTH_UPPER_UP_RIGHT,
    BlendShape::TONGUE_OUT,
};
static_assert(std::size(s_mouthShapeNames) == MOUTH_SHAPE_COUNT,
              "one ARKit name per MouthShape, in enum order");

/// s_shapes as one dense VisemeWeights row per viseme, built on first use.
static const std::array<VisemeWeights, static_cast<size_t>(Viseme::COUNT)>& denseShapes()
{
    static const auto table = []
    {
        std::array<VisemeWeights, static_cast<size_t>(Viseme::COUNT)> rows{};
        for (size_t v = 0; v < s_shapes.size(); ++v)
        {
            for (const auto& entry : s_shapes[v].entries)
            {
                size_t id = 0;
                while (id < MOUTH_SHAPE_COUNT
                       && std::strcmp(s_mouthShapeNames[id], entry.shapeName) != 0)
                {
                    ++id;
                }
                // Every shape a viseme drives needs a MouthShape id.
                assert(id < MOUTH_SHAPE_COUNT);
                if (id < MOUTH_SHAPE_COUNT)
                {
                    rows[v][id] = entry.weight;
                }
            }
        }
        return rows;
    }();
    return table;
}

// ---------------------------------------------------------------------------
// VisemeMap implementation
// ---------------------------------------------------------------------------

const VisemeShape& VisemeMap::get(Viseme viseme)
{
    auto idx = static_cast<size_t>(viseme);
    if (idx >= s_shapes.size())
    {
        return s_shapes[static_cast<size_t>(Viseme::X)];
    }
    return s_shapes[idx];
}

Viseme VisemeMap::fromRhubarbChar(char c)
{
    switch (c)
    {
        case 'X': case 'x': return Viseme::X;
        case 'A': case 'a': return Viseme::A;
        case 'B': case 'b': return Viseme::B;
        case 'C': case 'c': return Viseme::C;
        case 'D': case 'd': return Viseme::D;
        case 'E': case 'e': return Viseme::E;
        case 'F': case 'f': return Viseme::F;
        case 'G': case 'g': return Viseme::G;
        case 'H': case 'h': return Viseme::H;
        default:            return Viseme::X;
    }
}

char VisemeMap::toRhubarbChar(Viseme viseme)
{
    switch (viseme)
    {
        case Viseme::X: return 'X';
        case Viseme::A: return 'A';
        case Viseme::B: return 'B';
        case Viseme::C: return 'C';
        case Viseme::D: return 'D';
        case Viseme::E: return 'E';
        case Viseme::F: return 'F';
        case Viseme::G: return 'G';
        case Viseme::H: return 'H';
        default:        return 'X';
    }
}

void VisemeMap::blendWeights(Viseme a, Viseme b, float t,
                             std::unordered_map<std::string, float>& out)
{
    out.clear();
    t = std::clamp(t, 0.0f, 1.0f);

    const auto& shapeA = get(a);
    const auto& shapeB = get(b);

    // Add shape A entries weighted by (1 - t)
    for (const auto& entry : shapeA.entries)
    {
        out[entry.shapeName] = entry.weight * (1.0f - t);
    }

    // Add / blend shape B entries weighted by t
    for (const auto& entry : shapeB.entries)
    {
        out[entry.shapeName] += entry.weight * t;
    }
}

void VisemeMap::blendWeights(Viseme a, Viseme b, float t, VisemeWeights& out)
{
    t = std::clamp(t, 0.0f, 1.0f);
    const auto& rows = denseShapes();
    auto idxA = static_cast<size_t>(a);
    auto idxB = static_cast<size_t>(b);
    const VisemeWeights& weightsA = rows[idxA < rows.size() ? idxA : 0];
    const VisemeWeights& weightsB = rows[idxB < rows.size() ? idxB : 0];
    for (size_t i = 0; i < MOUTH_SHAPE_COUNT; ++i)
    {
        out[i] = weightsA[i] * (1.0f - t) + weightsB[i] * t;
    }
}

const char* VisemeMap::mouthShapeName(MouthShape shape)
{
    auto idx = static_cast<size_t>(shape);
    return (idx < MOUTH_SHAPE_COUNT) ? s_mouthShapeNames[idx] : "";
}

int VisemeMap::getCount()
{
    return static_cast<int>(Viseme::COUNT);
}

} // namespace Vestige
