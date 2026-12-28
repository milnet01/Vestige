// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file component_limits.h
/// @brief What a scene file may hold in a component's fields. The loader changes
///        and reports a number outside these; the inspector stops one typed there,
///        so that a saved scene always loads as it was.
#pragma once

#include <cstddef>

namespace Vestige::ComponentLimits
{

constexpr float MIN_SIZE = 0.001f;        ///< Smallest size or distance that must not be 0.
constexpr float MAX_EXTENT = 1.0e6f;      ///< Largest size or distance.
constexpr float MAX_SECONDS = 3600.0f;    ///< Longest wait.

constexpr float MIN_FOV = 1.0f;           ///< Degrees.
constexpr float MAX_FOV = 179.0f;
constexpr float MAX_FAR_PLANE = 2.0f * MAX_EXTENT;

constexpr float MIN_SHAPE_SIZE = 0.001f;  ///< Of a rigid body; Jolt asserts on 0.
constexpr float MAX_SHAPE_SIZE = 10000.0f;
constexpr float MIN_MASS = 0.01f;         ///< Of a rigid body, in kg.
constexpr float MAX_MASS = 1.0e6f;
constexpr float MAX_FRICTION = 10.0f;

constexpr float MAX_IK_ANGLE = 180.0f;    ///< Degrees.
constexpr float MAX_EYE_DISTANCE = 10000.0f;

constexpr float MAX_STATE_SPEED = 100.0f; ///< Of an animation state.
constexpr std::size_t MAX_ANIM_STATES = 256;

} // namespace Vestige::ComponentLimits
