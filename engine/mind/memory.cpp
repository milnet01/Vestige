// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file memory.cpp
/// @brief Taking, fading and weighing the notes of one person.
#include "mind/memory.h"

#include "mind/people_library.h"

#include <algorithm>
#include <cmath>

namespace Vestige
{

namespace
{

/// A note weaker than this is forgotten.
/// TODO(2026-12-30): revisit via Formula Workbench
constexpr float FORGOTTEN = 8.0f / 255.0f;

constexpr float TENTHS_PER_SECOND = 10.0f;

} // namespace

float strengthNow(const MemoryNote& note, const PeopleLibrary& people, float warmth,
                  std::uint32_t now)
{
    if (note.deed >= people.getDeeds().size())
    {
        return 0.0f;
    }
    const DeedKind& deed = people.getDeeds()[note.deed];
    const float halfLife = deed.goodness < 0.0f ? deed.halfLifeSeconds * std::exp2(-warmth)
                                                : deed.halfLifeSeconds;
    const float age =
        now > note.when ? static_cast<float>(now - note.when) / TENTHS_PER_SECOND : 0.0f;
    return static_cast<float>(note.strength) / static_cast<float>(MemoryNote::FULL_STRENGTH)
         * std::exp2(-age / halfLife);
}

bool Memory::remember(const MemoryNote& note, const PeopleLibrary& people, float warmth,
                      std::uint32_t now)
{
    const float strength = strengthNow(note, people, warmth, now);
    if (strength < FORGOTTEN)
    {
        return false;
    }
    MemoryNote* weakest = nullptr;
    float weakestStrength = 0.0f;
    for (std::size_t i = 0; i < m_count; ++i)
    {
        MemoryNote& held = m_notes[i];
        const float heldStrength = strengthNow(held, people, warmth, now);
        if (held.deed == note.deed && held.doer == note.doer && held.whom == note.whom)
        {
            const bool isHearsay = note.getSource() == NoteSource::TOLD
                                && held.getSource() != NoteSource::TOLD;
            if (isHearsay || strength < heldStrength)
            {
                return false;
            }
            held = note;
            return true;
        }
        if (!weakest || heldStrength < weakestStrength)
        {
            weakest = &held;
            weakestStrength = heldStrength;
        }
    }
    if (m_count < MAX_NOTES)
    {
        m_notes[m_count++] = note;
        return true;
    }
    if (strength < weakestStrength)
    {
        return false;
    }
    *weakest = note;
    return true;
}

void Memory::forgetFaded(const PeopleLibrary& people, float warmth, std::uint32_t now)
{
    MemoryNote* first = m_notes.data();
    const MemoryNote* last = std::remove_if(first, first + m_count, [&](const MemoryNote& note)
    {
        return strengthNow(note, people, warmth, now) < FORGOTTEN;
    });
    m_count = static_cast<std::size_t>(last - first);
}

float Memory::opinionOf(std::uint32_t who, const PeopleLibrary& people, float warmth,
                        std::uint32_t now) const
{
    if (who == MindRef::NOBODY)
    {
        return 0.0f;
    }
    float sum = 0.0f;
    for (const MemoryNote& note : *this)
    {
        if (note.doer == who && note.deed < people.getDeeds().size())
        {
            sum += people.getDeeds()[note.deed].goodness * strengthNow(note, people, warmth, now);
        }
    }
    return std::clamp(sum, -1.0f, 1.0f);
}

} // namespace Vestige
