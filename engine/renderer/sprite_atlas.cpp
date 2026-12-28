// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file sprite_atlas.cpp
/// @brief SpriteAtlas — TexturePacker JSON-Array atlas loader.
#include "renderer/sprite_atlas.h"
#include "renderer/texture.h"
#include "profiler/run_inputs.h"
#include "core/logger.h"

#include "utils/json_size_cap.h"

#include <nlohmann/json.hpp>

#include <fstream>

namespace Vestige
{

namespace
{

/// The atlases loaded from a file, by path. Weak, so none is kept alive.
std::unordered_map<std::string, std::weak_ptr<SpriteAtlas>>& loadedAtlases()
{
    static std::unordered_map<std::string, std::weak_ptr<SpriteAtlas>> s_atlases;
    return s_atlases;
}

} // namespace

std::shared_ptr<SpriteAtlas> SpriteAtlas::loadFromJson(const std::string& jsonPath,
                                                       const std::string& sourcePath)
try
{
    // An atlas of thousands of frames is a few MB; a file far over that is
    // not an atlas. The loader logs the reason.
    constexpr std::uintmax_t MAX_ATLAS_JSON_BYTES = 16ULL * 1024ULL * 1024ULL;
    std::optional<nlohmann::json> loaded =
        JsonSizeCap::loadJsonWithSizeCap(jsonPath, "[SpriteAtlas]", MAX_ATLAS_JSON_BYTES);
    if (!loaded)
    {
        return nullptr;
    }
    const nlohmann::json& root = *loaded;

    if (!root.contains("frames") || !root.contains("meta"))
    {
        Logger::error("[SpriteAtlas] Missing 'frames' or 'meta' in " + jsonPath);
        return nullptr;
    }

    auto atlas = std::make_shared<SpriteAtlas>();
    atlas->m_sourcePath = sourcePath.empty() ? jsonPath : sourcePath;

    // --- meta block ---
    const auto& meta = root["meta"];
    if (meta.contains("size"))
    {
        const auto& sz = meta["size"];
        atlas->m_atlasSize = glm::vec2(sz.value("w", 0), sz.value("h", 0));
    }
    if (meta.contains("image") && meta["image"].is_string())
    {
        atlas->m_imageName = meta["image"].get<std::string>();
    }

    if (atlas->m_atlasSize.x <= 0.0f || atlas->m_atlasSize.y <= 0.0f)
    {
        Logger::error("[SpriteAtlas] Invalid atlas size in meta block (" + jsonPath + ")");
        return nullptr;
    }

    // --- frames block ---
    //
    // TexturePacker supports two JSON shapes: an array (`"frames": [ {...}, ... ]`)
    // and a hash (`"frames": { "name": {...}, ... }`). The array form preserves
    // declaration order and is the default since v4.x; the hash form is legacy
    // but common in Phaser / melonJS pipelines, so we accept both.
    const auto& frames = root["frames"];
    auto parseFrameObject = [&](const nlohmann::json& entry, const std::string& fallbackName)
    {
        SpriteAtlasFrame f;
        f.name = entry.value("filename", fallbackName);

        if (!entry.contains("frame"))
        {
            Logger::error("[SpriteAtlas] Frame '" + f.name + "' has no 'frame' rect");
            return false;
        }

        const auto& r = entry["frame"];
        const float x = r.value("x", 0.0f);
        const float y = r.value("y", 0.0f);
        const float w = r.value("w", 0.0f);
        const float h = r.value("h", 0.0f);
        if (w <= 0.0f || h <= 0.0f)
        {
            Logger::error("[SpriteAtlas] Frame '" + f.name + "' has degenerate size");
            return false;
        }

        f.uv = glm::vec4(x / atlas->m_atlasSize.x,
                         y / atlas->m_atlasSize.y,
                         (x + w) / atlas->m_atlasSize.x,
                         (y + h) / atlas->m_atlasSize.y);

        // Prefer sourceSize if the packer recorded trim info; fall back to
        // the packed rect size for non-trimmed atlases.
        if (entry.contains("sourceSize"))
        {
            const auto& ss = entry["sourceSize"];
            f.sourceSize = glm::vec2(ss.value("w", w), ss.value("h", h));
        }
        else
        {
            f.sourceSize = glm::vec2(w, h);
        }

        // Optional explicit pivot (Aseprite / TexturePacker both support this).
        if (entry.contains("pivot") && entry["pivot"].is_object())
        {
            const auto& p = entry["pivot"];
            f.pivot = glm::vec2(p.value("x", 0.5f), p.value("y", 0.5f));
        }
        else
        {
            f.pivot = glm::vec2(0.5f, 0.5f);
        }

        atlas->m_index[f.name] = atlas->m_frames.size();
        atlas->m_frames.push_back(std::move(f));
        return true;
    };

    if (frames.is_array())
    {
        for (std::size_t i = 0; i < frames.size(); ++i)
        {
            const auto& entry = frames[i];
            if (!parseFrameObject(entry, "frame_" + std::to_string(i)))
            {
                return nullptr;
            }
        }
    }
    else if (frames.is_object())
    {
        for (auto it = frames.begin(); it != frames.end(); ++it)
        {
            if (!parseFrameObject(it.value(), it.key()))
            {
                return nullptr;
            }
        }
    }
    else
    {
        Logger::error("[SpriteAtlas] 'frames' is neither array nor object in " + jsonPath);
        return nullptr;
    }

    if (atlas->m_frames.empty())
    {
        Logger::error("[SpriteAtlas] No frames parsed from " + jsonPath);
        return nullptr;
    }

    Logger::info("[SpriteAtlas] Loaded " + std::to_string(atlas->m_frames.size()) +
                 " frames from " + jsonPath);
    loadedAtlases()[atlas->m_sourcePath] = atlas;
    return atlas;
}
catch (const nlohmann::json::exception& e)
{
    // A field of the wrong type (a string where a number belongs) lands here.
    Logger::error(std::string("[SpriteAtlas] Malformed field in ") + jsonPath +
                  ": " + e.what());
    return nullptr;
}

std::shared_ptr<SpriteAtlas> SpriteAtlas::findInUse(const std::string& jsonPath)
{
    const auto it = loadedAtlases().find(jsonPath);
    return it != loadedAtlases().end() ? it->second.lock() : nullptr;
}

std::shared_ptr<SpriteAtlas> SpriteAtlas::makeMissing(const std::string& jsonPath)
{
    auto atlas = std::make_shared<SpriteAtlas>();
    atlas->m_sourcePath = jsonPath;
    return atlas;
}

GLuint SpriteAtlas::textureId() const
{
    // Asked for at each draw: reloading an image file gives it a new id.
    return m_texture ? m_texture->getId() : m_textureId;
}

const SpriteAtlasFrame* SpriteAtlas::find(const std::string& name) const
{
    auto it = m_index.find(name);
    if (it == m_index.end())
    {
        return nullptr;
    }
    return &m_frames[it->second];
}

std::vector<std::string> SpriteAtlas::frameNames() const
{
    std::vector<std::string> names;
    names.reserve(m_frames.size());
    for (const auto& f : m_frames)
    {
        names.push_back(f.name);
    }
    return names;
}

} // namespace Vestige
