// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file motion_database.cpp
/// @brief Motion matching database implementation.

#include "experimental/animation/motion_database.h"
#include "experimental/animation/inertialization.h"
#include "animation/animation_sampler.h"
#include "core/logger.h"

#include <algorithm>
#include <cstring>

namespace Vestige
{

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

    if (m_numFeatures <= 0 || clips.empty())
    {
        Logger::warning("MotionDatabase::build — empty schema or no clips");
        return;
    }

    // Sample all clips at the given rate
    for (int i = 0; i < static_cast<int>(clips.size()); ++i)
    {
        sampleClip(i, clips[static_cast<size_t>(i)], skeleton, sampleRate);
    }

    if (m_poses.empty())
    {
        Logger::warning("MotionDatabase::build — no frames extracted");
        return;
    }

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
                                const Skeleton& skeleton, float sampleRate)
{
    if (!entry.clip)
        return;

    const auto& clip = *entry.clip;
    float duration = clip.getDuration();
    if (duration <= 0.0f || sampleRate <= 0.0f)
        return;

    float dt = 1.0f / sampleRate;
    int numJoints = skeleton.getJointCount();

    // Sample at each time step
    SkeletonPose prevPose;
    bool hasPrev = false;

    // Parents before children, as SkeletonAnimator::computeBoneMatrices
    // walks them: storage order need not put a parent first.
    const auto& updateOrder = skeleton.m_updateOrder;
    const bool useOrder = static_cast<int>(updateOrder.size()) == numJoints;

    for (float t = 0.0f; t < duration; t += dt)
    {
        SkeletonPose pose;
        pose.positions.resize(static_cast<size_t>(numJoints), glm::vec3(0.0f));
        pose.rotations.resize(static_cast<size_t>(numJoints), glm::quat(1.0f, 0.0f, 0.0f, 0.0f));
        pose.velocities.resize(static_cast<size_t>(numJoints), glm::vec3(0.0f));
        pose.angularVelocities.resize(static_cast<size_t>(numJoints), glm::vec3(0.0f));

        // Sample each channel of the clip at time t
        std::vector<glm::vec3> localTranslations(static_cast<size_t>(numJoints));
        std::vector<glm::quat> localRotations(static_cast<size_t>(numJoints));
        std::vector<glm::vec3> localScales(static_cast<size_t>(numJoints), glm::vec3(1.0f));

        // Initialize from bind pose
        for (int j = 0; j < numJoints; ++j)
        {
            const auto& joint = skeleton.m_joints[static_cast<size_t>(j)];
            const size_t ji = static_cast<size_t>(j);
            decomposeJointTransform(joint.localBindTransform, localTranslations[ji],
                                    localRotations[ji], localScales[ji]);
        }

        // Override with clip channel data
        for (const auto& channel : clip.m_channels)
        {
            if (channel.jointIndex < 0 || channel.jointIndex >= numJoints)
                continue;
            // No keyframes: the joint keeps its bind pose (see
            // SkeletonAnimator's sampling loop).
            if (channel.timestamps.empty())
                continue;

            size_t ji = static_cast<size_t>(channel.jointIndex);
            switch (channel.targetPath)
            {
                case AnimTargetPath::TRANSLATION:
                    localTranslations[ji] = sampleVec3(channel, t);
                    break;
                case AnimTargetPath::ROTATION:
                    localRotations[ji] = sampleQuat(channel, t);
                    break;
                case AnimTargetPath::SCALE:
                    localScales[ji] = sampleVec3(channel, t);
                    break;
                default:
                    break;
            }
        }

        // Compute model-space transforms by walking hierarchy
        std::vector<glm::mat4> globalTransforms(static_cast<size_t>(numJoints));
        for (int step = 0; step < numJoints; ++step)
        {
            const size_t ji = static_cast<size_t>(
                useOrder ? updateOrder[static_cast<size_t>(step)] : step);
            glm::mat4 local = glm::mat4_cast(localRotations[ji]);
            local[3] = glm::vec4(localTranslations[ji], 1.0f);
            // Apply scale
            local[0] *= localScales[ji].x;
            local[1] *= localScales[ji].y;
            local[2] *= localScales[ji].z;

            int parent = skeleton.m_joints[ji].parentIndex;
            if (parent >= 0)
                globalTransforms[ji] = globalTransforms[static_cast<size_t>(parent)] * local;
            else
                globalTransforms[ji] = local;

            pose.positions[ji] = glm::vec3(globalTransforms[ji][3]);
            pose.rotations[ji] = jointRotation(globalTransforms[ji]);
        }

        // Compute velocities via finite difference
        if (hasPrev)
        {
            for (int j = 0; j < numJoints; ++j)
            {
                size_t ji = static_cast<size_t>(j);
                pose.velocities[ji] = (pose.positions[ji] - prevPose.positions[ji]) / dt;
                pose.angularVelocities[ji] = Inertialization::toRotationVector(
                    pose.rotations[ji] * glm::inverse(prevPose.rotations[ji])) / dt;
            }
        }

        m_poses.push_back(std::move(pose));

        FrameInfo info;
        info.clipIndex = clipIdx;
        info.clipTime = t;
        info.tags = entry.defaultTags;
        info.mirrored = false;
        m_frameInfo.push_back(info);

        prevPose.positions = m_poses.back().positions;
        prevPose.rotations = m_poses.back().rotations;
        hasPrev = true;
    }
}

void MotionDatabase::extractFeatures()
{
    int numFrames = static_cast<int>(m_poses.size());
    m_features.resize(static_cast<size_t>(numFrames) * static_cast<size_t>(m_numFeatures), 0.0f);

    const auto& trajSamples = m_schema.getTrajectorySamples();
    int numTrajSamples = static_cast<int>(trajSamples.size());
    float dt = 1.0f / m_sampleRate;

    for (int f = 0; f < numFrames; ++f)
    {
        const auto& pose = m_poses[static_cast<size_t>(f)];

        // Root position and rotation for model-space transform
        glm::vec3 rootPos(0.0f);
        float rootRotY = 0.0f;
        if (!pose.positions.empty())
        {
            rootPos = pose.positions[0];
            rootRotY = FeatureExtractor::rootYaw(pose.rotations[0]);
        }

        // Compute trajectory features by looking ahead in the animation
        std::vector<glm::vec2> trajPositions(static_cast<size_t>(numTrajSamples));
        std::vector<glm::vec2> trajDirections(static_cast<size_t>(numTrajSamples));

        float cosY = std::cos(-rootRotY);
        float sinY = std::sin(-rootRotY);

        for (int t = 0; t < numTrajSamples; ++t)
        {
            // Past the end of the clip (on this mirror side) the look-ahead
            // holds at the clip's last frame, where the motion stops.
            const int lookAhead = static_cast<int>(trajSamples[static_cast<size_t>(t)].timeOffset / dt);
            const int target = std::min(f + lookAhead, numFrames - 1);
            int futureFrame = f;
            while (futureFrame < target && isSameClipAndSide(futureFrame + 1, f))
            {
                ++futureFrame;
            }

            const auto& futurePose = m_poses[static_cast<size_t>(futureFrame)];
            glm::vec3 futureRootPos = futurePose.positions[0];

            // Position relative to current root, in model space
            glm::vec3 relPos = futureRootPos - rootPos;
            trajPositions[static_cast<size_t>(t)] = glm::vec2(
                cosY * relPos.x + sinY * relPos.z,
                -sinY * relPos.x + cosY * relPos.z);

            // Direction from current facing
            glm::quat futureRot = futurePose.rotations[0];
            glm::vec3 futureForward = futureRot * CHARACTER_FORWARD;
            trajDirections[static_cast<size_t>(t)] = glm::vec2(
                cosY * futureForward.x + sinY * futureForward.z,
                -sinY * futureForward.x + cosY * futureForward.z);
        }

        FeatureExtractor::extract(m_schema, pose, rootPos, rootRotY,
                                  trajPositions.data(), trajDirections.data(),
                                  &m_features[static_cast<size_t>(f) * static_cast<size_t>(m_numFeatures)]);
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
    range.first = excludeFrame;
    range.last = excludeFrame;
    while (range.first > excludeFrame - excludeRadius
           && isSameClipAndSide(range.first - 1, excludeFrame))
    {
        --range.first;
    }
    while (range.last < excludeFrame + excludeRadius
           && isSameClipAndSide(range.last + 1, excludeFrame))
    {
        ++range.last;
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

    const bool masked = tagMask != 0;
    const KDSearchResult kdResult = m_kdTree.findNearest(
        t_query.data(),
        masked ? tagMask : MotionTags::RESERVED_ANY_FRAME,
        masked ? m_searchTags.data() : m_searchTagsAny.data(),
        excludedRange(excludeFrame, excludeRadius));

    MotionSearchResult result;
    result.frameIndex = kdResult.frameIndex;
    result.cost = kdResult.cost;
    result.distanceEvaluations = kdResult.distanceEvaluations;
    if (excludeFrame >= 0 && excludeFrame < getFrameCount())
    {
        result.currentFrameCost = rowCost(t_query.data(), excludeFrame);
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
    m_poses.reserve(originalCount * 2);
    m_frameInfo.reserve(originalCount * 2);
    for (size_t f = 0; f < originalCount; ++f)
    {
        SkeletonPose mirrored = m_poses[f];
        mirrorPose(mirrored, leftRightPairs);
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
