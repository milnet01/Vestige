// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file inspector_panel.h
/// @brief Inspector panel — displays and edits properties of the selected entity.
#pragma once

#include "editor/panels/edit_tracker.h"
#include "editor/panels/held_field.h"

#include "editor/material_preview.h"
#include "renderer/material.h"

#include <glm/glm.hpp>

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace Vestige
{

class CommandHistory;
class Entity;
class PeopleLibrary;
struct ParticleEmitterConfig;
struct WaterSurfaceConfig;
class ResourceManager;
class Scene;
class Selection;

/// @brief Records a particle-emitter edit as one undo step. Does nothing when
///        @a oldConfig equals @a newConfig, so a drag that ends where it
///        started leaves no step and does not mark the scene as changed.
void pushParticleUndo(CommandHistory* history, Scene* scene, uint32_t entityId,
                      const ParticleEmitterConfig& oldConfig,
                      const ParticleEmitterConfig& newConfig,
                      const char* propertyName);

/// @brief Records a water-surface edit as one undo step; does nothing when the
///        two configs are equal.
void pushWaterSurfaceUndo(CommandHistory* history, Scene* scene, uint32_t entityId,
                          const WaterSurfaceConfig& before,
                          const WaterSurfaceConfig& after);

/// @brief Draws and handles the inspector panel for the selected entity.
class InspectorPanel
{
public:
    /// @brief Initializes subsystems (material preview, etc.).
    /// @param assetPath Base path to assets directory.
    void initialize(const std::string& assetPath);

    /// @brief Sets the command history for undo support.
    void setCommandHistory(CommandHistory* history) { m_commandHistory = history; }

    /// @brief Sets the resource manager for material library operations.
    void setResourceManager(ResourceManager* rm) { m_resourceManager = rm; }

    /// @brief Sets where the personalities to pick from come from. Not owned; may
    ///        be null.
    void setPeople(const PeopleLibrary* people) { m_people = people; }

    /// @brief Draws the inspector contents inside the current ImGui window.
    /// @param scene Active scene (may be nullptr).
    /// @param selection Current editor selection.
    void draw(Scene* scene, Selection& selection);

    /// @brief What the last draw() has to tell the user; empty when nothing.
    ///        Reading it clears it.
    std::string takeNotice() { return std::exchange(m_notice, {}); }

private:
    void drawTransform(Entity& entity);
    void drawMeshRenderer(Entity& entity);
    void drawMaterial(class Material& material);
    void drawMaterialBlinnPhong(Material& material);
    void drawMaterialPbr(Material& material);
    void drawMaterialTextures(Material& material);
    void drawMaterialTransparency(Material& material);
    void drawCameraComponent(Entity& entity);
    void drawDirectionalLight(Entity& entity);
    void drawPointLight(Entity& entity);
    void drawSpotLight(Entity& entity);
    void drawEmissiveLight(Entity& entity);
    void drawParticleEmitter(Entity& entity);
    void drawAudioSource(Entity& entity);
    void drawWaterSurface(Entity& entity);
    void drawRigidBody(Entity& entity);
    void drawClothComponent(Entity& entity);
    void drawPressurePlate(Entity& entity);
    void drawInteractable(Entity& entity);
    void drawFreezable(Entity& entity);
    void drawTween(Entity& entity);
    void drawJoint(Entity& entity);
    void drawBreakable(Entity& entity);
    void drawRagdoll(Entity& entity);
    void drawMotionMatching(Entity& entity);
    void drawNavAgent(Entity& entity);
    void drawMind(Entity& entity);
    void drawDismemberable(Entity& entity);
    void drawIK(Entity& entity);
    void drawSkeletonAnimator(Entity& entity);
    void drawFacialAnimation(Entity& entity);
    void drawLipSync(Entity& entity);
    void drawAnimationStateMachine(Entity& entity);

    MaterialPreview m_materialPreview;

    // Undo support
    CommandHistory* m_commandHistory = nullptr;
    ResourceManager* m_resourceManager = nullptr;
    const PeopleLibrary* m_people = nullptr;
    std::string m_assetPath;
    Scene* m_currentScene = nullptr;

    /// The Transform section's undo value: one entry covers all three rows.
    struct TransformValues
    {
        glm::vec3 position{0.0f};
        glm::vec3 rotation{0.0f};
        glm::vec3 scale{1.0f};
        bool operator!=(const TransformValues& o) const
        {
            return position != o.position || rotation != o.rotation || scale != o.scale;
        }
    };
    DragUndo<TransformValues> m_transformUndo;
    HeldField m_heldField;

    // Ed2 — Material edit bracketing across the drawMaterial call chain.
    // drawMaterial / drawMaterialPbr / drawMaterialBlinnPhong call setters
    // directly inside sub-methods, so per-widget tracking would require
    // threading EditTracker through five signatures. Instead bracket the
    // whole call in a GroupEditWatch: snapshot while no widget in it is
    // held, push undo on the frame a held one is released (3D_E-0766).
    GroupEditWatch m_materialWatch;
    uint32_t m_materialEditingEntity = 0;

    /// Material preset names, cached (3D_E-1179); see drawMaterial.
    std::vector<std::string> m_presets;
    bool m_presetsStale = true;
    uint32_t m_presetsFor = 0;
    std::string m_presetsPath;
    std::string m_notice;
    Material m_materialBefore;
};

} // namespace Vestige
