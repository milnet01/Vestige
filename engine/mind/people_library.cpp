// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file people_library.cpp
/// @brief Reads people.json.
#include "mind/people_library.h"

#include "core/logger.h"
#include "utils/json_field.h"
#include "utils/json_size_cap.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <filesystem>
#include <system_error>
#include <utility>

namespace Vestige
{

namespace
{

using json = nlohmann::json;

constexpr std::array<const char*, static_cast<std::size_t>(MindInput::COUNT)> INPUT_NAMES = {
    "courage", "temper", "warmth", "curiosity", "talkativeness",
    "pleasure", "excitement", "opinion"};
constexpr std::array<const char*, static_cast<std::size_t>(ReactionMoment::COUNT)> MOMENT_NAMES = {
    "deed", "meeting", "telling", "listening"};
constexpr std::array<const char*, static_cast<std::size_t>(ReactionMove::COUNT)> MOVE_NAMES = {
    "none", "stop", "away", "come"};
constexpr std::array<const char*, static_cast<std::size_t>(ReactionLook::COUNT)> LOOK_NAMES = {
    "none", "doer", "place"};

/// Two numbers, each kept from @a low to @a high.
glm::vec2 readPair(const json& saved, const char* key, const glm::vec2& fallback, float low,
                   float high)
{
    const glm::vec2 read = JsonField::readVecOr(saved, key, fallback);
    const glm::vec2 kept = glm::clamp(read, low, high);
    if (kept != read)
    {
        JsonField::warnLimited(key);
    }
    return kept;
}

/// As readPair, for a lowest and a highest value.
glm::vec2 readSpan(const json& saved, const char* key, const glm::vec2& fallback, float low,
                   float high)
{
    const glm::vec2 span = readPair(saved, key, fallback, low, high);
    if (span.x > span.y)
    {
        JsonField::warnUnusable(key);
        return fallback;
    }
    return span;
}

/// One of a few words. A missing one leaves @a out as it is.
/// @return False for any other word, or something that is no word.
template <typename E, std::size_t N>
bool readChoice(const json& saved, const char* key, const std::array<const char*, N>& names, E& out)
{
    const auto it = saved.find(key);
    if (it == saved.end())
    {
        return true;
    }
    for (std::size_t i = 0; it->is_string() && i < N; ++i)
    {
        if (it->get_ref<const std::string&>() == names[i])
        {
            out = static_cast<E>(i);
            return true;
        }
    }
    JsonField::warn(std::string("\"") + key + "\" is not a word it can be; the entry is left out");
    return false;
}

/// The texts in a list of at most @a most. What is no text is told of once.
std::vector<std::string> readTexts(const json& saved, const char* key, std::size_t most)
{
    std::vector<std::string> texts;
    bool hasOthers = false;
    std::size_t place = 0;
    for (const json& text : JsonField::arrayAt(saved, key))
    {
        if (++place > most)
        {
            JsonField::warn(std::string("\"") + key + "\" is cut short: at most "
                            + std::to_string(most) + " are used");
            break;
        }
        if (text.is_string())
        {
            texts.push_back(text.get<std::string>());
        }
        else
        {
            hasOthers = true;
        }
    }
    if (hasOthers)
    {
        JsonField::warnUnusable(key);
    }
    return texts;
}

bool readPersonality(const json& saved, Personality& out)
{
    using P = Personality;
    out.courage = JsonField::readInRange(saved, "courage", out.courage, -1.0f, 1.0f);
    out.temper = JsonField::readInRange(saved, "temper", out.temper, -1.0f, 1.0f);
    out.warmth = JsonField::readInRange(saved, "warmth", out.warmth, -1.0f, 1.0f);
    out.curiosity = JsonField::readInRange(saved, "curiosity", out.curiosity, -1.0f, 1.0f);
    out.talkativeness =
        JsonField::readInRange(saved, "talkativeness", out.talkativeness, -1.0f, 1.0f);
    const glm::vec2 mood = readPair(saved, "mood", glm::vec2(0.0f), -1.0f, 1.0f);
    out.usualPleasure = mood.x;
    out.usualExcitement = mood.y;
    out.pace = JsonField::readInRange(saved, "pace", out.pace, P::MIN_PACE, P::MAX_PACE);
    return true;
}

bool readDeed(const json& saved, DeedKind& out)
{
    using D = DeedKind;
    out.goodness = JsonField::readInRange(saved, "goodness", out.goodness, -1.0f, 1.0f);
    out.startle = JsonField::readInRange(saved, "startle", out.startle, 0.0f, 1.0f);
    out.seenMetres = JsonField::readInRange(saved, "seen", out.seenMetres, 0.0f, D::MAX_METRES);
    out.heardMetres = JsonField::readInRange(saved, "heard", out.heardMetres, 0.0f, D::MAX_METRES);
    out.halfLifeSeconds = JsonField::readInRange(saved, "halfLife", out.halfLifeSeconds,
                                                 D::MIN_HALF_LIFE, D::MAX_HALF_LIFE);
    return true;
}

MindInputs readWeights(const json& saved)
{
    MindInputs weights{};
    const auto it = saved.find("weights");
    if (it == saved.end())
    {
        return weights;
    }
    if (!it->is_object())
    {
        JsonField::warnUnusable("weights");
        return weights;
    }
    std::size_t known = 0;
    for (std::size_t i = 0; i < weights.size(); ++i)
    {
        known += it->contains(INPUT_NAMES[i]) ? 1u : 0u;
        weights[i] = JsonField::readInRange(*it, INPUT_NAMES[i], 0.0f, -Reaction::MAX_WEIGHT,
                                            Reaction::MAX_WEIGHT);
    }
    if (known < it->size())
    {
        JsonField::warn("\"weights\" names something no score depends on; it is ignored");
    }
    return weights;
}

bool readReaction(const json& saved, Reaction& out)
{
    using R = Reaction;
    if (!readChoice(saved, "when", MOMENT_NAMES, out.when)
        || !readChoice(saved, "move", MOVE_NAMES, out.move)
        || !readChoice(saved, "look", LOOK_NAMES, out.look))
    {
        return false;
    }
    out.deeds = readTexts(saved, "deeds", PeopleLibrary::MAX_DEEDS);
    out.priority = JsonField::readInRange(saved, "priority", out.priority, 0, R::MAX_PRIORITY);
    out.base = JsonField::readInRange(saved, "base", out.base, -R::MAX_WEIGHT, R::MAX_WEIGHT);
    out.weights = readWeights(saved);
    out.opinion = readSpan(saved, "opinion", out.opinion, -1.0f, 1.0f);
    out.pace = JsonField::readInRange(saved, "pace", out.pace, R::MIN_PACE, R::MAX_PACE);
    out.seconds = readSpan(saved, "seconds", out.seconds, 0.0f, R::MAX_SECONDS);
    out.sign = JsonField::readOr(saved, "sign", out.sign);
    out.lines = readTexts(saved, "lines", R::MAX_LINES);
    return true;
}

/// The entries of the list at @a key. A broken one, or a second one of the same
/// name, is left out; it counts towards @a most, so that a file full of them
/// cannot fill the log.
template <typename T>
std::vector<T> readList(const json& root, const char* key, std::size_t most,
                        bool (*read)(const json&, T&))
{
    std::vector<T> list;
    std::size_t place = 0;
    for (const json& saved : JsonField::arrayAt(root, key))
    {
        if (++place > most)
        {
            JsonField::warn(std::string("\"") + key + "\" is cut short: at most "
                            + std::to_string(most) + " are used");
            break;
        }
        const JsonField::Scope scope("people.json, entry " + std::to_string(place) + " of \"" + key
                                     + "\"");
        T entry;
        entry.name = JsonField::readOr(saved, "name", std::string());
        if (entry.name.empty())
        {
            JsonField::warn("it has no name; it is left out");
            continue;
        }
        if (std::any_of(list.begin(), list.end(),
                        [&entry](const T& other) { return other.name == entry.name; }))
        {
            JsonField::warn("the name '" + entry.name + "' is taken; it is left out");
            continue;
        }
        if (read(saved, entry))
        {
            list.push_back(std::move(entry));
        }
    }
    return list;
}

template <typename T>
const T* findByName(const std::vector<T>& list, std::string_view name)
{
    const auto it = std::find_if(list.begin(), list.end(),
                                 [name](const T& entry) { return entry.name == name; });
    return it == list.end() ? nullptr : &*it;
}

} // namespace

void PeopleLibrary::clear()
{
    m_personalities.clear();
    m_deeds.clear();
    m_reactions.clear();
    m_answeredDeeds.clear();
}

bool PeopleLibrary::loadFromFile(const std::string& path)
{
    clear();
    std::error_code error;
    if (!std::filesystem::exists(path, error))
    {
        Logger::info("[PeopleLibrary] No '" + path + "': nobody reacts to anything.");
        return false;
    }
    const auto root = JsonSizeCap::loadJsonWithSizeCap(path, "PeopleLibrary", MAX_FILE_BYTES);
    return root.has_value() && loadFromJson(*root);
}

bool PeopleLibrary::loadFromJson(const json& root)
{
    clear();
    const JsonField::Scope scope("people.json");
    if (!root.is_object())
    {
        JsonField::warn("it is not a JSON object; it is refused");
        return false;
    }
    const auto version = root.find("version");
    if (version != root.end()
        && (!version->is_number() || version->get<double>() > static_cast<double>(NEWEST_VERSION)))
    {
        JsonField::warn("its \"version\" is no number up to " + std::to_string(NEWEST_VERSION)
                        + ", so it may be from a newer Vestige; it is refused");
        return false;
    }
    m_personalities =
        readList<Personality>(root, "personalities", MAX_PERSONALITIES, readPersonality);
    m_deeds = readList<DeedKind>(root, "deeds", MAX_DEEDS, readDeed);
    m_reactions = readList<Reaction>(root, "reactions", MAX_REACTIONS, readReaction);
    for (const Reaction& reaction : m_reactions)
    {
        std::bitset<MAX_DEEDS>& answered = m_answeredDeeds.emplace_back();
        const std::string* missing = nullptr;
        for (const std::string& name : reaction.deeds)
        {
            if (const auto deed = findDeed(name))
            {
                answered.set(*deed);
            }
            else if (!missing)
            {
                missing = &name;
            }
        }
        if (missing)  // one line, however many there are
        {
            JsonField::warn("the reaction '" + reaction.name + "' answers the deed '" + *missing
                            + "', which is not there");
        }
    }
    return true;
}

const Personality& PeopleLibrary::personalityOrOrdinary(std::string_view name) const
{
    static const Personality ORDINARY;
    const Personality* found = findByName(m_personalities, name);
    return found ? *found : ORDINARY;
}

std::optional<std::uint16_t> PeopleLibrary::findDeed(std::string_view name) const
{
    const DeedKind* found = findByName(m_deeds, name);
    if (!found)
    {
        return std::nullopt;
    }
    return static_cast<std::uint16_t>(found - m_deeds.data());
}

bool PeopleLibrary::isReactionTo(std::size_t reaction, std::size_t deed) const
{
    return reaction < m_answeredDeeds.size() && deed < MAX_DEEDS
        && m_answeredDeeds[reaction].test(deed);
}

} // namespace Vestige
