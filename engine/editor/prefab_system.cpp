// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file prefab_system.cpp
/// @brief PrefabSystem implementation — save/load entity trees as JSON files.
#include "editor/prefab_system.h"
#include "utils/atomic_write.h"
#include "utils/entity_serializer.h"
#include "utils/json_dump.h"
#include "utils/json_field.h"
#include "utils/json_size_cap.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "core/logger.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <exception>
#include <filesystem>

using json = nlohmann::json;
namespace fs = std::filesystem;

namespace Vestige
{

namespace
{

/// True when @a stem (case-insensitive) is a Windows reserved device name,
/// which Windows treats as the device whatever the extension.
bool isReservedDeviceName(const std::string& stem)
{
    std::string upper = stem;
    for (char& c : upper)
    {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    static const char* const kReserved[] = {"CON", "PRN", "AUX", "NUL"};
    for (const char* reserved : kReserved)
    {
        if (upper == reserved)
        {
            return true;
        }
    }
    return upper.size() == 4
        && (upper.compare(0, 3, "COM") == 0 || upper.compare(0, 3, "LPT") == 0)
        && upper[3] >= '1' && upper[3] <= '9';
}

} // namespace

std::string PrefabSystem::sanitizeFileName(const std::string& name)
{
    std::string filename = name;
    // Remove null bytes
    filename.erase(std::remove(filename.begin(), filename.end(), '\0'), filename.end());
    for (char& c : filename)
    {
        if (c == '/' || c == '\\' || c == ':' || c == '*'
            || c == '?' || c == '"' || c == '<' || c == '>' || c == '|'
            || static_cast<unsigned char>(c) < 0x20)
        {
            c = '_';
        }
    }
    // Strip leading/trailing dots and spaces
    while (!filename.empty() && (filename.front() == '.' || filename.front() == ' '))
    {
        filename.erase(filename.begin());
    }
    while (!filename.empty() && (filename.back() == '.' || filename.back() == ' '))
    {
        filename.pop_back();
    }
    // Reject directory traversal
    if (filename.find("..") != std::string::npos)
    {
        return std::string();
    }
    // Windows opens a device for CON, NUL, COM1 and the rest, with or without
    // an extension: rename the part before the first dot.
    const size_t dot = filename.find('.');
    if (isReservedDeviceName(filename.substr(0, dot)))
    {
        filename.insert(dot == std::string::npos ? filename.size() : dot, "_");
    }
    return filename;
}

bool PrefabSystem::savePrefab(const Entity& entity, const std::string& name,
                              const ResourceManager& resources,
                              const std::string& assetsPath,
                              bool overwrite,
                              std::string* savedFileName)
{
    // Ensure prefabs directory exists
    fs::path prefabDir = fs::path(assetsPath) / "prefabs";
    std::error_code ec;
    fs::create_directories(prefabDir, ec);
    if (ec)
    {
        Logger::error("Prefab save: could not create directory " + prefabDir.string()
            + " — " + ec.message());
        return false;
    }

    // Build prefab JSON
    json prefab;
    prefab["name"] = name;
    prefab["version"] = 1;
    prefab["root"] = EntitySerializer::serializeEntity(entity, resources);

    // Write to file (sanitize name for filename)
    std::string filename = sanitizeFileName(name);
    if (filename.empty())
    {
        Logger::error("Prefab save: invalid name after sanitization");
        return false;
    }

    // Never replace another prefab unasked: two names can also clean up to
    // the same file name ("a/b" and "a_b"). Take the first free "name (N)".
    fs::path filePath = prefabDir / (filename + ".json");
    if (!overwrite)
    {
        const std::string base = filename;
        for (int n = 2; fs::exists(filePath, ec); ++n)
        {
            filename = base + " (" + std::to_string(n) + ")";
            filePath = prefabDir / (filename + ".json");
        }
        if (ec)
        {
            Logger::error("Prefab save: could not check " + filePath.string()
                + " — " + ec.message());
            return false;
        }
    }
    const std::string payload = JsonDump::toText(prefab, 4);
    AtomicWrite::Status s = AtomicWrite::writeFile(filePath, payload);
    if (s != AtomicWrite::Status::Ok)
    {
        Logger::error(std::string("Prefab save: ") + AtomicWrite::describe(s)
            + " for " + filePath.string());
        return false;
    }

    Logger::info("Saved prefab '" + name + "' to " + filePath.string());
    if (savedFileName)
    {
        *savedFileName = filename;
    }
    return true;
}

Entity* PrefabSystem::loadPrefab(const std::string& filePath, Scene& scene,
                                 ResourceManager& resources, int* replacedValues)
{
    auto parsed = JsonSizeCap::loadJsonWithSizeCap(
        filePath, "Prefab load", JsonSizeCap::DEFAULT_MAX_BYTES, /*strict=*/true);
    if (!parsed)
    {
        return nullptr;
    }
    const json& prefab = *parsed;

    if (!prefab.contains("root") || !prefab["root"].is_object())
    {
        Logger::error("Prefab load: missing 'root' object in " + filePath);
        return nullptr;
    }

    // A field that cannot be used takes its default. Should a component still
    // throw part way through, what was built is taken out again, so the scene
    // stays as it was (3D_E-1457).
    const JsonField::Scope scope("prefab '" + Logger::fileNameForLog(filePath) + "'");
    Entity* root = scene.getRoot();
    const size_t childrenBefore = root->getChildren().size();
    try
    {
        const std::string prefabName = JsonField::readOr(prefab, "name", std::string("Prefab"));

        Entity* entity = EntitySerializer::deserializeEntity(prefab["root"], scene, resources);
        if (entity)
        {
            Logger::info("Loaded prefab '" + prefabName + "' from " + filePath);
        }
        if (replacedValues)
        {
            *replacedValues = scope.warnings();
        }

        return entity;
    }
    catch (const std::exception& e)
    {
        while (root->getChildren().size() > childrenBefore
               && scene.removeEntity(root->getChildren().back()->getId()))
        {
        }
        Logger::error("Prefab load: " + std::string(e.what()) + " in " + filePath);
        return nullptr;
    }
}

std::vector<std::string> PrefabSystem::listPrefabs(const std::string& assetsPath) const
{
    std::vector<std::string> result;

    // Error-code forms throughout: an unreadable folder means no prefabs,
    // not an exception out of the editor frame.
    fs::path prefabDir = fs::path(assetsPath) / "prefabs";
    std::error_code ec;
    if (!fs::is_directory(prefabDir, ec))
    {
        return result;
    }

    fs::directory_iterator it(prefabDir, ec);
    if (ec)
    {
        Logger::warning("Prefab list: could not read " + prefabDir.string()
            + " — " + ec.message());
        return result;
    }
    for (; it != fs::directory_iterator(); it.increment(ec))
    {
        if (ec)
        {
            break;
        }
        std::error_code entryEc;
        if (it->is_regular_file(entryEc) && it->path().extension() == ".json")
        {
            result.push_back(it->path().string());
        }
    }
    if (ec)
    {
        Logger::warning("Prefab list: stopped reading " + prefabDir.string()
            + " — " + ec.message());
    }

    // Sort alphabetically for consistent menu order
    std::sort(result.begin(), result.end());

    return result;
}

} // namespace Vestige
