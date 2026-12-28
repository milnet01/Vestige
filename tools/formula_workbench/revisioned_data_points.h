// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file revisioned_data_points.h
/// @brief The Workbench's data set, with a number that changes when it does.
#pragma once

#include "formula/curve_fitter.h"

#include <cstdint>
#include <vector>

namespace Vestige
{

/// @brief Data points that can only be changed through edit(), which raises
///        revision(). A cache compares the number, not every point.
class RevisionedDataPoints
{
public:
    const std::vector<DataPoint>& points() const { return m_points; }

    /// @brief The points, to change. Take it for each change: writing later
    ///        through a kept reference would not raise revision().
    std::vector<DataPoint>& edit()
    {
        ++m_revision;
        return m_points;
    }

    /// @brief Differs from every earlier value once the points may have changed.
    std::uint64_t revision() const { return m_revision; }

private:
    std::vector<DataPoint> m_points;
    std::uint64_t m_revision = 0;
};

} // namespace Vestige
