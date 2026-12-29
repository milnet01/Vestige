// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file gi_bake_setup.h
/// @brief Sizes the SH probe grid for whatever scene is open, so the editor
/// can bake global illumination without the Tabernacle demo (3D_E-1062).
#pragma once

#include "renderer/sh_probe_grid.h"
#include "scene/scene.h"
#include "utils/aabb.h"

namespace Vestige
{

/// @brief Probe spacing the editor bake aims for (metres). A coarser
/// spacing is used when a scene is so large that 2 m would exceed
/// kGiBakeMaxProbesPerAxis.
inline constexpr float kGiBakeProbeSpacing = 2.0f;

/// @brief Most probes along one axis; bounds the bake time on a big scene.
inline constexpr int kGiBakeMaxProbesPerAxis = 16;

/// @brief How many probes cover @p extent metres no more than
///        kGiBakeProbeSpacing apart: one at each end, so one more than the
///        gaps between them. At least 2.
int shGridProbesAlong(float extent);

/// @brief Union of every opaque and transparent item's world bounds.
/// @return false when the scene draws nothing.
bool sceneRenderBounds(const SceneRenderData& data, AABB& outBounds);

/// @brief A grid covering @p bounds plus a one-spacing margin, at about
/// kGiBakeProbeSpacing, never fewer than 2 probes per axis.
SHGridConfig makeSHGridConfigForBounds(const AABB& bounds);

} // namespace Vestige
