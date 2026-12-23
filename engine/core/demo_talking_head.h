// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file demo_talking_head.h
/// @brief The material demo's talking head.
#pragma once

namespace Vestige
{

class ResourceManager;
class Scene;

/// @brief Adds the station to @p scene, at x 7..13, z -13..-7: a bust on a
///        pedestal that blinks, looks at the camera, changes expression and
///        speaks.
void addTalkingHeadDemo(Scene& scene, ResourceManager& resources);

} // namespace Vestige
