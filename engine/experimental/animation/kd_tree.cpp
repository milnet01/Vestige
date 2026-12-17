// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file kd_tree.cpp
/// @brief KD-tree nearest-neighbor search implementation.

#include "experimental/animation/kd_tree.h"

#include <algorithm>
#include <numeric>

namespace Vestige
{

void KDTree::build(const float* features, int numFrames, int numFeatures)
{
    m_features = features;
    m_numFrames = numFrames;
    m_numFeatures = numFeatures;
    m_built = false;

    if (numFrames <= 0 || numFeatures <= 0 || !features)
        return;

    // Initialize indices [0, 1, 2, ..., numFrames-1]
    m_indices.resize(static_cast<size_t>(numFrames));
    std::iota(m_indices.begin(), m_indices.end(), 0);

    // Pre-allocate nodes (upper bound: 2*numFrames for a complete binary tree)
    m_nodes.clear();
    m_nodes.reserve(static_cast<size_t>(numFrames) * 2);

    // Create root node
    m_nodes.push_back({});
    buildRecursive(0, 0, numFrames, 0);

    m_built = true;
    ++m_buildCount;
}

void KDTree::buildRecursive(int nodeIndex, int start, int count, int depth)
{
    // Leaf node if count is small enough
    if (count <= MAX_LEAF_SIZE)
    {
        Node& node = m_nodes[static_cast<size_t>(nodeIndex)];
        node.splitDimension = -1;
        node.frameStart = start;
        node.frameCount = count;
        return;
    }

    // Find dimension with highest variance
    int splitDim = findHighestVarianceDimension(start, count);

    // Sort indices by the split dimension value and find the median
    int mid = count / 2;
    const size_t numFeat = static_cast<size_t>(m_numFeatures);
    const size_t splitDimZ = static_cast<size_t>(splitDim);
    std::nth_element(
        m_indices.begin() + start,
        m_indices.begin() + start + mid,
        m_indices.begin() + start + count,
        [this, numFeat, splitDimZ](int a, int b)
        {
            return m_features[static_cast<size_t>(a) * numFeat + splitDimZ]
                 < m_features[static_cast<size_t>(b) * numFeat + splitDimZ];
        });

    int medianFrame = m_indices[static_cast<size_t>(start + mid)];
    float splitValue = m_features[static_cast<size_t>(medianFrame) * numFeat + splitDimZ];

    // Create child nodes — push_back may reallocate m_nodes, so we must NOT
    // hold a reference to m_nodes[nodeIndex] across these calls.
    int leftIdx = static_cast<int>(m_nodes.size());
    m_nodes.push_back({});
    int rightIdx = static_cast<int>(m_nodes.size());
    m_nodes.push_back({});

    // Now safe to write — no more push_back calls before recursion
    m_nodes[static_cast<size_t>(nodeIndex)].splitDimension = splitDim;
    m_nodes[static_cast<size_t>(nodeIndex)].splitValue = splitValue;
    m_nodes[static_cast<size_t>(nodeIndex)].leftChild = leftIdx;
    m_nodes[static_cast<size_t>(nodeIndex)].rightChild = rightIdx;

    // Recurse
    buildRecursive(leftIdx, start, mid, depth + 1);
    buildRecursive(rightIdx, start + mid, count - mid, depth + 1);
}

int KDTree::findHighestVarianceDimension(int start, int count) const
{
    if (count <= 0)
    {
        return 0;
    }

    int bestDim = 0;
    float bestVariance = -1.0f;
    float invCount = 1.0f / static_cast<float>(count);

    for (int d = 0; d < m_numFeatures; ++d)
    {
        // Compute variance for this dimension across the subset
        float sum = 0.0f;
        float sumSq = 0.0f;
        for (int i = start; i < start + count; ++i)
        {
            float val = m_features[m_indices[static_cast<size_t>(i)] * m_numFeatures + d];
            sum += val;
            sumSq += val * val;
        }
        float mean = sum * invCount;
        float variance = sumSq * invCount - mean * mean;

        if (variance > bestVariance)
        {
            bestVariance = variance;
            bestDim = d;
        }
    }

    return bestDim;
}

bool KDTree::Filter::rejects(int frame) const
{
    if (excluded.contains(frame))
        return true;
    return tagMask != 0 && frameTags && (frameTags[frame] & tagMask) == 0;
}

KDSearchResult KDTree::findNearest(const float* query, uint32_t tagMask,
                                   const uint32_t* frameTags,
                                   KDExcludedRange excluded) const
{
    if (!m_built || m_numFrames <= 0)
        return {};

    if (m_numFrames < MIN_FRAMES_FOR_TREE)
        return bruteForceSearch(query, tagMask, frameTags, excluded);

    KDSearchResult best;
    searchRecursive(0, query, best, Filter{tagMask, frameTags, excluded});
    return best;
}

void KDTree::searchRecursive(int nodeIndex, const float* query,
                             KDSearchResult& best, const Filter& filter) const
{
    const Node& node = m_nodes[static_cast<size_t>(nodeIndex)];

    // Leaf node: check all frames
    if (node.splitDimension == -1)
    {
        for (int i = node.frameStart; i < node.frameStart + node.frameCount; ++i)
        {
            int frameIdx = m_indices[static_cast<size_t>(i)];
            if (filter.rejects(frameIdx))
                continue;

            float dist = computeDistance(query,
                &m_features[static_cast<size_t>(frameIdx) * static_cast<size_t>(m_numFeatures)]);
            ++best.distanceEvaluations;

            if (dist < best.cost)
            {
                best.cost = dist;
                best.frameIndex = frameIdx;
            }
        }
        return;
    }

    // Internal node: decide which child to visit first
    float queryVal = query[node.splitDimension];
    float diff = queryVal - node.splitValue;

    int nearChild = (diff <= 0.0f) ? node.leftChild : node.rightChild;
    int farChild = (diff <= 0.0f) ? node.rightChild : node.leftChild;

    // Always search near child
    searchRecursive(nearChild, query, best, filter);

    // Only search far child if the splitting plane is closer than current best
    if (diff * diff < best.cost)
    {
        searchRecursive(farChild, query, best, filter);
    }
}

KDSearchResult KDTree::bruteForceSearch(const float* query, uint32_t tagMask,
                                        const uint32_t* frameTags,
                                        KDExcludedRange excluded) const
{
    KDSearchResult best;
    if (!m_built)
        return best;

    const Filter filter{tagMask, frameTags, excluded};
    for (int i = 0; i < m_numFrames; ++i)
    {
        if (filter.rejects(i))
            continue;

        float dist = computeDistance(query, &m_features[static_cast<size_t>(i) * static_cast<size_t>(m_numFeatures)]);
        ++best.distanceEvaluations;

        if (dist < best.cost)
        {
            best.cost = dist;
            best.frameIndex = i;
        }
    }

    return best;
}

float KDTree::computeDistance(const float* a, const float* b) const
{
    float dist = 0.0f;
    for (int d = 0; d < m_numFeatures; ++d)
    {
        float diff = a[d] - b[d];
        dist += diff * diff;
    }
    return dist;
}

bool KDTree::isBuilt() const
{
    return m_built;
}

int KDTree::getFrameCount() const
{
    return m_numFrames;
}

int KDTree::getBuildCount() const
{
    return m_buildCount;
}

} // namespace Vestige
