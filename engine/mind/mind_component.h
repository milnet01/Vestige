// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file mind_component.h
/// @brief Gives a person a personality, a memory, a mood and reactions.
///
/// Before a character that opposes the player uses this component, or news one
/// person told another, a patent lawyer must look at it: see "Patents" in
/// docs/specs/3D_E-1843-living-people.md. What people do here is look, move away,
/// come near and speak; none of them ever turns on the player.
#pragma once

#include "mind/memory.h"
#include "mind/mind_rules.h"
#include "scene/component.h"
#include "utils/deterministic_lcg_rng.h"

#include <glm/glm.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace Vestige
{

/// @brief A deed as one person knows of it.
struct KnownDeed
{
    std::uint16_t deed = 0;                ///< Index in PeopleLibrary::getDeeds().
    std::uint32_t doer = MindRef::NOBODY;  ///< NOBODY too when it did not see who.
    std::uint32_t whom = MindRef::NOBODY;
    glm::vec3 place{0.0f};
};

/// @brief What a person is doing about something.
struct PresentReaction
{
    std::size_t reaction = 0;  ///< Index in PeopleLibrary::getReactions().
    double until = 0.0;        ///< In seconds of play.
    KnownDeed about;
};

/// @brief What in a mind belongs to the present Play only. MindSystem writes it.
struct MindState
{
    std::uint32_t play = 0;  ///< The Play it belongs to; 0: none yet.
    Memory memory;
    Mood mood;
    double moodTime = 0.0;      ///< When the mood was as in "mood" (seconds of play).
    double lastThought = 0.0;   ///< When it had its last turn.
    DeterministicLcgRng rng{};  ///< Its own chance, so that nobody else's disturbs it.
    std::optional<KnownDeed> news;  ///< What it reacts to at its next turn.
    std::optional<PresentReaction> reaction;
};

/// @brief One person's mind. Data only: MindSystem runs it while the scene plays.
///        Scenes and copies keep the personality and nothing else.
class MindComponent : public Component
{
public:
    MindComponent();
    ~MindComponent() override;

    /// @brief A name from people.json. Any other name is kept, and acts as an
    ///        ordinary person.
    std::string personality;

    /// @brief Creates a copy with the same personality, which remembers nothing.
    std::unique_ptr<Component> clone() const override;

    /// @brief What it remembers, feels and does. Not saved, nor copied.
    MindState state;

    /// @brief How many of these components exist, in any scene.
    static int liveCount() { return s_liveCount.load(std::memory_order_relaxed); }

private:
    static std::atomic<int> s_liveCount;
};

} // namespace Vestige
