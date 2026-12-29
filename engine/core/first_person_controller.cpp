// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file first_person_controller.cpp
/// @brief First-person controller implementation.
#include "core/first_person_controller.h"
#include "core/logger.h"
#include "environment/terrain.h"

#include <GLFW/glfw3.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

namespace Vestige
{

FirstPersonController::FirstPersonController(Camera& camera, InputManager& inputManager,
                                             const ControllerConfig& config)
    : m_camera(camera)
    , m_inputManager(inputManager)
    , m_config(config)
    , m_isEnabled(true)
    , m_gamepadId(-1)
{
    m_camera.setSensitivity(config.mouseSensitivity);
    m_cosMaxSlope = std::cos(glm::radians(m_config.maxSlopeAngle));

    // 3D_E-0628b — movement reads the binding layer, never a raw key, so
    // there must always be a map. Engine replaces this with the shared
    // one via setActionMap; an embedder without an Engine keeps it.
    addPlayerActions(m_defaultActionMap);
    m_actionMap = &m_defaultActionMap;
    m_bindingProbe = [this](const InputBinding& binding)
    {
        // Asking every joystick slot for each binding costs; without a pad
        // there is nothing to ask.
        const bool isPad = binding.device == InputDevice::Gamepad
            || binding.device == InputDevice::GamepadAxis;
        return (isPad && m_gamepadId < 0) ? 0.0f : m_inputManager.bindingAxisValue(binding);
    };

    // Check for connected gamepads
    for (int i = GLFW_JOYSTICK_1; i <= GLFW_JOYSTICK_LAST; i++)
    {
        if (glfwJoystickIsGamepad(i))
        {
            m_gamepadId = i;
            const char* name = glfwGetGamepadName(i);
            Logger::info("Gamepad detected: " + std::string(name ? name : "Unknown"));
            break;
        }
    }
}

void FirstPersonController::update(float deltaTime, const std::vector<AABB>& colliders)
{
    m_velocity = glm::vec3(0.0f);
    if (!m_isEnabled)
    {
        return;
    }

    updateGamepadConnection(deltaTime);
    processMouseLook();
    processLookActions(deltaTime);

    // Walk mode moves on the ground: its vertical input is dropped before
    // normalising, or W+Space walked at 0.707x (lane-02 lead).
    const glm::vec3 moveDir = normalizedMoveDirection(readMoveDirection(), !m_walkMode);

    // Apply movement
    if (glm::length(moveDir) > 0.0f || m_walkMode)
    {
        // Sprint check
        float speed = m_config.moveSpeed;
        if (activation(MovementActions::Sprint) >= AXIS_DIGITAL_THRESHOLD)
        {
            speed *= m_config.sprintMultiplier;
        }

        glm::vec3 currentPos = m_camera.getPosition();
        glm::vec3 newPosition = currentPos;

        if (glm::length(moveDir) > 0.0f)
        {
            glm::vec3 front = m_camera.getFront();
            glm::vec3 right = glm::normalize(glm::cross(front, glm::vec3(0.0f, 1.0f, 0.0f)));

            // Movement is along the ground plane (Y from up/down keys only in fly mode)
            glm::vec3 flatFront = glm::normalize(glm::vec3(front.x, 0.0f, front.z));
            glm::vec3 flatRight = glm::normalize(glm::vec3(right.x, 0.0f, right.z));

            newPosition += flatFront * moveDir.z * speed * deltaTime;
            newPosition += flatRight * moveDir.x * speed * deltaTime;

            if (!m_walkMode)
            {
                // Fly mode: vertical movement from Space/Shift
                newPosition.y += moveDir.y * speed * deltaTime;
            }
        }

        // Terrain collision in walk mode
        if (m_walkMode && m_terrain)
        {
            applyTerrainCollision(newPosition, deltaTime);
        }
        else
        {
            // Fly mode, or walk mode with no terrain: keep the eye above the ground
            newPosition.y = std::max(newPosition.y,
                flyModeFloorY(m_terrain, newPosition, m_config.flyGroundClearance));
        }

        // AABB collision detection
        if (!colliders.empty())
        {
            applyCollision(newPosition, colliders);
        }

        // Update camera position directly
        m_camera.setPosition(newPosition);
        if (deltaTime > 0.0f)
        {
            m_velocity = (newPosition - currentPos) / deltaTime;
        }
    }
}

void addPlayerActions(InputActionMap& map)
{
    // Bindings are stored as SCANCODES: a scancode names the physical key, so
    // WASD stays under the same fingers on AZERTY and Dvorak.
    const auto add = [&map](const char* category, const char* id, const char* label,
                            const InputBinding& key, const InputBinding& pad)
    {
        InputAction action;
        action.id = id;
        action.label = label;
        action.category = category;
        action.primary = key;
        action.gamepad = pad;
        map.addAction(action);
    };
    const auto key = [](int glfwKey) { return InputBinding::scancode(glfwGetKeyScancode(glfwKey)); };
    const auto axis = [](int glfwAxis, int sign) { return InputBinding::gamepadAxis(glfwAxis, sign); };

    // A stick pushed forward reads negative on its Y axis.
    add("Movement", MovementActions::Forward,  "Move forward",       key(GLFW_KEY_W),
        axis(GLFW_GAMEPAD_AXIS_LEFT_Y, -1));
    add("Movement", MovementActions::Backward, "Move backward",      key(GLFW_KEY_S),
        axis(GLFW_GAMEPAD_AXIS_LEFT_Y, +1));
    add("Movement", MovementActions::Left,     "Move left",          key(GLFW_KEY_A),
        axis(GLFW_GAMEPAD_AXIS_LEFT_X, -1));
    add("Movement", MovementActions::Right,    "Move right",         key(GLFW_KEY_D),
        axis(GLFW_GAMEPAD_AXIS_LEFT_X, +1));
    add("Movement", MovementActions::Up,       "Move up / jump",     key(GLFW_KEY_SPACE),
        axis(GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER, +1));
    add("Movement", MovementActions::Down,     "Move down / crouch", key(GLFW_KEY_LEFT_SHIFT),
        axis(GLFW_GAMEPAD_AXIS_LEFT_TRIGGER, +1));
    add("Movement", MovementActions::Sprint,   "Sprint",             key(GLFW_KEY_LEFT_CONTROL),
        InputBinding::gamepad(GLFW_GAMEPAD_BUTTON_LEFT_BUMPER));
    add("Look", LookActions::Up,    "Look up",    InputBinding::none(),
        axis(GLFW_GAMEPAD_AXIS_RIGHT_Y, -1));
    add("Look", LookActions::Down,  "Look down",  InputBinding::none(),
        axis(GLFW_GAMEPAD_AXIS_RIGHT_Y, +1));
    add("Look", LookActions::Left,  "Look left",  InputBinding::none(),
        axis(GLFW_GAMEPAD_AXIS_RIGHT_X, -1));
    add("Look", LookActions::Right, "Look right", InputBinding::none(),
        axis(GLFW_GAMEPAD_AXIS_RIGHT_X, +1));
}

float FirstPersonController::activation(const char* actionId) const
{
    // Always through the binding layer, never a raw key poll: engine/input's
    // spec § 12 forbids one reachable from gameplay code (3D_E-0628b).
    return axisValue(*m_actionMap, actionId, [this](const InputBinding& binding)
    {
        const float value = m_bindingProbe(binding);
        if (binding.device != InputDevice::GamepadAxis)
        {
            return value;
        }
        switch (unpackGamepadAxisIndex(binding.code))
        {
            case GLFW_GAMEPAD_AXIS_LEFT_X:
            case GLFW_GAMEPAD_AXIS_LEFT_Y:
                return applyDeadzone(value, m_config.gamepadDeadzoneLeft);
            case GLFW_GAMEPAD_AXIS_RIGHT_X:
            case GLFW_GAMEPAD_AXIS_RIGHT_Y:
                return applyDeadzone(value, m_config.gamepadDeadzoneRight);
            default:
                return applyDeadzone(value, 0.0f);  // a trigger rests at 0
        }
    });
}

glm::vec3 FirstPersonController::readMoveDirection() const
{
    return {activation(MovementActions::Right) - activation(MovementActions::Left),
            activation(MovementActions::Up) - activation(MovementActions::Down),
            activation(MovementActions::Forward) - activation(MovementActions::Backward)};
}

void FirstPersonController::processMouseLook()
{
    glm::vec2 mouseDelta = m_inputManager.getMouseDelta();
    if (mouseDelta.x != 0.0f || mouseDelta.y != 0.0f)
    {
        // Screen Y grows downward, so the pitch term is negated to make
        // "push the mouse forward" look up. invertY cancels that negation.
        const float pitch = m_config.invertY ? mouseDelta.y : -mouseDelta.y;
        m_camera.rotate(mouseDelta.x, pitch);
    }
}

void FirstPersonController::processLookActions(float deltaTime)
{
    const float right = activation(LookActions::Right) - activation(LookActions::Left);
    const float up = activation(LookActions::Up) - activation(LookActions::Down);
    if (right != 0.0f || up != 0.0f)
    {
        const float turn = m_config.gamepadLookSensitivity * deltaTime;
        m_camera.rotate(right * turn, (m_config.gamepadInvertY ? -up : up) * turn);
    }
}

void FirstPersonController::updateGamepadConnection(float deltaTime)
{
    if (m_gamepadId >= 0)
    {
        if (!glfwJoystickPresent(m_gamepadId))
        {
            Logger::info("Gamepad disconnected");
            m_gamepadId = -1;
        }
        return;
    }
    if (!tickJoystickScanTimer(deltaTime))
    {
        return;
    }
    for (int i = GLFW_JOYSTICK_1; i <= GLFW_JOYSTICK_LAST; i++)
    {
        if (glfwJoystickIsGamepad(i))
        {
            m_gamepadId = i;
            const char* name = glfwGetGamepadName(i);
            Logger::info("Gamepad connected: " + std::string(name ? name : "Unknown"));
            break;
        }
    }
}

void FirstPersonController::applyTerrainCollision(glm::vec3& newPosition, float deltaTime)
{
    if (!m_terrain || !m_terrain->isInitialized())
    {
        return;
    }

    float terrainH = m_terrain->getHeight(newPosition.x, newPosition.z);
    float targetY = terrainH + m_config.playerHeight;

    // Slope limiting: reject movement onto slopes steeper than maxSlopeAngle
    glm::vec3 terrainNormal = m_terrain->getNormal(newPosition.x, newPosition.z);
    if (terrainNormal.y < m_cosMaxSlope && targetY > m_smoothedTerrainY)
    {
        // Slope too steep and we'd be going uphill — revert XZ to previous position
        glm::vec3 camPos = m_camera.getPosition();
        newPosition.x = camPos.x;
        newPosition.z = camPos.z;

        // Recompute height at the reverted position
        terrainH = m_terrain->getHeight(newPosition.x, newPosition.z);
        targetY = terrainH + m_config.playerHeight;
    }

    // Going up, follow the ground exactly: the eye may never sink below
    // its height above the terrain. Going down, ease towards it.
    if (targetY >= m_smoothedTerrainY)
    {
        m_smoothedTerrainY = targetY;
    }
    else
    {
        m_smoothedTerrainY = glm::mix(
            m_smoothedTerrainY, targetY,
            1.0f - std::exp(-m_config.terrainDampingDown * deltaTime));
    }

    newPosition.y = m_smoothedTerrainY;
    m_heightAboveGround = m_smoothedTerrainY - targetY;
}

void FirstPersonController::applyCollision(glm::vec3& newPosition, const std::vector<AABB>& colliders)
{
    AABB playerBounds = playerBoundsAt(newPosition);

    for (const auto& collider : colliders)
    {
        if (playerBounds.intersects(collider))
        {
            glm::vec3 pushOut = playerBounds.getMinPushOut(collider);
            newPosition += pushOut;

            playerBounds = playerBoundsAt(newPosition);
        }
    }
}

float FirstPersonController::applyDeadzone(float value, float deadzone) const
{
    // AUDIT M28: sanitize at the input boundary — a faulty HID report or
    // driver bug can produce NaN or out-of-range axis values that would
    // otherwise propagate into camera rotation and movement. Finite check
    // first (NaN compares false with every clamp bound), then clamp to the
    // GLFW-documented [-1, 1] envelope.
    if (!std::isfinite(value))
    {
        return 0.0f;
    }
    value = std::clamp(value, -1.0f, 1.0f);

    // A deadzone of 1.0 would divide by zero below. Settings::validate
    // clamps to 0.9, but this class is constructible without Settings,
    // so guard here too rather than trusting a caller we do not own.
    deadzone = std::clamp(deadzone, 0.0f, 0.9f);

    if (std::abs(value) < deadzone)
    {
        return 0.0f;
    }
    // Remap remaining range to 0-1
    float sign = (value > 0.0f) ? 1.0f : -1.0f;
    return sign * (std::abs(value) - deadzone) / (1.0f - deadzone);
}

void FirstPersonController::setEnabled(bool isEnabled)
{
    m_isEnabled = isEnabled;
}

bool FirstPersonController::isEnabled() const
{
    return m_isEnabled;
}

void FirstPersonController::setMouseSensitivity(float sensitivity)
{
    m_config.mouseSensitivity = sensitivity;
    // The camera keeps its own copy — the constructor pushes it once, and
    // before 3D_E-0628a nothing pushed it again. Forward every change.
    m_camera.setSensitivity(sensitivity);
}

void FirstPersonController::setInvertY(bool invert)
{
    m_config.invertY = invert;
}

void FirstPersonController::setGamepadInvertY(bool invert)
{
    m_config.gamepadInvertY = invert;
}

void FirstPersonController::setBindingProbe(std::function<float(const InputBinding&)> probe)
{
    m_bindingProbe = std::move(probe);
}

void FirstPersonController::setGamepadDeadzones(float left, float right)
{
    m_config.gamepadDeadzoneLeft = left;
    m_config.gamepadDeadzoneRight = right;
}

void FirstPersonController::setActionMap(const InputActionMap* map)
{
    // Never leave it null — activation() dereferences it, and the
    // whole point of 3D_E-0628b is that there is no raw-key path to fall
    // back to. A null argument means "go back to the built-in map".
    m_actionMap = (map != nullptr) ? map : &m_defaultActionMap;
}

ControllerConfig& FirstPersonController::getConfig()
{
    return m_config;
}

AABB FirstPersonController::getPlayerBounds() const
{
    return playerBoundsAt(m_camera.getPosition());
}

AABB FirstPersonController::playerBoundsAt(const glm::vec3& eyePosition) const
{
    // The box runs from feet to head; the eye is at its top, so the body
    // centre is half the player height below it.
    const glm::vec3 bodyCenter(eyePosition.x,
                               eyePosition.y - m_config.playerHeight * 0.5f,
                               eyePosition.z);
    return AABB::fromCenterSize(
        bodyCenter,
        glm::vec3(m_config.playerRadius * 2.0f, m_config.playerHeight, m_config.playerRadius * 2.0f));
}

float FirstPersonController::flyModeFloorY(const Terrain* terrain,
                                           const glm::vec3& position,
                                           float clearance)
{
    if (!terrain || !terrain->isInitialized())
    {
        return clearance;
    }
    return terrain->getHeight(position.x, position.z) + clearance;
}

void FirstPersonController::setTerrain(const Terrain* terrain)
{
    m_terrain = terrain;
}

void FirstPersonController::setWalkMode(bool walk)
{
    if (walk && !m_walkMode)
    {
        // Initialize smoothed height from current camera position
        m_smoothedTerrainY = m_camera.getPosition().y;
    }
    if (walk != m_walkMode)
    {
        m_velocity = glm::vec3(0.0f);
        m_heightAboveGround = 0.0f;  // measured by the next update()
    }
    m_walkMode = walk;
}

bool FirstPersonController::isOnGround() const
{
    // Easing down towards falling ground trails it by its fall per second over
    // the easing rate; a sprint down the steepest walkable slope trails most.
    const float steepest = std::tan(glm::radians(m_config.maxSlopeAngle));
    const float trail = m_config.moveSpeed * m_config.sprintMultiplier * steepest
        / std::max(m_config.terrainDampingDown, 0.001f);
    return m_walkMode && m_heightAboveGround <= trail;
}

glm::vec3 FirstPersonController::getFeetPosition() const
{
    return m_camera.getPosition() - glm::vec3(0.0f, m_config.playerHeight, 0.0f);
}

bool FirstPersonController::isWalkMode() const
{
    return m_walkMode;
}

void FirstPersonController::processLookOnly(float deltaTime)
{
    if (!m_isEnabled)
    {
        return;
    }

    updateGamepadConnection(deltaTime);
    processMouseLook();
    processLookActions(deltaTime);
}

glm::vec3 FirstPersonController::computeDesiredVelocity(float /*deltaTime*/)
{
    if (!m_isEnabled)
    {
        return glm::vec3(0.0f);
    }

    // The physics character keeps its vertical input. A NaN trigger used to
    // pass the length check (NaN < x is false) and reach Jolt as a NaN
    // velocity (lane-02 lead).
    const glm::vec3 moveDir = normalizedMoveDirection(readMoveDirection(), /*keepVertical=*/true);
    if (moveDir == glm::vec3(0.0f))
    {
        return glm::vec3(0.0f);
    }

    // Sprint speed
    float speed = m_config.moveSpeed;
    if (activation(MovementActions::Sprint) >= AXIS_DIGITAL_THRESHOLD)
    {
        speed *= m_config.sprintMultiplier;
    }

    // Project onto world-space directions using camera orientation
    glm::vec3 front = m_camera.getFront();
    glm::vec3 right = glm::normalize(glm::cross(front, glm::vec3(0.0f, 1.0f, 0.0f)));
    glm::vec3 flatFront = glm::normalize(glm::vec3(front.x, 0.0f, front.z));
    glm::vec3 flatRight = glm::normalize(glm::vec3(right.x, 0.0f, right.z));

    glm::vec3 velocity = flatFront * moveDir.z * speed
                       + flatRight * moveDir.x * speed
                       + glm::vec3(0.0f, moveDir.y * speed, 0.0f);

    return velocity;
}

glm::vec3 FirstPersonController::normalizedMoveDirection(glm::vec3 moveDir, bool keepVertical)
{
    for (int i = 0; i < 3; ++i)
    {
        if (!std::isfinite(moveDir[i]))
        {
            moveDir[i] = 0.0f;
        }
    }
    if (!keepVertical)
    {
        moveDir.y = 0.0f;
    }
    if (glm::length(moveDir) < 0.001f)
    {
        return glm::vec3(0.0f);
    }
    return glm::normalize(moveDir);
}

bool FirstPersonController::tickJoystickScanTimer(float deltaTime)
{
    m_secondsUntilNextJoystickScan -= deltaTime;
    if (m_secondsUntilNextJoystickScan > 0.0f)
    {
        return false;
    }
    m_secondsUntilNextJoystickScan = kJoystickScanInterval;
    return true;
}

} // namespace Vestige
