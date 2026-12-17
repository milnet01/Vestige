// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file skeleton_animator.h
/// @brief Component that plays skeletal animations and computes bone matrices.
#pragma once

#include "animation/skeleton.h"
#include "animation/animation_clip.h"
#include "scene/component.h"

#include <glm/glm.hpp>
#include <glm/gtc/quaternion.hpp>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Vestige
{

/// @brief Root motion application mode.
enum class RootMotionMode
{
    IGNORE,              ///< Root motion discarded; game code controls movement
    APPLY_TO_TRANSFORM   ///< Delta is computed and exposed; the caller must apply it (nothing here moves the entity)
};

/// @brief Component that drives skeletal animation playback on an entity.
/// Attach to the root entity of a skinned model. Each frame, update() advances
/// playback, samples keyframes, walks the joint hierarchy, and computes the
/// final bone matrices for GPU upload.
///
/// Supports crossfade blending between two clips and root motion extraction.
class SkeletonAnimator : public Component
{
public:
    SkeletonAnimator();
    ~SkeletonAnimator() override;

    /// @brief Per-frame update — advances playback and recomputes bone matrices.
    void update(float deltaTime) override;

    /// @brief Deep copy for entity duplication.
    std::unique_ptr<Component> clone() const override;

    // --- Skeleton ---

    /// @brief Sets the skeleton (shared — multiple instances can share one).
    void setSkeleton(std::shared_ptr<Skeleton> skeleton);

    /// @brief Gets the skeleton.
    const std::shared_ptr<Skeleton>& getSkeleton() const;

    // --- Clip Management ---

    /// @brief Adds an animation clip (shared between instances).
    void addClip(std::shared_ptr<AnimationClip> clip);

    /// @brief Gets the number of available clips.
    int getClipCount() const;

    /// @brief Gets a clip by index.
    const std::shared_ptr<AnimationClip>& getClip(int index) const;

    /// @brief Plays a clip by name. Restarts from the beginning (instant switch).
    void play(const std::string& clipName);

    /// @brief Plays a clip by index. Restarts from the beginning (instant switch).
    void playIndex(int index);

    /// @brief Stops playback.
    void stop();

    /// @brief Pauses or unpauses.
    void setPaused(bool paused);

    /// @brief Returns true if paused.
    bool isPaused() const;

    /// @brief Sets looping.
    void setLooping(bool loop);

    /// @brief Returns true if looping.
    bool isLooping() const;

    /// @brief Sets playback speed multiplier (1.0 = normal).
    void setSpeed(float speed);

    /// @brief Gets playback speed.
    float getSpeed() const;

    /// @brief Returns true if currently playing.
    bool isPlaying() const;

    /// @brief Gets the current playback time.
    float getCurrentTime() const;

    /// @brief Gets the active clip index (-1 if none).
    int getActiveClipIndex() const;

    /// @brief Seeks the active clip to @a time seconds; the next update()
    /// samples from there. Root motion restarts its baseline, so the jump
    /// is not reported as travel.
    void setCurrentTime(float time);

    // --- Crossfade Blending ---

    /// @brief Crossfade from the current clip to a new clip by name.
    /// @param clipName Name of the target clip.
    /// @param duration Crossfade duration in seconds (0 = instant switch).
    void crossfadeTo(const std::string& clipName, float duration);

    /// @brief Crossfade from the current clip to a new clip by index.
    void crossfadeToIndex(int index, float duration);

    /// @brief Returns true if currently crossfading between two clips.
    bool isCrossfading() const;

    // --- Root Motion ---

    /// @brief Sets the root motion mode.
    void setRootMotionMode(RootMotionMode mode);

    /// @brief Gets the current root motion mode.
    RootMotionMode getRootMotionMode() const;

    /// @brief Sets which joint is the root motion bone (default: 0).
    void setRootMotionBone(int jointIndex);

    /// @brief Gets the root motion delta position accumulated this frame.
    glm::vec3 getRootMotionDeltaPosition() const;

    /// @brief Gets the root motion delta rotation accumulated this frame.
    glm::quat getRootMotionDeltaRotation() const;

    // --- Output ---

    /// @brief Gets the final bone matrices for GPU upload.
    /// Each matrix is: jointGlobalTransform * inverseBindMatrix.
    const std::vector<glm::mat4>& getBoneMatrices() const;

    /// @brief Gets the previous frame's bone matrices (for animated motion vectors).
    /// Equals the current matrices on the first frame and whenever the pose is frozen
    /// (paused/stopped), so the resulting pose-motion delta is zero in those cases.
    const std::vector<glm::mat4>& getPrevBoneMatrices() const;

    /// @brief Whether this animator has valid bone data to render.
    bool hasBones() const;

    // --- Morph Targets ---

    /// @brief Gets the current morph target weights (sampled from WEIGHTS animation channels).
    /// Empty if no WEIGHTS channels are present.
    const std::vector<float>& getMorphWeights() const;

    /// @brief Gets the previous frame's morph target weights (for animated motion vectors).
    /// Equals the current weights on the first frame / frozen pose — zero motion delta then.
    const std::vector<float>& getPrevMorphWeights() const;

    /// @brief Sets a morph weight by index (for procedural control, e.g., blink, look-at).
    /// @param index Morph target index.
    /// @param weight Weight value (typically 0.0 to 1.0).
    void setMorphWeight(int index, float weight);

    /// @brief Resizes the morph weight array (call once when the target count is known).
    void setMorphTargetCount(int count);

    /// @brief Joint transforms in model space, as of the last pose computed.
    const std::vector<glm::mat4>& getJointGlobalTransforms() const { return m_globalTransforms; }

    /// @brief Replaces the last pose's model-space joint transforms and
    /// rebuilds the bone matrices from them, for a pass that edits the pose
    /// in model space after update(). The local pose is untouched, so the
    /// next update() samples afresh. Ignored unless @a globals holds one
    /// transform per joint.
    void setJointGlobalTransforms(const std::vector<glm::mat4>& globals);

    /// @brief Changes each time the pose is recomputed from the local pose:
    /// every computeBoneMatrices() call, which a playing update() makes once
    /// (twice with IK), update(0) included. Unchanged while paused, stopped
    /// or finished, and by setJointGlobalTransforms(), so a post-pass can
    /// tell a fresh pose from one it has already edited.
    uint64_t getPoseGeneration() const { return m_poseGeneration; }

    /// @brief Joint local rotations. IKComponent edits these, then asks for a recompute.
    std::vector<glm::quat>& getLocalRotations() { return m_localRotations; }
private:
    /// @brief Evaluates all channels of the current clip at the current time,
    /// then walks the joint hierarchy to compute global transforms and bone matrices.
    void computeBoneMatrices();

    /// @brief Advances a clip's time and samples all channels into the given pose buffers.
    /// @param speed, looping The clip's own playback settings: an outgoing clip keeps
    /// the ones it had when the crossfade began.
    /// @return How many times a looping clip wrapped: positive forward, negative when
    /// playing backward, 0 when it did not wrap or does not loop.
    int advanceAndSample(int clipIndex, float& time, float deltaTime,
                         float speed, bool looping,
                         std::vector<glm::vec3>& translations,
                         std::vector<glm::quat>& rotations,
                         std::vector<glm::vec3>& scales);

    /// @brief The root travel a clip's loop points add to this frame's delta.
    ///
    /// A wrap jumps the root from its end pose back to its start pose. The travel
    /// lost there is the clip's whole start-to-end root motion, once per wrap, so
    /// this adds it back, scaled by the clip's blend weight.
    void addRootWrapTravel(int clipIndex, int wraps, float weight,
                           glm::vec3& offset, glm::quat& turn) const;

    /// @brief Extracts root motion delta and zeroes the root bone's horizontal motion.
    /// @param wrapOffset Travel lost at loop points this frame (addRootWrapTravel).
    /// @param wrapTurn Turn lost at loop points this frame (addRootWrapTravel).
    void extractRootMotion(const glm::vec3& wrapOffset, const glm::quat& wrapTurn);

    /// @brief Allocates pose buffers and initializes from bind pose.
    void initializeBuffers();

    std::shared_ptr<Skeleton> m_skeleton;
    std::vector<std::shared_ptr<AnimationClip>> m_clips;
    int m_activeClipIndex = -1;

    float m_currentTime = 0.0f;
    float m_speed = 1.0f;
    bool m_looping = true;
    bool m_paused = false;
    bool m_playing = false;

    // Per-joint local transforms (written by sampler each frame)
    std::vector<glm::vec3> m_localTranslations;
    std::vector<glm::quat> m_localRotations;
    std::vector<glm::vec3> m_localScales;

    // Intermediate: global transform per joint (before inverse bind)
    std::vector<glm::mat4> m_globalTransforms;
    uint64_t m_poseGeneration = 0;

    // Final output: jointGlobalTransform * inverseBindMatrix
    std::vector<glm::mat4> m_boneMatrices;

    // --- Previous-frame pose (for animated motion vectors, R2) ---
    // Snapshot of last frame's m_boneMatrices / m_morphWeights, captured at the top of
    // update() before this frame's pose is recomputed (capture-before-recompute).
    std::vector<glm::mat4> m_prevBoneMatrices;
    std::vector<float> m_prevMorphWeights;
    bool m_prevPoseValid = false;        ///< false until seeded on the first update

    // --- Crossfade state ---
    bool m_crossfading = false;
    float m_crossfadeTime = 0.0f;
    float m_crossfadeDuration = 0.0f;
    int m_sourceClipIndex = -1;         ///< -1 = frozen pose (no clip to advance)
    float m_sourceTime = 0.0f;
    float m_sourceSpeed = 1.0f;         ///< The outgoing clip's speed when the fade began
    bool m_sourceLooping = true;        ///< The outgoing clip's looping when the fade began
    std::vector<glm::vec3> m_sourceTranslations;
    std::vector<glm::quat> m_sourceRotations;
    std::vector<glm::vec3> m_sourceScales;
    /// The outgoing clip's morph weights this frame. Both clips sample into
    /// m_morphWeights, so the source's are copied here before the target's land.
    std::vector<float> m_sourceMorphWeights;

    // --- Morph target weights ---
    std::vector<float> m_morphWeights;

    // --- Root motion state ---
    RootMotionMode m_rootMotionMode = RootMotionMode::IGNORE;
    int m_rootMotionBone = 0;
    glm::vec3 m_rootMotionDeltaPos = glm::vec3(0.0f);
    glm::quat m_rootMotionDeltaRot = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    glm::vec3 m_prevRootPos = glm::vec3(0.0f);
    glm::quat m_prevRootRot = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    bool m_rootMotionInitialized = false;
};

} // namespace Vestige
