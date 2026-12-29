// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file animation_clip.h
/// @brief Animation clip data — keyframe channels loaded from glTF animations.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace Vestige
{

/// @brief Interpolation method for keyframes.
enum class AnimInterpolation
{
    STEP,         ///< No interpolation — snap to nearest keyframe
    LINEAR,       ///< Linear interpolation (SLERP for quaternions)
    CUBICSPLINE   ///< Hermite spline with in/out tangents (Phase 7B)
};

/// @brief What property a channel animates.
enum class AnimTargetPath
{
    TRANSLATION,  ///< vec3
    ROTATION,     ///< quat (vec4 xyzw in glTF)
    SCALE,        ///< vec3
    WEIGHTS       ///< float[] (morph target weights, one per target per keyframe)
};

/// @brief A single animation channel — targets one property of one joint.
struct AnimationChannel
{
    int jointIndex = -1;                   ///< Which joint this channel animates
    AnimTargetPath targetPath = AnimTargetPath::TRANSLATION;  ///< Which property (T, R, or S)
    AnimInterpolation interpolation = AnimInterpolation::LINEAR;  ///< How to interpolate between keyframes

    std::vector<float> timestamps;         ///< Keyframe times in seconds (sorted ascending)
    std::vector<float> values;             ///< Packed keyframe values:
                                           ///<   TRANSLATION/SCALE: 3 floats per key
                                           ///<   ROTATION: 4 floats per key (x,y,z,w)
                                           ///<   WEIGHTS: 1 float per key and target

    /// WEIGHTS only: what each morph target shows while no clip drives it, by
    /// target. One past the end rests at 0.
    std::vector<float> restWeights;

    /// WEIGHTS only: which mesh it moves. See Mesh::getMorphSet().
    std::uint64_t morphSet = 0;

    /// @brief False when a key's time or value is not finite, or absurdly large.
    ///        One such key breaks the pose, if only for a frame.
    bool hasUsableKeys() const;
};

/// @brief A named moment in a clip, such as a foot touching the ground.
struct ClipEvent
{
    float time = 0.0f;         ///< Seconds into the clip.
    std::string name;
    std::string mirroredName;  ///< Its name when the clip plays mirrored: left and right swapped.
    std::string value;         ///< Free text from the file; may be empty.
};

/// @brief A named animation clip containing one or more channels.
class AnimationClip
{
public:
    /// @brief Gets the clip duration (max timestamp across all channels).
    float getDuration() const;

    /// @brief Gets the clip name.
    const std::string& getName() const;

    /// @brief Recomputes m_duration from channel data.
    void computeDuration();

    std::string m_name;
    std::vector<AnimationChannel> m_channels;
    std::vector<ClipEvent> m_events;  ///< In order of time.
    float m_duration = 0.0f;  ///< Cached during load
};

} // namespace Vestige
