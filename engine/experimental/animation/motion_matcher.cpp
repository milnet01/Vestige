// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file motion_matcher.cpp
/// @brief Runtime motion matching driver implementation.

#include "experimental/animation/motion_matcher.h"
#include "animation/skeleton_animator.h"

#include <glm/gtc/matrix_transform.hpp>

#include <algorithm>
#include <chrono>
#include <cmath>

namespace Vestige
{

void MotionMatcher::setDatabase(std::shared_ptr<MotionDatabase> db)
{
    m_database = std::move(db);
    m_currentFrame = -1;
    m_searchAccumulator = m_searchInterval; // Force immediate first search
}

void MotionMatcher::setAnimator(SkeletonAnimator* animator)
{
    if (animator != m_animator)
    {
        m_correctedGeneration = 0;
    }
    m_animator = animator;
}

void MotionMatcher::update(const glm::vec2& inputDir, float inputSpeed,
                           float cameraYaw, float dt)
{
    if (!m_database || !m_database->isBuilt() || !m_animator)
        return;

    // Update trajectory prediction
    m_trajectoryPredictor.update(inputDir, inputSpeed, cameraYaw, dt);

    // Advance current frame time. Run before the animator's update(), so the
    // tracked time is the instant of the pose last shown, which is also where
    // the blend clock stands until the decay below.
    m_currentFrameTime += dt;
    m_timeSinceTransition += dt;
    ++m_framesSinceTransition;

    // Check if it's time to search
    m_searchAccumulator += dt;
    if (m_searchAccumulator >= m_searchInterval)
    {
        m_searchAccumulator -= m_searchInterval;
        performSearch();
    }

    // Decay the blend to this frame's instant, after any transition: the
    // offset a transition records is at the last shown instant, and the
    // animator's update() shows the destination dt later.
    m_inertialization.update(dt);
}

void MotionMatcher::performSearch()
{
    int numFeatures = m_database->getFeatureCount();
    if (numFeatures <= 0)
        return;

    // Advance the tracked frame by the time played since the last search
    // first, so the search excludes, and the gate scores, the frame playing
    // now. The tracked frame holds at the end of a clip, so it lags an
    // animator that loops the clip.
    advanceCurrentFrame();

    // Reuse query vector across searches to avoid per-search allocation
    m_queryBuffer.resize(static_cast<size_t>(numFeatures));
    std::fill(m_queryBuffer.begin(), m_queryBuffer.end(), 0.0f);
    buildQueryVector(m_queryBuffer.data());

    // Time the search
    auto startTime = std::chrono::high_resolution_clock::now();

    // Search with exclusion of current frame neighborhood
    const float dbSampleRate = m_database->getSampleRate();
    int excludeRadius = static_cast<int>(m_searchInterval * dbSampleRate); // ~3 frames at 30Hz
    MotionSearchResult result = m_database->search(
        m_queryBuffer.data(), m_tagMask, m_currentFrame, excludeRadius);

    auto endTime = std::chrono::high_resolution_clock::now();
    m_searchTimeMicros = std::chrono::duration<float, std::micro>(
        endTime - startTime).count();

    m_lastSearchCost = result.cost;
    m_lastMatchFrame = result.frameIndex;
    m_lastMatchClip = result.clipIndex;
    m_lastMatchClipTime = result.clipTime;

    if (result.frameIndex < 0)
        return;

    // Decide whether to transition
    bool shouldTransition = false;

    if (m_currentFrame < 0)
    {
        // No current animation — always transition
        shouldTransition = true;
    }
    else
    {
        // Transition to a match away from current playback when it beats the
        // current frame by the threshold, or when a second has passed
        // without one.
        const int frameDist = std::abs(result.frameIndex - m_currentFrame);
        const bool otherStretch = !m_database->isSameClipAndSide(result.frameIndex, m_currentFrame);

        if (otherStretch || frameDist > excludeRadius)
        {
            const float improvement = result.currentFrameCost - result.cost;
            if (improvement > m_transitionCostThreshold ||
                m_timeSinceTransition >= kForcedReevaluationSeconds)
            {
                shouldTransition = true;
            }
        }
    }

    if (shouldTransition)
    {
        // Blend from the pose as shown: the tracked playback time, plus the
        // offset (and its rate) of any blend still decaying, which start()
        // replaces.
        if (m_currentFrame >= 0 && m_animator->hasBones())
        {
            sampleTrackedPose(m_sourcePose);
            m_inertialization.apply(m_sourcePose);
            m_inertialization.start(m_sourcePose,
                                    m_database->getPose(result.frameIndex),
                                    m_inertializationHalflife);
        }

        // Play the matched clip from the matched time. A mirrored match plays
        // its clip as authored; applyPoseCorrections() mirrors the pose.
        if (result.clipIndex >= 0 && result.clipIndex < m_animator->getClipCount())
        {
            m_animator->playIndex(result.clipIndex);
            m_animator->setCurrentTime(result.clipTime);
        }

        m_currentFrame = result.frameIndex;
        m_currentFrameTime = 0.0f;
        m_framesSinceTransition = 0;
        m_timeSinceTransition = 0.0f;
    }
}

void MotionMatcher::advanceCurrentFrame()
{
    if (m_currentFrame < 0)
        return;

    const float sampleRate = m_database->getSampleRate();
    const int frameAdvance = static_cast<int>(m_currentFrameTime * sampleRate);
    if (frameAdvance <= 0)
        return;

    // Frames run in stretches of one clip on one mirror side (a clip's
    // mirrored copy follows all plain frames). Advance within the stretch,
    // stopping at its last frame.
    const int target = std::min(m_currentFrame + frameAdvance,
                                m_database->getFrameCount() - 1);
    int frame = m_currentFrame;
    while (frame < target && m_database->isSameClipAndSide(frame + 1, m_currentFrame))
    {
        ++frame;
    }
    m_currentFrame = frame;
    m_currentFrameTime -= static_cast<float>(frameAdvance) / sampleRate;
}

void MotionMatcher::sampleTrackedPose(SkeletonPose& pose) const
{
    pose = m_database->getPose(m_currentFrame);

    // Between the tracked frame and the next one in its stretch.
    const float fraction = glm::clamp(m_currentFrameTime * m_database->getSampleRate(), 0.0f, 1.0f);
    const int next = m_currentFrame + 1;
    if (fraction <= 0.0f || !m_database->isSameClipAndSide(next, m_currentFrame))
        return;

    const SkeletonPose& later = m_database->getPose(next);
    const auto mix = [fraction](std::vector<glm::vec3>& values, const std::vector<glm::vec3>& to)
    {
        const size_t count = std::min(values.size(), to.size());
        for (size_t i = 0; i < count; ++i)
        {
            values[i] = glm::mix(values[i], to[i], fraction);
        }
    };
    mix(pose.positions, later.positions);
    mix(pose.velocities, later.velocities);
    mix(pose.angularVelocities, later.angularVelocities);
    const size_t count = std::min(pose.rotations.size(), later.rotations.size());
    for (size_t i = 0; i < count; ++i)
    {
        pose.rotations[i] = glm::slerp(pose.rotations[i], later.rotations[i], fraction);
    }
}

void MotionMatcher::buildQueryVector(float* query)
{
    const auto& schema = m_database->getSchema();

    // The features read the root and the schema's bones only, so only those
    // are filled: positions and the root's yaw from the model-space joint
    // transforms, as the database stores them (the bone matrices would also
    // carry each joint's inverse bind), and velocities from the tracked
    // database frame, or zero without one. Other entries go unread.
    glm::vec3 rootPos(0.0f);
    float rootRotY = 0.0f;
    const bool hasPose = m_animator->hasBones();
    static const std::vector<glm::mat4> kNoJoints;
    const auto& jointTransforms = hasPose ? m_animator->getJointGlobalTransforms() : kNoJoints;
    const size_t jointCount = jointTransforms.size();
    const bool tracked = m_currentFrame >= 0 && m_currentFrame < m_database->getFrameCount();
    const std::vector<glm::vec3>* trackedVelocities =
        tracked ? &m_database->getPose(m_currentFrame).velocities : nullptr;
    const size_t velocityCount = !hasPose ? 0
                               : trackedVelocities ? trackedVelocities->size()
                                                   : jointCount;
    m_queryPose.positions.resize(jointCount);
    m_queryPose.velocities.resize(velocityCount);
    for (const auto& bf : schema.getBoneFeatures())
    {
        if (bf.boneIndex < 0)
        {
            continue;
        }
        const size_t bi = static_cast<size_t>(bf.boneIndex);
        if (bi < jointCount)
        {
            m_queryPose.positions[bi] = glm::vec3(jointTransforms[bi][3]);
        }
        if (bi < velocityCount)
        {
            m_queryPose.velocities[bi] = trackedVelocities ? (*trackedVelocities)[bi] : glm::vec3(0.0f);
        }
    }
    if (jointCount > 0)
    {
        rootPos = glm::vec3(jointTransforms[0][3]);
        rootRotY = FeatureExtractor::rootYaw(jointRotation(jointTransforms[0]));
    }

    // Get trajectory predictions
    const auto& trajSamples = schema.getTrajectorySamples();
    const size_t trajCount = trajSamples.size();
    const int numTraj = static_cast<int>(trajCount);
    m_trajectoryTimes.resize(trajCount);
    m_trajectoryPositions.resize(trajCount);
    m_trajectoryDirections.resize(trajCount);
    for (size_t i = 0; i < trajCount; ++i)
    {
        m_trajectoryTimes[i] = trajSamples[i].timeOffset;
    }
    m_trajectoryPredictor.predictTrajectory(
        m_trajectoryPositions.data(), m_trajectoryDirections.data(),
        m_trajectoryTimes.data(), numTraj);

    // Phase 10.9 A3: rotate trajectory features into root-relative model
    // space so the query frame-of-reference matches the database. The
    // predictor returns world-aligned XZ deltas + world facing direction;
    // MotionDatabase::extractFeatures pre-rotates by inverse root yaw at
    // bake time.
    rotateTrajectoryToRootSpace(m_trajectoryPositions.data(), m_trajectoryDirections.data(),
                                numTraj, rootRotY);

    FeatureExtractor::extract(schema, m_queryPose, rootPos, rootRotY,
                              m_trajectoryPositions.data(), m_trajectoryDirections.data(),
                              query);
}

void MotionMatcher::rotateTrajectoryToRootSpace(glm::vec2* positions,
                                                glm::vec2* directions,
                                                int count,
                                                float rootRotY)
{
    const float cosY = std::cos(-rootRotY);
    const float sinY = std::sin(-rootRotY);
    for (int i = 0; i < count; ++i)
    {
        const size_t si = static_cast<size_t>(i);
        if (positions)
        {
            const glm::vec2 p = positions[si];
            positions[si] = glm::vec2(cosY * p.x + sinY * p.y,
                                      -sinY * p.x + cosY * p.y);
        }
        if (directions)
        {
            const glm::vec2 d = directions[si];
            directions[si] = glm::vec2(cosY * d.x + sinY * d.y,
                                       -sinY * d.x + cosY * d.y);
        }
    }
}

TrajectoryPredictor& MotionMatcher::getTrajectoryPredictor()
{
    return m_trajectoryPredictor;
}

const Inertialization& MotionMatcher::getInertialization() const
{
    return m_inertialization;
}

void MotionMatcher::setSearchInterval(float seconds)
{
    m_searchInterval = seconds;
}

void MotionMatcher::setTransitionCost(float threshold)
{
    m_transitionCostThreshold = threshold;
}

void MotionMatcher::setInertializationHalflife(float halflife)
{
    m_inertializationHalflife = halflife;
}

void MotionMatcher::setTrajectoryHalflife(float halflife)
{
    m_trajectoryPredictor.setVelocityHalflife(halflife);
    m_trajectoryPredictor.setFacingHalflife(halflife);
}

void MotionMatcher::setTagMask(uint32_t mask)
{
    m_tagMask = mask;
}

float MotionMatcher::getLastSearchCost() const
{
    return m_lastSearchCost;
}

int MotionMatcher::getLastMatchFrame() const
{
    return m_lastMatchFrame;
}

int MotionMatcher::getLastMatchClip() const
{
    return m_lastMatchClip;
}

float MotionMatcher::getLastMatchClipTime() const
{
    return m_lastMatchClipTime;
}

float MotionMatcher::getSearchTimeMicros() const
{
    return m_searchTimeMicros;
}

int MotionMatcher::getCurrentFrame() const
{
    return m_currentFrame;
}

void MotionMatcher::applyPoseCorrections()
{
    if (!isActive() || !m_animator->hasBones() || m_currentFrame < 0)
        return;

    // The animator recomputes its pose on every playing update(), update(0)
    // included, but not while paused, stopped or finished; a pose this pass
    // already corrected must not be mirrored or offset twice.
    const uint64_t generation = m_animator->getPoseGeneration();
    if (generation == m_correctedGeneration)
        return;

    const bool mirrored = m_database->getFrameInfo(m_currentFrame).mirrored;
    if (!mirrored && !m_inertialization.isActive())
        return;

    // Split each joint's model-space transform into position, rotation and
    // scale: the form of the database's poses and the transition offsets.
    const auto& globals = m_animator->getJointGlobalTransforms();
    const size_t count = globals.size();
    m_correctedPose.positions.resize(count);
    m_correctedPose.rotations.resize(count);
    m_correctedScales.resize(count);
    for (size_t i = 0; i < count; ++i)
    {
        decomposeJointTransform(globals[i], m_correctedPose.positions[i],
                                m_correctedPose.rotations[i], m_correctedScales[i]);
    }

    if (mirrored)
    {
        // Root motion the animator extracted this frame is not mirrored.
        const auto& pairs = m_database->getMirrorPairs();
        MotionDatabase::mirrorPose(m_correctedPose, pairs);
        for (const auto& pair : pairs)
        {
            const size_t left = static_cast<size_t>(pair.first);
            const size_t right = static_cast<size_t>(pair.second);
            if (pair.first >= 0 && pair.second >= 0 && left < count && right < count)
            {
                std::swap(m_correctedScales[left], m_correctedScales[right]);
            }
        }
    }

    m_inertialization.apply(m_correctedPose.positions, m_correctedPose.rotations);

    m_correctedGlobals.resize(count);
    for (size_t i = 0; i < count; ++i)
    {
        m_correctedGlobals[i] = glm::translate(glm::mat4(1.0f), m_correctedPose.positions[i])
                              * glm::mat4_cast(m_correctedPose.rotations[i])
                              * glm::scale(glm::mat4(1.0f), m_correctedScales[i]);
    }
    m_animator->setJointGlobalTransforms(m_correctedGlobals);
    m_correctedGeneration = generation;
}

int MotionMatcher::getFramesSinceTransition() const
{
    return m_framesSinceTransition;
}

bool MotionMatcher::isActive() const
{
    return m_database && m_database->isBuilt() && m_animator;
}

} // namespace Vestige
