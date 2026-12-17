// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file motion_database.h
/// @brief Motion matching database — stores feature vectors and supports search.
#pragma once

#include "experimental/animation/feature_vector.h"
#include "experimental/animation/kd_tree.h"
#include "animation/animation_clip.h"
#include "animation/skeleton.h"

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Vestige
{

/// @brief Information about a single frame in the motion database.
struct FrameInfo
{
    int clipIndex = -1;        ///< Which animation clip this frame belongs to
    float clipTime = 0.0f;     ///< Time within that clip
    uint32_t tags = 0;         ///< Bitmask of annotation tags
    bool mirrored = false;     ///< Whether this is a mirrored frame
};

/// @brief Common tag bits for frame annotation.
namespace MotionTags
{
    constexpr uint32_t LOCOMOTION = 0x01;
    constexpr uint32_t IDLE       = 0x02;
    constexpr uint32_t TURNING    = 0x04;
    constexpr uint32_t STOPPING   = 0x08;
    constexpr uint32_t STARTING   = 0x10;
    constexpr uint32_t JUMPING    = 0x20;
    constexpr uint32_t NO_ENTRY   = 0x80; ///< Do not transition TO this frame
}

/// @brief An animation clip entry with optional per-frame tags.
struct AnimClipEntry
{
    std::shared_ptr<AnimationClip> clip;
    uint32_t defaultTags = 0;  ///< Applied to all frames unless overridden
};

/// @brief Result of a motion database search.
struct MotionSearchResult
{
    int frameIndex = -1;       ///< Index in the database
    float cost = 1e30f;        ///< Squared distance cost
    int clipIndex = -1;        ///< Source clip index
    float clipTime = 0.0f;     ///< Time within source clip
    bool mirrored = false;     ///< Whether the frame is mirrored
    float currentFrameCost = 1e30f; ///< Cost of search()'s excludeFrame (the caller's current frame); 1e30 when none
};

/// @brief Preprocessed motion matching database.
///
/// Stores a feature matrix (N frames × M features), normalization parameters,
/// per-frame metadata, and a KD-tree for fast search. Built offline from
/// animation clips using a FeatureSchema.
class MotionDatabase
{
public:
    MotionDatabase() = default;

    // The KD-tree points into m_features, so a copy would point at the
    // source's buffer. A move hands the buffer over with its pointer intact.
    MotionDatabase(const MotionDatabase&) = delete;
    MotionDatabase& operator=(const MotionDatabase&) = delete;
    MotionDatabase(MotionDatabase&&) noexcept = default;
    MotionDatabase& operator=(MotionDatabase&&) noexcept = default;

    /// @brief Builds the database from animation clips.
    /// @param schema Feature schema defining extraction.
    /// @param clips Animation clips to include.
    /// @param skeleton The character skeleton.
    /// @param sampleRate Frames per second for sampling (default 30).
    void build(const FeatureSchema& schema,
               const std::vector<AnimClipEntry>& clips,
               const Skeleton& skeleton,
               float sampleRate = 30.0f);

    /// @brief Searches for the best matching frame.
    /// @param query Unnormalized feature vector (will be normalized internally).
    /// @param tagMask If non-zero, only frames matching this tag mask are considered.
    /// @param excludeFrame Frame index to exclude (current playback, -1 to skip).
    /// @param excludeRadius Frames within this range of excludeFrame are also excluded.
    /// @return Best matching frame info.
    MotionSearchResult search(const float* query, uint32_t tagMask = 0,
                              int excludeFrame = -1, int excludeRadius = 0) const;

    /// @brief Normalizes a query vector in-place using the database's mean/stddev.
    void normalizeQuery(float* query) const;

    /// @brief Gets the number of frames in the database.
    int getFrameCount() const;

    /// @brief Gets the number of feature dimensions.
    int getFeatureCount() const;

    /// @brief Whether two frames belong to the same clip on the same mirror
    /// side: one stretch that plays straight through. A clip's mirrored
    /// frames share its clip index, so the index alone does not say this.
    /// False when either frame is out of range.
    bool isSameClipAndSide(int frameA, int frameB) const;

    /// @brief Gets frame info for a given frame index.
    const FrameInfo& getFrameInfo(int frameIndex) const;

    /// @brief Gets the skeleton pose data for a frame.
    const SkeletonPose& getPose(int frameIndex) const;

    /// @brief The frame's feature row as searched: normalised and weighted,
    ///        getFeatureCount() floats. Null when @a frameIndex is out of range.
    const float* getFeatures(int frameIndex) const;

    /// @brief Gets the feature schema.
    const FeatureSchema& getSchema() const;

    /// @brief Gets the normalizer.
    const FeatureNormalizer& getNormalizer() const;

    /// @brief Whether the database has been built.
    bool isBuilt() const;

    /// @brief Frames per second the clips were sampled at (set by build()).
    float getSampleRate() const { return m_sampleRate; }

    /// @brief Adds mirrored frames to the database (doubles frame count).
    /// @param leftRightPairs Bone index pairs (left, right) for mirroring.
    void addMirroredFrames(const std::vector<std::pair<int, int>>& leftRightPairs);

    /// @brief The bone pairs addMirroredFrames() was given (empty if none).
    const std::vector<std::pair<int, int>>& getMirrorPairs() const;

    /// @brief Mirrors a model-space pose across X = 0, swapping each
    /// left/right bone pair: what addMirroredFrames() stores for a frame.
    static void mirrorPose(SkeletonPose& pose,
                           const std::vector<std::pair<int, int>>& leftRightPairs);

private:
    void sampleClip(int clipIdx, const AnimClipEntry& entry,
                    const Skeleton& skeleton, float sampleRate);
    void extractFeatures();
    void buildSearchStructure();
    /// Squared distance between a normalised, weighted query and a frame's row.
    float rowCost(const float* query, int frameIndex) const;

    FeatureSchema m_schema;
    int m_numFeatures = 0;

    // Per-frame data
    std::vector<float> m_features;       ///< Row-major: numFrames × numFeatures
    std::vector<FrameInfo> m_frameInfo;
    std::vector<SkeletonPose> m_poses;
    std::vector<std::pair<int, int>> m_mirrorPairs;

    // Normalization
    FeatureNormalizer m_normalizer;

    // Search acceleration
    KDTree m_kdTree;
    bool m_built = false;

    // Clips (kept for reference)
    std::vector<AnimClipEntry> m_clips;
    float m_sampleRate = 30.0f;
};

} // namespace Vestige
