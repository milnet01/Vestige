// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file mind_rules.h
/// @brief How a deed moves a person's mood, and how a person picks a reaction.
#pragma once

#include "mind/people_library.h"

#include <cstddef>
#include <optional>

namespace Vestige
{

class DeterministicLcgRng;

/// @brief How a person feels now, each from -1 to 1.
struct Mood
{
    float pleasure = 0.0f;
    float excitement = 0.0f;
};

/// @brief The mood a person has when nothing has happened.
Mood usualMood(const Personality& personality);

/// @brief The mood after a new note of a deed.
/// @param strength Of the note, from 0 to 1.
/// @param isWitness False for news told, which startles nobody.
Mood moodAfterDeed(const Mood& mood, const Personality& personality, const DeedKind& deed,
                   float strength, bool isWitness);

/// @brief The mood after @a seconds in which nothing happened: nearer to the usual one.
Mood moodAfterRest(const Mood& mood, const Personality& personality, float seconds);

/// @brief What a person reacts to, and in what state.
struct MindSituation
{
    ReactionMoment when = ReactionMoment::DEED;
    std::size_t deed = 0;  ///< Index in PeopleLibrary::getDeeds(); read for DEED only.
    MindInputs inputs{};
};

/// @brief The inputs of a score, in the order of MindInput.
MindInputs mindInputs(const Personality& personality, const Mood& mood, float opinion);

/// @brief The score of a reaction, or nothing when it does not fit the situation.
std::optional<float> scoreOf(const PeopleLibrary& people, std::size_t reaction,
                             const MindSituation& situation);

/// @brief The priority of the reaction pickReaction would pick, or -1 when none fits.
int priorityOf(const PeopleLibrary& people, const MindSituation& situation);

/// @brief Picks a reaction: of the highest priority that scores enough, one of those
///        near the best, by chance in proportion to their scores.
/// @return Its index in PeopleLibrary::getReactions(), or nothing when none fits.
std::optional<std::size_t> pickReaction(const PeopleLibrary& people,
                                        const MindSituation& situation, DeterministicLcgRng& rng);

} // namespace Vestige
