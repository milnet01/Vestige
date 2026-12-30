// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file scene_color_look.cpp
/// @brief 3D_E-1838: a scene's loaded colour look, from the renderer to the
///        scene file and back.
#include "editor/scene_color_look.h"

#include "core/logger.h"
#include "renderer/color_grading_lut.h"
#include "renderer/renderer.h"
#include "utils/asset_path.h"
#include "utils/cube_loader.h"
#include "utils/path_sandbox.h"

#include <nlohmann/json.hpp>

#include <system_error>

namespace Vestige
{

namespace fs = std::filesystem;
using json = nlohmann::json;

/// The asset folder, absolute, so that an absolute file can be found below it.
static fs::path absoluteAssetRoot(const Renderer& renderer)
{
    std::error_code error;
    const fs::path root = fs::absolute(renderer.getAssetPath(), error);
    return error ? fs::path(renderer.getAssetPath()) : root;
}

ColorLookSceneSettings captureColorLook(const Renderer& renderer)
{
    ColorLookSceneSettings look;
    const ColorGradingLut* const looks = renderer.getColorGradingLut();
    if (looks != nullptr && !looks->getSceneLookFile().empty())
    {
        look.file = AssetPath::toKey(absoluteAssetRoot(renderer),
                                     looks->getSceneLookFile().string());
        look.isInUse = looks->isSceneLookInUse();
    }
    return look;
}

std::string applyColorLook(const ColorLookSceneSettings& look, Renderer& renderer)
{
    ColorGradingLut* const looks = renderer.getColorGradingLut();
    if (looks == nullptr)
    {
        return {};
    }
    looks->forgetLoadedLooks();
    if (look.file.empty())
    {
        return {};
    }

    const fs::path file = AssetPath::resolve(absoluteAssetRoot(renderer), look.file);
    if (renderer.loadColorGradingLut(file.string(), file.stem().string(), CubeFileSource::PROJECT)
        != ColorGradeLoad::FAILED)
    {
        looks->setEnabled(look.isInUse);
        return {};
    }
    looks->setUnreadSceneLook(file, look.isInUse);
    const std::string outside = colorLookOutsideAssetsNote(file);
    const std::string problem = "The colour look \"" + file.filename().string()
        + "\" of this scene could not be loaded, so its colours are neutral.\n\n"
        + (outside.empty() ? "The file is missing or damaged: " + file.string()
                                 + "\n\nSaving keeps its name, so the look returns with the file."
                           : outside);
    Logger::warning("Scene load: " + problem);
    return problem;
}

std::string colorLookOutsideAssetsNote(const fs::path& file)
{
    const auto& roots = CubeLoader::getSandboxRoots();
    if (roots.empty() || !PathSandbox::validateInsideRoots(file, roots).empty())
    {
        return {};
    }
    return "This file is outside the assets folder, so a scene cannot bring the look back. "
           "Copy it into this folder and load the copy:\n" + roots.front().string();
}

json colorLookToJson(const ColorLookSceneSettings& look)
{
    json block = {{"file", look.file}};
    if (!look.isInUse)
    {
        block["in_use"] = false;
    }
    return block;
}

int colorLookFromJson(const json& sceneJson, ColorLookSceneSettings& out)
{
    out = ColorLookSceneSettings{};
    const auto block = sceneJson.find("color_look");
    if (block == sceneJson.end())
    {
        return 0;
    }
    const auto file = block->is_object() ? block->find("file") : block->end();
    if (file == block->end() || !file->is_string())
    {
        Logger::warning("Scene load: the color_look block names no file; left out");
        return 1;
    }
    out.file = file->get<std::string>();
    const auto inUse = block->find("in_use");
    if (inUse != block->end() && !inUse->is_boolean())
    {
        Logger::warning("Scene load: color_look.in_use is not true or false; taken as true");
        return 1;
    }
    out.isInUse = inUse == block->end() || inUse->get<bool>();
    return 0;
}

} // namespace Vestige
