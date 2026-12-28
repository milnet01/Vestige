// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file caption_map.cpp
/// @brief Phase 10.7 slice B3 — CaptionMap implementation.
#include "ui/caption_map.h"

#include "core/logger.h"
#include <algorithm>
#include <cmath>
#include "utils/json_size_cap.h"
#include "utils/utf8.h"

#include <filesystem>
#include <nlohmann/json.hpp>
#include <system_error>

namespace Vestige
{

SubtitleCategory parseSubtitleCategory(const std::string& s)
{
    if (s == "Narrator") return SubtitleCategory::Narrator;
    if (s == "SoundCue") return SubtitleCategory::SoundCue;
    return SubtitleCategory::Dialogue;
}

namespace
{

// Cuts @a text to MAX_CAPTION_LETTERS and MAX_CAPTION_BYTES, between letters.
// Returns true if it was longer.
bool cutToCaptionLimit(std::string& text)
{
    std::size_t end = 0;
    for (std::size_t letters = 0; end < text.size() && letters < MAX_CAPTION_LETTERS; ++letters)
    {
        const std::size_t next = utf8::letterEnd(text, end);
        if (next > MAX_CAPTION_BYTES)
        {
            break;
        }
        end = next;
    }
    if (end == text.size())
    {
        return false;
    }
    if (end == 0)
    {
        // One letter with more accents than fit: keep those that do, cut
        // before a whole UTF-8 character.
        end = MAX_CAPTION_BYTES;
        while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0u) == 0x80u)
        {
            --end;
        }
    }
    text.resize(end);
    return true;
}

bool populateFromJson(const nlohmann::json& j,
                      std::unordered_map<std::string, Subtitle>& entries)
{
    entries.clear();
    if (!j.is_object())
    {
        Logger::warning("[CaptionMap] Root is not a JSON object; "
                        "caption map is empty.");
        return false;
    }

    for (auto it = j.begin(); it != j.end(); ++it)
    {
        const std::string& clipPath = it.key();
        const nlohmann::json& entry = it.value();
        if (!entry.is_object())
        {
            Logger::warning("[CaptionMap] Entry for '" + clipPath +
                            "' is not an object; skipped.");
            continue;
        }

        Subtitle sub;
        try
        {
            sub.text     = entry.value("text",    std::string{});
            sub.speaker  = entry.value("speaker", std::string{});
            sub.category = parseSubtitleCategory(
                entry.value("category", std::string{"Dialogue"}));
            // A number from a file: read as a double (no out-of-range
            // narrowing), then bound so a caption cannot stay up for ever.
            constexpr double kMaxCaptionSeconds = 60.0;
            const double dur = entry.value(
                "duration", static_cast<double>(DEFAULT_CAPTION_DURATION_SECONDS));
            sub.durationSeconds = (std::isfinite(dur) && dur > 0.0)
                ? static_cast<float>(std::min(dur, kMaxCaptionSeconds))
                : DEFAULT_CAPTION_DURATION_SECONDS;
        }
        catch (const nlohmann::json::exception& e)
        {
            // value() throws when a key is present with the wrong type.
            Logger::warning("[CaptionMap] Entry for '" + clipPath +
                            "' has a wrong-typed field (" + e.what() +
                            "); skipped.");
            continue;
        }

        // Skip entries with empty text — a caption with nothing to
        // display is authoring noise, not a feature.
        if (sub.text.empty())
        {
            Logger::warning("[CaptionMap] Entry for '" + clipPath +
                            "' has empty text; skipped.");
            continue;
        }

        const bool textCut    = cutToCaptionLimit(sub.text);
        const bool speakerCut = cutToCaptionLimit(sub.speaker);
        if (textCut || speakerCut)
        {
            Logger::warning("[CaptionMap] Entry for '" + clipPath + "' is longer than "
                            + std::to_string(MAX_CAPTION_LETTERS) + " letters or "
                            + std::to_string(MAX_CAPTION_BYTES) + " bytes; cut.");
        }

        entries.emplace(clipPath, std::move(sub));
    }
    return true;
}

} // namespace

bool CaptionMap::loadFromFile(const std::string& path)
{
    m_entries.clear();
    std::error_code error;
    if (!std::filesystem::exists(path, error))
    {
        // Absent captions.json is a valid state — not every project
        // ships captions — so that is silent. A path the system cannot even
        // look at is not.
        if (error)
        {
            Logger::warning("[CaptionMap] Cannot check for '" + path + "': "
                            + error.message() + ".");
        }
        return false;
    }

    const auto parsed = JsonSizeCap::loadJsonWithSizeCap(
        path, "CaptionMap");
    if (!parsed.has_value())
    {
        Logger::warning("[CaptionMap] Failed to parse '" + path + "'.");
        return false;
    }

    if (!populateFromJson(*parsed, m_entries))
    {
        return false;
    }
    Logger::info("[CaptionMap] Loaded " +
                 std::to_string(m_entries.size()) +
                 " caption(s) from '" + path + "'.");
    return true;
}

bool CaptionMap::loadFromString(const std::string& jsonText)
{
    m_entries.clear();
    nlohmann::json j;
    try
    {
        j = nlohmann::json::parse(jsonText);
    }
    catch (const nlohmann::json::exception& e)
    {
        // Not only parse_error: a number too large for a double is out_of_range.
        Logger::warning(std::string("[CaptionMap] Parse error: ") +
                        e.what());
        return false;
    }
    return populateFromJson(j, m_entries);
}

const Subtitle* CaptionMap::lookup(const std::string& clipPath) const
{
    auto it = m_entries.find(clipPath);
    if (it == m_entries.end())
    {
        return nullptr;
    }
    return &it->second;
}

bool CaptionMap::enqueueFor(const std::string& clipPath,
                            SubtitleQueue& queue) const
{
    const Subtitle* sub = lookup(clipPath);
    if (sub == nullptr)
    {
        return false;
    }
    queue.enqueue(*sub);
    return true;
}

} // namespace Vestige
