// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file acoustic_bake.h
/// @brief AX3 B2 — offline image-source impulse-response bake core (pure).
#pragma once

#include "physics/surface_material.h"

#include <glm/glm.hpp>

#include <vector>

namespace Vestige
{

/// @brief A finite planar reflecting surface, the unit the image-source baker
///        reflects across.
///
/// The `plane` is the infinite plane the image-source method mirrors probes
/// across (`n·x + d = 0`, `n` unit-length); `area` is the facet's finite
/// surface area `Sᵢ` (m²), the quantity Sabine's equation sums; `material` keys
/// the mid-frequency absorption α (`surfaceMaterialAbsorption`). Facet
/// extraction from the static physics geometry is the bake driver's job (B3);
/// this struct is all the pure core needs.
struct ReflectingFacet
{
    glm::vec4 plane = glm::vec4(0.0f);              ///< (nx,ny,nz,d), |n| = 1.
    float area = 0.0f;                              ///< Finite surface area Sᵢ (m²).
    SurfaceMaterial material = SurfaceMaterial::Default;
};

/// @brief Mid-frequency (≈500 Hz–1 kHz) Sabine absorption coefficient α for a
///        surface material. Literature-seeded architectural-acoustics values
///        (design §6.2); a Formula Workbench refinement candidate (§10).
///        Distinct from AX1's occlusion transmission coefficients — reflection
///        α is separate data keyed off the same `SurfaceMaterial` identity.
float surfaceMaterialAbsorption(SurfaceMaterial material);

/// @brief Offline bake parameters (design defaults). Not per-room geometry —
///        that flows in through `bakeProbeIr`'s facet list + reverb time.
struct BakeParams
{
    int reflectionOrder = 2;              ///< Image-source order K (clamped [0, kMaxReflectionOrder]).
    float speedOfSound = 343.0f;          ///< m/s (dry air, 20 °C).
    int sampleRate = 48000;               ///< IR sample rate (Hz).
    float maxIrSeconds = 6.0f;            ///< Hard cap on IR length.
    float minIrSeconds = 0.05f;           ///< Floor so an open room still yields a short IR.
    unsigned int tailSeed = 0x9E3779B9u;  ///< Diffuse-tail noise seed base (mixed with probe pos → deterministic).
    float coplanarMergeToleranceDeg = 1.0f;  ///< Max normal-angle delta under which adjacent triangles fold into one facet (§6.2). Trades facet count against image-source fidelity.
};

/// @brief What decides how one room rings: its size and how much it absorbs.
struct RoomAcoustics
{
    float volumeM3 = 0.0f;
    float surfaceM2 = 0.0f;
    float absorptionM2 = 0.0f;  ///< Σ(Sᵢ·αᵢ): open window of the same effect.
};

/// @brief The room of a known volume that @p facets enclose.
RoomAcoustics roomOfFacets(float roomVolumeM3, const std::vector<ReflectingFacet>& facets);

/// @brief Sabine reverberation time RT60 (s): `0.161·V / Σ(Sᵢ·αᵢ)`. Returns 0
///        for degenerate/open geometry (no absorbing surface, or zero volume) —
///        the caller then bakes early reflections only, no statistical tail.
float sabineRt60(const RoomAcoustics& room);
float sabineRt60(float roomVolumeM3, const std::vector<ReflectingFacet>& facets);

/// @brief Reverb gain [0, 0.5) for a room, for an impulse response of unit
///        energy (`irAtUnitEnergy`).
///
/// Follows the diffuse-field level relative to a source 1 m away, `16π/R`
/// with the room constant `R = A/(1−ᾱ)`: a hard room answers loudly, open air
/// hardly at all. That ratio is without limit for a small hard room, so it is
/// bent to stay under 1, and two neighbouring rooms end up at similar levels.
float roomWetGain(const RoomAcoustics& room);

/// @brief Schroeder backward-integration RT60 estimate of an impulse response
///        (T30: linear fit of the energy-decay curve over −5…−35 dB,
///        extrapolated to −60 dB). Validation/verification helper — measures
///        the decay an IR actually exhibits. Returns 0 when the IR is too short
///        or silent to fit.
float estimateRt60(const std::vector<float>& ir, int sampleRate);

/// @brief Highest image-source reflection order a bake runs; a larger
///        `BakeParams::reflectionOrder` is clamped to it.
inline constexpr int kMaxReflectionOrder = 8;

/// @brief Most image sources one probe bake generates. The count grows about
///        facets^order, so 20 facets at order `kMaxReflectionOrder` would need
///        ~2.5e10 entries and exhaust memory; past this cap generation stops
///        with a warning.
inline constexpr std::size_t kMaxImageSources = 250000;

/// @brief How many image sources (order 0 included) a bake of @p facets to
///        @p reflectionOrder (clamped [0, kMaxReflectionOrder]) generates,
///        after the cap.
std::size_t countImageSources(const std::vector<ReflectingFacet>& facets,
                              const glm::vec3& probePos, int reflectionOrder);

/// @brief Bake a mono impulse response at `probePos` for a room described by
///        `facets` that rings for `rt60` seconds (`sabineRt60` of the room
///        round the probe; 0 for no tail). Pure: no engine/physics access, so
///        it runs across MT2 workers over probes.
///
/// Early reflections use the image-source method (Allen & Berkley 1979) up to
/// `params.reflectionOrder`: each image contributes an impulse at delay
/// `distance / speedOfSound`, scaled by `1/distance` and the product of
/// per-bounce reflection factors `√(1−αᵢ)`. Beyond order K, a statistical
/// exponentially-decaying-noise late tail (deterministic per probe) whose
/// envelope reaches −60 dB over `rt60` stands in for the diffuse field. A room
/// that rings longer than `params.maxIrSeconds` has the end of it faded out.
///
/// The direct (order-0) path is deliberately omitted — this IR feeds the reverb
/// aux slot, where the dry signal is the source's own. Output is float PCM in
/// the [-1,1] convention at `params.sampleRate`. Only the levels within it
/// mean anything: `AudioEngine::loadReverbIr` brings the whole to one energy.
std::vector<float> bakeProbeIr(const std::vector<ReflectingFacet>& facets,
                               const glm::vec3& probePos,
                               float rt60,
                               const BakeParams& params);

} // namespace Vestige
