// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file motion_matcher.h
/// @brief Runtime motion matching driver component.
#pragma once

#include "animation/motion_database.h"
#include "animation/trajectory_predictor.h"
#include "animation/inertialization.h"

#include <cstdint>
#include <memory>

namespace Vestige
{

class SkeletonAnimator;

/// @brief Runtime motion matching driver.
///
/// Ties together the motion database, trajectory predictor, and inertialization
/// blending to drive a SkeletonAnimator. Replaces AnimationStateMachine for
/// locomotion by continuously searching the database for the best matching
/// animation frame.
///
/// Usage:
///   1. Build a MotionDatabase from clips; the animator holds the same clips
///      at the same indices
///   2. Set the database and animator
///   3. Each frame, call update() with player input before the animator's
///      update(), then applyPoseCorrections() after it
class MotionMatcher
{
public:
    /// @brief Sets the motion database.
    void setDatabase(std::shared_ptr<MotionDatabase> db);

    /// @brief Sets the animator to drive. It must outlive the matcher or be
    ///        taken away again with setAnimator(nullptr).
    void setAnimator(SkeletonAnimator* animator);

    /// @brief Forgets what is playing, so the next update() searches afresh and
    ///        starts its match without a blend.
    void restart();

    /// @brief restart(), but the clip the animator is playing, when the database
    ///        has it, counts as the frame shown: the first match blends from it.
    void restartFromPlaying();

    /// @brief Which way the character faces in the world: the yaw from
    ///        CHARACTER_FORWARD of what turns its model (radians). The wish given to
    ///        update() is a world direction, the clips are in the model's space.
    void setCharacterYaw(float yaw) { m_characterYaw = yaw; }

    /// @brief The speed of the slowest clip that travels, in the clips' own scale
    ///        (0 = none). A character told to go slower, or just setting off, is
    ///        matched as if it went at this speed: a standing clip would glide.
    void setSlowestTravel(float metresPerSecond) { m_slowestTravel = metresPerSecond; }

    /// @brief Per-frame update with player input. From the first call on the
    ///        animator counts as driven (SkeletonAnimator::setDriven); who stops
    ///        calling clears that.
    /// @param inputDir Desired movement direction (XZ, camera-relative).
    /// @param inputSpeed Desired speed (0 = stop).
    /// @param cameraYaw Camera Y rotation in radians.
    /// @param dt Delta time in seconds.
    void update(const glm::vec2& inputDir, float inputSpeed,
                float cameraYaw, float dt);

    /// @brief Applies the match to the animator's pose: mirrors it when the
    /// matched frame is a mirrored one, blends in the transition offset, and
    /// then lets the entity's IK bend the result.
    /// Call once per frame after the animator's update(); a call that finds
    /// no new animator pose (paused, stopped, finished) changes nothing.
    void applyPoseCorrections();

    /// @brief Gets the trajectory predictor for external configuration.
    TrajectoryPredictor& getTrajectoryPredictor();

    /// @brief Gets the inertialization state.
    const Inertialization& getInertialization() const;

    // --- Tuning Parameters ---

    /// @brief Sets how often the search runs (default 0.1s = 10 Hz).
    void setSearchInterval(float seconds);

    /// @brief Sets how far below the current frame's cost a match must be to
    /// trigger a transition (default 0.05). Lower, and a walk swaps now and
    /// then with its own mirror image, which lies all but as near.
    void setTransitionCost(float threshold);

    /// @brief Sets the inertialization decay halflife (default 0.1s).
    void setInertializationHalflife(float halflife);

    /// @brief Sets the trajectory spring halflife (default 0.27s).
    void setTrajectoryHalflife(float halflife);

    /// @brief Sets the tag mask for filtering database frames (0 = no filter).
    void setTagMask(uint32_t mask);

    // --- Debug / Query ---

    /// @brief Gets the cost of the last search result.
    float getLastSearchCost() const;

    /// @brief What the clip that was playing cost in the last search, in the same
    ///        measure; 1e30 when none was.
    float getLastPlayingCost() const { return m_lastPlayingCost; }

    /// @brief How many searches it has made.
    std::uint64_t getSearchCount() const { return m_searchCount; }

    /// @brief Gets the frame index of the last match.
    int getLastMatchFrame() const;

    /// @brief Gets the clip index of the last match.
    int getLastMatchClip() const;

    /// @brief Gets the time within the clip of the last match.
    float getLastMatchClipTime() const;

    /// @brief Gets the wall time of the last search in microseconds.
    float getSearchTimeMicros() const;

    /// @brief Database frame the matcher tracks as playing (-1 before the first match).
    int getCurrentFrame() const;

    /// @brief Clip of that frame (-1 before the first match).
    int getPlayingClip() const;

    /// @brief Gets the number of frames since the last transition.
    int getFramesSinceTransition() const;

    /// @brief Seconds since the last transition.
    float getTimeSinceTransition() const { return m_timeSinceTransition; }

    /// @brief Whether the matcher is active and has a valid database.
    bool isActive() const;

    /// @brief Rotates an array of XZ trajectory vectors from world-aligned
    /// space into root-relative model space (multiplies each by the inverse
    /// of the character's root-yaw rotation matrix).
    ///
    /// Phase 10.9 A3 invariant: `MotionDatabase::extractFeatures` stores
    /// trajectory in root-relative space, so the matcher must pre-rotate
    /// the predictor's world-space output before handing it to
    /// `FeatureExtractor::extract`. Exposed publicly so the rotation math
    /// can be tested without needing to instantiate a SkeletonAnimator.
    static void rotateTrajectoryToRootSpace(glm::vec2* positions,
                                            glm::vec2* directions,
                                            int count,
                                            float rootRotY);

private:
    void performSearch();
    /// Moves the tracked time on by one frame of the animator's playback.
    void advanceTrackedTime(float dt);
    void transitionTo(const MotionSearchResult& match);
    /// True when the animator takes the root's travel and turn out of the pose.
    bool extractsRootMotion() const;
    void buildQueryVector(float* query);

    void sampleTrackedPose(SkeletonPose& pose) const;

    /// Mirrors the animator's pose if asked, and adds the transition offset.
    void correctPose(bool mirrored);

    /// After this long without a transition, a search switches to its best
    /// match away from the current frame even when that scores worse. Not in a
    /// clip that loops without a seam: that can play for ever.
    static constexpr float kForcedReevaluationSeconds = 1.0f;

    std::shared_ptr<MotionDatabase> m_database;
    SkeletonAnimator* m_animator = nullptr;

    TrajectoryPredictor m_trajectoryPredictor;
    Inertialization m_inertialization;

    // Search timing
    float m_searchInterval = 0.1f;
    float m_searchAccumulator = 0.0f;

    // Transition parameters
    float m_transitionCostThreshold = 0.05f;  ///< TODO: revisit via Formula Workbench
    float m_inertializationHalflife = 0.1f;
    uint32_t m_tagMask = 0;

    // Current playback state
    int m_currentFrame = -1;
    float m_trackedTime = 0.0f;      ///< Clip time of the pose last shown
    float m_animatorTime = 0.0f;     ///< The animator's clock when last looked at
    float m_characterYaw = 0.0f;
    float m_slowestTravel = 0.0f;

    // Debug state
    float m_lastSearchCost = 0.0f;
    float m_lastPlayingCost = 1e30f;
    std::uint64_t m_searchCount = 0;
    int m_lastMatchFrame = -1;
    int m_lastMatchClip = -1;
    float m_lastMatchClipTime = 0.0f;
    float m_searchTimeMicros = 0.0f;
    int m_framesSinceTransition = 0;
    float m_timeSinceTransition = 0.0f;

    // Reusable query buffers (avoid per-search heap allocation)
    std::vector<float> m_queryBuffer;
    SkeletonPose m_queryPose;  ///< Only the schema's bones are filled
    std::vector<float> m_trajectoryTimes;
    std::vector<glm::vec2> m_trajectoryPositions;
    std::vector<glm::vec2> m_trajectoryDirections;

    // Reusable buffers for applyPoseCorrections() and transitions
    SkeletonPose m_correctedPose;
    SkeletonPose m_sourcePose;
    SkeletonPose m_destinationPose;
    mutable SkeletonPose m_loopStartPose;  ///< Reused by sampleTrackedPose()
    uint64_t m_correctedGeneration = 0; ///< Animator pose generation last corrected (0 = none)
    std::vector<glm::vec3> m_correctedScales;
    std::vector<glm::mat4> m_correctedGlobals;
};

} // namespace Vestige
