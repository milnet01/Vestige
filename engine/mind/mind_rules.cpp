// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file mind_rules.cpp
/// @brief Mood and choice. The numbers are hand-picked: there is no data to fit.
#include "mind/mind_rules.h"

#include "utils/deterministic_lcg_rng.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace Vestige
{

namespace
{

/// How much of a deed's goodness goes into the pleasure of who learns of it.
/// TODO(2026-12-30): revisit via Formula Workbench
constexpr float PLEASURE_SHARE = 0.5f;
/// After this long a mood is half way back to the usual one (s).
/// TODO(2026-12-30): revisit via Formula Workbench
constexpr float MOOD_HALF_LIFE = 30.0f;
/// A reaction that scores less is not worth showing.
/// TODO(2026-12-30): revisit via Formula Workbench
constexpr float LEAST_SCORE = 0.1f;
/// One with less than this share of the best score is never drawn.
/// TODO(2026-12-30): revisit via Formula Workbench
constexpr float SHARE_OF_BEST = 0.7f;

float withinOne(float value)
{
    return std::clamp(value, -1.0f, 1.0f);
}

} // namespace

Mood usualMood(const Personality& personality)
{
    return {personality.usualPleasure, personality.usualExcitement};
}

Mood moodAfterDeed(const Mood& mood, const Personality& personality, const DeedKind& deed,
                   float strength, bool isWitness)
{
    const float startle = isWitness ? deed.startle * (1.0f - personality.courage) / 2.0f : 0.0f;
    return {withinOne(mood.pleasure + PLEASURE_SHARE * deed.goodness * strength),
            withinOne(mood.excitement + startle)};
}

Mood moodAfterRest(const Mood& mood, const Personality& personality, float seconds)
{
    const Mood usual = usualMood(personality);
    const float left = std::exp2(-std::max(seconds, 0.0f) / MOOD_HALF_LIFE);
    return {usual.pleasure + (mood.pleasure - usual.pleasure) * left,
            usual.excitement + (mood.excitement - usual.excitement) * left};
}

MindInputs mindInputs(const Personality& personality, const Mood& mood, float opinion)
{
    return {personality.courage,       personality.temper, personality.warmth,
            personality.curiosity,     personality.talkativeness,
            mood.pleasure,             mood.excitement,    opinion};
}

std::optional<float> scoreOf(const PeopleLibrary& people, std::size_t reaction,
                             const MindSituation& situation)
{
    const Reaction& entry = people.getReactions()[reaction];
    const float opinion = situation.inputs[static_cast<std::size_t>(MindInput::OPINION)];
    if (entry.when != situation.when || opinion < entry.opinion.x || opinion > entry.opinion.y
        || (entry.when == ReactionMoment::DEED && !people.isReactionTo(reaction, situation.deed)))
    {
        return std::nullopt;
    }
    float score = entry.base;
    for (std::size_t i = 0; i < situation.inputs.size(); ++i)
    {
        score += entry.weights[i] * situation.inputs[i];
    }
    return score;
}

std::optional<std::size_t> pickReaction(const PeopleLibrary& people,
                                        const MindSituation& situation, DeterministicLcgRng& rng)
{
    const std::vector<Reaction>& reactions = people.getReactions();
    std::array<float, PeopleLibrary::MAX_REACTIONS> scores{};  // 0: it does not take part
    int priority = -1;
    float best = 0.0f;
    for (std::size_t i = 0; i < reactions.size(); ++i)
    {
        const std::optional<float> score = scoreOf(people, i, situation);
        if (!score || *score < LEAST_SCORE)
        {
            continue;
        }
        scores[i] = *score;
        if (reactions[i].priority > priority)
        {
            priority = reactions[i].priority;
            best = *score;
        }
        else if (reactions[i].priority == priority)
        {
            best = std::max(best, *score);
        }
    }
    if (priority < 0)
    {
        return std::nullopt;
    }
    float total = 0.0f;
    for (std::size_t i = 0; i < reactions.size(); ++i)
    {
        if (reactions[i].priority != priority || scores[i] < SHARE_OF_BEST * best)
        {
            scores[i] = 0.0f;
        }
        total += scores[i];
    }
    float drawn = rng.nextFloat() * total;
    std::optional<std::size_t> picked;
    for (std::size_t i = 0; i < reactions.size(); ++i)
    {
        if (scores[i] <= 0.0f)
        {
            continue;
        }
        picked = i;
        drawn -= scores[i];
        if (drawn < 0.0f)
        {
            break;
        }
    }
    return picked;
}

} // namespace Vestige
