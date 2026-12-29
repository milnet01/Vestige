// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file facial_animation.h
/// @brief FacialAnimator component: emotion presets, eye animation, and lip sync layering.
#pragma once

#include "animation/eye_controller.h"
#include "animation/facial_presets.h"
#include "animation/viseme_map.h"
#include "animation/morph_target.h"

#include <array>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace Vestige
{

class SkeletonAnimator;

/// @brief Drives facial blend shape animation. A scene uses it through
///        FacialAnimationComponent, which FacialAnimationSystem drives.
///
/// Manages three additive layers:
///   1. Emotion (base): Preset expressions with smooth crossfade transitions
///   2. Eye (additive): Procedural blink, look-at gaze, and saccade noise
///   3. Lip sync (regional override): Overrides mouth/jaw shapes (written by LipSyncPlayer)
///
/// Each frame, the layers are merged into getWeights(), and written to a
/// SkeletonAnimator if one is set. Requires mapBlendShapes() to be called once at
/// setup time to resolve ARKit shape names to indices; the per-frame merge then
/// works on those indices and allocates nothing.
class FacialAnimator
{
public:
    FacialAnimator();
    ~FacialAnimator();

    /// @brief Per-frame update: advances emotion transition, eye animation, and merges layers.
    void update(float deltaTime);

    // --- Setup ---

    /// @brief Sets a SkeletonAnimator to write the weights to, for one mesh whose
    ///        shapes are the mapped ones and that uses set 0. Null for none.
    void setAnimator(SkeletonAnimator* animator);

    /// @brief The weight of each mapped shape, in the order mapBlendShapes() got
    ///        them, as of the last update(). 0 for one that drivesShape() denies.
    const std::vector<float>& getWeights() const { return m_weights; }

    /// @brief Builds the name-to-index mapping from the model's morph target data.
    /// Call once after loading the model. Lip sync weights already set carry
    /// over by shape name.
    void mapBlendShapes(const MorphTargetData& morphData);

    /// @brief Builds the name-to-index mapping from a list of shape names.
    /// Convenience overload for testing and manual setup.
    void mapBlendShapes(const std::vector<std::string>& shapeNames);

    /// @brief Returns true if blend shapes have been mapped.
    bool isMapped() const;

    /// @brief Whether some layer moves the shape of this name: an expression,
    ///        the eyes, or lip sync's mouth, jaw and tongue. update() leaves
    ///        every other shape at the weight it has, which may be the model's
    ///        own default or an animation's.
    static bool drivesShape(const std::string& name);

    // --- Emotions ---

    /// @brief Transitions to an emotion over the given duration (seconds).
    void setEmotion(Emotion emotion, float transitionDuration = 0.5f);

    /// @brief Sets an emotion immediately with no transition.
    void setEmotionImmediate(Emotion emotion);

    /// @brief Gets the current (fully transitioned) emotion.
    Emotion getCurrentEmotion() const;

    /// @brief Gets the target emotion (may differ during transition).
    Emotion getTargetEmotion() const;

    /// @brief Returns true if an emotion transition is in progress, including
    ///        one back to the emotion the face is currently at.
    bool isTransitioning() const;

    /// @brief Sets the global emotion intensity multiplier [0, 1].
    void setEmotionIntensity(float intensity);

    /// @brief Gets the current emotion intensity multiplier.
    float getEmotionIntensity() const;

    /// @brief Manually blends between two emotions at parameter t [0, 1].
    /// Sets the result as the current emotion state (no transition).
    void blendEmotions(Emotion a, Emotion b, float t);

    // --- Eye controller ---

    /// @brief Gets the eye controller for blink/gaze configuration.
    EyeController& getEyeController();
    const EyeController& getEyeController() const;

    // --- Lip sync layer (LipSyncPlayer writes here) ---

    /// @brief Sets a lip sync blend shape weight. Any call turns the lip sync
    ///        layer on until clearLipSync(). A shape the model lacks is kept by
    ///        name and applies if a later mapBlendShapes() maps it.
    void setLipSyncWeight(const std::string& shapeName, float weight);

    /// @brief Replaces all lip sync weights with one weight per MouthShape,
    ///        without name lookups (the per-frame path LipSyncPlayer uses).
    ///        Weights at or below 0.001 count as unset; when all are, the lip
    ///        sync layer is off, as after clearLipSync(). As with
    ///        setLipSyncWeight(), a set weight turns the layer on even for a
    ///        shape the model lacks. Weights adding up to less than 0.5 take
    ///        over the mouth only in part, so an expression comes back
    ///        gradually as speech dies away, not in one step.
    void setLipSyncWeights(const VisemeWeights& weights);

    /// @brief Clears all lip sync weights.
    void clearLipSync();

    /// @brief Sets the lip sync override alpha [0, 1]. Default 0.8.
    /// Controls how much lip sync overrides the emotion layer for mouth shapes.
    void setLipSyncAlpha(float alpha);

private:
    /// @brief Resolves a preset's sparse entries into a per-index weight array.
    void resolvePresetWeights(Emotion emotion, std::vector<float>& outWeights) const;

    /// @brief Merges emotion + eye + lip sync layers into m_weights, and writes
    ///        those to the animator, if any.
    void mergeAndApply();

    /// @brief Resolves a shape name to a morph target index (-1 if not mapped).
    int resolveIndex(const std::string& shapeName) const;

    /// @brief Returns true if the shape name is a mouth/jaw/tongue region shape.
    static bool isMouthShape(const std::string& name);

    /// @brief A mapped morph target, with its layers resolved once in mapBlendShapes().
    struct MappedShape
    {
        int index;        ///< Morph target index.
        int eyeSlot;      ///< EyeController output slot, or -1.
        bool isMouth;     ///< In the lip sync region.
    };

    SkeletonAnimator* m_animator = nullptr;
    std::unordered_map<std::string, int> m_shapeNameToIndex;  ///< Setup-time lookups.
    std::vector<MappedShape> m_mappedShapes;                   ///< What mergeAndApply() walks.
    std::array<int, MOUTH_SHAPE_COUNT> m_mouthShapeToIndex;    ///< -1 where unmapped.
    int m_totalTargets = 0;

    // Emotion blending
    Emotion m_currentEmotion = Emotion::NEUTRAL;
    Emotion m_targetEmotion = Emotion::NEUTRAL;
    bool m_transitioning = false;  ///< Separate from the ids: A -> B -> A is a transition too.
    float m_transitionTime = 0.0f;
    float m_transitionDuration = 0.0f;
    float m_intensity = 1.0f;
    std::vector<float> m_weights;  ///< See getWeights().
    std::vector<float> m_sourceWeights;
    std::vector<float> m_targetWeights;

    // Eye controller
    EyeController m_eyeController;

    // Lip sync
    std::vector<float> m_lipSyncWeights;  ///< Per morph target index.
    std::unordered_map<std::string, float> m_unmappedLipSyncWeights;  ///< Set by name, not mapped.
    float m_lipSyncShare = 0.0f;  ///< How far the layer is on: 0 off, 1 full.
    float m_lipSyncAlpha = 0.8f;
};

} // namespace Vestige
