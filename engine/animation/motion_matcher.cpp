// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file motion_matcher.cpp
/// @brief Runtime motion matching driver implementation.

#include "animation/motion_matcher.h"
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
    restart();
}

void MotionMatcher::restart()
{
    m_currentFrame = -1;
    m_inertialization.reset();
    m_searchAccumulator = m_searchInterval; // Force immediate first search
}

void MotionMatcher::restartFromPlaying()
{
    restart();
    if (!isActive() || !m_animator->isPlaying())
        return;

    m_animatorTime = m_animator->getCurrentTime();
    m_trackedTime = m_animatorTime;
    m_timeSinceTransition = 0.0f;
    m_currentFrame = m_database->frameAt(m_animator->getActiveClipIndex(), false, m_trackedTime);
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

    m_animator->setDriven(true);

    // Update trajectory prediction
    m_trajectoryPredictor.update(inputDir, inputSpeed, cameraYaw, dt);

    // Advance current frame time. Run before the animator's update(), so the
    // tracked time is the instant of the pose last shown, which is also where
    // the blend clock stands until the decay below.
    advanceTrackedTime(dt);
    m_timeSinceTransition += dt;
    ++m_framesSinceTransition;

    // Check if it's time to search
    m_searchAccumulator += dt;
    if (m_searchAccumulator >= m_searchInterval)
    {
        // A frame longer than the interval owes one search, not several.
        m_searchAccumulator = m_searchInterval > 0.0f
            ? std::fmod(m_searchAccumulator, m_searchInterval) : 0.0f;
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

    // The search excludes, and the gate scores, the frame playing now.
    if (m_currentFrame >= 0)
    {
        const FrameInfo& info = m_database->getFrameInfo(m_currentFrame);
        m_currentFrame = m_database->frameAt(info.clipIndex, info.mirrored, m_trackedTime);
    }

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

    ++m_searchCount;
    m_lastSearchCost = result.cost;
    m_lastPlayingCost = result.currentFrameCost;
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
        // current frame by the threshold, when a second has passed without
        // one, or when a clip that cannot loop is about to run out.
        const int frameDist = std::abs(result.frameIndex - m_currentFrame);
        const bool otherStretch = !m_database->isSameClipAndSide(result.frameIndex, m_currentFrame);

        if (otherStretch || frameDist > excludeRadius)
        {
            const ClipSpan& span =
                m_database->getClipSpan(m_database->getFrameInfo(m_currentFrame).clipIndex);
            const bool runsOut = m_trackedTime + m_searchInterval * m_animator->getSpeed()
                               >= span.duration;
            const float improvement = result.currentFrameCost - result.cost;
            shouldTransition = improvement > m_transitionCostThreshold
                || (!span.loops
                    && (runsOut || m_timeSinceTransition >= kForcedReevaluationSeconds));
        }
    }

    if (shouldTransition)
    {
        transitionTo(result);
    }
}

void MotionMatcher::transitionTo(const MotionSearchResult& match)
{
    // Blend from the pose as shown: the tracked playback time, plus the
    // offset (and its rate) of any blend still decaying, which start()
    // replaces.
    if (m_currentFrame >= 0 && m_animator->hasBones())
    {
        sampleTrackedPose(m_sourcePose);
        m_destinationPose = m_database->getPose(match.frameIndex);
        if (extractsRootMotion())
        {
            // What is shown has no travel or turn in it, so neither may the
            // offset: two clips can be metres apart.
            m_database->makeRootRelative(m_sourcePose);
            m_database->makeRootRelative(m_destinationPose);
        }
        m_inertialization.apply(m_sourcePose);
        m_inertialization.start(m_sourcePose, m_destinationPose, m_inertializationHalflife);
    }

    // Play the matched clip from the matched time. A mirrored match plays
    // its clip as authored; applyPoseCorrections() mirrors the pose.
    if (match.clipIndex >= 0 && match.clipIndex < m_animator->getClipCount())
    {
        m_animator->playIndex(match.clipIndex);
        m_animator->setCurrentTime(match.clipTime);
    }

    m_currentFrame = match.frameIndex;
    m_trackedTime = match.clipTime;
    m_animatorTime = m_animator->getCurrentTime();
    m_framesSinceTransition = 0;
    m_timeSinceTransition = 0.0f;
}

bool MotionMatcher::extractsRootMotion() const
{
    return m_animator->getRootMotionMode() != RootMotionMode::IGNORE
        && m_animator->getRootMotionBone() == 0;
}

void MotionMatcher::advanceTrackedTime(float dt)
{
    if (m_currentFrame < 0)
        return;

    const FrameInfo& info = m_database->getFrameInfo(m_currentFrame);
    const float duration = m_database->getClipSpan(info.clipIndex).duration;
    const bool loops = m_animator->isLooping() && duration > 0.0f;
    m_trackedTime += dt * m_animator->getSpeed();
    if (loops)
    {
        m_trackedTime -= std::floor(m_trackedTime / duration) * duration;
    }
    m_trackedTime = glm::clamp(m_trackedTime, 0.0f, duration);

    // The animator's own clock says exactly what it showed: this and the last
    // frame need not be equally long. A clock far from the count was sought.
    constexpr float FRAME_TIME_JITTER = 0.1f;
    const float shown = m_animator->getCurrentTime();
    if (m_animator->getActiveClipIndex() == info.clipIndex && shown != m_animatorTime)
    {
        m_animatorTime = shown;
        const float off = shown - m_trackedTime;
        if (std::abs(loops ? std::remainder(off, duration) : off) < FRAME_TIME_JITTER)
        {
            m_trackedTime = shown;
        }
    }
}

void MotionMatcher::sampleTrackedPose(SkeletonPose& pose) const
{
    pose = m_database->getPose(m_currentFrame);

    // Between the tracked frame and the next one in its stretch. Past the last
    // frame of a loop comes the first, elsewhere on the clip's path.
    const FrameInfo& info = m_database->getFrameInfo(m_currentFrame);
    const ClipSpan& span = m_database->getClipSpan(info.clipIndex);
    int next = m_currentFrame + 1;
    float gap = 1.0f / m_database->getSampleRate();
    const SkeletonPose* later = nullptr;
    if (m_database->isSameClipAndSide(next, m_currentFrame))
    {
        later = &m_database->getPose(next);
    }
    else if (span.loops && extractsRootMotion())
    {
        next = m_currentFrame - (span.frameCount - 1);
        gap = span.duration - info.clipTime;
        m_loopStartPose = m_database->getPose(next);
        m_database->makeRootRelative(m_loopStartPose);
        m_database->makeRootRelative(pose);
        later = &m_loopStartPose;
    }
    const float fraction =
        gap > 0.0f ? glm::clamp((m_trackedTime - info.clipTime) / gap, 0.0f, 1.0f) : 0.0f;
    if (fraction <= 0.0f || !later)
        return;

    const auto mix = [fraction](std::vector<glm::vec3>& values, const std::vector<glm::vec3>& to)
    {
        const size_t count = std::min(values.size(), to.size());
        for (size_t i = 0; i < count; ++i)
        {
            values[i] = glm::mix(values[i], to[i], fraction);
        }
    };
    mix(pose.positions, later->positions);
    mix(pose.velocities, later->velocities);
    mix(pose.angularVelocities, later->angularVelocities);
    const size_t count = std::min(pose.rotations.size(), later->rotations.size());
    for (size_t i = 0; i < count; ++i)
    {
        pose.rotations[i] = glm::slerp(pose.rotations[i], later->rotations[i], fraction);
    }
}

void MotionMatcher::buildQueryVector(float* query)
{
    const auto& schema = m_database->getSchema();

    // The features read the root and the schema's bones only, so only those are
    // filled: places as shown, in model space as the database's are, and
    // velocities from the tracked frame, or zero without one.
    const bool hasPose = m_animator->hasBones();
    static const std::vector<glm::mat4> kNoJoints;
    const auto& jointTransforms = hasPose ? m_animator->getJointGlobalTransforms() : kNoJoints;
    const bool tracked = m_currentFrame >= 0 && m_currentFrame < m_database->getFrameCount();
    static const std::vector<glm::vec3> kNoVelocities;
    const std::vector<glm::vec3>& trackedVelocities =
        tracked ? m_database->getPose(m_currentFrame).velocities : kNoVelocities;
    // The shown pose need not face as the tracked frame does: with root motion on
    // its turn is taken out. So each is turned by its own heading.
    glm::vec3 rootPos(0.0f);
    float rootRotY = 0.0f;
    if (!jointTransforms.empty())
    {
        rootPos = glm::vec3(jointTransforms[0][3]);
        rootRotY = m_database->rootHeading(jointRotation(jointTransforms[0]));
    }
    const float trackedHeading = trackedVelocities.empty() ? 0.0f
        : m_database->rootHeading(m_database->getPose(m_currentFrame).rotations[0]);
    const glm::quat toShown =
        glm::angleAxis(rootRotY - trackedHeading, glm::vec3(0.0f, 1.0f, 0.0f));
    m_queryPose.positions.resize(jointTransforms.size());
    m_queryPose.velocities.resize(jointTransforms.size());
    for (const auto& bf : schema.getBoneFeatures())
    {
        const size_t bi = static_cast<size_t>(std::max(bf.boneIndex, 0));
        if (bi < jointTransforms.size())
        {
            m_queryPose.positions[bi] = glm::vec3(jointTransforms[bi][3]);
            m_queryPose.velocities[bi] =
                bi < trackedVelocities.size() ? toShown * trackedVelocities[bi] : glm::vec3(0.0f);
        }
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

    const glm::vec2 goal = m_trajectoryPredictor.getGoalVelocity();
    const float goalSpeed = glm::length(goal);
    for (size_t i = 0; i < trajCount && goalSpeed > 0.0f; ++i)
    {
        glm::vec2& ahead = m_trajectoryPositions[i];
        const float distance = glm::length(ahead);
        const float least = m_slowestTravel * m_trajectoryTimes[i];
        if (distance < least)
        {
            ahead = (distance > 1.0e-3f ? ahead / distance : goal / goalSpeed) * least;
        }
    }

    // The predictor speaks of world directions; the database of directions as
    // the character sees them, which is turned by the model's place in the world
    // and by its root's heading in the pose (none with root motion on).
    rotateTrajectoryToRootSpace(m_trajectoryPositions.data(), m_trajectoryDirections.data(),
                                numTraj, m_characterYaw + rootRotY);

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
    if (m_animator->getPoseGeneration() == m_correctedGeneration)
        return;

    const bool mirrored = m_database->getFrameInfo(m_currentFrame).mirrored;
    if (mirrored || m_inertialization.isActive())
    {
        correctPose(mirrored);
    }
    if (mirrored)
    {
        m_animator->mirrorReportedMotion(m_database->getRootMirrorTurn());
    }
    // IK last: a planted foot must stay on the side and the spot it was put.
    m_animator->finishDrivenPose();
    m_correctedGeneration = m_animator->getPoseGeneration();
}

void MotionMatcher::correctPose(bool mirrored)
{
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
        const auto& pairs = m_database->getMirrorPairs();
        m_database->mirror(m_correctedPose);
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
}

int MotionMatcher::getPlayingClip() const
{
    return m_database && m_currentFrame >= 0 ? m_database->getFrameInfo(m_currentFrame).clipIndex
                                             : -1;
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
