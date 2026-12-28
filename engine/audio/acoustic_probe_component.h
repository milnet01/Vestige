// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file acoustic_probe_component.h
/// @brief AX3 B1 — an acoustic probe: a point in the world that carries a
///        baked impulse response for reverb pre-baking.
#pragma once

#include "scene/component.h"

#include <glm/glm.hpp>

#include <algorithm>
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

namespace Vestige
{

/// @brief Marks a listening point in the world for acoustic pre-baking (AX3).
///
/// Like `ReverbZoneComponent`, the probe's *position* is the owning entity's
/// transform — there is no duplicate position field. Unlike a reverb zone
/// (which is authored by hand), a probe carries a **baked** impulse response:
/// the offline image-source baker (B2/B3) walks the static geometry, computes
/// the room's echo at this point, and writes a `.wav` sidecar whose path lands
/// in `bakedIrPath`. At runtime (B4) `ReverbSystem` picks the probe the listener is at
/// (`acousticProbeIndexAt`) and convolves its baked IR, preferring it over any authored zone.
///
/// The probe's reach is a scalar `influenceRadius` (a deliberate simplification
/// of `LightProbe`'s influence AABB — probes are point-like), used later by the
/// runtime blend. Baking has not run until `bakedIrPath` is non-empty.
class AcousticProbeComponent : public Component
{
public:
    AcousticProbeComponent() = default;

    /// @brief Radius (m) over which this probe's baked reverb applies. Beyond
    ///        it, a nearer probe (or an authored zone) wins.
    float influenceRadius = 10.0f;

    /// @brief Baked impulse-response path (relative, sandbox-validated on load),
    ///        written by the offline baker (B3). Empty ⇒ not yet baked.
    std::string bakedIrPath;

    /// @brief Deep copy (config only — no engine/AL state to duplicate).
    std::unique_ptr<Component> clone() const override
    {
        return std::make_unique<AcousticProbeComponent>(*this);
    }
};

/// @brief Index of the probe whose room @p listener is in: the one they are
///        nearest to in proportion to its reach, so the edge of a large room
///        does not give way to a small one next door, nor a small room inside
///        a large one's reach to the large one. -1 if the list is empty. They
///        may still be out of its reach. Ties resolve to the lower index,
///        keeping probe selection deterministic across a bake.
/// @param influenceRadii The reach of each probe, one per position.
/// @param isUsable       Called with an index; a probe it returns false for is
///                       passed over.
template <typename IsUsable>
int acousticProbeIndexAt(const std::vector<glm::vec3>& probePositions,
                         const std::vector<float>& influenceRadii,
                         const glm::vec3& listener, IsUsable isUsable)
{
    int best = -1;
    float bestDepth = 0.0f;
    for (std::size_t i = 0; i < probePositions.size() && i < influenceRadii.size(); ++i)
    {
        if (!isUsable(i))
        {
            continue;
        }
        constexpr float SMALLEST_REACH = 1e-3f;
        const float depth = glm::distance(probePositions[i], listener)
                          / std::max(influenceRadii[i], SMALLEST_REACH);
        if (best < 0 || depth < bestDepth)
        {
            best = static_cast<int>(i);
            bestDepth = depth;
        }
    }
    return best;
}

/// @brief The same with every probe usable.
inline int acousticProbeIndexAt(const std::vector<glm::vec3>& probePositions,
                                const std::vector<float>& influenceRadii,
                                const glm::vec3& listener)
{
    return acousticProbeIndexAt(probePositions, influenceRadii, listener,
                                [](std::size_t) { return true; });
}

} // namespace Vestige
