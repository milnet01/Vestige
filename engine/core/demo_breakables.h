// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file demo_breakables.h
/// @brief The material demo's breakable-objects station.
#pragma once

namespace Vestige
{

class FoliageManager;
class ResourceManager;
class Scene;

/// @brief Adds a plinth with a breakable column and two vases at the back of
///        the material demo (x -4..4, z -13..-8), and an iron ball that drops
///        on the middle vase when Play starts. Clears the grass there.
void addBreakablesDemo(Scene& scene, ResourceManager& resources, FoliageManager& foliage);

} // namespace Vestige
