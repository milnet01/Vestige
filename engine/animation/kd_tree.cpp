// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file kd_tree.cpp
/// @brief KD-tree nearest-neighbor search implementation.

#include "animation/kd_tree.h"

#include <algorithm>
#include <limits>
#include <numeric>
#include <utility>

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
    buildRecursive(0, 0, numFrames);
    buildBoxesAndRows();

    m_built = true;
    ++m_buildCount;
}

void KDTree::buildRecursive(int nodeIndex, int start, int count)
{
    // Leaf node if count is small enough
    if (count <= MAX_LEAF_SIZE)
    {
        Node& node = m_nodes[static_cast<size_t>(nodeIndex)];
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

    // Create child nodes — push_back may reallocate m_nodes, so we must NOT
    // hold a reference to m_nodes[nodeIndex] across these calls.
    int leftIdx = static_cast<int>(m_nodes.size());
    m_nodes.push_back({});
    int rightIdx = static_cast<int>(m_nodes.size());
    m_nodes.push_back({});

    // Now safe to write — no more push_back calls before recursion
    m_nodes[static_cast<size_t>(nodeIndex)].leftChild = leftIdx;
    m_nodes[static_cast<size_t>(nodeIndex)].rightChild = rightIdx;

    // Recurse
    buildRecursive(leftIdx, start, mid);
    buildRecursive(rightIdx, start + mid, count - mid);
}

void KDTree::buildBoxesAndRows()
{
    const size_t dims = static_cast<size_t>(m_numFeatures);
    m_paddedFeatures = (dims + LANES - 1) / LANES * LANES;

    m_rows.assign(m_indices.size() * m_paddedFeatures, 0.0f);
    for (size_t i = 0; i < m_indices.size(); ++i)
    {
        const float* row = m_features + static_cast<size_t>(m_indices[i]) * dims;
        std::copy(row, row + dims, &m_rows[i * m_paddedFeatures]);
    }

    // Children come after their parent, so going backwards meets them first.
    m_boxes.assign(m_nodes.size() * 2 * m_paddedFeatures, 0.0f);
    for (size_t n = m_nodes.size(); n-- > 0;)
    {
        const Node& node = m_nodes[n];
        float* low = &m_boxes[n * 2 * m_paddedFeatures];
        float* high = low + m_paddedFeatures;
        for (size_t d = 0; d < dims; ++d)
        {
            low[d] = std::numeric_limits<float>::max();
            high[d] = std::numeric_limits<float>::lowest();
        }
        const auto grow = [&](const float* otherLow, const float* otherHigh)
        {
            for (size_t d = 0; d < dims; ++d)
            {
                low[d] = std::min(low[d], otherLow[d]);
                high[d] = std::max(high[d], otherHigh[d]);
            }
        };
        if (node.leftChild < 0)
        {
            for (int i = node.frameStart; i < node.frameStart + node.frameCount; ++i)
            {
                const float* row = &m_rows[static_cast<size_t>(i) * m_paddedFeatures];
                grow(row, row);
            }
            continue;
        }
        for (const int child : {node.leftChild, node.rightChild})
        {
            const float* box = &m_boxes[static_cast<size_t>(child) * 2 * m_paddedFeatures];
            grow(box, box + m_paddedFeatures);
        }
    }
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

    // Per thread: reused, so it allocates only when a thread first meets this
    // width, and never shared between threads searching one tree.
    thread_local std::vector<float> t_padded;
    t_padded.assign(m_paddedFeatures, 0.0f);
    std::copy(query, query + m_numFeatures, t_padded.begin());

    KDSearchResult best;
    searchRecursive(0, t_padded.data(), best, Filter{tagMask, frameTags, excluded});
    return best;
}

float KDTree::distanceToBox(int nodeIndex, const float* paddedQuery) const
{
    const float* low = &m_boxes[static_cast<size_t>(nodeIndex) * 2 * m_paddedFeatures];
    const float* high = low + m_paddedFeatures;
    float sums[LANES] = {};
    for (size_t d = 0; d < m_paddedFeatures; d += LANES)
    {
        for (size_t lane = 0; lane < LANES; ++lane)
        {
            const float q = paddedQuery[d + lane];
            const float below = low[d + lane] - q;
            const float above = q - high[d + lane];
            const float beyond = below > above ? below : above;  // at most one is positive
            const float outside = beyond > 0.0f ? beyond : 0.0f;
            sums[lane] += outside * outside;
        }
    }
    return (sums[0] + sums[1]) + (sums[2] + sums[3]);
}

void KDTree::searchRecursive(int nodeIndex, const float* paddedQuery,
                             KDSearchResult& best, const Filter& filter) const
{
    const Node& node = m_nodes[static_cast<size_t>(nodeIndex)];
    if (node.leftChild < 0)
    {
        searchLeaf(node, paddedQuery, best, filter);
        return;
    }

    // The nearer box first: a good match early skips more of the rest.
    int nearChild = node.leftChild;
    int farChild = node.rightChild;
    float nearDistance = distanceToBox(nearChild, paddedQuery);
    float farDistance = distanceToBox(farChild, paddedQuery);
    if (farDistance < nearDistance)
    {
        std::swap(nearChild, farChild);
        std::swap(nearDistance, farDistance);
    }
    if (nearDistance < best.cost)
    {
        searchRecursive(nearChild, paddedQuery, best, filter);
    }
    if (farDistance < best.cost)
    {
        searchRecursive(farChild, paddedQuery, best, filter);
    }
}

void KDTree::searchLeaf(const Node& leaf, const float* paddedQuery,
                        KDSearchResult& best, const Filter& filter) const
{
    for (int i = leaf.frameStart; i < leaf.frameStart + leaf.frameCount; ++i)
    {
        const int frame = m_indices[static_cast<size_t>(i)];
        if (filter.rejects(frame))
        {
            continue;
        }
        ++best.distanceEvaluations;

        const float* row = &m_rows[static_cast<size_t>(i) * m_paddedFeatures];
        float sums[LANES] = {};
        for (size_t d = 0; d < m_paddedFeatures; d += LANES)
        {
            for (size_t lane = 0; lane < LANES; ++lane)
            {
                const float diff = paddedQuery[d + lane] - row[d + lane];
                sums[lane] += diff * diff;
            }
        }
        const float cost = (sums[0] + sums[1]) + (sums[2] + sums[3]);
        if (cost < best.cost)
        {
            best.cost = cost;
            best.frameIndex = frame;
        }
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
