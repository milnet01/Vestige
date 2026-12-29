// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file skeleton_animator.cpp
/// @brief SkeletonAnimator component implementation.
#include "animation/skeleton_animator.h"
#include "animation/animation_sampler.h"
#include "animation/feature_vector.h"
#include "animation/ik_component.h"
#include "animation/skeleton_pose.h"
#include "scene/entity.h"
#include "scene/joint_space.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>
#include <limits>
#include <utility>

namespace Vestige
{

std::atomic<bool> SkeletonAnimator::s_anyEventPassed{false};

/// What a mesh gets that no weights are kept for.
static const std::vector<float> NO_WEIGHTS;

SkeletonAnimator::SkeletonAnimator() = default;
SkeletonAnimator::~SkeletonAnimator() = default;

// ---------------------------------------------------------------------------
// Morph weights
// ---------------------------------------------------------------------------

/// Floats a WEIGHTS channel packs per key and morph target: a cubic key holds
/// an in-tangent, the value and an out-tangent; any other key only the value.
static size_t weightElementsPerKey(const AnimationChannel& channel)
{
    return channel.interpolation == AnimInterpolation::CUBICSPLINE ? 3 : 1;
}

/// How many morph targets a WEIGHTS channel drives.
static size_t countMorphTargets(const AnimationChannel& channel)
{
    const size_t keys = channel.timestamps.size() * weightElementsPerKey(channel);
    return keys == 0 ? 0 : channel.values.size() / keys;
}

/// @brief Writes a WEIGHTS channel's value at `time` into the first
///        `targetCount` of `weights`, which must hold that many.
static void sampleMorphWeights(const AnimationChannel& channel, float time,
                               size_t targetCount, std::vector<float>& weights)
{
    constexpr size_t IN_TANGENT = 0;
    constexpr size_t VALUE = 1;
    constexpr size_t OUT_TANGENT = 2;
    const size_t elementsPerKey = weightElementsPerKey(channel);
    const bool cubic = elementsPerKey > 1;
    const auto at = [&](size_t key, size_t element, size_t target)
    {
        const size_t slot = cubic ? key * elementsPerKey + element : key;
        return channel.values[slot * targetCount + target];
    };

    // The last key at or before the time, and the one after it. Outside the
    // keys both ends hold.
    const auto& times = channel.timestamps;
    const auto next = std::upper_bound(times.begin(), times.end(), time);
    const size_t k = next == times.begin()
        ? 0 : static_cast<size_t>(std::distance(times.begin(), next)) - 1;
    const size_t k1 = std::min(k + 1, times.size() - 1);

    if (channel.interpolation == AnimInterpolation::STEP || k == k1)
    {
        for (size_t m = 0; m < targetCount; ++m)
        {
            weights[m] = at(k, VALUE, m);
        }
        return;
    }

    const float dt = times[k1] - times[k];
    const float alpha = dt > 0.0f ? glm::clamp((time - times[k]) / dt, 0.0f, 1.0f) : 0.0f;
    if (!cubic)
    {
        for (size_t m = 0; m < targetCount; ++m)
        {
            weights[m] = glm::mix(at(k, VALUE, m), at(k1, VALUE, m), alpha);
        }
        return;
    }

    // Cubic Hermite spline (glTF 2.0 Appendix C).
    const float a2 = alpha * alpha;
    const float a3 = a2 * alpha;
    const float h00 = 2.0f * a3 - 3.0f * a2 + 1.0f;
    const float h10 = a3 - 2.0f * a2 + alpha;
    const float h01 = -2.0f * a3 + 3.0f * a2;
    const float h11 = a3 - a2;
    for (size_t m = 0; m < targetCount; ++m)
    {
        weights[m] = h00 * at(k, VALUE, m) + h10 * dt * at(k, OUT_TANGENT, m)
                   + h01 * at(k1, VALUE, m) + h11 * dt * at(k1, IN_TANGENT, m);
    }
}

SkeletonAnimator::MorphSet& SkeletonAnimator::morphSetAt(std::uint64_t morphSet)
{
    const auto found = std::find_if(m_morphSets.begin(), m_morphSets.end(),
                                    [morphSet](const MorphSet& set) { return set.id == morphSet; });
    if (found != m_morphSets.end())
    {
        return *found;
    }
    m_morphSets.emplace_back();
    m_morphSets.back().id = morphSet;
    return m_morphSets.back();
}

void SkeletonAnimator::noteClipDrivesWeights(MorphSet& set, const AnimationChannel& channel,
                                             size_t targetCount)
{
    if (set.clipRest.size() < targetCount)
    {
        set.clipRest.resize(targetCount, 0.0f);
    }
    for (size_t m = 0; m < targetCount; ++m)
    {
        set.clipRest[m] = m < channel.restWeights.size() ? channel.restWeights[m] : 0.0f;
    }
    if (set.weights.size() < targetCount)
    {
        const auto from = set.clipRest.begin()
            + static_cast<std::ptrdiff_t>(set.weights.size());
        set.weights.insert(set.weights.end(), from,
                           set.clipRest.begin() + static_cast<std::ptrdiff_t>(targetCount));
    }
    // The renderer reads as many previous weights as current ones, and update()
    // has already taken this frame's previous ones.
    for (size_t m = set.previous.size(); m < set.weights.size(); ++m)
    {
        set.previous.push_back(set.weights[m]);
    }
}

void SkeletonAnimator::restClipDrivenWeights()
{
    for (MorphSet& set : m_morphSets)
    {
        const size_t count = std::min(set.clipRest.size(), set.weights.size());
        std::copy_n(set.clipRest.begin(), count, set.weights.begin());
        if (!m_crossfading)
        {
            // The clip sampled next names its own again. A weight no clip drives
            // is left to whoever sets it.
            set.clipRest.clear();
        }
    }
}

int SkeletonAnimator::sampleActiveClip(float deltaTime)
{
    restClipDrivenWeights();
    return advanceAndSample(m_activeClipIndex, m_currentTime, deltaTime, m_speed, m_looping,
                            m_localTranslations, m_localRotations, m_localScales,
                            &MorphSet::weights);
}

// ---------------------------------------------------------------------------
// advanceAndSample — advance a clip's playback time and sample all channels
// ---------------------------------------------------------------------------
int SkeletonAnimator::advanceAndSample(
    int clipIndex, float& time, float deltaTime,
    float speed, bool looping,
    std::vector<glm::vec3>& translations,
    std::vector<glm::quat>& rotations,
    std::vector<glm::vec3>& scales,
    std::vector<float> MorphSet::* morphWeights)
{
    if (clipIndex < 0 || clipIndex >= static_cast<int>(m_clips.size()))
    {
        return 0;  // Frozen pose — buffers unchanged
    }

    const auto& clip = m_clips[static_cast<size_t>(clipIndex)];
    if (!clip)
    {
        return 0;
    }

    // Advance time
    time += deltaTime * speed;
    int wraps = 0;

    if (clip->getDuration() <= 0.0f)
    {
        time = 0.0f;  // A single-key clip is a still pose.
    }
    else if (looping)
    {
        // Clamped before the int conversion; a huge time step would overflow it.
        constexpr float MAX_WRAPS = 1024.0f;
        wraps = static_cast<int>(std::clamp(std::floor(time / clip->getDuration()),
                                            -MAX_WRAPS, MAX_WRAPS));
        time = std::fmod(time, clip->getDuration());
        if (time < 0.0f)
        {
            time += clip->getDuration();
        }
    }
    else
    {
        time = std::clamp(time, 0.0f, clip->getDuration());
    }

    // A joint this clip does not move shows its bind pose, not what the clip
    // before it, or IK, left there (3D_E-1412).
    std::copy(m_bindTranslations.begin(), m_bindTranslations.end(), translations.begin());
    std::copy(m_bindRotations.begin(), m_bindRotations.end(), rotations.begin());
    std::copy(m_bindScales.begin(), m_bindScales.end(), scales.begin());

    // Sample all channels into the provided buffers
    for (const auto& channel : clip->m_channels)
    {
        // A channel with no keyframes says nothing: the joint keeps its bind
        // pose. Sampled, it would read as zero and collapse a scale.
        if (channel.timestamps.empty())
        {
            continue;
        }

        int ji = channel.jointIndex;

        // WEIGHTS channels have jointIndex = -1 (they target the mesh, not a joint).
        // For all other channels, validate the joint index.
        if (channel.targetPath != AnimTargetPath::WEIGHTS)
        {
            if (ji < 0 || ji >= getJointCount())
            {
                continue;
            }
        }

        size_t idx = (ji >= 0) ? static_cast<size_t>(ji) : 0;

        switch (channel.targetPath)
        {
        case AnimTargetPath::TRANSLATION:
            translations[idx] = sampleVec3(channel, time);
            break;
        case AnimTargetPath::ROTATION:
            rotations[idx] = sampleQuat(channel, time);
            break;
        case AnimTargetPath::SCALE:
            scales[idx] = sampleVec3(channel, time);
            break;
        case AnimTargetPath::WEIGHTS:
        {
            const size_t targetCount = countMorphTargets(channel);
            if (targetCount == 0)
            {
                break;
            }
            MorphSet& set = morphSetAt(channel.morphSet);
            noteClipDrivesWeights(set, channel, targetCount);
            std::vector<float>& weights = set.*morphWeights;
            if (weights.size() < targetCount)
            {
                weights.resize(targetCount, 0.0f);
            }
            sampleMorphWeights(channel, time, targetCount, weights);
            break;
        }
        }
    }
    return wraps;
}

// ---------------------------------------------------------------------------
// update — main per-frame update
// ---------------------------------------------------------------------------
void SkeletonAnimator::update(float deltaTime)
{
    // Snapshot last frame's pose as "previous" (for animated motion vectors) — ABOVE the
    // early-return guard, so it runs even on the paused/stopped path. m_boneMatrices still
    // holds last frame's uploaded pose at this point; copy it before this frame recomputes.
    keepPreviousPose();
    m_passedEvents.clear();

    if (!m_playing || m_paused || m_activeClipIndex < 0)
    {
        // Clear root motion delta when not playing
        m_rootMotionDeltaPos = glm::vec3(0.0f);
        m_rootMotionDeltaRot = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
        // A scene file or a copy poses the animator before the mesh is there.
        // That pose was never right, so leaving it is no motion.
        if (hasMeshTurned())
        {
            poseAgain();
            m_prevPoseValid = false;
        }
        // Seed prev = current so the frozen pose yields zero motion (prev == current).
        seedPreviousPose();
        return;
    }

    m_atClipStart = false;
    RootStep rootStep;
    const float timeBefore = m_currentTime;

    if (m_crossfading)
    {
        // Advance crossfade timer
        m_crossfadeTime += deltaTime;
        float blendFactor = glm::clamp(
            m_crossfadeTime / m_crossfadeDuration, 0.0f, 1.0f);

        // Sample source (outgoing) clip into source buffers
        // If m_sourceClipIndex == -1, buffers hold a frozen pose — skip sampling
        const float sourceBefore = m_sourceTime;
        int sourceWraps = advanceAndSample(m_sourceClipIndex, m_sourceTime, deltaTime,
                                           m_sourceSpeed, m_sourceLooping,
                                           m_sourceTranslations, m_sourceRotations,
                                           m_sourceScales, &MorphSet::source);

        // Sample target (incoming) clip into primary buffers
        int targetWraps = sampleActiveClip(deltaTime);
        m_passedClipEnd = m_passedClipEnd || isRoundDone(timeBefore, deltaTime * m_speed);
        // Each clip's own step is blended, not the step of the blended root:
        // that would count the gap between the two roots as travel.
        const RootStep sourceStep =
            rootStepOf(m_sourceClipIndex, sourceBefore, m_sourceTime, sourceWraps);
        const RootStep targetStep =
            rootStepOf(m_activeClipIndex, timeBefore, m_currentTime, targetWraps);
        rootStep.travel = glm::mix(sourceStep.travel, targetStep.travel, blendFactor);
        rootStep.turn = glm::slerp(sourceStep.turn, targetStep.turn, blendFactor);
        notePassedEvents(timeBefore, m_currentTime, deltaTime * m_speed, targetWraps);

        // Blend per-bone: source → target
        int jointCount = getJointCount();
        for (int j = 0; j < jointCount; ++j)
        {
            size_t idx = static_cast<size_t>(j);
            m_localTranslations[idx] = glm::mix(
                m_sourceTranslations[idx], m_localTranslations[idx], blendFactor);
            m_localRotations[idx] = glm::slerp(
                m_sourceRotations[idx], m_localRotations[idx], blendFactor);
            m_localScales[idx] = glm::mix(
                m_sourceScales[idx], m_localScales[idx], blendFactor);
        }

        // Blend the morph weights a clip drives the same way. One the source
        // has no value for was at rest.
        for (MorphSet& set : m_morphSets)
        {
            for (size_t m = 0; m < set.clipRest.size(); ++m)
            {
                const float source = m < set.source.size() ? set.source[m] : set.clipRest[m];
                set.weights[m] = glm::mix(source, set.weights[m], blendFactor);
            }
        }

        // Crossfade complete?
        if (blendFactor >= 1.0f)
        {
            m_crossfading = false;
            m_sourceClipIndex = -1;
        }
    }
    else
    {
        // Single clip playback
        int wraps = sampleActiveClip(deltaTime);
        m_passedClipEnd = m_passedClipEnd || isRoundDone(timeBefore, deltaTime * m_speed);
        rootStep = rootStepOf(m_activeClipIndex, timeBefore, m_currentTime, wraps);
        notePassedEvents(timeBefore, m_currentTime, deltaTime * m_speed, wraps);

        // Check if non-looping clip finished
        if (isAtEndOfOneShot())
        {
            m_playing = false;
            noteStoppedAtEdge();
        }
    }

    // Root motion extraction (after sampling/blending, before bone matrix computation)
    extractRootMotion(rootStep);

    computeBoneMatrices();

    if (!m_driven)
    {
        applyIk();
    }

    // First update with a real pose: seed prev = current so frame 1 has zero pose motion.
    seedPreviousPose();
}

void SkeletonAnimator::keepPreviousPose()
{
    if (m_prevPoseValid)
    {
        m_prevBoneMatrices = m_boneMatrices;
        for (MorphSet& set : m_morphSets)
        {
            set.previous = set.weights;
        }
    }
}

void SkeletonAnimator::seedPreviousPose()
{
    if (!m_prevPoseValid)
    {
        m_prevBoneMatrices = m_boneMatrices;
        for (MorphSet& set : m_morphSets)
        {
            set.previous = set.weights;
        }
        m_prevPoseValid = true;
    }
}

const IKComponent* SkeletonAnimator::findWorkingIk() const
{
    const Entity* owner = getOwner();
    const IKComponent* ik = owner ? owner->getComponent<IKComponent>() : nullptr;
    return ik && ik->isEnabled() && ik->weight > 0.0f ? ik : nullptr;
}

void SkeletonAnimator::applyIk()
{
    // IK corrects the sampled pose, then the bone matrices are rebuilt from it.
    const IKComponent* ik = findWorkingIk();
    if (ik && ik->apply(*this))
    {
        computeBoneMatrices();
    }
}

void SkeletonAnimator::finishDrivenPose()
{
    if (m_driven && hasBones() && findWorkingIk())
    {
        takeLocalsFromGlobals();  // what IK bends is the corrected pose
        applyIk();
    }
}

void SkeletonAnimator::takeLocalsFromGlobals()
{
    for (size_t i = 0; i < m_globalTransforms.size(); ++i)
    {
        decomposeJointTransform(jointInParentSpace(*m_skeleton, m_globalTransforms, i),
                                m_localTranslations[i], m_localRotations[i], m_localScales[i]);
    }
}

void SkeletonAnimator::mirrorReportedMotion(const glm::quat& rootTurn)
{
    m_rootMotionDeltaPos.x = -m_rootMotionDeltaPos.x;
    m_rootMotionDeltaRot.y = -m_rootMotionDeltaRot.y;
    m_rootMotionDeltaRot.z = -m_rootMotionDeltaRot.z;
    // The delta is measured in the root joint's own axes, and those turned.
    m_rootMotionDeltaRot = glm::inverse(rootTurn) * m_rootMotionDeltaRot * rootTurn;
    for (PassedClipEvent& passed : m_passedEvents)
    {
        passed.mirrored = !passed.mirrored;
    }
}

void SkeletonAnimator::makeRoomForEvents()
{
    // An update passes each event of one clip once at most, so the list need
    // not grow in play.
    for (const auto& clip : m_clips)
    {
        if (clip && clip->m_events.size() > m_passedEvents.capacity())
        {
            m_passedEvents.reserve(clip->m_events.size());
        }
    }
}

void SkeletonAnimator::notePassedEvents(float before, float after, float step, int wraps)
{
    const auto& clip = m_clips[static_cast<size_t>(m_activeClipIndex)];
    if (!clip || clip->m_events.empty() || step == 0.0f || clip->getDuration() <= 0.0f)
    {
        return;
    }
    // Each step takes the instant it starts from and leaves the one it ends at
    // to the next, but for the edge a clip stops at.
    const bool forward = step > 0.0f;
    const bool stopsAtEdge = !m_looping
        && (forward ? after >= clip->getDuration() && before < after
                    : after <= 0.0f && before > after);
    const auto sinceBefore = [&](const ClipEvent& event)
    {
        return forward ? event.time >= before : event.time <= before;
    };
    const auto untilAfter = [&](const ClipEvent& event)
    {
        return stopsAtEdge || (forward ? event.time < after : event.time > after);
    };
    const auto noteEach = [&](const auto& passed)
    {
        const std::size_t count = clip->m_events.size();
        for (std::size_t i = 0; i < count; ++i)
        {
            const ClipEvent& event = clip->m_events[forward ? i : count - 1 - i];
            if (passed(event))
            {
                m_passedEvents.push_back({clip, &event, false});
                s_anyEventPassed.store(true, std::memory_order_relaxed);
            }
        }
    };
    if (wraps == 0)
    {
        noteEach([&](const ClipEvent& event) { return sinceBefore(event) && untilAfter(event); });
        return;
    }
    // The rest of this round first, then what the rounds after it add.
    noteEach(sinceBefore);
    noteEach([&](const ClipEvent& event)
    {
        return !sinceBefore(event) && (untilAfter(event) || std::abs(wraps) > 1);
    });
}

float SkeletonAnimator::getClipTravelSpeed() const
{
    const auto& clip = getClip(m_activeClipIndex);
    if (!clip || clip->getDuration() <= 0.0f)
    {
        return 0.0f;
    }
    for (const auto& channel : clip->m_channels)
    {
        if (channel.jointIndex == m_rootMotionBone && !channel.timestamps.empty()
            && channel.targetPath == AnimTargetPath::TRANSLATION)
        {
            const glm::vec3 travel =
                jointsToEntity()
                * (sampleVec3(channel, clip->getDuration()) - sampleVec3(channel, 0.0f));
            return std::hypot(travel.x, travel.z) / clip->getDuration() * std::abs(m_speed);
        }
    }
    return 0.0f;
}

void SkeletonAnimator::updateInEditor(float /*deltaTime*/)
{
    const bool hasPose = m_skeleton && m_activeClipIndex >= 0;
    const bool bends = hasPose && findWorkingIk() != nullptr;
    // A scene file gives the animator its pose before the mesh is there.
    if (!bends && !m_ikHeld && !hasMeshTurned())
    {
        // The pose is still, so last frame's equals this one's: the previous-
        // pose getters return the current pose while this is false.
        m_prevPoseValid = false;
        return;
    }
    // Once more after the IK is gone, to straighten up.
    keepPreviousPose();
    if (hasPose)
    {
        poseAgain();
    }
    seedPreviousPose();
    m_ikHeld = bends;
}

bool SkeletonAnimator::hasMeshTurned() const
{
    return m_skeleton && m_activeClipIndex >= 0 && m_rootMotionMode != RootMotionMode::IGNORE
        && jointsToEntity() != m_rootMotionSpace;
}

void SkeletonAnimator::poseAgain()
{
    // From the clip's own pose, or a part weight would bend further each time.
    resetToBindPose();
    sampleHeldPose();
    applyIk();
}

void SkeletonAnimator::applyPose()
{
    if (!m_skeleton && m_clips.empty())
    {
        return;
    }
    initializeBuffers();
    if (m_activeClipIndex < 0)
    {
        restClipDrivenWeights();
        showBindPose();
        return;
    }
    sampleHeldPose();
}

void SkeletonAnimator::showBindPose()
{
    if (m_skeleton)
    {
        bindPoseInModelSpace(*m_skeleton, m_globalTransforms);
        rebuildBoneMatrices();
        ++m_poseGeneration;
    }
}

void SkeletonAnimator::sampleHeldPose()
{
    sampleActiveClip(0.0f);
    // As update() shows it, root motion taken out; the next update() starts
    // its own baseline.
    m_rootMotionInitialized = false;
    extractRootMotion(RootStep{});
    m_rootMotionInitialized = false;
    computeBoneMatrices();
}

// ---------------------------------------------------------------------------
// Root motion: a clip's step and its extraction
// ---------------------------------------------------------------------------
SkeletonAnimator::RootStep SkeletonAnimator::rootStepOf(int clipIndex, float before, float after,
                                                        int wraps) const
{
    RootStep step;
    const auto& clip = getClip(clipIndex);
    if (!clip || m_rootMotionMode == RootMotionMode::IGNORE)
    {
        return step;
    }

    const float duration = clip->getDuration();
    for (const auto& channel : clip->m_channels)
    {
        if (channel.jointIndex != m_rootMotionBone || channel.timestamps.empty())
        {
            continue;
        }
        if (channel.targetPath == AnimTargetPath::TRANSLATION)
        {
            // A loop point jumps the root back to its start pose, so each wrap
            // adds the loop's whole travel.
            const glm::vec3 loopTravel = sampleVec3(channel, duration) - sampleVec3(channel, 0.0f);
            step.travel = sampleVec3(channel, after) - sampleVec3(channel, before)
                        + loopTravel * static_cast<float>(wraps);
        }
        else if (channel.targetPath == AnimTargetPath::ROTATION)
        {
            // One loop's turn, end relative to start; a backward wrap undoes it.
            glm::quat loopTurn = sampleQuat(channel, duration)
                               * glm::inverse(sampleQuat(channel, 0.0f));
            if (wraps < 0)
            {
                loopTurn = glm::inverse(loopTurn);
            }
            glm::quat wrapTurn(1.0f, 0.0f, 0.0f, 0.0f);
            for (int i = 0; i < std::abs(wraps); ++i)
            {
                wrapTurn = loopTurn * wrapTurn;
            }
            step.turn = glm::inverse(sampleQuat(channel, before)) * wrapTurn
                      * sampleQuat(channel, after);
        }
    }
    return step;
}

glm::mat3 SkeletonAnimator::jointsToEntity() const
{
    const glm::mat3 space =
        getOwner() ? glm::mat3(jointSpaceToCharacter(*getOwner())) : glm::mat3(1.0f);
    const bool hasWayBack =
        std::abs(glm::determinant(space)) >= std::numeric_limits<float>::min();
    return hasWayBack ? space : glm::mat3(1.0f);
}

void SkeletonAnimator::extractRootMotion(const RootStep& step)
{
    m_rootMotionDeltaPos = glm::vec3(0.0f);
    m_rootMotionDeltaRot = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);

    if (m_rootMotionMode == RootMotionMode::IGNORE)
    {
        return;
    }

    m_rootMotionSpace = jointsToEntity();
    int ri = m_rootMotionBone;
    if (ri < 0 || ri >= getJointCount())
    {
        return;
    }
    size_t ridx = static_cast<size_t>(ri);
    const glm::mat3& toEntity = m_rootMotionSpace;
    const glm::mat3 toJoints = glm::inverse(toEntity);

    // The first update after a start or a seek reports no travel.
    if (m_rootMotionInitialized)
    {
        m_rootMotionDeltaPos = toEntity * step.travel;
        m_rootMotionDeltaRot = step.turn;
    }
    m_rootMotionInitialized = true;

    // Zero out the root bone's horizontal motion so the skeleton stays centered
    // Keep Y translation for vertical movement (jumps, stairs)
    const float height = (toEntity * m_localTranslations[ridx]).y;
    m_localTranslations[ridx] = toJoints * glm::vec3(0.0f, height, 0.0f);
    // Only the turn is motion. A root joint at rest need not be unrotated, and
    // its lean belongs to the pose.
    const glm::quat fromRest = m_localRotations[ridx] * glm::inverse(m_bindRotations[ridx]);
    const glm::vec3 ahead = toEntity * (fromRest * (toJoints * CHARACTER_FORWARD));
    const float heading = FeatureExtractor::headingYaw(glm::vec2(ahead.x, ahead.z));
    // Seen in a mirrored space, the same turn goes the other way round.
    const float turnBack = glm::determinant(toEntity) < 0.0f ? heading : -heading;
    const glm::vec3 up = glm::normalize(toJoints * glm::vec3(0.0f, 1.0f, 0.0f));
    m_localRotations[ridx] = glm::angleAxis(turnBack, up) * m_localRotations[ridx];
}

// ---------------------------------------------------------------------------
// initializeBuffers — allocate pose buffers and set bind pose
// ---------------------------------------------------------------------------
void SkeletonAnimator::initializeBuffers()
{
    int jc = getJointCount();
    size_t count = static_cast<size_t>(jc);
    m_localTranslations.resize(count);
    m_localRotations.resize(count);
    m_localScales.resize(count);
    m_globalTransforms.resize(count);
    m_boneMatrices.resize(count, glm::mat4(1.0f));

    // Invalidate previous-pose history so the next update re-seeds prev = current for
    // this (possibly new) skeleton — avoids a stale-skeleton prev frame on a swap.
    m_prevPoseValid = false;

    // Source buffers for crossfade
    m_sourceTranslations.resize(count);
    m_sourceRotations.resize(count);
    m_sourceScales.resize(count);

    m_bindTranslations.resize(count);
    m_bindRotations.resize(count);
    m_bindScales.resize(count);
    for (size_t i = 0; i < count; ++i)
    {
        // quat_cast of a scaled or reflected matrix is not its rotation.
        decomposeJointTransform(m_skeleton->m_joints[i].localBindTransform,
                                m_bindTranslations[i], m_bindRotations[i], m_bindScales[i]);
    }
    resetToBindPose();
}

void SkeletonAnimator::resetToBindPose()
{
    m_localTranslations = m_bindTranslations;
    m_localRotations = m_bindRotations;
    m_localScales = m_bindScales;
}

// ---------------------------------------------------------------------------
// computeBoneMatrices
//
// AUDIT A1 — iterate Skeleton::m_updateOrder (DFS pre-order) so a parent's
// global transform is always written before any child reads it. Falls back
// to storage order when m_updateOrder is empty (skeleton constructed by
// hand without buildUpdateOrder() — debug assert flags it).
// ---------------------------------------------------------------------------
void SkeletonAnimator::computeBoneMatrices()
{
    if (!m_skeleton)
    {
        return;  // the clips move blend shapes only
    }
    const int jointCount = m_skeleton->getJointCount();
    const auto& updateOrder = m_skeleton->m_updateOrder;
    const bool useOrder = static_cast<int>(updateOrder.size()) == jointCount;
    assert(useOrder || updateOrder.empty());

    for (int step = 0; step < jointCount; ++step)
    {
        const int i = useOrder ? updateOrder[static_cast<size_t>(step)] : step;
        const size_t idx = static_cast<size_t>(i);

        // Build local transform from T * R * S
        glm::mat4 local = glm::translate(glm::mat4(1.0f), m_localTranslations[idx])
                        * glm::mat4_cast(m_localRotations[idx])
                        * glm::scale(glm::mat4(1.0f), m_localScales[idx]);

        // Compute global transform: parent's global * local
        int parentIdx = m_skeleton->m_joints[idx].parentIndex;
        if (parentIdx >= 0)
        {
            m_globalTransforms[idx] = m_globalTransforms[static_cast<size_t>(parentIdx)] * local;
        }
        else
        {
            m_globalTransforms[idx] = local;
        }

        // Final bone matrix: global * inverse bind
        m_boneMatrices[idx] = m_globalTransforms[idx]
                            * m_skeleton->m_joints[idx].inverseBindMatrix;
    }
    ++m_poseGeneration;
}

// ---------------------------------------------------------------------------
// clone
// ---------------------------------------------------------------------------
std::unique_ptr<Component> SkeletonAnimator::clone() const
{
    auto copy = std::make_unique<SkeletonAnimator>();
    copy->m_addedForWeights = m_addedForWeights;
    copy->m_modelPath = m_modelPath;
    copy->m_missingClip = m_missingClip;
    copy->m_skeleton = m_skeleton;
    copy->m_clips = m_clips;
    copy->makeRoomForEvents();
    copy->m_activeClipIndex = m_activeClipIndex;
    copy->m_currentTime = 0.0f;  // Reset playback for cloned entity
    copy->m_speed = m_speed;
    copy->m_looping = m_looping;
    copy->m_paused = false;
    copy->m_playing = m_playing;
    copy->m_rootMotionMode = m_rootMotionMode;
    copy->m_rootMotionBone = m_rootMotionBone;
    copy->setEnabled(isEnabled());
    copy->m_atClipStart = m_playing;
    copy->goToClipStart();

    copy->applyPose();  // a copy made in Edit mode is not updated

    return copy;
}

// ---------------------------------------------------------------------------
// Model and playback settings (3D_E-1425)
// ---------------------------------------------------------------------------
void SkeletonAnimator::setModel(std::string assetPath, std::shared_ptr<Skeleton> skeleton,
                                std::vector<std::shared_ptr<AnimationClip>> clips)
{
    stop();
    m_modelPath = std::move(assetPath);
    m_clips.clear();
    for (auto& clip : clips)
    {
        addClip(std::move(clip));
    }
    setSkeleton(std::move(skeleton));
}

int SkeletonAnimator::findClip(const std::string& name, int index) const
{
    const int count = static_cast<int>(m_clips.size());
    if (index >= 0 && index < count && m_clips[static_cast<size_t>(index)]->getName() == name)
    {
        return index;
    }
    for (int i = 0; i < count; ++i)
    {
        if (m_clips[static_cast<size_t>(i)]->getName() == name)
        {
            return i;
        }
    }
    return -1;
}

AnimatorPlayback SkeletonAnimator::getPlayback() const
{
    AnimatorPlayback playback;
    if (m_missingClip)
    {
        playback = *m_missingClip;
    }
    else
    {
        if (m_activeClipIndex >= 0)
        {
            playback.clip = m_clips[static_cast<size_t>(m_activeClipIndex)]->getName();
            playback.clipIndex = m_activeClipIndex;
        }
        // 0 stands for the start, whichever end the clip starts at.
        playback.time = m_atClipStart ? 0.0f : m_currentTime;
        playback.playing = m_playing;
        playback.paused = m_paused;
    }
    playback.speed = m_speed;
    playback.looping = m_looping;
    playback.rootMotionMode = m_rootMotionMode;
    playback.rootMotionBone = m_rootMotionBone;
    return playback;
}

void SkeletonAnimator::setPlayback(const AnimatorPlayback& playback)
{
    // The old clip's shapes are not this one's; what drives a face sizes the
    // list again.
    for (MorphSet& set : m_morphSets)
    {
        set.weights.clear();
        set.previous.clear();
        set.clipRest.clear();
    }
    resumePlayback(playback);
}

void SkeletonAnimator::resumePlayback(const AnimatorPlayback& playback)
{
    stop();
    m_speed = playback.speed;
    m_looping = playback.looping;
    m_paused = playback.paused;
    m_rootMotionMode = playback.rootMotionMode;
    m_rootMotionBone = playback.rootMotionBone;

    if (!playback.clip.empty())
    {
        const int index = findClip(playback.clip, playback.clipIndex);
        if (index < 0)
        {
            m_missingClip = playback;
        }
        else
        {
            m_activeClipIndex = index;
            m_currentTime = playback.time;
            m_passedClipEnd = false;
            m_playing = playback.playing;
            m_atClipStart = m_playing && m_currentTime == 0.0f;
            goToClipStart();
            noteStoppedAtEdge();
        }
    }
    applyPose();
}

// ---------------------------------------------------------------------------
// setSkeleton
// ---------------------------------------------------------------------------
void SkeletonAnimator::setSkeleton(std::shared_ptr<Skeleton> skeleton)
{
    m_skeleton = std::move(skeleton);

    if (m_skeleton)
    {
        initializeBuffers();
        showBindPose();
    }
    else
    {
        m_localTranslations.clear();
        m_localRotations.clear();
        m_localScales.clear();
        m_globalTransforms.clear();
        m_boneMatrices.clear();
        m_sourceTranslations.clear();
        m_sourceRotations.clear();
        m_sourceScales.clear();
        m_bindTranslations.clear();
        m_bindRotations.clear();
        m_bindScales.clear();
    }
}

const std::shared_ptr<Skeleton>& SkeletonAnimator::getSkeleton() const
{
    return m_skeleton;
}

// ---------------------------------------------------------------------------
// Clip management
// ---------------------------------------------------------------------------
void SkeletonAnimator::addClip(std::shared_ptr<AnimationClip> clip)
{
    if (!clip)
    {
        return;  // every later lookup by name dereferences the clip
    }
    m_clips.push_back(std::move(clip));
    makeRoomForEvents();
}

int SkeletonAnimator::getClipCount() const
{
    return static_cast<int>(m_clips.size());
}

const std::shared_ptr<AnimationClip>& SkeletonAnimator::getClip(int index) const
{
    static const std::shared_ptr<AnimationClip> s_null;
    if (index < 0 || index >= static_cast<int>(m_clips.size()))
    {
        return s_null;
    }
    return m_clips[static_cast<size_t>(index)];
}

// ---------------------------------------------------------------------------
// Playback control (instant switch)
// ---------------------------------------------------------------------------
void SkeletonAnimator::play(const std::string& clipName)
{
    for (int i = 0; i < static_cast<int>(m_clips.size()); ++i)
    {
        if (m_clips[static_cast<size_t>(i)]->getName() == clipName)
        {
            playIndex(i);
            return;
        }
    }
}

void SkeletonAnimator::playIndex(int index)
{
    if (index < 0 || index >= static_cast<int>(m_clips.size()))
    {
        return;
    }
    m_missingClip.reset();
    m_activeClipIndex = index;
    m_atClipStart = true;
    goToClipStart();
    m_passedClipEnd = false;
    m_playing = true;
    m_stoppedAtClipEdge = false;
    m_paused = false;
    m_crossfading = false;
    m_rootMotionInitialized = false;
}

void SkeletonAnimator::stop()
{
    m_passedEvents.clear();
    m_missingClip.reset();
    m_playing = false;
    m_stoppedAtClipEdge = false;
    m_atClipStart = false;
    m_currentTime = 0.0f;
    m_passedClipEnd = false;
    m_activeClipIndex = -1;
    m_crossfading = false;
    m_rootMotionInitialized = false;
}

void SkeletonAnimator::setPaused(bool paused)
{
    m_paused = paused;
}

bool SkeletonAnimator::isPaused() const
{
    return m_paused;
}

void SkeletonAnimator::setLooping(bool loop)
{
    m_looping = loop;
    goToClipStart();
}

bool SkeletonAnimator::isLooping() const
{
    return m_looping;
}

void SkeletonAnimator::setSpeed(float speed)
{
    m_speed = speed;
    goToClipStart();
    const bool leavesEdge = m_currentTime <= 0.0f ? speed > 0.0f : speed < 0.0f;
    if (m_stoppedAtClipEdge && leavesEdge)
    {
        m_playing = true;
        m_stoppedAtClipEdge = false;
    }
}

float SkeletonAnimator::getSpeed() const
{
    return m_speed;
}

bool SkeletonAnimator::isPlaying() const
{
    return m_playing;
}

float SkeletonAnimator::getCurrentTime() const
{
    return m_currentTime;
}

void SkeletonAnimator::setCurrentTime(float time)
{
    m_currentTime = time;
    m_atClipStart = false;
    noteStoppedAtEdge();
    m_passedClipEnd = false;
    m_rootMotionInitialized = false;
}

bool SkeletonAnimator::isAtEndOfOneShot() const
{
    const auto& clip = getClip(m_activeClipIndex);
    return clip && !m_looping
        && (m_speed < 0.0f ? m_currentTime <= 0.0f : m_currentTime >= clip->getDuration());
}

bool SkeletonAnimator::isRoundDone(float before, float step) const
{
    const auto& clip = getClip(m_activeClipIndex);
    const float duration = clip ? clip->getDuration() : 0.0f;
    if (!m_looping || duration <= 0.0f)
    {
        return false;
    }
    if (step >= 0.0f)
    {
        return before + step >= duration;
    }
    // Backward, a round goes from the clip's end to its start, and time 0 is
    // both: a step from there begins a round.
    return (before > 0.0f ? before : duration) + step <= 0.0f;
}

float SkeletonAnimator::getClipProgress() const
{
    const auto& clip = getClip(m_activeClipIndex);
    if (!clip || clip->getDuration() <= 0.0f)
    {
        return 1.0f;
    }
    const float place = m_currentTime / clip->getDuration();
    if (m_speed >= 0.0f)
    {
        return place;
    }
    return m_looping && place <= 0.0f ? 0.0f : 1.0f - place;
}

void SkeletonAnimator::noteStoppedAtEdge()
{
    // A clip without length has one time only, so no speed leads away from it.
    m_stoppedAtClipEdge =
        !m_playing && isAtEndOfOneShot() && getClip(m_activeClipIndex)->getDuration() > 0.0f;
}

void SkeletonAnimator::goToClipStart()
{
    if (m_atClipStart)
    {
        const bool startsAtEnd = m_speed < 0.0f && !m_looping;
        m_currentTime = startsAtEnd ? getClip(m_activeClipIndex)->getDuration() : 0.0f;
    }
}

int SkeletonAnimator::getActiveClipIndex() const
{
    return m_activeClipIndex;
}

// ---------------------------------------------------------------------------
// Crossfade blending
// ---------------------------------------------------------------------------
void SkeletonAnimator::crossfadeTo(const std::string& clipName, float duration)
{
    for (int i = 0; i < static_cast<int>(m_clips.size()); ++i)
    {
        if (m_clips[static_cast<size_t>(i)]->getName() == clipName)
        {
            crossfadeToIndex(i, duration);
            return;
        }
    }
}

void SkeletonAnimator::crossfadeToIndex(int index, float duration)
{
    if (index < 0 || index >= static_cast<int>(m_clips.size()))
    {
        return;
    }

    if (duration <= 0.0f)
    {
        // Instant switch
        playIndex(index);
        return;
    }

    // The weights the outgoing clip does not drive are blended from here too.
    for (MorphSet& set : m_morphSets)
    {
        set.source = set.weights;
    }
    if (m_crossfading || (m_activeClipIndex >= 0 && !m_playing))
    {
        // Mid-fade, or a clip that has ended: fade from the pose that shows
        m_sourceTranslations = m_localTranslations;
        m_sourceRotations = m_localRotations;
        m_sourceScales = m_localScales;
        m_sourceClipIndex = -1;  // Frozen pose
    }
    else if (m_activeClipIndex >= 0)
    {
        // Normal: current clip becomes source
        m_sourceTranslations = m_localTranslations;
        m_sourceRotations = m_localRotations;
        m_sourceScales = m_localScales;
        m_sourceClipIndex = m_activeClipIndex;
        m_sourceTime = m_currentTime;
        m_sourceSpeed = m_speed;
        m_sourceLooping = m_looping;
    }
    else
    {
        // Not playing anything — just start the new clip
        playIndex(index);
        return;
    }

    m_activeClipIndex = index;
    m_atClipStart = true;
    goToClipStart();
    m_passedClipEnd = false;
    m_crossfading = true;
    m_crossfadeTime = 0.0f;
    m_crossfadeDuration = duration;
    m_playing = true;
    m_stoppedAtClipEdge = false;
    m_paused = false;
}

bool SkeletonAnimator::isCrossfading() const
{
    return m_crossfading;
}

// ---------------------------------------------------------------------------
// Root motion
// ---------------------------------------------------------------------------
void SkeletonAnimator::setRootMotionMode(RootMotionMode mode)
{
    m_rootMotionMode = mode;
    m_rootMotionInitialized = false;
}

RootMotionMode SkeletonAnimator::getRootMotionMode() const
{
    return m_rootMotionMode;
}

void SkeletonAnimator::setRootMotionBone(int jointIndex)
{
    m_rootMotionBone = jointIndex;
    m_rootMotionInitialized = false;
}

glm::vec3 SkeletonAnimator::getRootMotionDeltaPosition() const
{
    return m_rootMotionDeltaPos;
}

glm::quat SkeletonAnimator::getRootMotionDeltaRotation() const
{
    return m_rootMotionDeltaRot;
}

// ---------------------------------------------------------------------------
// Output
// ---------------------------------------------------------------------------
const std::vector<glm::mat4>& SkeletonAnimator::getBoneMatrices() const
{
    return m_boneMatrices;
}

void SkeletonAnimator::setJointGlobalTransforms(const std::vector<glm::mat4>& globals)
{
    if (!m_skeleton || globals.size() != m_globalTransforms.size()
        || globals.size() != m_skeleton->m_joints.size())
    {
        return;
    }
    m_globalTransforms = globals;
    rebuildBoneMatrices();
}

void SkeletonAnimator::rebuildBoneMatrices()
{
    for (size_t i = 0; i < m_globalTransforms.size(); ++i)
    {
        m_boneMatrices[i] = m_globalTransforms[i] * m_skeleton->m_joints[i].inverseBindMatrix;
    }
}

const std::vector<glm::mat4>& SkeletonAnimator::getPrevBoneMatrices() const
{
    // Before the first update seeds it, prev mirrors current ⇒ zero motion.
    return m_prevPoseValid ? m_prevBoneMatrices : m_boneMatrices;
}

bool SkeletonAnimator::hasBones() const
{
    // Deliberately NOT gated on m_playing: a finished one-shot clip holds a
    // valid final pose, and scene.cpp gates RenderItem::boneMatrices on this,
    // so gating on playback snapped skinned meshes back to bind pose the
    // moment a non-looping clip ended (3D_E-0634).
    return m_skeleton && !m_boneMatrices.empty();
}

// ---------------------------------------------------------------------------
// Morph Targets
// ---------------------------------------------------------------------------
const std::vector<float>& SkeletonAnimator::getMorphWeights(std::uint64_t morphSet) const
{
    const MorphSet* set = findMorphSet(morphSet);
    return set ? set->weights : NO_WEIGHTS;
}

const std::vector<float>& SkeletonAnimator::getPrevMorphWeights(std::uint64_t morphSet) const
{
    const MorphSet* set = findMorphSet(morphSet);
    return !set ? NO_WEIGHTS : m_prevPoseValid ? set->previous : set->weights;
}

const SkeletonAnimator::MorphSet* SkeletonAnimator::findMorphSet(std::uint64_t morphSet) const
{
    for (const MorphSet& set : m_morphSets)
    {
        if (set.id == morphSet)
        {
            return &set;
        }
    }
    return nullptr;
}

void SkeletonAnimator::setMorphWeight(int index, float weight, std::uint64_t morphSet)
{
    for (MorphSet& set : m_morphSets)
    {
        if (set.id == morphSet && index >= 0 && index < static_cast<int>(set.weights.size()))
        {
            set.weights[static_cast<size_t>(index)] = weight;
        }
    }
}

void SkeletonAnimator::setMorphTargetCount(int count, std::uint64_t morphSet)
{
    if (count > 0)
    {
        MorphSet& set = morphSetAt(morphSet);
        set.weights.resize(static_cast<size_t>(count), 0.0f);
        // The renderer reads as many previous weights as current ones.
        set.previous.resize(static_cast<size_t>(count), 0.0f);
    }
}

} // namespace Vestige
