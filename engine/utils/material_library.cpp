// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file material_library.cpp
/// @brief Material preset save/load implementation.
#include "utils/material_library.h"
#include "renderer/material.h"
#include "core/logger.h"
#include "utils/atomic_write.h"
#include "utils/json_dump.h"
#include "utils/json_field.h"
#include "utils/json_size_cap.h"
#include "utils/material_json.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <exception>
#include <filesystem>
#include <system_error>

using json = nlohmann::json;
namespace fs = std::filesystem;

namespace Vestige
{
namespace
{

std::string materialsDir(const std::string& assetPath)
{
    return assetPath + "/materials";
}

/// A preset name becomes "<name>.json" inside materials/, so it must be one
/// plain file name: a separator or a dot-only name would reach outside it.
bool isPlainPresetName(const std::string& name)
{
    return !name.empty() && name != "." && name != ".."
        && name.find_first_of("/\\") == std::string::npos;
}

} // anonymous namespace

namespace MaterialLibrary
{

bool saveMaterial(const std::string& name, const Material& material,
                  const ResourceManager& resources, const std::string& assetPath)
{
    if (!isPlainPresetName(name))
    {
        Logger::error("MaterialLibrary: Preset name '" + name + "' is not a plain file name");
        return false;
    }

    std::string filepath = materialsDir(assetPath) + "/" + name + ".json";
    json j = MaterialJson::toJson(material, resources);
    j["name"] = material.name;

    // writeFile creates materials/ and never leaves a half-written preset.
    const AtomicWrite::Status status = AtomicWrite::writeFile(filepath, JsonDump::toText(j, 2));
    if (status != AtomicWrite::Status::Ok)
    {
        Logger::error("MaterialLibrary: Failed to write " + filepath + ": "
                      + AtomicWrite::describe(status));
        return false;
    }
    Logger::info("MaterialLibrary: Saved preset '" + name + "' to " + filepath);
    return true;
}

bool loadMaterial(const std::string& name, Material& target,
                  ResourceManager& resources, const std::string& assetPath,
                  int* replacedValues)
{
    if (!isPlainPresetName(name))
    {
        Logger::error("MaterialLibrary: Preset name '" + name + "' is not a plain file name");
        return false;
    }

    std::string filepath = materialsDir(assetPath) + "/" + name + ".json";
    auto j = JsonSizeCap::loadJsonWithSizeCap(filepath, "MaterialLibrary");
    if (!j)
    {
        return false;
    }

    if (!j->is_object())
    {
        Logger::error("MaterialLibrary: Preset '" + name + "' holds no material");
        return false;
    }

    // Into a copy: a load that fails must leave the material as it was (3D_E-1457).
    const JsonField::Scope scope("material preset '" + name + "'");
    Material staged = target;
    try
    {
        MaterialJson::apply(*j, staged, resources, MaterialJson::TexturePaths::Any);
    }
    catch (const std::exception& e)
    {
        // The editor calls this while it draws, where one would end the program.
        Logger::error("MaterialLibrary: Preset '" + name + "' was not loaded: " + e.what());
        return false;
    }
    target = staged;
    if (replacedValues)
    {
        *replacedValues = scope.warnings();
    }
    Logger::info("MaterialLibrary: Loaded preset '" + name + "'");
    return true;
}

std::vector<std::string> listPresets(const std::string& assetPath)
{
    std::vector<std::string> names;
    const std::string dir = materialsDir(assetPath);

    // The error_code forms throughout: the editor calls this while it draws,
    // where an exception would end the program.
    std::error_code ec;
    const fs::directory_iterator end;
    for (fs::directory_iterator it(dir, ec); !ec && it != end; it.increment(ec))
    {
        std::error_code entryError;
        if (it->is_regular_file(entryError) && it->path().extension() == ".json")
        {
            names.push_back(it->path().stem().string());
        }
    }
    // No folder yet only means that no preset has been saved.
    if (ec && ec != std::errc::no_such_file_or_directory)
    {
        Logger::warning("MaterialLibrary: Cannot list the presets in " + dir + ": " + ec.message());
    }
    std::sort(names.begin(), names.end());
    return names;
}

} // namespace MaterialLibrary
} // namespace Vestige
