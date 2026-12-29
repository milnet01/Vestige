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

#include <atomic>
#include <cstdint>
#include <memory>
#include <optional>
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

/// @brief What an animator is playing and how: what a scene file, the
///        Inspector and undo keep of it (3D_E-1425).
struct AnimatorPlayback
{
    std::string clip;     ///< Name of the chosen clip; empty = none.
    int clipIndex = -1;   ///< Its place in the model; tells apart clips that share a name.
    float time = 0.0f;    ///< Seconds into the clip.
    float speed = 1.0f;
    bool looping = true;
    bool playing = false;
    bool paused = false;
    RootMotionMode rootMotionMode = RootMotionMode::IGNORE;
    int rootMotionBone = 0;

    bool operator==(const AnimatorPlayback& o) const
    {
        return clip == o.clip && clipIndex == o.clipIndex && time == o.time && speed == o.speed
            && looping == o.looping && playing == o.playing && paused == o.paused
            && rootMotionMode == o.rootMotionMode && rootMotionBone == o.rootMotionBone;
    }
};

class IKComponent;

/// @brief A clip event the animator passed in its last update.
struct PassedClipEvent
{
    std::shared_ptr<AnimationClip> clip;  ///< Holds @a event, which is one of its own.
    const ClipEvent* event = nullptr;
    bool mirrored = false;  ///< Shown mirrored: event->mirroredName is its name.

    const std::string& name() const { return mirrored ? event->mirroredName : event->name; }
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
    SkeletonAnimator(const SkeletonAnimator&) = delete;  // see clone()
    SkeletonAnimator& operator=(const SkeletonAnimator&) = delete;

    /// @brief Per-frame update — advances playback and recomputes bone matrices.
    void update(float deltaTime) override;

    /// @brief Holds the pose: a clip plays only while the scene does. IK still
    ///        bends the held pose, so its target can be placed by eye.
    void updateInEditor(float deltaTime) override;

    /// @brief Deep copy for entity duplication.
    std::unique_ptr<Component> clone() const override;

    // --- Model (what a scene file keeps) ---

    /// @brief Takes the skeleton and clips of a model, replacing any it had.
    ///        Nothing plays until play() or setPlayback().
    /// @param assetPath The model's path below the asset root, kept for saving.
    ///        It is kept when the model could not be loaded (a null skeleton),
    ///        so saving the scene again does not lose it.
    void setModel(std::string assetPath, std::shared_ptr<Skeleton> skeleton,
                  std::vector<std::shared_ptr<AnimationClip>> clips);

    /// @brief The path setModel() was given; empty when built in code.
    const std::string& getModelPath() const { return m_modelPath; }

    /// @brief The chosen clip and how it plays. A clip that setPlayback()
    ///        asked for and the model lacks is still reported here.
    AnimatorPlayback getPlayback() const;

    /// @brief Takes up @a playback and poses the skeleton at its time. The
    ///        clip is found by index when the name there matches, else by
    ///        name; one the model lacks leaves nothing playing.
    void setPlayback(const AnimatorPlayback& playback);

    /// @brief setPlayback() for a character in play: its blend shapes keep their
    ///        weights, so a face does not lose its expression.
    void resumePlayback(const AnimatorPlayback& playback);

    /// @brief Poses the skeleton at the current time without advancing it, for
    ///        a scene that is not running.
    void applyPose();

    /// @brief Marks this animator as one the engine added to a face without
    ///        one, only to hold its blend shape weights.
    void setWeightCarrier() { m_addedForWeights = true; }

    /// @brief Whether it is such an animator still: neither saved nor shown in
    ///        the Inspector. Giving it a model, a skeleton or a clip makes it
    ///        an animator like any other.
    bool isWeightCarrier() const
    {
        return m_addedForWeights && m_modelPath.empty() && !m_skeleton && m_clips.empty();
    }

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

    /// @brief Gets every clip, in the model's order.
    const std::vector<std::shared_ptr<AnimationClip>>& getClips() const { return m_clips; }

    /// @brief Plays a clip by name. Restarts from the beginning (instant switch):
    ///        from its end when the speed is negative and it does not loop, also
    ///        where setSpeed() and setLooping() follow before the next update().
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

    /// @brief Sets playback speed multiplier (1.0 = normal; negative plays
    ///        backward). A clip that does not loop stops at the edge it runs to;
    ///        a speed that leads away from that edge sets it going again.
    void setSpeed(float speed);

    /// @brief Gets playback speed.
    float getSpeed() const;

    /// @brief Returns true if currently playing.
    bool isPlaying() const;

    /// @brief Gets the current playback time.
    float getCurrentTime() const;

    /// @brief True once a looping clip has been through a whole round, in either
    ///        direction, since it was started or last sought.
    bool hasPassedClipEnd() const { return m_passedClipEnd; }

    /// @brief How much of the active clip's round has been played, 0 to 1. Played
    ///        backward it grows too. 1 for a clip without length, or none.
    float getClipProgress() const;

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

    /// @brief Gets which joint is the root motion bone.
    int getRootMotionBone() const { return m_rootMotionBone; }

    /// @brief How fast the active clip carries its root joint over the ground,
    ///        at the current playback speed (per second, in the entity's units,
    ///        never negative). 0 for a clip that stays in place, or none.
    float getClipTravelSpeed() const;

    /// @brief Gets the root motion delta position accumulated this frame, in the
    ///        entity's space.
    glm::vec3 getRootMotionDeltaPosition() const;

    /// @brief Gets the root motion delta rotation accumulated this frame, in the
    ///        root joint's own axes.
    glm::quat getRootMotionDeltaRotation() const;

    // --- Clip events ---

    /// @brief The events of the active clip that the last update() passed, each
    ///        at most once, in the order it came by them. A seek passes none, and
    ///        neither does the clip a crossfade leaves. Valid until the next
    ///        update(), setModel() or clearPassedEvents().
    const std::vector<PassedClipEvent>& getPassedEvents() const { return m_passedEvents; }

    /// @brief For who has dealt with them: an animator that is not updated again
    ///        would go on reporting them.
    void clearPassedEvents() { m_passedEvents.clear(); }

    /// @brief True when any animator passed an event since this was last asked,
    ///        so that a frame without any costs no search for them.
    static bool takeAnyEventPassed()
    {
        return s_anyEventPassed.exchange(false, std::memory_order_relaxed);
    }

    // --- Driving from outside (motion matching) ---

    /// @brief While driven, a MotionMatcher picks the clips and corrects the
    ///        pose after update(). So update() leaves IK to finishDrivenPose(),
    ///        and an AnimationStateMachineComponent keeps its hands off.
    void setDriven(bool driven) { m_driven = driven; }
    bool isDriven() const { return m_driven; }

    /// @brief A pointer that is empty once this animator is gone, for a driver
    ///        that has to hand it back. It does not keep the animator alive.
    std::weak_ptr<SkeletonAnimator> getWeakHandle() const { return m_handle; }

    /// @brief Bends the corrected pose with the entity's IK component. The
    ///        driver calls it once per pose; does nothing unless driven.
    void finishDrivenPose();

    /// @brief Mirrors what the last update() reports besides the pose: the
    ///        root motion delta (across X = 0) and the sides of passed events.
    /// @param rootTurn The turn the mirrored root joint gets in its own space
    ///        (MotionDatabase::getRootMirrorTurn).
    void mirrorReportedMotion(const glm::quat& rootTurn);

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

    // Each mesh has a set of weights of its own: see Mesh::getMorphSet().

    /// @brief Gets a mesh's current morph target weights (sampled from WEIGHTS
    /// animation channels). Empty when nothing has driven them.
    const std::vector<float>& getMorphWeights(std::uint64_t morphSet = 0) const;

    /// @brief Gets the previous frame's morph target weights (for animated motion vectors).
    /// Equals the current weights on the first frame / frozen pose — zero motion delta then.
    const std::vector<float>& getPrevMorphWeights(std::uint64_t morphSet = 0) const;

    /// @brief Sets a morph weight by index (for procedural control, e.g., blink, look-at).
    /// @param index Morph target index.
    /// @param weight Weight value (typically 0.0 to 1.0).
    void setMorphWeight(int index, float weight, std::uint64_t morphSet = 0);

    /// @brief Resizes a set's weights (call once when the target count is known).
    void setMorphTargetCount(int count, std::uint64_t morphSet = 0);

    /// @brief Joint transforms in the space of the mesh they pose
    ///        (jointSpaceToCharacter), as of the last pose computed.
    const std::vector<glm::mat4>& getJointGlobalTransforms() const { return m_globalTransforms; }

    /// @brief Replaces the last pose's model-space joint transforms and
    /// rebuilds the bone matrices from them, for a pass that edits the pose
    /// in model space after update(). The local pose is untouched, so the
    /// next update() samples afresh. Ignored unless @a globals holds one
    /// transform per joint.
    void setJointGlobalTransforms(const std::vector<glm::mat4>& globals);

    /// @brief Changes each time the pose is recomputed from the local pose:
    /// every computeBoneMatrices() call, which a playing update() makes once
    /// (IK adds one), update(0) included, and each return to the bind pose.
    /// Unchanged by setJointGlobalTransforms(), and while paused, stopped or
    /// finished, unless root motion is on and the mesh was turned or scaled. So
    /// a post-pass can tell a fresh pose from one it has already edited.
    uint64_t getPoseGeneration() const { return m_poseGeneration; }

    /// @brief Joint local rotations. IKComponent edits these, then asks for a recompute.
    std::vector<glm::quat>& getLocalRotations() { return m_localRotations; }
private:
    /// @brief The morph target weights of one mesh.
    struct MorphSet
    {
        std::uint64_t id = 0;  ///< The mesh's getMorphSet().
        std::vector<float> weights;
        std::vector<float> previous;  ///< Last frame's, for motion vectors.
        /// The outgoing clip's this frame, in a crossfade; those it does not
        /// drive stay as they were when the fade began.
        std::vector<float> source;
        /// The rest value of each weight, from 0 up, that the playing clips drive.
        std::vector<float> clipRest;
    };

    /// @brief The set with that id, made if need be. Making one moves the others.
    MorphSet& morphSetAt(std::uint64_t morphSet);

    /// @brief The set with that id, or null when nothing has driven it.
    const MorphSet* findMorphSet(std::uint64_t morphSet) const;

    /// @brief The skeleton's joint count, 0 without one: a model may only have
    ///        blend shapes.
    int getJointCount() const { return m_skeleton ? m_skeleton->getJointCount() : 0; }

    /// @brief Whether a step takes the active clip, looping, through the end of a
    ///        round: the clip's end, or its start when it plays backward.
    /// @param before Playback time before the step.
    bool isRoundDone(float before, float step) const;

    /// @brief Turn and scale from the joints' space to the entity's; identity for
    ///        a mesh squashed flat, which has no way back.
    glm::mat3 jointsToEntity() const;

    /// @brief Whether root motion was taken out of the pose with the mesh at
    ///        another turn or scale than it has now.
    bool hasMeshTurned() const;

    /// @brief Whether a clip that does not loop is where it stops.
    bool isAtEndOfOneShot() const;

    /// @brief Works out m_stoppedAtClipEdge from where the clip is.
    void noteStoppedAtEdge();

    /// @brief Puts a clip that was started and not updated yet at its beginning,
    ///        which is its last instant when it plays backward and does not loop.
    void goToClipStart();

    /// @brief Makes the bone matrices those of the joints' global transforms.
    void rebuildBoneMatrices();

    /// @brief Makes room for all events of any one clip in m_passedEvents.
    void makeRoomForEvents();

    /// @brief Adds the active clip's events between two times to m_passedEvents.
    /// @param before, after Playback time before and after the step.
    /// @param wraps advanceAndSample()'s answer for the step.
    void notePassedEvents(float before, float after, float step, int wraps);

    /// @brief The entity's IK component when it would bend the pose, or null.
    const IKComponent* findWorkingIk() const;

    /// @brief Sets the local pose to what gives the current global pose.
    void takeLocalsFromGlobals();

    /// @brief Evaluates all channels of the current clip at the current time,
    /// then walks the joint hierarchy to compute global transforms and bone matrices.
    void computeBoneMatrices();

    /// @brief Advances a clip's time and samples all channels into the given pose
    /// buffers. Joints the clip has no channel for get their bind pose; morph
    /// weights it has none for are left as they are.
    /// @param speed, looping The clip's own playback settings: an outgoing clip keeps
    /// the ones it had when the crossfade began.
    /// @return How many times a looping clip wrapped: positive forward, negative when
    /// playing backward, 0 when it did not wrap or does not loop.
    int advanceAndSample(int clipIndex, float& time, float deltaTime,
                         float speed, bool looping,
                         std::vector<glm::vec3>& translations,
                         std::vector<glm::quat>& rotations,
                         std::vector<glm::vec3>& scales,
                         std::vector<float> MorphSet::* morphWeights);

    /// @brief Advances and samples the active clip into the local pose. A morph
    ///        weight that an earlier clip drove and this one does not goes back
    ///        to rest.
    /// @return As advanceAndSample().
    int sampleActiveClip(float deltaTime);

    /// @brief Puts the morph weights that clips have driven back to rest.
    void restClipDrivenWeights();

    /// @brief Notes the rest values of the weights a WEIGHTS channel drives,
    ///        and makes room for them.
    static void noteClipDrivesWeights(MorphSet& set, const AnimationChannel& channel,
                                      size_t targetCount);

    /// @brief How far a clip moves and turns its root joint in one update.
    struct RootStep
    {
        glm::vec3 travel{0.0f};
        glm::quat turn{1.0f, 0.0f, 0.0f, 0.0f};
    };

    /// @brief A clip's own root step between two of its times, whole loops
    ///        included. No step while root motion is ignored, or without a clip.
    /// @param wraps advanceAndSample()'s answer for the step.
    RootStep rootStepOf(int clipIndex, float before, float after, int wraps) const;

    /// @brief Reports the root's step as this update's delta, and takes the root
    /// bone's horizontal place and its turn from the bind pose's heading out of
    /// the pose. Its height and lean stay. Up is the entity's, not the joints'.
    void extractRootMotion(const RootStep& step);

    /// @brief Allocates pose buffers and initializes from bind pose.
    void initializeBuffers();

    /// @brief Puts every joint's local transform back to the bind pose.
    void resetToBindPose();

    /// @brief Puts the joints and the mesh in the bind pose.
    void showBindPose();

    /// @brief Poses the skeleton at the current time of the active clip. A clip
    ///        without length is a still pose.
    void sampleHeldPose();

    /// @brief Makes the held pose anew from the clip and bends it with the IK.
    void poseAgain();

    /// @brief Bends the pose with the entity's IK component, if one is at work.
    void applyIk();

    /// @brief Takes the pose as last frame's, before this frame's is computed.
    void keepPreviousPose();

    /// @brief Makes the previous pose the current one, unless there is one.
    void seedPreviousPose();

    /// @brief The clip setPlayback() means, or -1. See setPlayback().
    int findClip(const std::string& name, int index) const;

    /// Owns nothing: see getWeakHandle().
    std::shared_ptr<SkeletonAnimator> m_handle{this, [](SkeletonAnimator*) {}};

    bool m_addedForWeights = false;  ///< See setWeightCarrier().
    bool m_driven = false;           ///< See setDriven().
    bool m_ikHeld = false;           ///< updateInEditor() last showed an IK pose.
    std::string m_modelPath;
    /// What setPlayback() asked for when the model has no such clip.
    std::optional<AnimatorPlayback> m_missingClip;
    std::shared_ptr<Skeleton> m_skeleton;
    std::vector<std::shared_ptr<AnimationClip>> m_clips;
    int m_activeClipIndex = -1;

    float m_currentTime = 0.0f;
    float m_speed = 1.0f;
    bool m_looping = true;
    bool m_paused = false;
    bool m_playing = false;
    bool m_atClipStart = false;        ///< Started, and not updated or sought since.
    bool m_stoppedAtClipEdge = false;  ///< A clip that does not loop ran to its end. See setSpeed().
    bool m_passedClipEnd = false;    ///< See hasPassedClipEnd().

    // Per-joint local transforms (written by sampler each frame)
    std::vector<glm::vec3> m_localTranslations;
    std::vector<glm::quat> m_localRotations;
    std::vector<glm::vec3> m_localScales;

    // The bind pose, split once per skeleton: every sample starts from it.
    std::vector<glm::vec3> m_bindTranslations;
    std::vector<glm::quat> m_bindRotations;
    std::vector<glm::vec3> m_bindScales;

    std::vector<PassedClipEvent> m_passedEvents;
    static std::atomic<bool> s_anyEventPassed;

    // Intermediate: global transform per joint (before inverse bind)
    std::vector<glm::mat4> m_globalTransforms;
    uint64_t m_poseGeneration = 0;

    // Final output: jointGlobalTransform * inverseBindMatrix
    std::vector<glm::mat4> m_boneMatrices;

    // --- Previous-frame pose (for animated motion vectors, R2) ---
    // Snapshot of last frame's m_boneMatrices, captured at the top of
    // update() before this frame's pose is recomputed (capture-before-recompute).
    std::vector<glm::mat4> m_prevBoneMatrices;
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

    // --- Morph target weights, one set per mesh: a handful at most ---
    std::vector<MorphSet> m_morphSets;

    // --- Root motion state ---
    RootMotionMode m_rootMotionMode = RootMotionMode::IGNORE;
    int m_rootMotionBone = 0;
    glm::vec3 m_rootMotionDeltaPos = glm::vec3(0.0f);
    glm::quat m_rootMotionDeltaRot = glm::quat(1.0f, 0.0f, 0.0f, 0.0f);
    glm::mat3 m_rootMotionSpace{1.0f};     ///< jointsToEntity() when the pose was made.
    bool m_rootMotionInitialized = false;  ///< An update has run since the start or a seek.
};

} // namespace Vestige
