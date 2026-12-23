// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file motion_database.h
/// @brief Motion matching database — stores feature vectors and supports search.
#pragma once

#include "animation/feature_vector.h"
#include "animation/kd_tree.h"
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
    /// Reserved: MotionDatabase::search() sets it on every frame it may
    /// enter for an unmasked search. Do not tag frames with it.
    constexpr uint32_t RESERVED_ANY_FRAME = 0x80000000u;
}

/// @brief An animation clip entry with optional per-frame tags.
struct AnimClipEntry
{
    std::shared_ptr<AnimationClip> clip;
    uint32_t defaultTags = 0;  ///< Applied to all frames unless overridden
    /// It ends in the pose it starts in, so it can play on past its end: the
    /// look-ahead runs through the loop point. See MotionDatabase::isSeamlessLoop.
    bool loops = false;
};

/// @brief Where a clip's frames are in the database, and what its loop does.
struct ClipSpan
{
    int firstFrame = -1;       ///< Of its plain frames; -1 when it gave none.
    int frameCount = 0;
    float duration = 0.0f;     ///< Seconds.
    bool loops = false;        ///< See AnimClipEntry::loops.
    glm::vec3 startRoot{0.0f}; ///< Root place at time 0.
    glm::vec3 endRoot{0.0f};   ///< Root place at the clip's end.
    float loopTurn = 0.0f;     ///< Heading at the end less the one at the start (radians).
    /// A short loop is a gait: its look-ahead is the even travel and turn below,
    /// without the sway and twist of each step.
    bool isGait = false;
    glm::vec3 gaitVelocity{0.0f}; ///< As the character sees it (m/s).
    float gaitTurnRate = 0.0f;    ///< Radians per second.
};

/// @brief Result of a motion database search.
struct MotionSearchResult
{
    int frameIndex = -1;       ///< Index in the database
    float cost = 1e30f;        ///< Squared distance cost
    int clipIndex = -1;        ///< Source clip index
    float clipTime = 0.0f;     ///< Time within source clip
    bool mirrored = false;     ///< Whether the frame is mirrored
    float currentFrameCost = 1e30f; ///< Least cost of search()'s excludeFrame (the caller's current frame) and the frames excluded round it; 1e30 when none
    int distanceEvaluations = 0; ///< Frames whose distance the search computed, currentFrameCost's excluded (diagnostics)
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

    /// @brief The longest clip build() takes. A mistaken last key can stretch a
    ///        clip to days, which would fill the memory.
    static constexpr float MAX_CLIP_SECONDS = 600.0f;

    /// @brief The most frames build() makes, mirrored ones included.
    static constexpr int MAX_FRAMES = 60000;

    /// @brief The fastest a clip's first joint may move, in m/s for a person whose
    ///        joints reach a metre from it; for other sizes, in proportion.
    static constexpr float MAX_ROOT_SPEED = 100.0f;

    /// @brief Builds the database from animation clips. A clip is left out, with
    ///        a warning, when it is too long, does not fit within MAX_FRAMES any
    ///        more, moves faster than MAX_ROOT_SPEED, or has a key, on any
    ///        channel, with a number no pose can have.
    /// @param schema Feature schema defining extraction.
    /// @param clips Animation clips to include.
    /// @param skeleton The character skeleton.
    /// @param sampleRate Frames per second for sampling (default 30).
    /// @param mirrorPairs Bone index pairs (left, right). When given, every
    ///        frame also gets a mirrored copy, as addMirroredFrames() adds,
    ///        within the one feature and search-index pass.
    void build(const FeatureSchema& schema,
               const std::vector<AnimClipEntry>& clips,
               const Skeleton& skeleton,
               float sampleRate = 30.0f,
               const std::vector<std::pair<int, int>>& mirrorPairs = {});

    /// @brief Searches for the best matching frame.
    /// @param query Unnormalized feature vector (will be normalized internally).
    /// @param tagMask If non-zero, only frames matching this tag mask are considered.
    /// @param excludeFrame Current playback frame (-1 for none).
    /// @param excludeRadius When above 0, frames of excludeFrame's clip and
    ///        mirror side within this many frames of it, itself included,
    ///        are not returned.
    /// @return Best matching frame info.
    ///
    /// Allocates nothing once the calling thread has searched a database
    /// with this many features.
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

    /// @brief Gets a clip's span. An empty one when @a clipIndex is out of range.
    const ClipSpan& getClipSpan(int clipIndex) const;

    /// @brief The last frame at or before @a time in a clip's stretch, or -1.
    int frameAt(int clipIndex, bool mirrored, float time) const;

    /// @brief How far a root rotation has turned from the bind pose about +Y
    ///        (radians): the character's heading in model space.
    float rootHeading(const glm::quat& rootRotation) const;

    /// @brief Takes the root's travel and turn, and their rates, out of a pose,
    ///        as SkeletonAnimator does with root motion on. Height and lean stay.
    void makeRootRelative(SkeletonPose& pose) const;

    /// @brief True when a clip ends in the pose it starts in, the root's travel
    ///        and turn aside.
    static bool isSeamlessLoop(const AnimationClip& clip, const Skeleton& skeleton);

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

    /// @brief How many times the search index has been built (diagnostics).
    int getSearchStructureBuildCount() const { return m_kdTree.getBuildCount(); }

    /// @brief Frames per second the clips were sampled at (set by build()).
    float getSampleRate() const { return m_sampleRate; }

    /// @brief Adds mirrored frames to the database (doubles frame count),
    /// re-extracting features and rebuilding the search index. build() with
    /// mirror pairs gives the same database in one pass. Does nothing (and
    /// logs a warning) when the database already holds mirrored frames.
    /// @param leftRightPairs Bone index pairs (left, right) for mirroring.
    void addMirroredFrames(const std::vector<std::pair<int, int>>& leftRightPairs);

    /// @brief The bone pairs addMirroredFrames() was given (empty if none).
    const std::vector<std::pair<int, int>>& getMirrorPairs() const;

    /// @brief Mirrors a pose as addMirroredFrames() stores it: mirrorPose(),
    ///        then each joint turned so that its mesh is mirrored too. A joint
    ///        whose axes are not the mirror image of its partner's (a pelvis
    ///        that points sideways, say) would turn its mesh round otherwise.
    void mirror(SkeletonPose& pose) const;

    /// @brief The turn mirror() gives the root joint in its own space.
    glm::quat getRootMirrorTurn() const;

    /// @brief Mirrors a model-space pose across X = 0, swapping each
    /// left/right bone pair.
    static void mirrorPose(SkeletonPose& pose,
                           const std::vector<std::pair<int, int>>& leftRightPairs);

private:
    /// Samples a clip into frames, at most @a frameLimit of them in all.
    void sampleClip(int clipIdx, const AnimClipEntry& entry,
                    const Skeleton& skeleton, float sampleRate, int frameLimit);
    /// Appends a mirrored copy of every frame's pose and info.
    void appendMirroredFrames(const std::vector<std::pair<int, int>>& leftRightPairs);
    /// From the poses: features, normalisation, weighting, search tags and
    /// the search index.
    void buildFeaturesAndIndex();
    void extractFeatures();
    /// Works out a looping clip's ClipSpan::isGait and what goes with it.
    void findGait(ClipSpan& span) const;
    /// How far the root goes in the @a seconds after a frame, as the character
    /// sees it there, and how far it turns.
    void lookAhead(int frame, float seconds, glm::vec3& outTravel, float& outTurn) const;
    /// The root's place and heading @a seconds after a frame, sway and all.
    void rootAhead(int frame, float seconds, glm::vec3& outPosition, float& outHeading) const;
    /// Frames search() skips for this exclusion (empty when radius <= 0).
    KDExcludedRange excludedRange(int excludeFrame, int excludeRadius) const;
    /// Squared distance between a normalised, weighted query and a frame's row.
    float rowCost(const float* query, int frameIndex) const;

    FeatureSchema m_schema;
    int m_numFeatures = 0;

    // Per-frame data
    std::vector<float> m_features;       ///< Row-major: numFrames × numFeatures
    std::vector<FrameInfo> m_frameInfo;
    std::vector<ClipSpan> m_spans;       ///< Per clip given to build()
    int m_plainFrameCount = 0;           ///< Mirrored frames follow the plain ones
    glm::quat m_rootRest{1.0f, 0.0f, 0.0f, 0.0f}; ///< Of m_bindRotations, the root joint's
    std::vector<SkeletonPose> m_poses;
    std::vector<std::pair<int, int>> m_mirrorPairs;
    std::vector<glm::quat> m_bindRotations; ///< Per joint, model space
    std::vector<glm::quat> m_mirrorTurns;   ///< Per joint: see mirror()

    // Normalization and weighting
    FeatureNormalizer m_normalizer;
    std::vector<float> m_sqrtWeights;    ///< Per feature; rows are pre-scaled by these

    // Per-frame tags as the search filters them: 0 for a NO_ENTRY frame;
    // m_searchTagsAny also sets RESERVED_ANY_FRAME, for unmasked searches.
    std::vector<uint32_t> m_searchTags;
    std::vector<uint32_t> m_searchTagsAny;

    // Search acceleration
    KDTree m_kdTree;
    bool m_built = false;

    float m_sampleRate = 30.0f;
};

} // namespace Vestige
