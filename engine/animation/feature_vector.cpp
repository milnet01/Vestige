// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file feature_vector.cpp
/// @brief Motion matching feature schema and extraction implementation.

#include "animation/feature_vector.h"

#include <algorithm>
#include <cmath>

namespace Vestige
{

// ---------------------------------------------------------------------------
// FeatureSchema
// ---------------------------------------------------------------------------

void FeatureSchema::addBoneFeature(const BoneFeature& bf)
{
    m_boneFeatures.push_back(bf);
}

void FeatureSchema::addTrajectorySample(const TrajectorySample& ts)
{
    m_trajectorySamples.push_back(ts);
}

int FeatureSchema::getDimensionCount() const
{
    int dims = 0;
    for (const auto& bf : m_boneFeatures)
    {
        if (bf.position) dims += 3;
        if (bf.velocity) dims += 3;
    }
    for (const auto& ts : m_trajectorySamples)
    {
        if (ts.positionWeight > 0.0f) dims += 2; // XZ
        if (ts.directionWeight > 0.0f) dims += 2; // XZ
    }
    return dims;
}

FeatureSchema FeatureSchema::createDefault(int leftFootBone, int rightFootBone,
                                           int hipBone, float trajectoryWeight)
{
    FeatureSchema schema;

    // Foot positions and velocities
    schema.addBoneFeature({leftFootBone, true, true, 1.0f});
    schema.addBoneFeature({rightFootBone, true, true, 1.0f});

    // Hip velocity only (no position — root-relative position is always 0)
    schema.addBoneFeature({hipBone, false, true, 1.0f});

    // Three future trajectory sample points
    schema.addTrajectorySample({0.33f, trajectoryWeight, trajectoryWeight});
    schema.addTrajectorySample({0.67f, trajectoryWeight, trajectoryWeight});
    schema.addTrajectorySample({1.00f, trajectoryWeight, trajectoryWeight});

    return schema;
}

const std::vector<BoneFeature>& FeatureSchema::getBoneFeatures() const
{
    return m_boneFeatures;
}

const std::vector<TrajectorySample>& FeatureSchema::getTrajectorySamples() const
{
    return m_trajectorySamples;
}

std::vector<float> FeatureSchema::getWeights() const
{
    std::vector<float> weights;
    weights.reserve(static_cast<size_t>(getDimensionCount()));

    for (const auto& bf : m_boneFeatures)
    {
        if (bf.position)
        {
            weights.push_back(bf.weight);
            weights.push_back(bf.weight);
            weights.push_back(bf.weight);
        }
        if (bf.velocity)
        {
            weights.push_back(bf.weight);
            weights.push_back(bf.weight);
            weights.push_back(bf.weight);
        }
    }

    for (const auto& ts : m_trajectorySamples)
    {
        if (ts.positionWeight > 0.0f)
        {
            weights.push_back(ts.positionWeight);
            weights.push_back(ts.positionWeight);
        }
        if (ts.directionWeight > 0.0f)
        {
            weights.push_back(ts.directionWeight);
            weights.push_back(ts.directionWeight);
        }
    }

    return weights;
}

// ---------------------------------------------------------------------------
// FeatureExtractor
// ---------------------------------------------------------------------------

float FeatureExtractor::rootYaw(const glm::quat& rootRotation)
{
    const glm::vec3 forward = rootRotation * CHARACTER_FORWARD;
    return headingYaw(glm::vec2(forward.x, forward.z));
}

float FeatureExtractor::headingFrom(const glm::quat& rest, const glm::quat& rotation)
{
    return rootYaw(rotation * glm::inverse(rest));
}

float FeatureExtractor::headingYaw(const glm::vec2& directionXZ)
{
    // A yaw of θ about +Y turns +Z to (sin θ, 0, cos θ), so atan2(x, z) is
    // the yaw from +Z; less the forward axis's own, it is the yaw from it.
    return std::atan2(directionXZ.x, directionXZ.y)
         - std::atan2(CHARACTER_FORWARD.x, CHARACTER_FORWARD.z);
}

glm::vec2 FeatureExtractor::headingDirection(float yaw)
{
    // A yaw of θ about +Y takes (x, z) to (x cos θ + z sin θ, -x sin θ + z cos θ).
    const float c = std::cos(yaw);
    const float s = std::sin(yaw);
    return glm::vec2(c * CHARACTER_FORWARD.x + s * CHARACTER_FORWARD.z,
                     -s * CHARACTER_FORWARD.x + c * CHARACTER_FORWARD.z);
}

void FeatureExtractor::extract(const FeatureSchema& schema,
                               const SkeletonPose& pose,
                               const glm::vec3& rootPosition,
                               float rootRotationY,
                               const glm::vec2* trajectoryPositions,
                               const glm::vec2* trajectoryDirections,
                               float* output)
{
    int idx = 0;

    // Inverse root yaw: turns the root's heading back to CHARACTER_FORWARD.
    const float cosY = std::cos(-rootRotationY);
    const float sinY = std::sin(-rootRotationY);
    const auto writeTurned = [&](const glm::vec3& v)
    {
        output[idx++] = cosY * v.x + sinY * v.z;
        output[idx++] = v.y;
        output[idx++] = -sinY * v.x + cosY * v.z;
    };
    const auto writeZeros = [&](int count)
    {
        for (int i = 0; i < count; ++i)
        {
            output[idx++] = 0.0f;
        }
    };

    for (const auto& bf : schema.getBoneFeatures())
    {
        const bool hasBone = bf.boneIndex >= 0;
        const size_t bi = hasBone ? static_cast<size_t>(bf.boneIndex) : 0;

        if (bf.position)
        {
            if (hasBone && bi < pose.positions.size())
            {
                writeTurned(pose.positions[bi] - rootPosition);
            }
            else
            {
                writeZeros(3);
            }
        }

        if (bf.velocity)
        {
            if (hasBone && bi < pose.velocities.size())
            {
                writeTurned(pose.velocities[bi]);
            }
            else
            {
                writeZeros(3);
            }
        }
    }

    // Trajectory features (already in root-relative XZ space, stored as vec2)
    int trajIdx = 0;
    for (const auto& ts : schema.getTrajectorySamples())
    {
        if (ts.positionWeight > 0.0f)
        {
            if (trajectoryPositions)
            {
                output[idx++] = trajectoryPositions[trajIdx].x;
                output[idx++] = trajectoryPositions[trajIdx].y;
            }
            else
            {
                writeZeros(2);
            }
        }
        if (ts.directionWeight > 0.0f)
        {
            if (trajectoryDirections)
            {
                output[idx++] = trajectoryDirections[trajIdx].x;
                output[idx++] = trajectoryDirections[trajIdx].y;
            }
            else
            {
                writeZeros(2);
            }
        }
        ++trajIdx;
    }
}

// ---------------------------------------------------------------------------
// FeatureNormalizer
// ---------------------------------------------------------------------------

void FeatureNormalizer::compute(const float* features, int numFrames, int numFeatures)
{
    m_mean.assign(static_cast<size_t>(numFeatures), 0.0f);
    m_stddev.assign(static_cast<size_t>(numFeatures), 1.0f);

    if (numFrames <= 0 || numFeatures <= 0)
    {
        m_ready = true;
        return;
    }

    // Compute mean
    for (int f = 0; f < numFrames; ++f)
    {
        for (int d = 0; d < numFeatures; ++d)
        {
            m_mean[static_cast<size_t>(d)] += features[f * numFeatures + d];
        }
    }
    for (int d = 0; d < numFeatures; ++d)
    {
        m_mean[static_cast<size_t>(d)] /= static_cast<float>(numFrames);
    }

    // Compute stddev
    std::fill(m_stddev.begin(), m_stddev.end(), 0.0f);
    for (int f = 0; f < numFrames; ++f)
    {
        for (int d = 0; d < numFeatures; ++d)
        {
            float diff = features[f * numFeatures + d] - m_mean[static_cast<size_t>(d)];
            m_stddev[static_cast<size_t>(d)] += diff * diff;
        }
    }
    for (int d = 0; d < numFeatures; ++d)
    {
        m_stddev[static_cast<size_t>(d)] =
            std::sqrt(m_stddev[static_cast<size_t>(d)] / static_cast<float>(numFrames));
        // Next to nothing would turn rounding noise into a large cost.
        m_stddev[static_cast<size_t>(d)] =
            std::max(m_stddev[static_cast<size_t>(d)], MIN_SPREAD);
    }

    m_ready = true;
}

void FeatureNormalizer::normalize(float* feature, int numFeatures) const
{
    for (int d = 0; d < numFeatures; ++d)
    {
        feature[d] = (feature[d] - m_mean[static_cast<size_t>(d)])
                   / m_stddev[static_cast<size_t>(d)];
    }
}

void FeatureNormalizer::denormalize(float* feature, int numFeatures) const
{
    for (int d = 0; d < numFeatures; ++d)
    {
        feature[d] = feature[d] * m_stddev[static_cast<size_t>(d)]
                   + m_mean[static_cast<size_t>(d)];
    }
}

const std::vector<float>& FeatureNormalizer::getMean() const
{
    return m_mean;
}

const std::vector<float>& FeatureNormalizer::getStddev() const
{
    return m_stddev;
}

bool FeatureNormalizer::isReady() const
{
    return m_ready;
}

} // namespace Vestige
