// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file motion_database_cache.h
/// @brief Motion databases shared by characters of one model, built off the main thread.
#pragma once

#include "animation/motion_database.h"

#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Vestige
{

class JobSystem;
class SkeletonAnimator;
struct HumanoidRig;

/// @brief A motion database and what it was made from.
struct SharedMotionDatabase
{
    std::shared_ptr<Skeleton> skeleton;
    /// One per clip of the model, so the database's clip numbers are the
    /// animator's; null for a clip that is left out.
    std::vector<std::shared_ptr<AnimationClip>> clips;
    std::shared_ptr<MotionDatabase> database;  ///< Null until isReady().
    enum class State
    {
        BUILDING,
        READY,
        FAILED
    };
    std::atomic<State> state{State::BUILDING};  ///< Set last, by finish().

    /// @brief True when the database can be used.
    bool isReady() const { return state.load(std::memory_order_acquire) == State::READY; }

    /// @brief True when there will be none: no clip was usable, or building it threw.
    bool hasFailed() const { return state.load(std::memory_order_acquire) == State::FAILED; }

    /// @brief Makes the database, on the worker, and settles the state whatever happens.
    void finish(const std::function<std::shared_ptr<MotionDatabase>()>& build);

    /// @brief True when it was made for this animator's skeleton and the same
    ///        choice of clips.
    bool isFor(const SkeletonAnimator& animator, const std::vector<std::string>& excludedClips) const;
};

/// @brief True when a clip can be matched: it has a length and moves a joint,
///        and is not among the names left out.
bool isMatchableClip(const AnimationClip& clip, const std::vector<std::string>& excludedClips);

/// @brief Hands out one database per skeleton and choice of clips. It keeps none
///        alive: a database goes with the last character that uses it.
class MotionDatabaseCache
{
public:
    /// @brief The database for an animator. One nobody has is built on a worker;
    ///        until isReady() the character goes on as it is. Main thread only.
    std::shared_ptr<SharedMotionDatabase> get(const SkeletonAnimator& animator,
                                              const HumanoidRig& rig,
                                              const std::vector<std::string>& excludedClips,
                                              JobSystem& jobs);

private:
    std::vector<std::weak_ptr<SharedMotionDatabase>> m_databases;
};

} // namespace Vestige
