// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file demo_walker.h
/// @brief The material demo's walking character.
#pragma once

namespace Vestige
{

class FoliageManager;
class ResourceManager;
class Scene;

/// @brief Adds a tailed figure on the right of the material demo (x 8..15,
///        z -7..-1) that walks round a loop while the scene plays, and runs along
///        its far side, by motion matching. Clears the grass there.
void addWalkerDemo(Scene& scene, ResourceManager& resources, FoliageManager& foliage);

} // namespace Vestige
