// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file motion_database.cpp
/// @brief Motion matching database implementation.

#include "animation/motion_database.h"
#include "animation/inertialization.h"
#include "animation/animation_sampler.h"
#include "core/logger.h"

#include <glm/gtc/constants.hpp>
#include <glm/gtc/type_ptr.hpp>

#include <algorithm>
#include <cmath>

namespace Vestige
{

namespace
{

const glm::vec3 UP(0.0f, 1.0f, 0.0f);

glm::vec3 turnedBy(float yaw, const glm::vec3& v)
{
    return glm::angleAxis(yaw, UP) * v;
}

/// Buffers samplePose() reuses from one sample to the next.
struct SampleBuffers
{
    std::vector<glm::vec3> translations;
    std::vector<glm::quat> rotations;
    std::vector<glm::vec3> scales;
    std::vector<glm::mat4> globals;
};

/// Samples a clip's model-space pose at a time; velocities are left at zero.
void samplePose(const AnimationClip& clip, const Skeleton& skeleton, float time,
                SampleBuffers& buffers, SkeletonPose& pose)
{
    const size_t count = skeleton.m_joints.size();
    pose.positions.resize(count);
    pose.rotations.resize(count);
    pose.velocities.assign(count, glm::vec3(0.0f));
    pose.angularVelocities.assign(count, glm::vec3(0.0f));
    buffers.translations.resize(count);
    buffers.rotations.resize(count);
    buffers.scales.resize(count);
    buffers.globals.resize(count);

    for (size_t j = 0; j < count; ++j)
    {
        decomposeJointTransform(skeleton.m_joints[j].localBindTransform, buffers.translations[j],
                                buffers.rotations[j], buffers.scales[j]);
    }
    for (const auto& channel : clip.m_channels)
    {
        // No keyframes: the joint keeps its bind pose (see
        // SkeletonAnimator's sampling loop).
        if (channel.jointIndex < 0 || static_cast<size_t>(channel.jointIndex) >= count
            || channel.timestamps.empty())
        {
            continue;
        }
        const size_t j = static_cast<size_t>(channel.jointIndex);
        switch (channel.targetPath)
        {
            case AnimTargetPath::TRANSLATION:
                buffers.translations[j] = sampleVec3(channel, time);
                break;
            case AnimTargetPath::ROTATION:
                buffers.rotations[j] = sampleQuat(channel, time);
                break;
            case AnimTargetPath::SCALE:
                buffers.scales[j] = sampleVec3(channel, time);
                break;
            default:
                break;
        }
    }

    // Parents before children, as SkeletonAnimator::computeBoneMatrices
    // walks them: storage order need not put a parent first.
    const auto& updateOrder = skeleton.m_updateOrder;
    const bool useOrder = updateOrder.size() == count;
    for (size_t step = 0; step < count; ++step)
    {
        const size_t j = useOrder ? static_cast<size_t>(updateOrder[step]) : step;
        glm::mat4 local = glm::mat4_cast(buffers.rotations[j]);
        local[0] *= buffers.scales[j].x;
        local[1] *= buffers.scales[j].y;
        local[2] *= buffers.scales[j].z;
        local[3] = glm::vec4(buffers.translations[j], 1.0f);

        const int parent = skeleton.m_joints[j].parentIndex;
        buffers.globals[j] = parent >= 0
            ? buffers.globals[static_cast<size_t>(parent)] * local : local;
        pose.positions[j] = glm::vec3(buffers.globals[j][3]);
        pose.rotations[j] = jointRotation(buffers.globals[j]);
    }
}

/// False when a joint's model-space matrix, from samplePose(), has a number that
/// is not finite or absurdly large. Usable keys can still multiply to one.
bool isUsablePose(const std::vector<glm::mat4>& globals)
{
    static constexpr float LARGEST = 1.0e6f;
    return std::all_of(globals.begin(), globals.end(), [](const glm::mat4& joint)
    {
        const float* const numbers = glm::value_ptr(joint);
        return std::all_of(numbers, numbers + 16,
                           [](float value) { return std::abs(value) <= LARGEST; });  // NaN is not
    });
}

/// How far the farthest joint is from the first one: about a metre for a person
/// whose model is in metres.
float reachOf(const SkeletonPose& pose)
{
    float reach = 0.0f;
    for (const glm::vec3& position : pose.positions)
    {
        reach = std::max(reach, glm::distance(position, pose.positions[0]));
    }
    return reach > 1.0e-4f ? reach : 1.0f;
}

/// The root joint's rotation in the bind pose.
glm::quat rootRestOf(const Skeleton& skeleton)
{
    return skeleton.m_joints.empty() ? glm::quat(1.0f, 0.0f, 0.0f, 0.0f)
                                     : jointRotation(skeleton.m_joints.front().localBindTransform);
}

} // namespace

void MotionDatabase::build(const FeatureSchema& schema,
                           const std::vector<AnimClipEntry>& clips,
                           const Skeleton& skeleton,
                           float sampleRate,
                           const std::vector<std::pair<int, int>>& mirrorPairs)
{
    m_schema = schema;
    m_numFeatures = schema.getDimensionCount();
    m_sampleRate = sampleRate;
    m_built = false;

    m_features.clear();
    m_frameInfo.clear();
    m_poses.clear();
    m_mirrorPairs.clear();
    m_spans.assign(clips.size(), ClipSpan{});
    m_plainFrameCount = 0;
    m_rootRest = rootRestOf(skeleton);
    SampleBuffers buffers;
    SkeletonPose bind;
    samplePose(AnimationClip{}, skeleton, 0.0f, buffers, bind);  // no channels: the bind pose
    m_bindRotations = std::move(bind.rotations);
    m_mirrorTurns.clear();

    if (m_numFeatures <= 0 || clips.empty())
    {
        Logger::warning("MotionDatabase::build — empty schema or no clips");
        return;
    }

    // Sample all clips at the given rate
    const int frameLimit = mirrorPairs.empty() ? MAX_FRAMES : MAX_FRAMES / 2;
    for (int i = 0; i < static_cast<int>(clips.size()); ++i)
    {
        sampleClip(i, clips[static_cast<size_t>(i)], skeleton, sampleRate, frameLimit);
    }

    if (m_poses.empty())
    {
        Logger::warning("MotionDatabase::build — no frames extracted");
        return;
    }

    m_plainFrameCount = getFrameCount();

    // Mirror before the feature pass, so features, normalisation and the
    // search index are made once, over every frame.
    if (!mirrorPairs.empty())
    {
        appendMirroredFrames(mirrorPairs);
    }
    buildFeaturesAndIndex();

    m_built = true;
    Logger::info("MotionDatabase built: " + std::to_string(getFrameCount())
                 + " frames, " + std::to_string(m_numFeatures) + " features");
}

void MotionDatabase::buildFeaturesAndIndex()
{
    extractFeatures();

    const int numFrames = getFrameCount();
    const size_t stride = static_cast<size_t>(m_numFeatures);
    m_normalizer.compute(m_features.data(), numFrames, m_numFeatures);

    // Rows are normalised, then scaled by sqrt(weight), so a squared
    // distance between rows is the weighted cost.
    const std::vector<float> weights = m_schema.getWeights();
    m_sqrtWeights.resize(weights.size());
    for (size_t d = 0; d < weights.size(); ++d)
    {
        m_sqrtWeights[d] = std::sqrt(weights[d]);
    }
    for (int f = 0; f < numFrames; ++f)
    {
        float* row = &m_features[static_cast<size_t>(f) * stride];
        m_normalizer.normalize(row, m_numFeatures);
        for (size_t d = 0; d < stride; ++d)
        {
            row[d] *= m_sqrtWeights[d];
        }
    }

    // NO_ENTRY frames are excluded on every path: the tree only filters when
    // its mask is non-zero, so an unmasked search uses RESERVED_ANY_FRAME,
    // which NO_ENTRY frames lack.
    m_searchTags.resize(static_cast<size_t>(numFrames));
    m_searchTagsAny.resize(static_cast<size_t>(numFrames));
    for (size_t i = 0; i < m_frameInfo.size(); ++i)
    {
        const uint32_t tags = m_frameInfo[i].tags;
        const bool enterable = (tags & MotionTags::NO_ENTRY) == 0;
        m_searchTags[i] = enterable ? tags : 0u;
        m_searchTagsAny[i] = enterable ? (tags | MotionTags::RESERVED_ANY_FRAME) : 0u;
    }

    m_kdTree.build(m_features.data(), numFrames, m_numFeatures);
}

void MotionDatabase::sampleClip(int clipIdx, const AnimClipEntry& entry,
                                const Skeleton& skeleton, float sampleRate, int frameLimit)
{
    if (!entry.clip || skeleton.m_joints.empty())
        return;

    const AnimationClip& clip = *entry.clip;
    const float duration = clip.getDuration();
    if (duration <= 0.0f || sampleRate <= 0.0f)
        return;

    const size_t first = m_poses.size();
    const auto leaveOut = [&](const char* why)
    {
        Logger::warning("MotionDatabase: clip \"" + clip.getName() + "\" is left out: " + why);
        m_poses.resize(first);
        m_frameInfo.resize(first);
    };
    // Counted before anything is sampled. A NaN length passes neither test.
    const double frames = std::ceil(static_cast<double>(duration) * static_cast<double>(sampleRate));
    if (!(duration <= MAX_CLIP_SECONDS))
    {
        leaveOut("it is longer than 10 minutes");
        return;
    }
    if (!(static_cast<double>(first) + frames <= static_cast<double>(frameLimit)))
    {
        leaveOut("the database is full");
        return;
    }
    const char* const badKey = "a key holds a number that no pose can have";
    if (!std::all_of(clip.m_channels.begin(), clip.m_channels.end(),
                     [](const AnimationChannel& channel) { return channel.hasUsableKeys(); }))
    {
        leaveOut(badKey);
        return;
    }
    // One leap would set the scale all speeds are compared on.
    const char* const tooFast = "its first joint moves faster than any character";

    const float dt = 1.0f / sampleRate;
    SampleBuffers buffers;
    float fastest = 0.0f;  // of the first joint, in the model's units per second
    for (int i = 0; static_cast<float>(i) * dt < duration; ++i)
    {
        const float time = static_cast<float>(i) * dt;
        SkeletonPose pose;
        samplePose(clip, skeleton, time, buffers, pose);
        if (!isUsablePose(buffers.globals))
        {
            leaveOut(badKey);
            return;
        }
        if (i == 0)
        {
            fastest = MAX_ROOT_SPEED * reachOf(pose);
        }
        else if (glm::distance(pose.positions[0], m_poses.back().positions[0]) > fastest * dt)
        {
            leaveOut(tooFast);
            return;
        }

        // Velocities by finite difference
        if (i > 0)
        {
            const SkeletonPose& previous = m_poses.back();
            for (size_t j = 0; j < pose.positions.size(); ++j)
            {
                pose.velocities[j] = (pose.positions[j] - previous.positions[j]) / dt;
                pose.angularVelocities[j] = Inertialization::toRotationVector(
                    pose.rotations[j] * glm::inverse(previous.rotations[j])) / dt;
            }
        }
        m_poses.push_back(std::move(pose));

        FrameInfo info;
        info.clipIndex = clipIdx;
        info.clipTime = time;
        info.tags = entry.defaultTags;
        m_frameInfo.push_back(info);
    }

    SkeletonPose end;
    samplePose(clip, skeleton, duration, buffers, end);
    if (!isUsablePose(buffers.globals))
    {
        leaveOut(badKey);
        return;
    }
    // The rest after the last frame can be too short to measure a speed by.
    const float rest = std::max(duration - m_frameInfo.back().clipTime, 1.0e-3f);
    if (glm::distance(end.positions[0], m_poses.back().positions[0]) > fastest * rest)
    {
        leaveOut(tooFast);
        return;
    }

    // Nothing comes before the first frame, so it moves as it is about to.
    if (m_poses.size() > first + 1)
    {
        m_poses[first].velocities = m_poses[first + 1].velocities;
        m_poses[first].angularVelocities = m_poses[first + 1].angularVelocities;
    }

    ClipSpan& span = m_spans[static_cast<size_t>(clipIdx)];
    span.firstFrame = static_cast<int>(first);
    span.frameCount = static_cast<int>(m_poses.size() - first);
    span.duration = duration;
    span.loops = entry.loops;
    span.startRoot = m_poses[first].positions[0];
    span.endRoot = end.positions[0];
    span.loopTurn = rootHeading(end.rotations[0]) - rootHeading(m_poses[first].rotations[0]);
    findGait(span);
}

bool MotionDatabase::isSeamlessLoop(const AnimationClip& clip, const Skeleton& skeleton)
{
    if (clip.getDuration() <= 0.0f || skeleton.m_joints.empty())
    {
        return false;
    }
    // Only the rest rotation is needed to take the travel and turn out.
    MotionDatabase frame;
    frame.m_rootRest = rootRestOf(skeleton);
    SampleBuffers buffers;
    SkeletonPose start;
    SkeletonPose end;
    samplePose(clip, skeleton, 0.0f, buffers, start);
    samplePose(clip, skeleton, clip.getDuration(), buffers, end);
    frame.makeRootRelative(start);
    frame.makeRootRelative(end);

    float size = 0.0f;  // the pose's reach from its root
    float gap = 0.0f;
    for (size_t j = 0; j < start.positions.size(); ++j)
    {
        size = std::max(size, glm::length(start.positions[j] - start.positions[0]));
        gap = std::max(gap, glm::length(start.positions[j] - end.positions[j]));
        // A joint turned on the spot moves no other joint when nothing hangs from it.
        const glm::vec3 turn = Inertialization::toRotationVector(
            end.rotations[j] * glm::inverse(start.rotations[j]));
        if (glm::length(turn) > glm::radians(5.0f))
        {
            return false;
        }
    }
    return gap <= 0.02f * size + 1e-4f;
}

float MotionDatabase::rootHeading(const glm::quat& rootRotation) const
{
    return FeatureExtractor::headingFrom(m_rootRest, rootRotation);
}

void MotionDatabase::makeRootRelative(SkeletonPose& pose) const
{
    if (pose.positions.empty() || pose.rotations.empty())
    {
        return;
    }
    const glm::vec3 root(pose.positions[0].x, 0.0f, pose.positions[0].z);
    const glm::quat unturn = glm::angleAxis(-rootHeading(pose.rotations[0]), UP);
    const glm::vec3 rootVelocity = pose.velocities.empty()
        ? glm::vec3(0.0f) : glm::vec3(pose.velocities[0].x, 0.0f, pose.velocities[0].z);
    const glm::vec3 turnRate = pose.angularVelocities.empty()
        ? glm::vec3(0.0f) : glm::vec3(0.0f, pose.angularVelocities[0].y, 0.0f);
    for (size_t j = 0; j < pose.velocities.size() && j < pose.positions.size(); ++j)
    {
        const glm::vec3 carried = rootVelocity + glm::cross(turnRate, pose.positions[j] - root);
        pose.velocities[j] = unturn * (pose.velocities[j] - carried);
    }
    for (glm::vec3& angular : pose.angularVelocities)
    {
        angular = unturn * (angular - turnRate);
    }
    for (glm::vec3& position : pose.positions)
    {
        position = unturn * (position - root);
    }
    for (glm::quat& rotation : pose.rotations)
    {
        rotation = unturn * rotation;
    }
}

void MotionDatabase::findGait(ClipSpan& span) const
{
    // Every step sways and twists the root. Left in the look-ahead that would
    // outweigh the wish: the search would go back, again and again, to the
    // moment of the step where the sway comes to nothing, and the feet would
    // never pass it. A longer loop is more than one gait, and keeps its path.
    constexpr float LONGEST_GAIT = 2.5f;                  // seconds
    constexpr float MOST_TURN = 0.75f * glm::pi<float>(); // per round; near a circle nothing is left to go by
    const float turn = std::remainder(span.loopTurn, 2.0f * glm::pi<float>());
    if (!span.loops || span.frameCount <= 0 || span.duration > LONGEST_GAIT
        || std::abs(turn) > MOST_TURN)
    {
        return;
    }
    const auto headingAt = [&](int index)
    {
        return rootHeading(m_poses[static_cast<size_t>(span.firstFrame + index)].rotations[0]);
    };
    const float first = headingAt(0);
    float twist = 0.0f;  // the mean of what the heading differs from an even turn
    for (int i = 0; i < span.frameCount; ++i)
    {
        const float time = m_frameInfo[static_cast<size_t>(span.firstFrame + i)].clipTime;
        twist += std::remainder(headingAt(i) - first - turn * time / span.duration,
                                2.0f * glm::pi<float>()) / static_cast<float>(span.frameCount);
    }

    // The way round the arc from the loop's start to its end.
    const float half = 0.5f * turn;
    const float chord = std::abs(half) > 1e-4f ? std::sin(half) / half : 1.0f;
    glm::vec3 travel = span.endRoot - span.startRoot;
    travel.y = 0.0f;
    span.gaitVelocity = turnedBy(-(first + twist + half), travel) / (span.duration * chord);
    span.gaitTurnRate = turn / span.duration;
    span.isGait = true;
}

void MotionDatabase::lookAhead(int frame, float seconds, glm::vec3& outTravel, float& outTurn) const
{
    const FrameInfo& info = m_frameInfo[static_cast<size_t>(frame)];
    const ClipSpan& span = m_spans[static_cast<size_t>(info.clipIndex)];
    if (span.isGait)
    {
        const float side = info.mirrored ? -1.0f : 1.0f;
        outTurn = side * span.gaitTurnRate * seconds;
        const float half = 0.5f * outTurn;
        const float chord = std::abs(half) > 1e-4f ? std::sin(half) / half : 1.0f;
        const glm::vec3 velocity(side * span.gaitVelocity.x, 0.0f, span.gaitVelocity.z);
        outTravel = turnedBy(half, velocity) * (seconds * chord);
        return;
    }
    const SkeletonPose& pose = m_poses[static_cast<size_t>(frame)];
    const float heading = rootHeading(pose.rotations[0]);
    glm::vec3 position(0.0f);
    float futureHeading = 0.0f;
    rootAhead(frame, seconds, position, futureHeading);
    outTravel = turnedBy(-heading, position - pose.positions[0]);
    outTurn = futureHeading - heading;
}

void MotionDatabase::rootAhead(int frame, float seconds, glm::vec3& outPosition,
                               float& outHeading) const
{
    const FrameInfo& info = m_frameInfo[static_cast<size_t>(frame)];
    const ClipSpan& span = m_spans[static_cast<size_t>(info.clipIndex)];
    const auto rootAt = [this](int index, glm::vec3& position, float& heading)
    {
        const SkeletonPose& pose = m_poses[static_cast<size_t>(index)];
        position = pose.positions[0];
        heading = rootHeading(pose.rotations[0]);
    };
    // A looping clip plays on: each time round carries the root on from where,
    // and how far turned, the last one left it. Any other holds its end.
    const float time = span.loops ? info.clipTime + seconds
                                  : std::min(info.clipTime + seconds, span.duration);
    const int rounds = span.loops ? static_cast<int>(std::floor(time / span.duration)) : 0;
    const float local = time - static_cast<float>(rounds) * span.duration;
    glm::vec3 start = span.startRoot;
    glm::vec3 end = span.endRoot;
    float turn = span.loopTurn;
    if (info.mirrored)
    {
        start.x = -start.x;
        end.x = -end.x;
        turn = -turn;
    }

    const int at = frameAt(info.clipIndex, info.mirrored, local);
    rootAt(at, outPosition, outHeading);
    const float atTime = m_frameInfo[static_cast<size_t>(at)].clipTime;
    glm::vec3 nextPosition(0.0f);
    float nextHeading = 0.0f;
    float step = 1.0f / m_sampleRate;
    if (isSameClipAndSide(at, at + 1))
    {
        rootAt(at + 1, nextPosition, nextHeading);
    }
    else
    {
        step = span.duration - atTime;  // the clip's end
        rootAt(at - (span.frameCount - 1), nextPosition, nextHeading);
        nextPosition = end;
        nextHeading += turn;
    }
    const float mix = step > 0.0f ? glm::clamp((local - atTime) / step, 0.0f, 1.0f) : 0.0f;
    outPosition = glm::mix(outPosition, nextPosition, mix);
    outHeading += std::remainder(nextHeading - outHeading, 2.0f * glm::pi<float>()) * mix;

    for (int round = 0; round < rounds; ++round)
    {
        outPosition = turnedBy(turn, outPosition - start) + end;
        outHeading += turn;
    }
}

void MotionDatabase::extractFeatures()
{
    const int numFrames = getFrameCount();
    const size_t stride = static_cast<size_t>(m_numFeatures);
    m_features.resize(static_cast<size_t>(numFrames) * stride, 0.0f);

    const auto& samples = m_schema.getTrajectorySamples();
    std::vector<glm::vec2> positions(samples.size());
    std::vector<glm::vec2> directions(samples.size());
    for (int f = 0; f < numFrames; ++f)
    {
        const SkeletonPose& pose = m_poses[static_cast<size_t>(f)];
        const glm::vec3 root = pose.positions[0];
        const float heading = rootHeading(pose.rotations[0]);

        // Where the root goes from here, as seen by the character.
        for (size_t s = 0; s < samples.size(); ++s)
        {
            glm::vec3 travel(0.0f);
            float turn = 0.0f;
            lookAhead(f, samples[s].timeOffset, travel, turn);
            positions[s] = glm::vec2(travel.x, travel.z);
            directions[s] = FeatureExtractor::headingDirection(turn);
        }
        FeatureExtractor::extract(m_schema, pose, root, heading, positions.data(),
                                  directions.data(), &m_features[static_cast<size_t>(f) * stride]);
    }
}

KDExcludedRange MotionDatabase::excludedRange(int excludeFrame, int excludeRadius) const
{
    KDExcludedRange range;
    if (excludeRadius <= 0 || excludeFrame < 0 || excludeFrame >= getFrameCount())
    {
        return range;
    }
    // A clip's frames on one mirror side are consecutive, so the excluded
    // frames are one range, cut where the stretch ends.
    const FrameInfo& info = m_frameInfo[static_cast<size_t>(excludeFrame)];
    const ClipSpan& span = m_spans[static_cast<size_t>(info.clipIndex)];
    const int start = span.firstFrame + (info.mirrored ? m_plainFrameCount : 0);
    const int end = start + span.frameCount - 1;
    const int before = excludeFrame - excludeRadius;
    const int after = excludeFrame + excludeRadius;
    range.first = std::max(before, start);
    range.last = std::min(after, end);
    // In a loop the last frame and the first are neighbours too.
    if (span.loops && before < start)
    {
        range.wrappedFirst = std::max(end + 1 - (start - before), range.last + 1);
        range.wrappedLast = end;
    }
    else if (span.loops && after > end)
    {
        range.wrappedFirst = start;
        range.wrappedLast = std::min(start - 1 + (after - end), range.first - 1);
    }
    return range;
}

MotionSearchResult MotionDatabase::search(const float* query, uint32_t tagMask,
                                          int excludeFrame, int excludeRadius) const
{
    if (!m_built)
        return {};

    // Normalise and weight the query as the rows are. The buffer is per
    // thread: reused, so it allocates only when a thread first meets this
    // width, and never shared between threads searching one database.
    thread_local std::vector<float> t_query;
    t_query.assign(query, query + m_numFeatures);
    m_normalizer.normalize(t_query.data(), m_numFeatures);
    for (size_t d = 0; d < t_query.size(); ++d)
    {
        t_query[d] *= m_sqrtWeights[d];
    }

    const KDExcludedRange excluded = excludedRange(excludeFrame, excludeRadius);
    const bool masked = tagMask != 0;
    const KDSearchResult kdResult = m_kdTree.findNearest(
        t_query.data(),
        masked ? tagMask : MotionTags::RESERVED_ANY_FRAME,
        masked ? m_searchTags.data() : m_searchTagsAny.data(),
        excluded);

    MotionSearchResult result;
    result.frameIndex = kdResult.frameIndex;
    result.cost = kdResult.cost;
    result.distanceEvaluations = kdResult.distanceEvaluations;
    if (excludeFrame >= 0 && excludeFrame < getFrameCount())
    {
        // What is shown lies between two frames, so its neighbours speak for the
        // current one too: else the same frame of a twin clip could beat it.
        result.currentFrameCost = rowCost(t_query.data(), excludeFrame);
        const auto count = [&](int first, int last)
        {
            for (int f = first; f <= last; ++f)
            {
                result.currentFrameCost =
                    std::min(result.currentFrameCost, rowCost(t_query.data(), f));
            }
        };
        count(excluded.first, excluded.last);
        count(excluded.wrappedFirst, excluded.wrappedLast);
    }

    if (kdResult.frameIndex >= 0)
    {
        const auto& info = m_frameInfo[static_cast<size_t>(kdResult.frameIndex)];
        result.clipIndex = info.clipIndex;
        result.clipTime = info.clipTime;
        result.mirrored = info.mirrored;
    }

    return result;
}

float MotionDatabase::rowCost(const float* query, int frameIndex) const
{
    const float* row = &m_features[static_cast<size_t>(frameIndex) * static_cast<size_t>(m_numFeatures)];
    float dist = 0.0f;
    for (int d = 0; d < m_numFeatures; ++d)
    {
        const float diff = query[d] - row[d];
        dist += diff * diff;
    }
    return dist;
}

void MotionDatabase::normalizeQuery(float* query) const
{
    m_normalizer.normalize(query, m_numFeatures);
}

int MotionDatabase::getFrameCount() const
{
    return static_cast<int>(m_frameInfo.size());
}

int MotionDatabase::getFeatureCount() const
{
    return m_numFeatures;
}

const float* MotionDatabase::getFeatures(int frameIndex) const
{
    if (frameIndex < 0 || frameIndex >= getFrameCount())
    {
        return nullptr;
    }
    return &m_features[static_cast<size_t>(frameIndex) * static_cast<size_t>(m_numFeatures)];
}

bool MotionDatabase::isSameClipAndSide(int frameA, int frameB) const
{
    const int count = getFrameCount();
    if (frameA < 0 || frameB < 0 || frameA >= count || frameB >= count)
    {
        return false;
    }
    const FrameInfo& a = m_frameInfo[static_cast<size_t>(frameA)];
    const FrameInfo& b = m_frameInfo[static_cast<size_t>(frameB)];
    return a.clipIndex == b.clipIndex && a.mirrored == b.mirrored;
}

const ClipSpan& MotionDatabase::getClipSpan(int clipIndex) const
{
    static const ClipSpan s_none{};
    return clipIndex >= 0 && clipIndex < static_cast<int>(m_spans.size())
        ? m_spans[static_cast<size_t>(clipIndex)] : s_none;
}

int MotionDatabase::frameAt(int clipIndex, bool mirrored, float time) const
{
    const ClipSpan& span = getClipSpan(clipIndex);
    if (span.frameCount <= 0 || (mirrored && getFrameCount() <= m_plainFrameCount))
    {
        return -1;
    }
    // A frame's own time can come out just below it.
    constexpr float ROUNDING = 0.01f;
    const float frames = glm::clamp(time * m_sampleRate + ROUNDING, 0.0f,
                                    static_cast<float>(span.frameCount - 1));
    return span.firstFrame + static_cast<int>(frames) + (mirrored ? m_plainFrameCount : 0);
}

const FrameInfo& MotionDatabase::getFrameInfo(int frameIndex) const
{
    // std::clamp(x, 0, -1) is UB (hi < lo); guard against an empty database.
    if (m_frameInfo.empty())
    {
        static const FrameInfo s_empty{};
        return s_empty;
    }
    size_t idx = static_cast<size_t>(std::clamp(frameIndex, 0,
        static_cast<int>(m_frameInfo.size()) - 1));
    return m_frameInfo[idx];
}

const SkeletonPose& MotionDatabase::getPose(int frameIndex) const
{
    if (m_poses.empty())
    {
        static const SkeletonPose s_empty{};
        return s_empty;
    }
    size_t idx = static_cast<size_t>(std::clamp(frameIndex, 0,
        static_cast<int>(m_poses.size()) - 1));
    return m_poses[idx];
}

const FeatureSchema& MotionDatabase::getSchema() const
{
    return m_schema;
}

const FeatureNormalizer& MotionDatabase::getNormalizer() const
{
    return m_normalizer;
}

bool MotionDatabase::isBuilt() const
{
    return m_built;
}

void MotionDatabase::addMirroredFrames(
    const std::vector<std::pair<int, int>>& leftRightPairs)
{
    const int originalCount = getFrameCount();
    if (originalCount == 0)
        return;
    // A second pass would mirror the mirrored frames back, label them
    // mirrored too, and break the one-stretch-per-clip-and-side order that
    // search() and the matcher rely on.
    if (std::any_of(m_frameInfo.begin(), m_frameInfo.end(),
                    [](const FrameInfo& info) { return info.mirrored; }))
    {
        Logger::warning("MotionDatabase::addMirroredFrames — already mirrored; ignored");
        return;
    }

    appendMirroredFrames(leftRightPairs);
    buildFeaturesAndIndex();

    Logger::info("MotionDatabase mirrored: " + std::to_string(getFrameCount())
                 + " total frames (doubled from " + std::to_string(originalCount) + ")");
}

void MotionDatabase::appendMirroredFrames(
    const std::vector<std::pair<int, int>>& leftRightPairs)
{
    const size_t originalCount = m_poses.size();
    m_mirrorPairs = leftRightPairs;

    // Mirrored, a joint must stand to its own bind pose as its partner stands
    // to the partner's. Taken from the bind pose mirrored as mirrorPose() does it.
    SkeletonPose bind;
    bind.rotations = m_bindRotations;
    mirrorPose(bind, leftRightPairs);
    m_mirrorTurns.resize(m_bindRotations.size());
    for (size_t j = 0; j < m_mirrorTurns.size(); ++j)
    {
        m_mirrorTurns[j] = glm::inverse(bind.rotations[j]) * m_bindRotations[j];
    }

    m_poses.reserve(originalCount * 2);
    m_frameInfo.reserve(originalCount * 2);
    for (size_t f = 0; f < originalCount; ++f)
    {
        SkeletonPose mirrored = m_poses[f];
        mirror(mirrored);
        m_poses.push_back(std::move(mirrored));

        FrameInfo mirrorInfo = m_frameInfo[f];
        mirrorInfo.mirrored = true;
        m_frameInfo.push_back(mirrorInfo);
    }
}

const std::vector<std::pair<int, int>>& MotionDatabase::getMirrorPairs() const
{
    return m_mirrorPairs;
}

glm::quat MotionDatabase::getRootMirrorTurn() const
{
    return m_mirrorTurns.empty() ? glm::quat(1.0f, 0.0f, 0.0f, 0.0f) : m_mirrorTurns.front();
}

void MotionDatabase::mirror(SkeletonPose& pose) const
{
    mirrorPose(pose, m_mirrorPairs);
    const size_t count = std::min(pose.rotations.size(), m_mirrorTurns.size());
    for (size_t j = 0; j < count; ++j)
    {
        pose.rotations[j] = pose.rotations[j] * m_mirrorTurns[j];
    }
}

void MotionDatabase::mirrorPose(SkeletonPose& pose,
                                const std::vector<std::pair<int, int>>& leftRightPairs)
{
    const auto swapPairs = [&leftRightPairs](auto& values)
    {
        for (const auto& pair : leftRightPairs)
        {
            if (pair.first < 0 || pair.second < 0)
            {
                continue;
            }
            const size_t left = static_cast<size_t>(pair.first);
            const size_t right = static_cast<size_t>(pair.second);
            if (left < values.size() && right < values.size())
            {
                std::swap(values[left], values[right]);
            }
        }
    };
    swapPairs(pose.positions);
    swapPairs(pose.rotations);
    swapPairs(pose.velocities);
    swapPairs(pose.angularVelocities);

    // Reflect across X = 0 (the sagittal plane). A rotation reflects by
    // negating its quaternion's Y and Z, and an angular velocity likewise.
    for (auto& p : pose.positions)
    {
        p.x = -p.x;
    }
    for (auto& v : pose.velocities)
    {
        v.x = -v.x;
    }
    for (auto& q : pose.rotations)
    {
        q.y = -q.y;
        q.z = -q.z;
    }
    for (auto& w : pose.angularVelocities)
    {
        w.y = -w.y;
        w.z = -w.z;
    }
}

} // namespace Vestige
