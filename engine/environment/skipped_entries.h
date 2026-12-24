// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file skipped_entries.h
/// @brief Counts the entries a scene load leaves out because they cannot be read.
#pragma once

#include "core/logger.h"

#include <string>

namespace Vestige
{

/// @brief Collects the entries one load skipped. The first few are named in
///        the log; the rest are only counted, so a badly damaged file does not
///        flood it.
class SkippedEntries
{
public:
    static constexpr int MAX_NAMED = 20;

    /// @brief Records one skipped entry.
    /// @param what The entry and what is wrong with it, for the log.
    void add(const std::string& what)
    {
        ++m_count;
        if (m_count <= MAX_NAMED)
        {
            Logger::warning("Scene load: skipped " + what);
        }
        else if (m_count == MAX_NAMED + 1)
        {
            Logger::warning("Scene load: more entries were skipped; they are counted, not named");
        }
    }

    int count() const { return m_count; }

private:
    int m_count = 0;
};

} // namespace Vestige
