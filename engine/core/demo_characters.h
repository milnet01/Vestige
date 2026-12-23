// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file demo_characters.h
/// @brief The material demo's falling and dismemberable characters.
#pragma once

namespace Vestige
{

class FoliageManager;
class ResourceManager;
class Scene;

/// @brief Adds two tailed figures on the left of the material demo (x -12..-9,
///        z -5..4). When Play starts a ball knocks the first one over, which
///        then gets up, and another takes an arm off the second, which stays
///        up. Clears the grass there.
void addCharactersDemo(Scene& scene, ResourceManager& resources, FoliageManager& foliage);

} // namespace Vestige
