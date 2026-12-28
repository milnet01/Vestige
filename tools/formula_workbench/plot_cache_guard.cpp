// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file plot_cache_guard.cpp
/// @brief PlotCacheGuard implementation.
#include "plot_cache_guard.h"

namespace Vestige
{

bool PlotCacheGuard::needsRebuild(std::uint64_t dataRevision,
                                  const std::string& plotVariable,
                                  const std::string& formulaName) const
{
    return !m_built
        || plotVariable != m_plotVariable
        || formulaName != m_formulaName
        || dataRevision != m_dataRevision;
}

void PlotCacheGuard::markBuilt(std::uint64_t dataRevision,
                               const std::string& plotVariable,
                               const std::string& formulaName)
{
    m_built = true;
    m_dataRevision = dataRevision;
    m_plotVariable = plotVariable;
    m_formulaName = formulaName;
}

}  // namespace Vestige
