// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file camera_component.cpp
/// @brief Camera component implementation.
#define GLM_ENABLE_EXPERIMENTAL
#include "scene/camera_component.h"
#include "physics/rigid_body.h"
#include "scene/entity.h"

#include <glm/gtx/euler_angles.hpp>

#include <algorithm>
#include <cmath>

namespace Vestige
{

namespace
{

/// @brief Turns @p camera to look along @p forward. An entity looks along its
///        own -Z, while a Camera with yaw 0 looks along +X, so the angles come
///        from the world direction and not from the entity's rotation.
/// @param up The entity's up direction: it gives the heading when @p forward is
///        straight up or down.
void aimCamera(Camera& camera, const glm::vec3& forward, const glm::vec3& up)
{
    constexpr float MIN_LEVEL_LENGTH = 1e-4f;
    glm::vec3 heading = forward;
    if (std::hypot(forward.x, forward.z) < MIN_LEVEL_LENGTH)
    {
        heading = (forward.y > 0.0f) ? -up : up;
    }
    camera.setYaw(glm::degrees(std::atan2(heading.z, heading.x)));
    camera.setPitch(glm::degrees(std::asin(std::clamp(forward.y, -1.0f, 1.0f))));
}

} // namespace

CameraComponent::CameraComponent()
    : m_camera(glm::vec3(0.0f), DEFAULT_YAW, DEFAULT_PITCH)
{
}

void CameraComponent::update(float /* deltaTime */)
{
    // Mark the internal camera as needing re-sync from entity transform.
    m_cameraDirty = true;
}

std::unique_ptr<Component> CameraComponent::clone() const
{
    auto copy = std::make_unique<CameraComponent>();
    copy->fov = fov;
    copy->nearPlane = nearPlane;
    copy->farPlane = farPlane;
    copy->orthoSize = orthoSize;
    copy->projectionType = projectionType;
    copy->setEnabled(isEnabled());
    return copy;
}

glm::mat4 CameraComponent::getViewMatrix() const
{
    if (!m_owner)
    {
        return glm::mat4(1.0f);
    }

    // View matrix = inverse of the camera entity's world transform.
    // The entity's world matrix encodes position and orientation.
    // We only want translation + rotation (ignore scale for camera).
    glm::mat4 world = m_owner->getWorldMatrix();

    // Extract the 3x3 rotation (normalize columns to remove scale).
    glm::vec3 right = glm::normalize(glm::vec3(world[0]));
    glm::vec3 up = glm::normalize(glm::vec3(world[1]));
    glm::vec3 forward = glm::normalize(glm::vec3(world[2]));
    glm::vec3 pos = glm::vec3(world[3]);

    // Build view matrix by hand (inverse of pure rotation+translation):
    //   V = transpose(R) * translate(-pos)
    glm::mat4 view(1.0f);
    view[0][0] = right.x;    view[1][0] = right.y;    view[2][0] = right.z;
    view[0][1] = up.x;       view[1][1] = up.y;       view[2][1] = up.z;
    view[0][2] = forward.x;  view[1][2] = forward.y;  view[2][2] = forward.z;
    view[3][0] = -glm::dot(right, pos);
    view[3][1] = -glm::dot(up, pos);
    view[3][2] = -glm::dot(forward, pos);

    return view;
}

glm::mat4 CameraComponent::getProjectionMatrix(float aspectRatio) const
{
    if (projectionType == ProjectionType::ORTHOGRAPHIC)
    {
        float halfW = orthoSize * aspectRatio;
        float halfH = orthoSize;
        // Reverse-Z orthographic: near maps to 1.0, far maps to 0.0
        glm::mat4 ortho = glm::ortho(-halfW, halfW, -halfH, halfH, farPlane, nearPlane);
        return ortho;
    }

    return reverseZInfinitePerspective(fov, aspectRatio, nearPlane);
}

glm::mat4 CameraComponent::getCullingProjectionMatrix(float aspectRatio) const
{
    if (projectionType == ProjectionType::ORTHOGRAPHIC)
    {
        float halfW = orthoSize * aspectRatio;
        float halfH = orthoSize;
        return glm::ortho(-halfW, halfW, -halfH, halfH, nearPlane, farPlane);
    }

    return glm::perspective(glm::radians(fov), aspectRatio, nearPlane, farPlane);
}

glm::vec3 CameraComponent::getWorldPosition() const
{
    if (!m_owner)
    {
        return glm::vec3(0.0f);
    }
    return m_owner->getWorldPosition();
}

glm::vec3 CameraComponent::getForward() const
{
    if (!m_owner)
    {
        return glm::vec3(0.0f, 0.0f, -1.0f);
    }
    glm::mat4 world = m_owner->getWorldMatrix();
    // Camera forward is -Z in local space
    return -glm::normalize(glm::vec3(world[2]));
}

glm::vec3 CameraComponent::getRight() const
{
    if (!m_owner)
    {
        return glm::vec3(1.0f, 0.0f, 0.0f);
    }
    glm::mat4 world = m_owner->getWorldMatrix();
    return glm::normalize(glm::vec3(world[0]));
}

glm::vec3 CameraComponent::getUp() const
{
    if (!m_owner)
    {
        return glm::vec3(0.0f, 1.0f, 0.0f);
    }
    glm::mat4 world = m_owner->getWorldMatrix();
    return glm::normalize(glm::vec3(world[1]));
}

const Camera& CameraComponent::getCamera() const
{
    if (m_cameraDirty && m_owner)
    {
        // Sync internal Camera from entity transform so getViewMatrix etc. match.
        glm::vec3 pos = m_owner->getWorldPosition();
        m_camera.setPosition(pos);

        aimCamera(m_camera, getForward(), getUp());

        m_cameraDirty = false;
    }

    // fov is a public field, so a change to it never marks the camera dirty.
    m_camera.setFov(fov);
    return m_camera;
}

void CameraComponent::syncFromCamera(const Camera& camera)
{
    fov = camera.getFov();

    if (m_owner)
    {
        // The view matrix's rotation is the inverse of the camera's own.
        glm::mat4 rotation(glm::transpose(glm::mat3(camera.getViewMatrix())));
        glm::vec3 position = camera.getPosition();

        // The transform is local, so take the parent's pose out. A parent
        // squashed flat has no inverse: leave its pose in.
        const Entity* parent = m_owner->getParent();
        if (parent)
        {
            const glm::mat4 parentWorld = parent->getWorldMatrix();
            if (std::abs(glm::determinant(glm::mat3(parentWorld))) > 1e-12f)
            {
                rotation = glm::mat4_cast(glm::inverse(worldRotationOf(parentWorld))) * rotation;
                position = glm::vec3(glm::inverse(parentWorld) * glm::vec4(position, 1.0f));
            }
        }

        // Transform::rotation is Euler degrees applied X, then Y, then Z.
        glm::vec3 xyz(0.0f);
        glm::extractEulerAngleXYZ(rotation, xyz.x, xyz.y, xyz.z);
        m_owner->transform.position = position;
        m_owner->transform.rotation = glm::degrees(xyz);
    }

    m_cameraDirty = true;
}

void CameraComponent::syncToCamera(Camera& camera) const
{
    camera.setFov(fov);
    if (m_owner)
    {
        camera.setPosition(m_owner->getWorldPosition());
        aimCamera(camera, getForward(), getUp());
    }
}

} // namespace Vestige
