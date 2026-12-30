// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file scene_color_look.h
/// @brief 3D_E-1838: the colour look a scene file carries: a loaded .cube file,
///        named by its path as other assets are.
///
/// The renderer holds the look in use. A scene save writes its path as the
/// scene's `color_look` block, and a load reads the file again. The built-in
/// looks are not saved.
#pragma once

#include <nlohmann/json_fwd.hpp>

#include <filesystem>
#include <string>

namespace Vestige
{

class Renderer;

/// @brief The loaded colour look of one scene.
struct ColorLookSceneSettings
{
    /// Path as AssetPath::toKey() gives it: below the asset folder where the
    /// file lies there. Empty: the scene has no loaded look.
    std::string file;
    /// False when the user turned the look off or chose a built-in one. The
    /// scene keeps it, to be turned on again.
    bool isInUse = true;

    bool operator==(const ColorLookSceneSettings& other) const
    {
        return file == other.file && isInUse == other.isInUse;
    }
    bool operator!=(const ColorLookSceneSettings& other) const { return !(*this == other); }
};

/// @brief The scene's loaded look, and whether it shows now.
ColorLookSceneSettings captureColorLook(const Renderer& renderer);

/// @brief Gives the renderer the look of a scene that replaces the last one,
///        whose loaded looks are forgotten. A scene without a loaded look leaves
///        a built-in one alone; one whose look is not in use shows neutral
///        colours. A look that cannot be loaded gives neutral colours too, and
///        stays with the scene (ColorGradingLut::setUnreadSceneLook()).
/// @return What to tell the user when it could not be loaded, or empty.
std::string applyColorLook(const ColorLookSceneSettings& look, Renderer& renderer);

/// @brief What to tell a user who loaded a look from outside the asset folders,
///        which a scene may not read; empty for one inside them.
std::string colorLookOutsideAssetsNote(const std::filesystem::path& file);

/// @brief The scene file's `color_look` block.
nlohmann::json colorLookToJson(const ColorLookSceneSettings& look);

/// @brief Reads the `color_look` block of @a sceneJson into @a out, which is
///        empty when there is none. Returns the number of values it had to drop.
int colorLookFromJson(const nlohmann::json& sceneJson, ColorLookSceneSettings& out);

} // namespace Vestige
