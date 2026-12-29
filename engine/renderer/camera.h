// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file camera.h
/// @brief First-person camera with keyboard and mouse controls.
#pragma once

#include <glm/glm.hpp>

#include <cstdint>

namespace Vestige
{

/// @brief Default camera configuration values.
constexpr float DEFAULT_YAW = -90.0f;
constexpr float DEFAULT_PITCH = 0.0f;
constexpr float DEFAULT_SPEED = 2.5f;
constexpr float DEFAULT_SENSITIVITY = 0.1f;
constexpr float DEFAULT_FOV = 45.0f;

/// @brief Default depth-range planes. The near plane applies to the render and
/// the culling projection; the render projection is infinite-far, so the far
/// plane only applies to `getCullingProjectionMatrix()`. Exposed so tests can mirror the engine
/// defaults instead of duplicating the literals.
constexpr float DEFAULT_NEAR_PLANE = 0.1f;
constexpr float DEFAULT_FAR_PLANE = 1000.0f;

/// @brief The engine's perspective render projection: reverse-Z (the near plane
///        maps to depth 1, infinity to 0) in a [0, 1] depth range.
/// @param fovDegrees Vertical field of view in degrees.
/// @param aspectRatio Width / height.
/// @param nearPlane Near plane distance in metres.
glm::mat4 reverseZInfinitePerspective(float fovDegrees, float aspectRatio, float nearPlane);

/// @brief How a camera flattens the world onto the picture. The numbers are
///        saved in scene files.
enum class ProjectionType : uint8_t
{
    PERSPECTIVE,
    ORTHOGRAPHIC  ///< Parallel view lines: things keep their size at any distance.
};

/// @brief Everything about a camera but where it is and where it looks.
struct CameraLens
{
    ProjectionType projection = ProjectionType::PERSPECTIVE;
    float fov = DEFAULT_FOV;                ///< Vertical, in degrees; perspective only.
    float nearPlane = DEFAULT_NEAR_PLANE;   ///< Metres.
    float farPlane = DEFAULT_FAR_PLANE;     ///< Metres. A perspective picture has none; there it limits culling.
    float orthoSize = 10.0f;                ///< Half the height of the view in metres; orthographic only.

    /// @brief The render projection: reverse-Z in a [0, 1] depth range.
    glm::mat4 getProjectionMatrix(float aspectRatio) const;

    /// @brief The view volume between two distances, with standard depth, for
    ///        culling and for fitting shadow cascades.
    glm::mat4 getSliceProjectionMatrix(float aspectRatio, float nearDistance,
                                       float farDistance) const;
};

/// @brief The four numbers of a render projection that turn stored depth back
///        into distance; viewDepth() and the shaders' u_depthTerms take them.
glm::vec4 depthTerms(const glm::mat4& projection);

/// @brief depthTerms() of the default lens.
const glm::vec4 DEFAULT_DEPTH_TERMS(0.0f, -1.0f, DEFAULT_NEAR_PLANE, 0.0f);

/// @brief Distance in front of the camera, along its view direction, of a
///        stored depth above 0.
float viewDepth(const glm::vec4& terms, float depth);

/// @brief First-person fly camera with WASD movement and mouse look.
class Camera
{
public:
    /// @brief Creates a camera at the given position.
    /// @param position Starting world position.
    /// @param yaw Initial horizontal angle in degrees.
    /// @param pitch Initial vertical angle in degrees.
    explicit Camera(
        const glm::vec3& position = glm::vec3(0.0f, 0.0f, 3.0f),
        float yaw = DEFAULT_YAW,
        float pitch = DEFAULT_PITCH
    );

    /// @brief Gets the view matrix for rendering.
    /// @return The 4x4 view matrix.
    glm::mat4 getViewMatrix() const;

    /// @brief Gets the reverse-Z projection matrix for rendering: infinite far
    ///        for a perspective lens.
    /// @param aspectRatio Window width / height.
    glm::mat4 getProjectionMatrix(float aspectRatio) const;

    /// @brief Gets a standard projection matrix for frustum culling.
    /// Uses a finite far plane so frustum plane extraction works correctly.
    /// @param aspectRatio Window width / height.
    glm::mat4 getCullingProjectionMatrix(float aspectRatio) const;

    /// @brief Moves the camera forward/backward and left/right.
    /// @param forward Forward movement amount (negative = backward).
    /// @param right Right movement amount (negative = left).
    /// @param up Up movement amount (negative = down).
    /// @param deltaTime Time since last frame for frame-rate independent movement.
    void move(float forward, float right, float up, float deltaTime);

    /// @brief Rotates the camera based on mouse movement.
    /// @param xOffset Horizontal mouse movement.
    /// @param yOffset Vertical mouse movement.
    void rotate(float xOffset, float yOffset);

    /// @brief Adjusts the field of view (for scroll zoom).
    /// @param offset Scroll amount.
    void adjustFov(float offset);

    /// @brief Sets the field of view in degrees, clamped to 1-120.
    void setFov(float degrees);

    /// @brief Sets the whole lens; its field of view is clamped as in setFov().
    void setLens(const CameraLens& lens);

    /// @brief Gets the whole lens.
    const CameraLens& getLens() const;

    /// @brief Gets the camera's world position.
    glm::vec3 getPosition() const;

    /// @brief Gets the camera's forward direction.
    glm::vec3 getFront() const;

    /// @brief Gets the current field of view in degrees.
    float getFov() const;

    /// @brief Sets the movement speed.
    void setSpeed(float speed);

    /// @brief Sets the mouse sensitivity.
    void setSensitivity(float sensitivity);

    /// @brief Sets the camera position directly.
    void setPosition(const glm::vec3& position);

    /// @brief Gets the yaw angle in degrees.
    float getYaw() const;

    /// @brief Gets the pitch angle in degrees.
    float getPitch() const;

    /// @brief Sets the yaw angle directly (in degrees) and recalculates vectors.
    void setYaw(float yaw);

    /// @brief Sets the pitch angle directly (in degrees) and recalculates vectors.
    void setPitch(float pitch);

private:
    void updateVectors();

    glm::vec3 m_position;
    glm::vec3 m_front;
    glm::vec3 m_up;
    glm::vec3 m_right;
    glm::vec3 m_worldUp;

    float m_yaw;
    float m_pitch;
    float m_speed;
    float m_sensitivity;
    CameraLens m_lens;
};

} // namespace Vestige
