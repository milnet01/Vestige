// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file older_2d_scene.h
/// @brief Tells the maker of a 2D scene what an older version of the engine did
///        not take into account.
#pragma once

#include <string>
#include <string_view>

namespace Vestige
{

class Scene;

/// @brief The warning for a scene that release 0.1.78 or an earlier one saved.
///
/// Until then, 2D bodies ignored the scale of their object, their masks and
/// whether they were switched off; an edge chain was solid from one side; an unseen floor lay under every level; and a
/// tilemap was drawn behind all sprites.
/// @param savedBy The `engine_version` in the scene's file.
/// @return One text that names the objects this can change, or an empty one.
std::string older2DSceneWarning(const Scene& scene, std::string_view savedBy);

} // namespace Vestige
