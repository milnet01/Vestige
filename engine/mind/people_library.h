// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file people_library.h
/// @brief The kinds of people, deeds and reactions of a game, read from people.json.
#pragma once

#include <glm/glm.hpp>
#include <nlohmann/json_fwd.hpp>

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Vestige
{

/// @brief One kind of person. Each slider goes from -1 to 1; 0 is ordinary, so a
///        blank one is the ordinary person.
struct Personality
{
    std::string name;
    float courage = 0.0f;
    float temper = 0.0f;
    float warmth = 0.0f;
    float curiosity = 0.0f;
    float talkativeness = 0.0f;
    float usualPleasure = 0.0f;    ///< The mood it goes back to, -1 to 1.
    float usualExcitement = 0.0f;  ///< Likewise.
    float pace = 1.0f;             ///< Times its walking speed.

    static constexpr float MIN_PACE = 0.5f;
    static constexpr float MAX_PACE = 1.5f;
};

/// @brief Something a person can do that others notice.
struct DeedKind
{
    std::string name;
    float goodness = 0.0f;          ///< -1 to 1.
    float startle = 0.0f;           ///< 0 to 1.
    float seenMetres = 20.0f;
    float heardMetres = 0.0f;
    float halfLifeSeconds = 300.0f; ///< A memory of it is half as strong after this.

    static constexpr float MAX_METRES = 1000.0f;
    static constexpr float MIN_HALF_LIFE = 1.0f;
    static constexpr float MAX_HALF_LIFE = 86400.0f;  ///< A day.
};

/// @brief What the score of a reaction can depend on.
enum class MindInput : std::uint8_t
{
    COURAGE,
    TEMPER,
    WARMTH,
    CURIOSITY,
    TALKATIVENESS,
    PLEASURE,
    EXCITEMENT,
    OPINION,
    COUNT
};

/// One number for each MindInput.
using MindInputs = std::array<float, static_cast<std::size_t>(MindInput::COUNT)>;

/// @brief When a reaction can come.
enum class ReactionMoment : std::uint8_t
{
    DEED,       ///< The person saw or heard a deed. Being told of one does not count.
    MEETING,    ///< The player is near.
    TELLING,    ///< It tells somebody of a deed.
    LISTENING,  ///< It is told of one.
    COUNT
};

/// @brief Where a reaction takes a person. There is nothing here that opposes the
///        player, on purpose: see mind_component.h.
enum class ReactionMove : std::uint8_t
{
    NONE,  ///< Goes on with what it does.
    STOP,
    AWAY,
    COME,
    COUNT
};

/// @brief What a person looks at while it reacts.
enum class ReactionLook : std::uint8_t
{
    NONE,
    DOER,
    PLACE,
    COUNT
};

/// @brief One way to react.
struct Reaction
{
    static constexpr std::size_t MAX_LINES = 8;
    static constexpr int MAX_PRIORITY = 100;
    static constexpr float MAX_WEIGHT = 10.0f;  ///< Of the base and each weight, either way.
    static constexpr float MIN_PACE = 0.5f;
    static constexpr float MAX_PACE = 2.5f;
    static constexpr float MAX_SECONDS = 60.0f;

    std::string name;
    ReactionMoment when = ReactionMoment::DEED;
    std::vector<std::string> deeds;  ///< As the file names them, unknown ones too.
    int priority = 0;                ///< A lower one never interrupts a higher one.
    float base = 0.0f;
    MindInputs weights{};
    glm::vec2 opinion{-1.0f, 1.0f};  ///< It comes only with an opinion from x to y.
    ReactionMove move = ReactionMove::NONE;
    ReactionLook look = ReactionLook::NONE;
    float pace = 1.0f;
    glm::vec2 seconds{3.0f, 5.0f};   ///< It lasts from x to y.
    std::string sign;                ///< A short mark above the head.
    std::vector<std::string> lines;  ///< String-table keys; one of them is spoken.
};

/// @brief Holds what people.json says. Plain data: MindSystem uses it.
///
/// The file is untrusted input. What is wrong in it is limited or left out, with
/// a line in the log, and the rest works.
class PeopleLibrary
{
public:
    static constexpr std::size_t MAX_FILE_BYTES = 1024 * 1024;
    static constexpr std::size_t MAX_PERSONALITIES = 64;
    static constexpr std::size_t MAX_DEEDS = 64;
    static constexpr std::size_t MAX_REACTIONS = 256;
    static constexpr int NEWEST_VERSION = 1;

    /// @brief Replaces everything by what the file at @a path says.
    /// @return False, with nothing held, when there is no file or it is refused.
    bool loadFromFile(const std::string& path);

    /// @brief As loadFromFile, from a parsed file.
    bool loadFromJson(const nlohmann::json& root);

    void clear();

    const std::vector<Personality>& getPersonalities() const { return m_personalities; }
    const std::vector<DeedKind>& getDeeds() const { return m_deeds; }
    const std::vector<Reaction>& getReactions() const { return m_reactions; }

    /// @brief The personality of that name; the ordinary one when there is none.
    const Personality& personalityOrOrdinary(std::string_view name) const;

    /// @brief The index in getDeeds() of the deed of that name.
    std::optional<std::uint16_t> findDeed(std::string_view name) const;

    /// @brief Whether the reaction at @a reaction is one to the deed at @a deed.
    bool isReactionTo(std::size_t reaction, std::size_t deed) const;

private:
    std::vector<Personality> m_personalities;
    std::vector<DeedKind> m_deeds;
    std::vector<Reaction> m_reactions;
    /// For each reaction, the deeds it answers, by index.
    std::vector<std::bitset<MAX_DEEDS>> m_answeredDeeds;
};

} // namespace Vestige
