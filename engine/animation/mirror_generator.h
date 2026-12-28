// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file mirror_generator.h
/// @brief Animation mirroring for motion matching database doubling.
#pragma once

#include "animation/skeleton.h"

#include <string>
#include <utility>
#include <vector>

namespace Vestige
{

/// @brief Configuration for animation mirroring.
struct MirrorConfig
{
    /// @brief Left/right bone pairs (indices into skeleton).
    std::vector<std::pair<int, int>> bonePairs;
};

/// @brief Utilities for generating mirrored bone pair mappings from skeletons.
///
/// A humanoid's arms and legs are paired by the parts HumanoidRig finds in them,
/// other joints by name ("LeftToe" <-> "RightToe", "toe.L" <-> "toe.R",
/// "Bip01 L Toe0" <-> "Bip01 R Toe0").
class MirrorGenerator
{
public:
    /// @brief Finds the left/right bone pairs of a skeleton.
    /// @param skeleton The skeleton to analyze.
    /// @return Mirror configuration with detected bone pairs.
    static MirrorConfig autoDetect(const Skeleton& skeleton);

    /// @brief A joint or event name with its side swapped: "LeftFoot" gives
    ///        "RightFoot", "footstep_L" gives "footstep_R". Empty when the
    ///        name has no side.
    static std::string mirroredName(const std::string& name);

    /// @brief Creates a mirror config from explicit bone name pairs.
    /// @param skeleton The skeleton.
    /// @param namePairs Pairs of bone names (left, right).
    /// @return Mirror configuration.
    static MirrorConfig fromNames(const Skeleton& skeleton,
                                  const std::vector<std::pair<std::string, std::string>>& namePairs);
};

} // namespace Vestige
