// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file kd_tree.h
/// @brief KD-tree for fast nearest-neighbor search in feature space.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Vestige
{

/// @brief Result of a KD-tree nearest-neighbor query.
struct KDSearchResult
{
    int frameIndex = -1;    ///< Index of the nearest frame
    float cost = 1e30f;     ///< Squared distance to the nearest frame
    int distanceEvaluations = 0; ///< Frames whose distance the search computed (diagnostics)
};

/// @brief Frames a search skips: the inclusive index range [first, last], and
/// a second one for frames that are neighbours across a loop's end.
/// A range is empty when its last < first, as by default.
struct KDExcludedRange
{
    int first = 0;
    int last = -1;
    int wrappedFirst = 0;
    int wrappedLast = -1;

    bool contains(int frame) const
    {
        return (frame >= first && frame <= last)
            || (frame >= wrappedFirst && frame <= wrappedLast);
    }
};

/// @brief KD-tree for nearest-neighbor search over feature vectors.
///
/// Built offline from a normalized feature matrix. Supports weighted distance
/// by pre-scaling features by sqrt(weight) before construction.
///
/// Leaf nodes contain up to MAX_LEAF_SIZE frames. Splits on the dimension
/// with highest variance using the median value. Each node keeps the box its
/// frames fill, and a search skips a node whose whole box is further away
/// than the best frame so far. A split plane alone prunes nothing for a query
/// far from every frame, which is what a character's wish usually gives
/// (3D_E-1420).
class KDTree
{
public:
    /// @brief Maximum frames per leaf node.
    static constexpr int MAX_LEAF_SIZE = 16;

    /// @brief findNearest() walks the tree only for this many frames or
    /// more; a smaller tree is searched by bruteForceSearch().
    static constexpr int MIN_FRAMES_FOR_TREE = 512;

    /// @brief Builds the KD-tree from a feature matrix.
    /// @param features Row-major feature matrix (numFrames × numFeatures).
    ///                 Must remain valid for the lifetime of the tree.
    /// @param numFrames Number of frames (rows).
    /// @param numFeatures Number of feature dimensions (columns).
    void build(const float* features, int numFrames, int numFeatures);

    /// @brief Finds the nearest neighbor to the query vector.
    /// @param query Feature vector (numFeatures floats).
    /// @param tagMask If non-zero, only frames whose tag ANDs with this mask
    ///               are considered. Pass 0 to search all frames.
    /// @param frameTags Per-frame tag bitmask array (same size as numFrames).
    ///                  May be nullptr if tagMask is 0.
    /// @param excluded Frames never returned, nor their distance computed.
    /// @return The frame index and squared distance of the best match.
    KDSearchResult findNearest(const float* query, uint32_t tagMask = 0,
                               const uint32_t* frameTags = nullptr,
                               KDExcludedRange excluded = {}) const;

    /// @brief Scans every frame the tag mask and excluded range allow, without
    /// the tree (what findNearest() does below MIN_FRAMES_FOR_TREE).
    KDSearchResult bruteForceSearch(const float* query, uint32_t tagMask = 0,
                                    const uint32_t* frameTags = nullptr,
                                    KDExcludedRange excluded = {}) const;

    /// @brief Whether the tree has been built.
    bool isBuilt() const;

    /// @brief Gets the number of frames in the tree.
    int getFrameCount() const;

    /// @brief How many times build() has built this tree (diagnostics).
    int getBuildCount() const;

private:
    struct Node
    {
        int leftChild = -1;       ///< Index into m_nodes; -1 = leaf node
        int rightChild = -1;

        // Leaf data
        int frameStart = 0;       ///< Start index in m_indices
        int frameCount = 0;       ///< Number of frames in this leaf
    };

    /// Distances are summed in this many lanes, which compilers turn into one
    /// vector instruction each. Rows and boxes are padded with zeros to it.
    static constexpr size_t LANES = 4;

    /// Which frames a search may return.
    struct Filter
    {
        uint32_t tagMask = 0;
        const uint32_t* frameTags = nullptr;
        KDExcludedRange excluded;

        bool rejects(int frame) const;
    };

    void buildRecursive(int nodeIndex, int start, int count);
    /// From the finished nodes: the boxes, and the rows in m_indices' order.
    void buildBoxesAndRows();
    void searchRecursive(int nodeIndex, const float* paddedQuery,
                         KDSearchResult& best, const Filter& filter) const;
    void searchLeaf(const Node& leaf, const float* paddedQuery,
                    KDSearchResult& best, const Filter& filter) const;
    /// Squared distance from the query to the nearest point of a node's box.
    float distanceToBox(int nodeIndex, const float* paddedQuery) const;
    float computeDistance(const float* a, const float* b) const;
    int findHighestVarianceDimension(int start, int count) const;

    const float* m_features = nullptr;
    int m_numFrames = 0;
    int m_numFeatures = 0;
    size_t m_paddedFeatures = 0;  ///< m_numFeatures rounded up to whole LANES.
    bool m_built = false;
    int m_buildCount = 0;

    std::vector<Node> m_nodes;
    std::vector<int> m_indices;  ///< Permuted frame indices
    std::vector<float> m_boxes;  ///< Per node: padded lows, then padded highs
    std::vector<float> m_rows;   ///< Padded rows in m_indices' order, so a leaf's are together
};

} // namespace Vestige
