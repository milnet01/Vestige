// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file demo_interaction.h
/// @brief The material demo's station for grabbing, throwing and freezing.
#pragma once

namespace Vestige
{

class ResourceManager;
class Scene;

/// @brief Adds the station to @p scene, at x -13..-7, z -13..-7: crates and a
///        ball to pick up and throw, a block too heavy to lift, and a
///        swinging weight to freeze.
void addInteractionDemo(Scene& scene, ResourceManager& resources);

} // namespace Vestige
