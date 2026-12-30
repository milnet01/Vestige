// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file scene_serializer.cpp
/// @brief Scene save/load implementation.
#include "editor/scene_serializer.h"
#include "editor/older_2d_scene.h"
#include "audio/audio_music_player.h"
#include "utils/atomic_write.h"
#include "utils/entity_references.h"
#include "utils/entity_serializer.h"
#include "utils/json_dump.h"
#include "environment/foliage_manager.h"
#include "environment/terrain.h"
#include "scene/camera_component.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "resource/resource_manager.h"
#include "core/logger.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <ctime>
#include <exception>
#include <fstream>
#include <functional>
#include <iomanip>
#include <optional>
#include <sstream>
#include <string_view>
#include <system_error>
#include <utility>

using json = nlohmann::json;
namespace fs = std::filesystem;

namespace Vestige
{

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------

/// @brief Maximum on-disk size of a .scene file (matches obj_loader /
///        gltf_loader caps). A malicious or corrupt scene file would
///        otherwise be parsed into unbounded memory and OOM-kill the
///        process. (AUDIT H4.)
static constexpr std::uintmax_t MAX_SCENE_FILE_BYTES = 256ull * 1024 * 1024;

/// @brief Opens and parses a .scene file, enforcing the size cap. On
///        success fills ``outJson`` and returns empty string; on failure
///        returns a human-readable error and leaves ``outJson`` empty.
static std::string openAndParseSceneJson(const fs::path& path, json& outJson)
{
    std::error_code ec;
    const std::uintmax_t sz = fs::file_size(path, ec);
    if (ec)
    {
        return "Could not stat file: " + path.string();
    }
    if (sz > MAX_SCENE_FILE_BYTES)
    {
        return "Scene file exceeds " + std::to_string(MAX_SCENE_FILE_BYTES)
             + "-byte cap: " + path.string() + " (" + std::to_string(sz) + " bytes)";
    }

    std::ifstream file(path);
    if (!file.is_open())
    {
        return "Could not open file: " + path.string();
    }

    try
    {
        outJson = json::parse(file);
    }
    catch (const json::exception& e)
    {
        // Not only parse_error: a number too large for a double is out_of_range.
        return "JSON parse error in " + path.string() + ": " + e.what();
    }
    return {};
}

/// @brief Runs one part of a scene load. A part that throws on data nothing
///        else caught is reported and left out, so a damaged file never stops
///        the program or the rest of the load.
/// @return False when the part threw. What it did before that stays, unless the
///         caller undoes it.
template <typename Load>
static bool loadScenePart(const std::string& part, const fs::path& path, int& warningCount,
                          Load&& load)
{
    try
    {
        load();
        return true;
    }
    catch (const std::exception& e)
    {
        ++warningCount;
        Logger::warning("Scene load: skipped " + part + " in " + path.string()
                        + ": " + e.what());
        return false;
    }
}

// json::value() throws when the key holds another type, so a broken or
// hostile scene file would stop the editor. These fall back instead
// (3D_E-1096).
static int intOr(const json& obj, const char* key, int fallback)
{
    const auto it = obj.find(key);
    return (it != obj.end() && it->is_number_integer()) ? it->get<int>() : fallback;
}

static std::string stringOr(const json& obj, const char* key, const std::string& fallback)
{
    const auto it = obj.find(key);
    return (it != obj.end() && it->is_string()) ? it->get<std::string>() : fallback;
}

static bool boolOr(const json& obj, const char* key, bool fallback)
{
    const auto it = obj.find(key);
    return (it != obj.end() && it->is_boolean()) ? it->get<bool>() : fallback;
}

/// @brief Returns the current time as an ISO 8601 UTC string.
static std::string currentTimestamp()
{
    auto now = std::chrono::system_clock::now();
    auto time = std::chrono::system_clock::to_time_t(now);
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &time);
#else
    gmtime_r(&time, &utc);
#endif

    std::ostringstream ss;
    ss << std::put_time(&utc, "%Y-%m-%dT%H:%M:%SZ");
    return ss.str();
}

/// @brief Reads the scene file that a save is about to replace.
/// @param oldJson Receives it; stays null when there is none.
/// @return False when there is a file and it cannot be read.
static bool readOldScene(const fs::path& path, json& oldJson)
{
    return !fs::exists(path) || openAndParseSceneJson(path, oldJson).empty();
}

/// @brief Gives a scene about to replace @a oldJson that one's creation time,
///        when it has one.
static void keepCreatedTime(json& sceneJson, const json& oldJson)
{
    const auto meta = oldJson.find("vestige_scene");
    if (meta == oldJson.end() || !meta->is_object())
    {
        return;
    }
    const std::string created = stringOr(*meta, "created", "");
    if (!created.empty())
    {
        sceneJson["vestige_scene"]["created"] = created;
    }
}

/// @brief The heightmap and splatmap of the scene @a sceneJson at @a path, as a
///        load would look for them; none without terrain.
static std::vector<fs::path> terrainFilesOf(const json& sceneJson, const fs::path& path)
{
    const auto terrain = sceneJson.find("terrain");
    if (terrain == sceneJson.end() || !terrain->is_object())
    {
        return {};
    }
    const std::string stem = path.stem().string();
    return {SceneSerializer::terrainSideFile(path.parent_path(),
                                             stringOr(*terrain, "heightmap_file", ""),
                                             stem + ".heightmap.r32"),
            SceneSerializer::terrainSideFile(path.parent_path(),
                                             stringOr(*terrain, "splatmap_file", ""),
                                             stem + ".splatmap.splat")};
}

/// @brief Counts entities in a subtree (including the root).
static int countEntities(const Entity& entity)
{
    int count = 1;
    for (const auto& child : entity.getChildren())
    {
        count += countEntities(*child);
    }
    return count;
}

/// @brief Counts entities in a JSON children array.
///
/// Phase 10.9 Slice 5 D7: depth-capped at 128 to prevent a JSON
/// stack-bomb (`{"children":[{"children":[...]}]}` with 10⁵ levels
/// blows the default 8 MB stack). Mirrors the depth cap in
/// `entity_serializer.cpp::deserializeEntityRecursive`. Beyond the
/// cap, returns the partial count instead of recursing — this is
/// only a count, so under-counting is acceptable; the deserialiser
/// will reject the document on the same boundary.
static int countJsonEntities(const json& entities, int depth = 0)
{
    constexpr int kMaxEntityRecursionDepth = 128;
    if (depth > kMaxEntityRecursionDepth)
        return 0;

    int count = 0;
    for (const auto& e : entities)
    {
        count++;
        if (e.contains("children") && e["children"].is_array())
        {
            count += countJsonEntities(e["children"], depth + 1);
        }
    }
    return count;
}

/// @brief Builds the scene envelope JSON (metadata + entities).
static json buildSceneJson(const Scene& scene, const ResourceManager& resources)
{
    json root;

    // Scene metadata
    json metadata;
    metadata["format_version"] = SceneSerializer::CURRENT_FORMAT_VERSION;
    metadata["name"] = scene.getName();
    metadata["engine_version"] = SceneSerializer::ENGINE_VERSION;

    metadata["created"] = currentTimestamp();
    metadata["modified"] = metadata["created"];

    root["vestige_scene"] = metadata;

    // Serialize all root children (skip the hidden root node itself)
    std::vector<const Entity*> topLevel;
    const Entity* sceneRoot = const_cast<Scene&>(scene).getRoot();
    if (sceneRoot)
    {
        for (const auto& child : sceneRoot->getChildren())
        {
            if (!child->isTransient())
            {
                topLevel.push_back(child.get());
            }
        }
    }

    const CameraComponent* activeCamera = scene.getActiveCamera();
    root["entities"] = EntitySerializer::serializeEntities(
        topLevel, resources, activeCamera ? activeCamera->getOwner()->getId() : 0);

    return root;
}

// ---------------------------------------------------------------------------
// Phase 10.9 Slice 12 Ed11 — scene-envelope atomicity helpers
// ---------------------------------------------------------------------------
//
// The save sequence used to be: write scene.json, re-read it, inject
// environment+terrain, write scene.json again, then write heightmap
// + splatmap as two more atomic operations. Four separate atomic commits
// across four files — a crash between any pair left an inconsistent
// hybrid (new heightmap, old scene.json that still pointed at "no
// terrain", etc.).
//
// Ed11 collapses this to one commit. The terrain side-files (heightmap +
// splatmap) get an epoch token in their filename (e.g.
// `mySceneStem.heightmap.1747349123456-7.r32`) and are written FIRST.
// The scene.json itself acts as the manifest: its `terrain.heightmap_file`
// / `terrain.splatmap_file` keys name the current epoch's files. The
// scene.json atomic write is the single commit point — a crash before
// that write leaves the old scene.json intact (still pointing at the old
// epoch or at no terrain at all), and the orphaned new-epoch side-files
// get swept on the next successful save.
//
// Backwards compatibility: if `heightmap_file` / `splatmap_file` are
// missing from a loaded scene's terrain section, we fall back to the
// pre-Ed11 unsuffixed names (`<stem>.heightmap.r32`,
// `<stem>.splatmap.splat`). Existing scenes on disk keep loading.

/// @brief Generates a monotonic-ish epoch token unique within a save
///        directory. UTC milliseconds + a process-scoped counter; two
///        rapid saves in the same millisecond still get distinct tokens.
static std::string makeEpochToken()
{
    using namespace std::chrono;
    auto now = system_clock::now().time_since_epoch();
    auto ms = duration_cast<milliseconds>(now).count();
    static std::atomic<unsigned> counter{0};
    return std::to_string(ms) + "-"
         + std::to_string(counter.fetch_add(1, std::memory_order_relaxed));
}

/// @brief True for "<digits>-<digits>", the token makeEpochToken() writes.
static bool isEpochToken(const std::string& s)
{
    const size_t dash = s.find('-');
    if (dash == std::string::npos || dash == 0 || dash + 1 >= s.size())
    {
        return false;
    }
    const auto allDigits = [](const std::string& part)
    {
        return std::all_of(part.begin(), part.end(),
                           [](unsigned char c) { return std::isdigit(c) != 0; });
    };
    return allDigits(s.substr(0, dash)) && allDigits(s.substr(dash + 1));
}

static bool isAscii(const std::string& text)
{
    return std::all_of(text.begin(), text.end(),
                       [](char c) { return static_cast<unsigned char>(c) < 0x80; });
}

/// @brief Takes out of @a files each one whose name is in the scene file @a scene.
/// @return False when the file could not be read to its end and a name may be
///         in the part that was not.
static bool keepFilesNamedIn(const fs::path& scene, std::vector<fs::path>& files)
{
    // The quoted names, as a scene file holds them. Looking for those is much
    // quicker than parsing every scene of the folder at each save.
    // Another tool may write a letter outside ASCII as an escape. A scene with
    // any escape may then name such a file, which counts as named.
    constexpr std::string_view ESCAPE = "\\u";
    std::vector<std::string> names;
    std::size_t longest = 0;
    for (const fs::path& file : files)
    {
        names.push_back(JsonDump::toText(json(file.filename().string()), -1));
        longest = std::max(longest, names.back().size());
    }

    std::error_code ec;
    const std::uintmax_t size = fs::file_size(scene, ec);
    std::ifstream in(scene, std::ios::binary);
    if (ec || size > MAX_SCENE_FILE_BYTES || !in.is_open())
    {
        return false;
    }
    constexpr std::size_t BLOCK_BYTES = 1024 * 1024;
    // Each block follows the end of the one before, for a name cut in two.
    std::vector<char> text(longest + BLOCK_BYTES);
    std::size_t carried = 0;
    std::uintmax_t total = 0;
    while (!files.empty())
    {
        in.read(text.data() + carried, static_cast<std::streamsize>(BLOCK_BYTES));
        const auto got = static_cast<std::size_t>(in.gcount());
        total += got;
        const auto end = text.begin() + static_cast<std::ptrdiff_t>(carried + got);
        const bool hasEscape = !std::all_of(names.begin(), names.end(), isAscii)
            && std::string_view(text.data(), carried + got).find(ESCAPE) != std::string_view::npos;
        for (std::size_t i = files.size(); i-- > 0;)
        {
            const std::boyer_moore_horspool_searcher name(names[i].begin(), names[i].end());
            if ((hasEscape && !isAscii(names[i])) || std::search(text.begin(), end, name) != end)
            {
                files.erase(files.begin() + static_cast<std::ptrdiff_t>(i));
                names.erase(names.begin() + static_cast<std::ptrdiff_t>(i));
            }
        }
        if (got < BLOCK_BYTES)
        {
            return files.empty() || (in.eof() && !in.bad() && total == size);
        }
        carried = std::min(longest, carried + got);
        std::copy(end - static_cast<std::ptrdiff_t>(carried), end, text.begin());
    }
    return true;
}

/// @brief Takes out of @a files, all inside @a dir, each one that a .scene
///        there other than `<stem>.scene` names. When one of those scenes
///        cannot be read, takes out all: any may still be needed.
static void keepFilesOfOtherScenes(const fs::path& dir, const std::string& stem,
                                   std::vector<fs::path>& files)
{
    std::error_code ec;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end && !files.empty();
         it.increment(ec))
    {
        const fs::path& scene = it->path();
        std::error_code entryError;
        if (scene.extension() != ".scene" || scene.stem().string() == stem
            || !it->is_regular_file(entryError))
        {
            continue;
        }
        if (!keepFilesNamedIn(scene, files))
        {
            Logger::warning("Scene GC: could not read " + scene.string()
                            + ", which may name older terrain files; they stay");
            files.clear();
        }
    }
    if (ec)
    {
        files.clear();
    }
}

/// @brief collectTerrainFiles(), which catches what this throws. Nothing is
///        removed before every scene that may name a file has been read.
static void removeStaleTerrainFiles(const fs::path& dir, const std::string& stem,
                                    const std::vector<fs::path>& keep)
{
    if (dir.empty() || !fs::exists(dir))
    {
        return;
    }

    const std::string heightmapPrefix = stem + ".heightmap.";
    const std::string splatmapPrefix  = stem + ".splatmap.";
    const std::string heightmapSuffix = ".r32";
    const std::string splatmapSuffix  = ".splat";

    std::vector<fs::path> stale;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(dir, ec))
    {
        if (ec) break;
        if (!entry.is_regular_file()) continue;

        const fs::path& p = entry.path();
        if (std::find(keep.begin(), keep.end(), p) != keep.end()) continue;

        const std::string name = p.filename().string();

        // Legacy unsuffixed names from pre-Ed11 scene files.
        if (name == stem + ".heightmap.r32" || name == stem + ".splatmap.splat")
        {
            stale.push_back(p);
            continue;
        }

        // Epoch-suffixed names from a previous Ed11 save.
        // The middle segment must be an epoch token, so another scene whose
        // stem starts "<stem>.heightmap." keeps its files (3D_E-1272).
        const bool isHeightmap =
            name.size() > heightmapPrefix.size() + heightmapSuffix.size() &&
            name.compare(0, heightmapPrefix.size(), heightmapPrefix) == 0 &&
            name.compare(name.size() - heightmapSuffix.size(),
                         heightmapSuffix.size(), heightmapSuffix) == 0 &&
            isEpochToken(name.substr(heightmapPrefix.size(),
                                     name.size() - heightmapPrefix.size()
                                         - heightmapSuffix.size()));
        const bool isSplatmap =
            name.size() > splatmapPrefix.size() + splatmapSuffix.size() &&
            name.compare(0, splatmapPrefix.size(), splatmapPrefix) == 0 &&
            name.compare(name.size() - splatmapSuffix.size(),
                         splatmapSuffix.size(), splatmapSuffix) == 0 &&
            isEpochToken(name.substr(splatmapPrefix.size(),
                                     name.size() - splatmapPrefix.size()
                                         - splatmapSuffix.size()));

        if (isHeightmap || isSplatmap)
        {
            stale.push_back(p);
        }
    }

    keepFilesOfOtherScenes(dir, stem, stale);
    for (const fs::path& p : stale)
    {
        std::error_code remEc;
        fs::remove(p, remEc);
        if (remEc)
        {
            Logger::warning("Scene GC: could not remove stale "
                            + p.string() + ": " + remEc.message());
        }
    }
}

/// @brief SceneSerializer::garbageCollectEpochFiles() for any number of files
///        to @a keep.
static void collectTerrainFiles(const fs::path& dir, const std::string& stem,
                                const std::vector<fs::path>& keep)
{
    try
    {
        removeStaleTerrainFiles(dir, stem, keep);
    }
    catch (const std::exception& e)
    {
        // The scene is saved already: this must not make the save look failed.
        Logger::warning(std::string("Scene GC: older terrain files stay: ") + e.what());
    }
}

/// @copydoc SceneSerializer::garbageCollectEpochFiles
void SceneSerializer::garbageCollectEpochFiles(const fs::path& dir,
                                                const std::string& stem,
                                                const fs::path& keepHeightmap,
                                                const fs::path& keepSplatmap)
{
    collectTerrainFiles(dir, stem, {keepHeightmap, keepSplatmap});
}

// ---------------------------------------------------------------------------
// Version migration
// ---------------------------------------------------------------------------

// --- Music block (W8 part 2/2) --------------------------------------------

/// @brief Maps a scene-JSON `"layer"` label to a MusicLayer (case-sensitive
///        exact match against `musicLayerLabel`). Returns false for unknown
///        labels so the caller can warn + skip.
static bool musicLayerFromLabel(const std::string& label, MusicLayer& out)
{
    for (std::size_t i = 0; i < MusicLayerCount; ++i)
    {
        const auto layer = static_cast<MusicLayer>(i);
        if (label == musicLayerLabel(layer))
        {
            out = layer;
            return true;
        }
    }
    return false;
}

/// @brief Serialises a MusicSceneSettings into the scene-JSON `music` block.
static json musicSettingsToJson(const MusicSceneSettings& music)
{
    json m;
    m["loopAll"] = music.loopAll;
    json layers = json::array();
    for (const auto& entry : music.layers)
    {
        layers.push_back({{"layer", musicLayerLabel(entry.layer)},
                          {"clip", entry.clipPath}});
    }
    m["layers"] = layers;
    return m;
}

/// @brief Reads the scene-JSON `music` block into `out`. Absent block →
///        empty settings (v1 files). Unknown layer labels warn + skip but
///        don't fail the load; bumps `warningCount` per skipped layer.
static void musicSettingsFromJson(const json& sceneJson, MusicSceneSettings& out,
                                  int& warningCount)
{
    out = MusicSceneSettings{};
    if (!sceneJson.contains("music") || !sceneJson["music"].is_object())
    {
        return;
    }
    const auto& m = sceneJson["music"];
    out.loopAll = boolOr(m, "loopAll", true);
    if (m.contains("layers") && m["layers"].is_array())
    {
        for (const auto& entry : m["layers"])
        {
            if (!entry.is_object() || !entry.contains("layer")
                || !entry.contains("clip"))
            {
                continue;
            }
            const std::string label = stringOr(entry, "layer", std::string{});
            const std::string clip = stringOr(entry, "clip", std::string{});
            MusicLayer layer = MusicLayer::Ambient;
            if (!musicLayerFromLabel(label, layer))
            {
                Logger::warning("Scene load: unknown music layer '" + label
                                + "' — skipping");
                ++warningCount;
                continue;
            }
            out.layers.push_back({layer, clip});
        }
    }
}

/// @brief v1 → v2 migration (W8): v1 simply has no `music` block, which the
///        read path already treats as empty `MusicSceneSettings`. No JSON
///        rewrite needed — this is a documented no-op so the migrateScene
///        switch reads honestly rather than silently skipping the version.
static void migrateV1toV2(json& /*sceneJson*/)
{
    // No-op: v2 only adds an optional block; absence == empty settings.
}

/// @brief v2 → v3 migration (3D_E-0967): v2 has no `procedural` mesh
///        recipes, and its editor-built meshes were never written, so there
///        is nothing to rewrite. A documented no-op, like migrateV1toV2.
static void migrateV2toV3(json& /*sceneJson*/)
{
    // No-op: v3 only adds an optional field.
}

/// @brief Migrates scene JSON from an older format version to the current version.
/// @param sceneJson The parsed scene JSON (modified in place).
/// @param fromVersion The format_version in the file.
/// @return True if migration succeeded (or was not needed).
static void migrateV3toV4(json& /*sceneJson*/)
{
    // No-op: v4 only adds an optional `fog` block; absence == no fog.
}

/// @brief v4 → v5 migration (3D_E-1838): v5 only adds an optional block.
static void migrateV4toV5(json& /*sceneJson*/)
{
    // No-op: without a `color_look` block the scene has no loaded look.
}

static bool migrateScene(json& sceneJson, int fromVersion)
{
    if (fromVersion > SceneSerializer::CURRENT_FORMAT_VERSION)
    {
        return false;  // Future version — cannot migrate forward
    }

    if (fromVersion < 2)
    {
        migrateV1toV2(sceneJson);
    }
    if (fromVersion < 3)
    {
        migrateV2toV3(sceneJson);
    }
    if (fromVersion < 4)
    {
        migrateV3toV4(sceneJson);
    }
    if (fromVersion < 5)
    {
        migrateV4toV5(sceneJson);
    }

    return true;
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

SceneSerializerResult SceneSerializer::saveScene(
    const Scene& scene,
    const fs::path& path,
    const ResourceManager& resources)
{
    SceneSerializerResult result;

    // Build JSON
    json sceneJson = buildSceneJson(scene, resources);
    json oldJson;
    readOldScene(path, oldJson);
    keepCreatedTime(sceneJson, oldJson);

    std::string content = JsonDump::toText(sceneJson, 4);

    // Durable write via the canonical helper (F7: single implementation
    // with fsync(file) + rename + fsync(dir)).
    AtomicWrite::Status status = AtomicWrite::writeFile(path, content);
    if (!AtomicWrite::wasWritten(status))
    {
        result.success = false;
        result.errorMessage = std::string("atomic-write: ")
                            + AtomicWrite::describe(status);
        Logger::error("Scene save failed: " + result.errorMessage
                      + " for " + path.string());
        return result;
    }

    // Count entities for the result
    if (sceneJson.contains("entities") && sceneJson["entities"].is_array())
    {
        result.entityCount = countJsonEntities(sceneJson["entities"]);
    }

    result.success = true;
    result.isDurable = status == AtomicWrite::Status::Ok;
    Logger::info("Saved scene '" + scene.getName() + "' to " + path.string()
                 + " (" + std::to_string(result.entityCount) + " entities)");

    return result;
}

/// @brief Validates the file, then empties @p scene and fills it with the
///        file's entities (3D_E-0730).
///
/// The scene is emptied by emplacing a `Scene::Replacement` into
/// @p replacement, only once the file has passed validation, so a rejected
/// file announces nothing and leaves the scene as it was (INV-7). The caller
/// owns the replacement and destroys it once everything it restores from the
/// file is in place; that is when `SceneLoadedEvent` is published.
/// @p sceneJson receives the parsed and migrated file, so the caller reads its
/// other blocks without parsing the file again.
static SceneSerializerResult loadSceneEntities(
    Scene& scene,
    const fs::path& path,
    ResourceManager& resources,
    std::optional<Scene::Replacement>& replacement,
    json& sceneJson)
{
    SceneSerializerResult result;

    // Read + parse (size-capped) JSON
    if (auto err = openAndParseSceneJson(path, sceneJson); !err.empty())
    {
        result.errorMessage = std::move(err);
        Logger::error("Scene load: " + result.errorMessage);
        return result;
    }

    // Validate scene envelope
    if (!sceneJson.contains("vestige_scene") || !sceneJson["vestige_scene"].is_object())
    {
        result.errorMessage = "Missing 'vestige_scene' header in " + path.string();
        Logger::error("Scene load: " + result.errorMessage);
        return result;
    }

    const auto& meta = sceneJson["vestige_scene"];
    int formatVersion = intOr(meta, "format_version", 0);

    if (formatVersion == 0)
    {
        result.errorMessage = "Missing or invalid format_version in " + path.string();
        Logger::error("Scene load: " + result.errorMessage);
        return result;
    }

    // Version migration
    if (!migrateScene(sceneJson, formatVersion))
    {
        result.errorMessage = "Scene format version " + std::to_string(formatVersion)
                              + " is newer than supported version "
                              + std::to_string(SceneSerializer::CURRENT_FORMAT_VERSION);
        Logger::error("Scene load: " + result.errorMessage);
        return result;
    }

    // Validate entities array
    if (!sceneJson.contains("entities") || !sceneJson["entities"].is_array())
    {
        result.errorMessage = "Missing 'entities' array in " + path.string();
        Logger::error("Scene load: " + result.errorMessage);
        return result;
    }

    // Clear existing scene
    std::string sceneName = stringOr(meta, "name", path.stem().u8string());
    replacement.emplace(scene);
    scene.setName(sceneName);

    // Deserialize entities
    const auto& entities = sceneJson["entities"];
    EntityReferences::Loader references;
    for (size_t i = 0; i < entities.size(); ++i)
    {
        loadScenePart("part of entity " + std::to_string(i), path, result.warningCount, [&]()
        {
            Entity* entity = EntitySerializer::deserializeEntity(entities[i], scene, resources,
                                                                 references);
            if (entity)
            {
                result.entityCount++;
                // Count descendants too
                result.entityCount += countEntities(*entity) - 1;
            }
            else
            {
                result.warningCount++;
                Logger::warning("Scene load: failed to deserialize an entity");
            }
        });
    }

    loadScenePart("links between entities", path, result.warningCount,
                  [&]() { references.resolve(); });
    result.missingAssetCount = references.missingAssets();
    result.warningCount += references.warnings();

    // Rebuild entity ID lookup index after bulk deserialization
    scene.rebuildEntityIndex();
    if (Entity* cameraEntity = scene.findEntityById(references.activeCameraEntityId()))
    {
        scene.setActiveCamera(cameraEntity->getComponent<CameraComponent>());
    }

    // Record where this scene came from so runtime systems can find its
    // sidecars (AX3 B4: ReverbSystem loads `<stem>_acoustics/` baked probe IRs).
    scene.setSourcePath(path.string());

    const std::string changedSince =
        older2DSceneWarning(scene, stringOr(meta, "engine_version", ""));
    if (!changedSince.empty())
    {
        Logger::warning("Scene '" + sceneName + "': " + changedSince);
    }

    result.success = true;
    Logger::info("Loaded scene '" + sceneName + "' from " + path.string()
                 + " (" + std::to_string(result.entityCount) + " entities, "
                 + std::to_string(result.warningCount) + " warnings, "
                 + std::to_string(result.missingAssetCount) + " missing files)");

    return result;
}

SceneSerializerResult SceneSerializer::loadScene(
    Scene& scene,
    const fs::path& path,
    ResourceManager& resources)
{
    std::optional<Scene::Replacement> replacement;
    json sceneJson;
    return loadSceneEntities(scene, path, resources, replacement, sceneJson);
}

std::string SceneSerializer::serializeToString(
    const Scene& scene,
    const ResourceManager& resources)
{
    try
    {
        json sceneJson = buildSceneJson(scene, resources);
        return JsonDump::toText(sceneJson, 4);
    }
    catch (const std::exception& e)
    {
        Logger::error("Scene serialize to string failed: " + std::string(e.what()));
        return "";
    }
}

fs::path SceneSerializer::terrainSideFile(const fs::path& dir,
                                          const std::string& named,
                                          const std::string& fallbackName)
{
    if (named.empty())
    {
        return dir / fallbackName;
    }
    // A bare file name only: no folder part, no root, not "." or ".."
    // (3D_E-1033), so a scene cannot make the loader read outside its folder.
    const fs::path p(named);
    if (p != p.filename() || named == "." || named == "..")
    {
        Logger::warning("Scene: terrain side file '" + named
            + "' is not a file name in the scene's folder; ignoring it");
        return {};
    }
    return dir / p;
}

SceneMetadata SceneSerializer::readMetadata(const fs::path& path)
{
    SceneMetadata metadata;

    json sceneJson;
    if (!openAndParseSceneJson(path, sceneJson).empty())
    {
        return metadata;
    }

    if (!sceneJson.contains("vestige_scene") || !sceneJson["vestige_scene"].is_object())
    {
        return metadata;
    }

    const auto& meta = sceneJson["vestige_scene"];
    metadata.formatVersion = intOr(meta, "format_version", 0);
    metadata.name = stringOr(meta, "name", "");
    metadata.description = stringOr(meta, "description", "");
    metadata.author = stringOr(meta, "author", "");
    metadata.created = stringOr(meta, "created", "");
    metadata.modified = stringOr(meta, "modified", "");
    metadata.engineVersion = stringOr(meta, "engine_version", "");

    return metadata;
}

// --- Environment-aware overloads ---

SceneSerializerResult SceneSerializer::saveScene(
    const Scene& scene,
    const fs::path& path,
    const ResourceManager& resources,
    const FoliageManager* environment,
    const Terrain* terrain)
{
    return saveScene(scene, path, resources, environment, terrain, nullptr);
}

SceneSerializerResult SceneSerializer::saveScene(
    const Scene& scene,
    const fs::path& path,
    const ResourceManager& resources,
    const FoliageManager* environment,
    const Terrain* terrain,
    const MusicSceneSettings* music)
{
    return saveScene(scene, path, resources, environment, terrain, music, nullptr);
}

/// @brief The scene file's content: entities and every block that is present.
///        The terrain block does not name its side files yet.
static json buildFullSceneJson(const Scene& scene, const ResourceManager& resources,
                               const FoliageManager* environment, const Terrain* terrain,
                               const MusicSceneSettings* music, const FogSceneSettings* fog,
                               const ColorLookSceneSettings* look)
{
    json sceneJson = buildSceneJson(scene, resources);
    if (environment)
    {
        sceneJson["environment"] = environment->serialize();
    }
    if (terrain && terrain->isInitialized())
    {
        sceneJson["terrain"] = terrain->serializeSettings();
    }

    // W8: per-scene streaming music. Only emit the block when there's at
    // least one layer — an empty MusicSceneSettings round-trips as "no music".
    if (music && !music->layers.empty())
    {
        sceneJson["music"] = musicSettingsToJson(*music);
    }

    // 3D_E-1063: the scene's fog (distance, height, volumetric, god rays and
    // placed mist volumes).
    if (fog)
    {
        sceneJson["fog"] = fogSettingsToJson(*fog);
    }

    // 3D_E-1838: the colour look the user loaded.
    if (look && !look->file.empty())
    {
        sceneJson["color_look"] = colorLookToJson(*look);
    }
    return sceneJson;
}

/// @brief Writes a scene built by buildFullSceneJson(), side files first.
/// @param saveHeightmap, saveSplatmap Write one terrain side file to a given
///        path, returning success. Called only when the scene has a terrain block.
template <typename SaveHeightmap, typename SaveSplatmap>
static SceneSerializerResult writeSceneFiles(json& sceneJson, const fs::path& path,
                                             SaveHeightmap&& saveHeightmap,
                                             SaveSplatmap&& saveSplatmap)
{
    SceneSerializerResult result;
    json oldJson;
    const bool isOldKnown = readOldScene(path, oldJson);
    keepCreatedTime(sceneJson, oldJson);
    const std::vector<fs::path> oldTerrainFiles = terrainFilesOf(oldJson, path);
    oldJson = nullptr;  // it can be large

    // Mint an epoch token for the terrain side files and name them in the
    // terrain block, which is their manifest.
    const bool hasTerrain = sceneJson.contains("terrain");
    fs::path heightmapPath;
    fs::path splatmapPath;
    if (hasTerrain)
    {
        const std::string epoch = makeEpochToken();
        const std::string stem  = path.stem().string();
        const std::string heightmapFileName = stem + ".heightmap." + epoch + ".r32";
        const std::string splatmapFileName  = stem + ".splatmap."  + epoch + ".splat";
        sceneJson["terrain"]["heightmap_file"] = heightmapFileName;
        sceneJson["terrain"]["splatmap_file"]  = splatmapFileName;
        heightmapPath = path.parent_path() / heightmapFileName;
        splatmapPath  = path.parent_path() / splatmapFileName;

        // Stage the side files first. If either fails, return without
        // touching scene.json — the on-disk scene stays at its previous epoch
        // and the partially-written side-file is an orphan that the next
        // successful save will GC.
        if (!saveHeightmap(heightmapPath))
        {
            result.success = false;
            result.errorMessage = "heightmap write failed for "
                                + heightmapPath.string();
            return result;
        }
        if (!saveSplatmap(splatmapPath))
        {
            result.success = false;
            result.errorMessage = "splatmap write failed for "
                                + splatmapPath.string();
            return result;
        }
    }

    // The commit. Once this has written the file, the new epoch is
    // referenced; before that, the old epoch is still authoritative.
    const std::string content = JsonDump::toText(sceneJson, 4);
    AtomicWrite::Status status = AtomicWrite::writeFile(path, content);
    if (!AtomicWrite::wasWritten(status))
    {
        result.success = false;
        result.errorMessage = std::string("atomic-write: ")
                            + AtomicWrite::describe(status);
        Logger::error("Scene save failed: " + result.errorMessage
                      + " for " + path.string());
        return result;
    }

    // Post-commit cleanup. Once the folder is flushed too, which covers the
    // side files beside the scene file, any other epoch-suffixed (or legacy
    // unsuffixed) heightmap / splatmap files in the directory are stale and can
    // go. Until then a power cut can bring the replaced scene file back, so the
    // files that one names stay too. Older ones go even so: some drives never
    // confirm a flush, and their files would pile up. Failures here are logged
    // but never propagated — a leftover stale file is harmless.
    result.isDurable = status == AtomicWrite::Status::Ok;
    if (hasTerrain && (result.isDurable || isOldKnown))
    {
        std::vector<fs::path> keep{heightmapPath, splatmapPath};
        if (!result.isDurable)
        {
            keep.insert(keep.end(), oldTerrainFiles.begin(), oldTerrainFiles.end());
        }
        collectTerrainFiles(path.parent_path(), path.stem().string(), keep);
    }

    // Count entities for the result.
    if (sceneJson.contains("entities") && sceneJson["entities"].is_array())
    {
        result.entityCount = countJsonEntities(sceneJson["entities"]);
    }

    result.success = true;
    Logger::info("Saved scene '" + stringOr(sceneJson["vestige_scene"], "name", "")
                 + "' to " + path.string()
                 + " (" + std::to_string(result.entityCount) + " entities)");

    return result;
}

SceneSerializerResult SceneSerializer::saveScene(
    const Scene& scene,
    const fs::path& path,
    const ResourceManager& resources,
    const FoliageManager* environment,
    const Terrain* terrain,
    const MusicSceneSettings* music,
    const FogSceneSettings* fog,
    const ColorLookSceneSettings* look)
{
    json sceneJson = buildFullSceneJson(scene, resources, environment, terrain, music, fog, look);
    return writeSceneFiles(
        sceneJson, path,
        [terrain](const fs::path& file) { return terrain->saveHeightmap(file); },
        [terrain](const fs::path& file) { return terrain->saveSplatmap(file); });
}

/// A copy of everything a scene file and its terrain side files hold.
struct SceneSerializer::Snapshot
{
    json sceneJson;
    std::vector<float> heights;       ///< Empty without terrain.
    std::vector<glm::vec4> splats;    ///< Empty without terrain.
};

std::shared_ptr<SceneSerializer::Snapshot> SceneSerializer::takeSnapshot(
    const Scene& scene,
    const ResourceManager& resources,
    const FoliageManager* environment,
    const Terrain* terrain,
    const MusicSceneSettings* music,
    const FogSceneSettings* fog,
    const ColorLookSceneSettings* look)
{
    auto snapshot = std::make_shared<Snapshot>();
    snapshot->sceneJson =
        buildFullSceneJson(scene, resources, environment, terrain, music, fog, look);
    if (terrain && terrain->isInitialized())
    {
        snapshot->heights = terrain->getHeights();
        snapshot->splats = terrain->getSplats();
    }
    return snapshot;
}

bool SceneSerializer::hasTerrain(const Snapshot& snapshot)
{
    return snapshot.sceneJson.contains("terrain");
}

SceneSerializerResult SceneSerializer::writeSnapshot(Snapshot& snapshot, const fs::path& path)
{
    return writeSceneFiles(
        snapshot.sceneJson, path,
        [&snapshot](const fs::path& file)
        { return Terrain::writeHeightmapFile(file, snapshot.heights); },
        [&snapshot](const fs::path& file)
        { return Terrain::writeSplatmapFile(file, snapshot.splats); });
}

/// @brief Sets up the terrain from its settings block and side files. A side
///        file the block names but that is missing or unusable leaves that part
///        flat (heights) or grass (splatmap) and adds a warning.
/// @return False when the settings are unusable: the scene then has no terrain
///         and no side file is read into the previous one (3D_E-1138).
static bool loadTerrainBlock(const json& terrainJson, const fs::path& path, Terrain& terrain,
                             int& warningCount)
{
    if (!terrain.deserializeSettings(terrainJson))
    {
        Logger::warning("Scene load: invalid terrain settings in " + path.string()
                        + "; the scene loads without terrain");
        ++warningCount;
        return false;
    }

    // Ed11: prefer manifest-named side-files (heightmap_file /
    // splatmap_file keys), fall back to the pre-Ed11 unsuffixed
    // names so existing scenes on disk still load. An unnamed splatmap that is
    // missing is no fault: unpainted ground is grass anyway. Every save writes
    // the heights, so without them the ground would be flat for no reason given.
    const auto loadSideFile = [&](const char* key, const std::string& fallbackName,
                                  bool isOptional, auto load)
    {
        const auto saved = terrainJson.find(key);
        const bool isDamaged = saved != terrainJson.end() && !saved->is_string();
        if (isDamaged)
        {
            ++warningCount;
            Logger::warning("Scene load: the terrain's " + std::string(key)
                            + " is not a file name; trying " + fallbackName);
        }
        const std::string named = stringOr(terrainJson, key, "");
        const fs::path file = SceneSerializer::terrainSideFile(path.parent_path(), named,
                                                               fallbackName);
        std::error_code ec;
        if (named.empty() && !isDamaged && isOptional && !fs::exists(file, ec))
        {
            return;
        }
        std::size_t replacedValues = 0;
        if (file.empty() || !load(file, replacedValues))
        {
            warningCount += isDamaged ? 0 : 1;  // the damaged name is counted already
            Logger::warning("Scene load: the terrain's " + std::string(key) + " could not be read ("
                            + (named.empty() ? fallbackName : named) + ")");
        }
        else if (replacedValues > 0)
        {
            ++warningCount;  // the terrain has logged what it replaced
        }
    };
    const std::string stem = path.stem().string();
    loadSideFile("heightmap_file", stem + ".heightmap.r32", /*isOptional=*/false,
                 [&](const fs::path& file, std::size_t& replacedValues)
                 { return terrain.loadHeightmap(file, &replacedValues); });
    loadSideFile("splatmap_file", stem + ".splatmap.splat", /*isOptional=*/true,
                 [&](const fs::path& file, std::size_t& replacedValues)
                 { return terrain.loadSplatmap(file, &replacedValues); });
    return true;
}

SceneSerializerResult SceneSerializer::loadScene(
    Scene& scene,
    const fs::path& path,
    ResourceManager& resources,
    FoliageManager* environment,
    Terrain* terrain)
{
    return loadScene(scene, path, resources, environment, terrain, nullptr);
}

SceneSerializerResult SceneSerializer::loadScene(
    Scene& scene,
    const fs::path& path,
    ResourceManager& resources,
    FoliageManager* environment,
    Terrain* terrain,
    MusicSceneSettings* music)
{
    return loadScene(scene, path, resources, environment, terrain, music, nullptr);
}

SceneSerializerResult SceneSerializer::loadScene(
    Scene& scene,
    const fs::path& path,
    ResourceManager& resources,
    FoliageManager* environment,
    Terrain* terrain,
    MusicSceneSettings* music,
    FogSceneSettings* fog,
    ColorLookSceneSettings* look)
{
    // Standard entity load. The replacement stays open until the terrain
    // below is restored, so SceneLoadedEvent announces the whole scene.
    std::optional<Scene::Replacement> replacement;
    json sceneJson;
    SceneSerializerResult result = loadSceneEntities(scene, path, resources, replacement, sceneJson);
    if (!result.success)
    {
        return result;
    }

    if (music)
    {
        loadScenePart("the music", path, result.warningCount, [&]()
        {
            musicSettingsFromJson(sceneJson, *music, result.warningCount);
        });
    }

    if (fog)
    {
        loadScenePart("the fog", path, result.warningCount, [&]()
        {
            result.warningCount += fogSettingsFromJson(sceneJson, *fog);
        });
    }

    if (look)
    {
        loadScenePart("the colour look", path, result.warningCount, [&]()
        {
            result.warningCount += colorLookFromJson(sceneJson, *look);
        });
    }

    // A block of the wrong type cannot be read at all; say so, then treat it
    // as absent.
    const auto readableBlock = [&](const char* key) -> bool
    {
        const auto it = sceneJson.find(key);
        if (it == sceneJson.end() || it->is_object())
        {
            return it != sceneJson.end();
        }
        ++result.warningCount;
        Logger::warning(std::string("Scene load: skipped the ") + key + " block in "
                        + path.string() + ": it is not a table of values");
        return false;
    };

    if (environment)
    {
        // Without a block the scene has no foliage. Keep nothing of the last
        // one (3D_E-0854); File New does the same.
        const bool loaded = readableBlock("environment")
            && loadScenePart("the environment", path, result.warningCount, [&]()
               {
                   result.warningCount += environment->deserialize(sceneJson["environment"]);
               });
        if (!loaded)
        {
            environment->clear();
        }
    }

    if (terrain)
    {
        // Without a block the scene has no terrain (3D_E-0854).
        bool loaded = false;
        if (readableBlock("terrain"))
        {
            loadScenePart("the terrain", path, result.warningCount, [&]()
            {
                loaded = loadTerrainBlock(sceneJson["terrain"], path, *terrain,
                                          result.warningCount);
            });
        }
        if (!loaded && terrain->isInitialized())
        {
            terrain->shutdown();
        }
    }

    return result;
}

int applyMusicSceneSettings(AudioMusicPlayer& player,
                            const MusicSceneSettings& music)
{
    player.clearAllLayers();  // drop the previous scene's music.
    int warnings = 0;
    for (const auto& entry : music.layers)
    {
        if (!player.loadLayer(entry.layer, entry.clipPath))
        {
            ++warnings;
            Logger::warning("Failed to load music layer "
                            + std::string(musicLayerLabel(entry.layer))
                            + " clip " + entry.clipPath);
            continue;
        }
        player.setLayerLooping(entry.layer, music.loopAll);
        player.playLayer(entry.layer);
    }
    return warnings;
}

} // namespace Vestige
