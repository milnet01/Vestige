// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file interaction_system.h
/// @brief The player's hands: grab, carry, throw and freeze objects.
#pragma once

#include "core/i_system.h"
#include "core/scene_playback_gate.h"
#include "input/input_bindings.h"
#include "physics/grab_system.h"
#include "physics/stasis_system.h"

#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace Vestige
{

class Camera;
class FreezableComponent;
class PhysicsCharacterController;
class RigidBody;
class UIInteractionPrompt;
struct AABB;

/// @brief Ids of the player's interaction actions in the InputActionMap.
namespace InteractionActions
{
inline constexpr const char* GRAB   = "GrabDrop";
inline constexpr const char* THROW  = "Throw";
inline constexpr const char* FREEZE = "Freeze";
} // namespace InteractionActions

/// @brief Registers the interaction actions with their default keyboard and
///        gamepad bindings. GLFW must be initialised (keys are scancodes).
void addInteractionActions(InputActionMap& map);

/// @brief Drives GrabSystem and StasisSystem from the player's input.
///
/// Each frame while the scene plays it finds what the player looks at,
/// carries the held object and runs out timed freezes. An entity takes part
/// through its components: InteractableComponent (type Grab) to be grabbed
/// and thrown, FreezableComponent to be frozen; both need a dynamic
/// RigidBody. Leaving play, or unloading the scene, lets go of everything.
class InteractionSystem : public ISystem
{
public:
    /// @brief What the system needs to know of the player. Everything
    ///        pointed to must outlive the system's last update.
    struct Player
    {
        Camera* camera = nullptr;
        const InputActionMap* bindings = nullptr;
        std::function<bool(const InputBinding&)> isBindingDown;
        /// False while a menu is open or the cursor is free: no action fires
        /// and no prompt shows, but a held object stays held.
        std::function<bool()> hasControl;
    };

    InteractionSystem() = default;

    // -- ISystem interface --
    const std::string& getSystemName() const override { return m_name; }
    bool initialize(Engine& engine) override;
    void shutdown() override;
    void update(float deltaTime) override;
    void onSceneUnload(Scene& scene) override;

    /// @brief Connects the player, before or after initialize(). Without one,
    ///        update() does nothing.
    void setPlayer(Player player) { m_player = std::move(player); }

    /// @brief The boxes FirstPersonController collides with this frame: the
    ///        scene's, without those of the object the player holds, or has let
    ///        go of but still overlaps. Solid, it would push the player about.
    ///        The physics character has its own rule, setIgnoredBody().
    /// @param playerBounds That controller's collision box.
    /// @param colliders Output vector — cleared but capacity is preserved.
    void collectPlayerColliders(Scene& scene, const AABB& playerBounds,
                                std::vector<AABB>& colliders);

    const GrabSystem& getGrabSystem() const { return m_grab; }
    const StasisSystem& getStasisSystem() const { return m_stasis; }

private:
    /// @brief True on the frame an action's binding goes down. Call once per
    ///        frame for each action.
    bool wasPressed(const char* actionId, bool& wasDown) const;

    void handleActions(PhysicsWorld& world, Scene& scene, bool hasControl);

    /// @brief Freezes the looked-at object, or releases it when it is frozen.
    void toggleFreeze();

    /// @brief The looked-at entity's FreezableComponent when the freeze action
    ///        works on it, else null. @p outBodyId receives its body.
    const FreezableComponent* findFreezeTarget(uint32_t& outBodyId) const;

    /// @brief Makes the held object the one the player passes through, and lets
    ///        the physics character collide with a dropped one again once the
    ///        two are apart. collectPlayerColliders() does that for
    ///        FirstPersonController.
    void updatePassThrough();

    void updatePrompts(const PhysicsWorld& world, bool hasControl);
    void showPrompt(UIInteractionPrompt& prompt, const glm::vec3& position,
                    const char* actionId, const std::string& verb) const;
    void hidePrompts();

    /// @brief Drops the held object and ends every freeze.
    void letGoOfEverything();

    static inline const std::string m_name = "Interaction";

    Engine* m_engine = nullptr;
    PhysicsCharacterController* m_character = nullptr;
    ScenePlaybackGate m_playbackGate;  ///< Objects are left alone in EDIT mode.
    Player m_player;

    GrabSystem m_grab;
    StasisSystem m_stasis;
    // The object the player passes through: held, or dropped but still
    // touching the player. One for each controller, since only the one in use
    // stands where the player is.
    JPH::BodyID m_passThroughBody;       ///< For the physics character.
    uint32_t m_passThroughEntityId = 0;  ///< For FirstPersonController; 0 is none.

    // Whether each action was down last frame.
    bool m_wasGrabDown = false;
    bool m_wasThrowDown = false;
    bool m_wasFreezeDown = false;

    // Owned by UISystem's world canvas; null without a UISystem.
    UIInteractionPrompt* m_upperPrompt = nullptr;  ///< Grab, or drop while holding.
    UIInteractionPrompt* m_lowerPrompt = nullptr;  ///< Freeze, or throw while holding.
};

} // namespace Vestige
