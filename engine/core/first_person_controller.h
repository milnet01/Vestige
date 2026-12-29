// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file first_person_controller.h
/// @brief First-person character controller with keyboard, mouse, and gamepad input.
#pragma once

#include "core/input_manager.h"
#include "input/input_bindings.h"
#include "renderer/camera.h"
#include "utils/aabb.h"

#include <glm/glm.hpp>

#include <functional>
#include <vector>

namespace Vestige
{

class Terrain;

/// @brief The action ids `FirstPersonController` polls for movement.
///
/// `Engine::initialize` registers exactly these on the `InputActionMap`
/// (3D_E-0628b). Both sides name the same constants deliberately: a
/// controller polling an id nobody registered gets a permanent `false`,
/// so the key simply stops working with no error anywhere. Sharing the
/// spelling makes that drift impossible instead of merely tested-for.
namespace MovementActions
{
inline constexpr const char* Forward  = "MoveForward";
inline constexpr const char* Backward = "MoveBackward";
inline constexpr const char* Left     = "MoveLeft";
inline constexpr const char* Right    = "MoveRight";
inline constexpr const char* Up       = "MoveUp";
inline constexpr const char* Down     = "MoveDown";
inline constexpr const char* Sprint   = "Sprint";
} // namespace MovementActions

/// @brief The actions that turn the view. The mouse turns it too, without an
///        action.
namespace LookActions
{
inline constexpr const char* Up    = "LookUp";
inline constexpr const char* Down  = "LookDown";
inline constexpr const char* Left  = "LookLeft";
inline constexpr const char* Right = "LookRight";
} // namespace LookActions

/// @brief Adds the actions the controller reads, each on its default key and
///        gamepad stick, trigger or button.
void addPlayerActions(InputActionMap& map);

/// @brief Configuration for the first-person controller.
struct ControllerConfig
{
    float moveSpeed = 3.0f;
    float sprintMultiplier = 2.0f;
    float mouseSensitivity = 0.1f;
    bool  invertY = false;                  // Invert vertical look with the mouse
    bool  gamepadInvertY = false;           // Invert vertical look with the look actions
    float gamepadLookSensitivity = 350.0f;  // Degrees per second
    // Per-stick deadzones. Separate because the sticks do different jobs:
    // the left one walks you into a wall, the right one swings the camera,
    // so the tolerable amount of drift differs. Defaults match
    // `ControlsSettings` (3D_E-0628a), which is what feeds them at runtime.
    float gamepadDeadzoneLeft = 0.15f;
    float gamepadDeadzoneRight = 0.10f;
    float playerHeight = 1.7f;     // Eye height above ground (walk mode)
    // Fly mode may skim the ground (a rat's-eye view, a dive into the pond);
    // this only has to keep the ground out of the 0.1 m near clip plane.
    float flyGroundClearance = 0.15f;
    float playerRadius = 0.3f;     // Collision radius
    float maxSlopeAngle = 50.0f;   // Maximum walkable slope in degrees
    // How fast the eye eases down to falling ground. Rising ground is
    // followed at once, so there is no matching rate for going up.
    float terrainDampingDown = 12.0f;
};

/// @brief First-person controller — handles movement, looking, and collision.
class FirstPersonController
{
public:
    /// @brief Creates the controller.
    /// @param camera The camera to control.
    /// @param inputManager Input manager for reading input state.
    /// @param config Controller settings.
    FirstPersonController(Camera& camera, InputManager& inputManager,
                          const ControllerConfig& config = ControllerConfig());

    // m_actionMap may point at this object's own m_defaultActionMap, so a
    // copy or move would point into its source (C-412).
    FirstPersonController(const FirstPersonController&) = delete;
    FirstPersonController& operator=(const FirstPersonController&) = delete;
    FirstPersonController(FirstPersonController&&) = delete;
    FirstPersonController& operator=(FirstPersonController&&) = delete;

    /// @brief Updates movement and camera based on input.
    /// @param deltaTime Time elapsed since last frame.
    /// @param colliders World-space AABBs to collide against.
    void update(float deltaTime, const std::vector<AABB>& colliders = {});

    /// @brief Enables or disables input processing.
    void setEnabled(bool isEnabled);

    /// @brief Checks if input processing is enabled.
    bool isEnabled() const;

    /// @brief Gets the controller configuration (for runtime adjustment).
    ControllerConfig& getConfig();

    /// @brief Sets look sensitivity, forwarding to the camera (3D_E-0628a).
    ///
    /// The camera holds its own copy, set once at construction. Writing
    /// `getConfig().mouseSensitivity` alone therefore changed nothing —
    /// which is what left the Settings slider inert. Use this instead.
    void setMouseSensitivity(float sensitivity);

    /// @brief Inverts vertical look with the mouse.
    void setInvertY(bool invert);

    /// @brief Inverts vertical look with a stick, or whatever LookUp and
    ///        LookDown are bound to.
    void setGamepadInvertY(bool invert);

    /// @brief Sets the dead zone of each stick, whatever it is bound to.
    void setGamepadDeadzones(float left, float right);

    /// @brief How far one input is pressed or pushed, 0 to 1. Replaces the
    ///        real devices; tests stand in a gamepad with it.
    void setBindingProbe(std::function<float(const InputBinding&)> probe);

    /// @brief Points the controller at the action map that names its
    ///        movement verbs (3D_E-0628b).
    ///
    /// Movement is always read through `MovementActions::*` — never by
    /// polling a raw key. `engine/input`'s spec § 12 forbids a raw poll
    /// reachable from gameplay code, and a fallback that polled keys
    /// when no map was set would reintroduce exactly that, one call
    /// site instead of fourteen.
    ///
    /// So the controller builds its own map of the default bindings at
    /// construction and uses that until this is called. An embedder
    /// with no `Engine` therefore still gets working WASD, through the
    /// binding layer rather than around it. Passing `nullptr` restores
    /// the built-in map.
    ///
    /// Does not take ownership. A supplied map must outlive the
    /// controller.
    void setActionMap(const InputActionMap* map);

    /// @brief Gets the player's collision AABB in world space.
    AABB getPlayerBounds() const;

    /// @brief Sets the terrain for ground collision queries.
    void setTerrain(const Terrain* terrain);

    /// @brief Toggles between walk mode (terrain-grounded) and fly mode.
    void setWalkMode(bool walk);

    /// @brief Returns true if walk mode is active.
    bool isWalkMode() const;

    /// @brief How the player really moved in the last update(), after walls
    ///        and ground (m/s). Zero while disabled, and right after a change
    ///        between walking and flying.
    glm::vec3 getLinearVelocity() const { return m_velocity; }

    /// @brief True while walking with the feet on the ground, or no further
    ///        above it than the eye trails on a downhill run. Without terrain
    ///        a walk keeps its height, and counts as on the ground.
    bool isOnGround() const;

    /// @brief Where the player's feet are: the player's height below the eye.
    glm::vec3 getFeetPosition() const;

    /// @brief Processes only camera look input (mouse and look actions).
    /// Used when the physics character controller handles movement.
    void processLookOnly(float deltaTime);

    /// @brief Computes the desired world-space velocity from input without moving the camera.
    /// Returns the velocity vector including sprint. Y component is set from move up / down.
    glm::vec3 computeDesiredVelocity(float deltaTime);

    /// @brief Lowest camera Y allowed in fly mode at world XZ @a position.
    /// Keeps the eye @a clearance above the ground under it (the terrain, or
    /// world Y = 0 without one) so the camera cannot fly down through it.
    static float flyModeFloorY(const Terrain* terrain, const glm::vec3& position,
                               float clearance);

    /// @brief The unit move direction from summed inputs: non-finite axes
    ///        (a NaN trigger) count as 0, the vertical part is dropped unless
    ///        @a keepVertical, and an input under 0.001 is no movement.
    ///        Dropping vertical BEFORE normalising keeps walk-mode forward
    ///        speed whole when an up key is also held.
    static glm::vec3 normalizedMoveDirection(glm::vec3 moveDir, bool keepVertical);

private:
    /// @brief The movement actions as right (x), up (y) and forward (z),
    ///        each -1 to 1.
    glm::vec3 readMoveDirection() const;
    void processMouseLook();
    void processLookActions(float deltaTime);

    /// @brief Keeps m_gamepadId on a connected gamepad, or -1.
    void updateGamepadConnection(float deltaTime);

    /// @brief How far an action is pressed or pushed, 0 to 1: the furthest of
    ///        its three bindings, with a stick's dead zone taken off.
    float activation(const char* actionId) const;
    void applyCollision(glm::vec3& newPosition, const std::vector<AABB>& colliders);
    void applyTerrainCollision(glm::vec3& newPosition, float deltaTime);
    float applyDeadzone(float value, float deadzone) const;

    /// @brief The player's collision box with the eye at @a eyePosition.
    AABB playerBoundsAt(const glm::vec3& eyePosition) const;

    Camera& m_camera;
    InputManager& m_inputManager;
    ControllerConfig m_config;
    /// Default bindings, used until `setActionMap` supplies the engine's.
    InputActionMap m_defaultActionMap;
    /// Never null — points at `m_defaultActionMap` or a supplied map.
    const InputActionMap* m_actionMap = nullptr;
    std::function<float(const InputBinding&)> m_bindingProbe;
    const Terrain* m_terrain = nullptr;
    bool m_isEnabled;
    bool m_walkMode = false;
    int m_gamepadId;
    float m_smoothedTerrainY = 0.0f; // Smoothed terrain height for damping
    float m_heightAboveGround = 0.0f; // Of the feet, while walking on terrain
    glm::vec3 m_velocity{0.0f};
    float m_cosMaxSlope = 0.0f;      // Pre-computed cos(maxSlopeAngle)

    // Joystick-presence probe rate-limit (ROADMAP Pe7). Before it we ran
    // glfwJoystickIsGamepad over all 16 slots every frame (~960 probes/sec
    // at 60 FPS) to detect hot-plug, even on machines without a gamepad.
    // Now we only re-scan once per second when no gamepad is connected;
    // the connected-gamepad poll is unaffected because that's a single
    // glfwJoystickPresent() call per frame.
    float m_secondsUntilNextJoystickScan = 0.0f;
    static constexpr float kJoystickScanInterval = 1.0f;
    /// @brief Returns true if it's time to re-scan for hot-plugged gamepads,
    /// resetting the timer. Stays at most one branch in the hot path when
    /// a gamepad is already connected.
    bool tickJoystickScanTimer(float deltaTime);
};

} // namespace Vestige
