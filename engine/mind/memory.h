// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file memory.h
/// @brief What one person remembers of the deeds of others.
#pragma once

#include "core/mind_ref.h"

#include <array>
#include <cstddef>
#include <cstdint>

namespace Vestige
{

class PeopleLibrary;

/// @brief How a person came to know of a deed.
enum class NoteSource : std::uint8_t
{
    SEEN,
    HEARD,
    TOLD
};

/// @brief One deed a person remembers. Kept small: every person has many.
struct MemoryNote
{
    static constexpr std::uint8_t FULL_STRENGTH = 255;

    std::uint32_t doer = MindRef::NOBODY;
    std::uint32_t whom = MindRef::NOBODY;  ///< The thing or person it was done to.
    std::uint32_t when = 0;                ///< Tenths of a second of play, as of strength.
    std::uint16_t deed = 0;                ///< Index in PeopleLibrary::getDeeds().
    std::uint8_t strength = FULL_STRENGTH; ///< At the time in "when"; 255 is 1 in the formulas.
    std::uint8_t sourceAndHops = 0;        ///< A NoteSource in the low two bits, hops above.

    NoteSource getSource() const { return static_cast<NoteSource>(sourceAndHops & 3u); }
    /// How often it was passed on.
    int getHops() const { return sourceAndHops >> 2; }
    void setSource(NoteSource source, int hops)
    {
        sourceAndHops = static_cast<std::uint8_t>(static_cast<unsigned>(source)
                                                  | (static_cast<unsigned>(hops) << 2));
    }
};
static_assert(sizeof(MemoryNote) == 16, "a note must stay 16 bytes");

/// @brief How strong a note is after it has faded until @a now, from 0 to 1.
/// @param warmth Of the person who holds it: kind people forget bad deeds sooner.
/// @param now In tenths of a second of play, as MemoryNote::when.
float strengthNow(const MemoryNote& note, const PeopleLibrary& people, float warmth,
                  std::uint32_t now);

/// @brief The notes of one person, in a list that never grows.
class Memory
{
public:
    static constexpr std::size_t MAX_NOTES = 32;

    /// @brief Takes a note. One of the same deed, doer and whom is replaced if it is no
    ///        stronger now; one told never replaces one seen or heard. In a full
    ///        list the weakest now gives way, unless the new one is weaker still.
    /// @return False when the note was not taken.
    bool remember(const MemoryNote& note, const PeopleLibrary& people, float warmth,
                  std::uint32_t now);

    /// @brief Drops the notes that have faded away.
    void forgetFaded(const PeopleLibrary& people, float warmth, std::uint32_t now);

    void clear() { m_count = 0; }

    /// @brief What this person thinks of @a who, from -1 to 1: the goodness of what it
    ///        remembers of their deeds, each as strong as the note is now.
    float opinionOf(std::uint32_t who, const PeopleLibrary& people, float warmth,
                    std::uint32_t now) const;

    std::size_t size() const { return m_count; }
    const MemoryNote* begin() const { return m_notes.data(); }
    const MemoryNote* end() const { return m_notes.data() + m_count; }

private:
    std::array<MemoryNote, MAX_NOTES> m_notes{};
    std::size_t m_count = 0;
};

} // namespace Vestige
