// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file inspector_panel.cpp
/// @brief Inspector panel implementation — property editing for selected entities.
#include "editor/panels/inspector_panel.h"
#include "editor/panels/edit_tracker.h"
#include "editor/panels/add_component.h"
#include "editor/panels/water_presets.h"
#include "editor/light_color.h"
#include "editor/load_notice.h"
#include "editor/command_history.h"
#include "editor/dialog_layout.h"
#include "editor/commands/transform_command.h"
#include "editor/commands/clear_matrix_override_command.h"
#include "editor/commands/entity_property_command.h"
#include "editor/selection.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/mesh_renderer.h"
#include "scene/light_component.h"
#include "scene/camera_component.h"
#include "scene/component_limits.h"
#include "scene/particle_emitter.h"
#include "scene/water_surface.h"
#include "audio/audio_source_component.h"
#include "physics/cloth_component.h"
#include "scene/pressure_plate_component.h"
#include "scene/interactable_component.h"
#include "scene/freezable_component.h"
#include "physics/rigid_body.h"
#include "physics/breakable_component.h"
#include "physics/dismemberable_component.h"
#include "physics/joint_component.h"
#include "physics/ragdoll_component.h"
#include "animation/ik_component.h"
#include "animation/motion_matching_component.h"
#include "animation/skeleton_animator.h"
#include "animation/tween.h"
#include "animation/facial_animation_component.h"
#include "animation/lip_sync_component.h"
#include "animation/animation_state_machine_component.h"
#include "mind/mind_component.h"
#include "mind/people_library.h"
#include "navigation/nav_agent_component.h"
#include "physics/fabric_material.h"
#include "editor/commands/component_property_command.h"
#include "editor/commands/particle_property_command.h"
#include "editor/widgets/curve_editor_widget.h"
#include "editor/widgets/gradient_editor_widget.h"
#include "renderer/material.h"
#include "renderer/texture.h"
#include "renderer/light_utils.h"
#include "resource/model.h"
#include "resource/resource_manager.h"
#include "utils/material_json.h"
#include "utils/material_library.h"
#include "utils/path_sandbox.h"

#include <imgui.h>
#include <glad/gl.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <optional>

namespace Vestige
{

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------


/// Keeps a value the user has just changed to what a scene file can hold. A
/// field's own range stops a drag, not a number typed after Ctrl+click.
static bool limited(bool changed, float& value, float low, float high)
{
    if (changed)
    {
        value = std::clamp(value, low, high);
    }
    return changed;
}

/// A number field whose drag stops at @p dragHigh, a handy range, while a typed
/// number may go on to @p typedHigh, the most the engine takes. A larger value
/// that the scene already holds is not cut.
static bool dragOrType(const char* label, float& value, float speed, float low, float dragHigh,
                       float typedHigh, const char* format)
{
    const float highest = std::max(typedHigh, value);
    return limited(ImGui::DragFloat(label, &value, speed, low, std::max(dragHigh, value), format),
                   value, low, highest);
}

/// @brief Draws a labelled separator for component sections.
static bool drawComponentHeader(const char* label, bool canRemove = false)
{
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(scaledPx(4.0f), scaledPx(4.0f)));
    bool open = ImGui::CollapsingHeader(label, ImGuiTreeNodeFlags_DefaultOpen);
    ImGui::PopStyleVar();
    (void)canRemove; // reserved for future "Remove Component" button
    return open;
}

// ---------------------------------------------------------------------------
// 3D_E-1076: undo for the sections that wrote straight to their component.
// Each snapshot holds the fields its section edits; capture() reads them,
// apply() writes them back.
// ---------------------------------------------------------------------------

namespace
{

struct MeshRendererFlags
{
    bool castsShadow = true;
    bool blocksMovement = false;
    SurfaceMaterial surfaceMaterial = SurfaceMaterial::Default;

    static MeshRendererFlags capture(const MeshRenderer& mr)
    {
        return {mr.castsShadow(), mr.blocksMovement(), mr.surfaceMaterial()};
    }
    void apply(MeshRenderer& mr) const
    {
        mr.setCastsShadow(castsShadow);
        mr.setBlocksMovement(blocksMovement);
        mr.setSurfaceMaterial(surfaceMaterial);
    }
    bool operator==(const MeshRendererFlags& o) const
    {
        return castsShadow == o.castsShadow && blocksMovement == o.blocksMovement
            && surfaceMaterial == o.surfaceMaterial;
    }
};

struct CameraFields
{
    ProjectionType projectionType = ProjectionType::PERSPECTIVE;
    float fov = 0.0f;
    float orthoSize = 0.0f;
    float nearPlane = 0.0f;
    float farPlane = 0.0f;

    static CameraFields capture(const CameraComponent& c)
    {
        return {c.projectionType, c.fov, c.orthoSize, c.nearPlane, c.farPlane};
    }
    void apply(CameraComponent& c) const
    {
        c.projectionType = projectionType;
        c.fov = fov;
        c.orthoSize = orthoSize;
        c.nearPlane = nearPlane;
        c.farPlane = farPlane;
    }
    bool operator==(const CameraFields& o) const
    {
        return projectionType == o.projectionType && fov == o.fov && orthoSize == o.orthoSize
            && nearPlane == o.nearPlane && farPlane == o.farPlane;
    }
};

struct AudioSourceFields
{
    std::string clipPath;
    bool autoPlay = false;
    bool loop = false;
    bool spatial = true;
    AudioBus bus = AudioBus::Sfx;
    float volume = 1.0f;
    float pitch = 1.0f;
    float minDistance = 0.0f;
    float maxDistance = 0.0f;
    float rolloffFactor = 0.0f;
    AttenuationModel attenuationModel = AttenuationModel::InverseDistance;
    glm::vec3 velocity{0.0f};
    AudioOcclusionMaterialPreset occlusionMaterial{};
    float occlusionFraction = 0.0f;
    SoundPriority priority{};

    static AudioSourceFields capture(const AudioSourceComponent& c)
    {
        AudioSourceFields f;
        f.clipPath = c.clipPath;
        f.autoPlay = c.autoPlay;
        f.loop = c.loop;
        f.spatial = c.spatial;
        f.bus = c.bus;
        f.volume = c.volume;
        f.pitch = c.pitch;
        f.minDistance = c.minDistance;
        f.maxDistance = c.maxDistance;
        f.rolloffFactor = c.rolloffFactor;
        f.attenuationModel = c.attenuationModel;
        f.velocity = c.velocity;
        f.occlusionMaterial = c.occlusionMaterial;
        f.occlusionFraction = c.occlusionFraction;
        f.priority = c.priority;
        return f;
    }
    void apply(AudioSourceComponent& c) const
    {
        c.clipPath = clipPath;
        c.autoPlay = autoPlay;
        c.loop = loop;
        c.spatial = spatial;
        c.bus = bus;
        c.volume = volume;
        c.pitch = pitch;
        c.minDistance = minDistance;
        c.maxDistance = maxDistance;
        c.rolloffFactor = rolloffFactor;
        c.attenuationModel = attenuationModel;
        c.velocity = velocity;
        c.occlusionMaterial = occlusionMaterial;
        c.occlusionFraction = occlusionFraction;
        c.priority = priority;
    }
    bool operator==(const AudioSourceFields& o) const
    {
        return clipPath == o.clipPath && autoPlay == o.autoPlay && loop == o.loop
            && spatial == o.spatial && bus == o.bus && volume == o.volume
            && pitch == o.pitch && minDistance == o.minDistance
            && maxDistance == o.maxDistance && rolloffFactor == o.rolloffFactor
            && attenuationModel == o.attenuationModel && velocity == o.velocity
            && occlusionMaterial == o.occlusionMaterial
            && occlusionFraction == o.occlusionFraction && priority == o.priority;
    }
};

struct PressurePlateFields
{
    float detectionRadius = 0.0f;
    float detectionHeight = 0.0f;
    float queryInterval = 0.0f;
    bool inverted = false;

    static PressurePlateFields capture(const PressurePlateComponent& p)
    {
        return {p.detectionRadius, p.detectionHeight, p.queryInterval, p.inverted};
    }
    void apply(PressurePlateComponent& p) const
    {
        p.detectionRadius = detectionRadius;
        p.detectionHeight = detectionHeight;
        p.queryInterval = queryInterval;
        p.inverted = inverted;
    }
    bool operator==(const PressurePlateFields& o) const
    {
        return detectionRadius == o.detectionRadius && detectionHeight == o.detectionHeight
            && queryInterval == o.queryInterval && inverted == o.inverted;
    }
};

/// The material a component gives to cut faces.
struct InsideMaterialFields
{
    std::shared_ptr<Material> material;
    glm::vec3 colour{0.0f};
    float roughness = 0.0f;

    static InsideMaterialFields capture(const std::shared_ptr<Material>& material)
    {
        return material ? InsideMaterialFields{material, material->getAlbedo(),
                                               material->getRoughness()}
                        : InsideMaterialFields{};
    }
    void apply(std::shared_ptr<Material>& to) const
    {
        to = material;
        if (material)
        {
            material->setAlbedo(colour);
            material->setRoughness(roughness);
        }
    }
    bool operator==(const InsideMaterialFields& o) const
    {
        return material == o.material && colour == o.colour && roughness == o.roughness;
    }
};

struct BreakableFields
{
    float breakImpulse = 0.0f;
    int fragmentCount = 0;
    float fragmentLifetime = 0.0f;
    float fragmentMassDensity = 0.0f;
    InsideMaterialFields inside;

    static BreakableFields capture(const BreakableComponent& c)
    {
        return {c.breakImpulse, c.fragmentCount, c.fragmentLifetime, c.fragmentMassDensity,
                InsideMaterialFields::capture(c.insideMaterial)};
    }
    void apply(BreakableComponent& c) const
    {
        c.breakImpulse = breakImpulse;
        c.fragmentCount = fragmentCount;
        c.fragmentLifetime = fragmentLifetime;
        c.fragmentMassDensity = fragmentMassDensity;
        inside.apply(c.insideMaterial);
    }
    bool operator==(const BreakableFields& o) const
    {
        return breakImpulse == o.breakImpulse && fragmentCount == o.fragmentCount
            && fragmentLifetime == o.fragmentLifetime
            && fragmentMassDensity == o.fragmentMassDensity && inside == o.inside;
    }
};

struct RagdollFields
{
    float knockdownImpulse = 0.0f;
    float bodyMass = 0.0f;
    float stiffness = 0.0f;
    bool getsUp = false;
    float getUpDelay = 0.0f;
    float getUpTime = 0.0f;

    static RagdollFields capture(const RagdollComponent& c)
    {
        return {c.knockdownImpulse, c.bodyMass, c.stiffness, c.getsUp, c.getUpDelay, c.getUpTime};
    }
    void apply(RagdollComponent& c) const
    {
        c.knockdownImpulse = knockdownImpulse;
        c.bodyMass = bodyMass;
        c.stiffness = stiffness;
        c.getsUp = getsUp;
        c.getUpDelay = getUpDelay;
        c.getUpTime = getUpTime;
    }
    bool operator==(const RagdollFields& o) const
    {
        return knockdownImpulse == o.knockdownImpulse && bodyMass == o.bodyMass
            && stiffness == o.stiffness && getsUp == o.getsUp && getUpDelay == o.getUpDelay
            && getUpTime == o.getUpTime;
    }
};

struct MotionMatchingFields
{
    std::vector<MotionRoutePoint> route;
    bool loopRoute = true;
    std::vector<std::string> excludedClips;

    static MotionMatchingFields capture(const MotionMatchingComponent& c)
    {
        return {c.route, c.loopRoute, c.excludedClips};
    }
    void apply(MotionMatchingComponent& c) const
    {
        c.route = route;
        c.loopRoute = loopRoute;
        c.excludedClips = excludedClips;
    }
    bool operator==(const MotionMatchingFields& o) const
    {
        return route == o.route && loopRoute == o.loopRoute && excludedClips == o.excludedClips;
    }
};

struct NavAgentFields
{
    float radius = 0.0f;
    float height = 0.0f;
    float maxSpeed = 0.0f;
    float maxAcceleration = 0.0f;
    float restSeconds = 0.0f;
    std::vector<glm::vec3> rounds;

    static NavAgentFields capture(const NavAgentComponent& c)
    {
        return {c.radius, c.height, c.maxSpeed, c.maxAcceleration, c.restSeconds, c.rounds};
    }
    void apply(NavAgentComponent& c) const
    {
        c.radius = radius;
        c.height = height;
        c.maxSpeed = maxSpeed;
        c.maxAcceleration = maxAcceleration;
        c.restSeconds = restSeconds;
        c.rounds = rounds;
    }
    bool operator==(const NavAgentFields& o) const
    {
        return radius == o.radius && height == o.height && maxSpeed == o.maxSpeed
            && maxAcceleration == o.maxAcceleration && restSeconds == o.restSeconds
            && rounds == o.rounds;
    }
};

struct MindFields
{
    std::string personality;

    static MindFields capture(const MindComponent& c) { return {c.personality}; }
    void apply(MindComponent& c) const { c.personality = personality; }
    bool operator==(const MindFields& o) const { return personality == o.personality; }
};

struct DismemberableFields
{
    float toughness = 0.0f;
    float minimumImpulse = 0.0f;
    float limbLifetime = 0.0f;
    InsideMaterialFields inside;

    static DismemberableFields capture(const DismemberableComponent& c)
    {
        return {c.toughness, c.minimumImpulse, c.limbLifetime,
                InsideMaterialFields::capture(c.insideMaterial)};
    }
    void apply(DismemberableComponent& c) const
    {
        c.toughness = toughness;
        c.minimumImpulse = minimumImpulse;
        c.limbLifetime = limbLifetime;
        inside.apply(c.insideMaterial);
    }
    bool operator==(const DismemberableFields& o) const
    {
        return toughness == o.toughness && minimumImpulse == o.minimumImpulse
            && limbLifetime == o.limbLifetime && inside == o.inside;
    }
};

struct InteractableFields
{
    InteractionType type = InteractionType::GRAB;
    float maxGrabMass = 0.0f;
    float throwForce = 0.0f;
    float grabDistance = 0.0f;
    float holdDistance = 0.0f;
    float holdSpringFrequency = 0.0f;
    float holdSpringDamping = 0.0f;
    std::string promptText;

    static InteractableFields capture(const InteractableComponent& c)
    {
        return {c.type, c.maxGrabMass, c.throwForce, c.grabDistance, c.holdDistance,
                c.holdSpringFrequency, c.holdSpringDamping, c.promptText};
    }
    void apply(InteractableComponent& c) const
    {
        c.type = type;
        c.maxGrabMass = maxGrabMass;
        c.throwForce = throwForce;
        c.grabDistance = grabDistance;
        c.holdDistance = holdDistance;
        c.holdSpringFrequency = holdSpringFrequency;
        c.holdSpringDamping = holdSpringDamping;
        c.promptText = promptText;
    }
    bool operator==(const InteractableFields& o) const
    {
        return type == o.type && maxGrabMass == o.maxGrabMass && throwForce == o.throwForce
            && grabDistance == o.grabDistance && holdDistance == o.holdDistance
            && holdSpringFrequency == o.holdSpringFrequency
            && holdSpringDamping == o.holdSpringDamping && promptText == o.promptText;
    }
};

struct FreezableFields
{
    float duration = 0.0f;
    float timeScale = 0.0f;

    static FreezableFields capture(const FreezableComponent& c)
    {
        return {c.duration, c.timeScale};
    }
    void apply(FreezableComponent& c) const
    {
        c.duration = duration;
        c.timeScale = timeScale;
    }
    bool operator==(const FreezableFields& o) const
    {
        return duration == o.duration && timeScale == o.timeScale;
    }
};

struct TweenFields
{
    TransformTweenSettings settings;

    static TweenFields capture(const TweenManager& c) { return {c.startTween}; }
    void apply(TweenManager& c) const { c.startTween = settings; }
    bool operator==(const TweenFields& o) const
    {
        const TransformTweenSettings& a = settings;
        const TransformTweenSettings& b = o.settings;
        return a.property == b.property && a.change == b.change && a.duration == b.duration
            && a.ease == b.ease && a.playback == b.playback;
    }
};

/// Holds the loaded model itself, so an undo needs no file.
struct SkeletonAnimatorFields
{
    std::string modelPath;
    std::shared_ptr<Skeleton> skeleton;
    std::vector<std::shared_ptr<AnimationClip>> clips;
    AnimatorPlayback playback;

    static SkeletonAnimatorFields capture(const SkeletonAnimator& c)
    {
        return {c.getModelPath(), c.getSkeleton(), c.getClips(), c.getPlayback()};
    }
    void apply(SkeletonAnimator& c) const
    {
        c.setModel(modelPath, skeleton, clips);
        c.setPlayback(playback);
    }
    bool operator==(const SkeletonAnimatorFields& o) const
    {
        return modelPath == o.modelPath && skeleton == o.skeleton && clips == o.clips
            && playback == o.playback;
    }
};

struct FacialAnimationFields
{
    Emotion expression = Emotion::NEUTRAL;
    float intensity = 0.0f;
    float transitionSeconds = 0.0f;
    bool blink = false;
    float blinkMinSeconds = 0.0f;
    float blinkMaxSeconds = 0.0f;
    bool eyeJitter = false;
    FacialAnimationComponent::GazeMode gaze = FacialAnimationComponent::GazeMode::AHEAD;
    std::string gazeTarget;
    glm::vec3 eyePosition{0.0f};
    std::string headJoint;

    static FacialAnimationFields capture(const FacialAnimationComponent& c)
    {
        return {c.expression, c.intensity, c.transitionSeconds, c.blink, c.blinkMinSeconds,
                c.blinkMaxSeconds, c.eyeJitter, c.gaze, c.gazeTarget, c.eyePosition, c.headJoint};
    }
    void apply(FacialAnimationComponent& c) const
    {
        c.expression = expression;
        c.intensity = intensity;
        c.transitionSeconds = transitionSeconds;
        c.blink = blink;
        c.blinkMinSeconds = blinkMinSeconds;
        c.blinkMaxSeconds = blinkMaxSeconds;
        c.eyeJitter = eyeJitter;
        c.gaze = gaze;
        c.gazeTarget = gazeTarget;
        c.eyePosition = eyePosition;
        c.headJoint = headJoint;
    }
    bool operator==(const FacialAnimationFields& o) const
    {
        return expression == o.expression && intensity == o.intensity
            && transitionSeconds == o.transitionSeconds && blink == o.blink
            && blinkMinSeconds == o.blinkMinSeconds && blinkMaxSeconds == o.blinkMaxSeconds
            && eyeJitter == o.eyeJitter && gaze == o.gaze && gazeTarget == o.gazeTarget
            && eyePosition == o.eyePosition && headJoint == o.headJoint;
    }
};

struct LipSyncFields
{
    LipSyncComponent::Source source = LipSyncComponent::Source::TRACK;
    std::string trackPath;
    bool loop = false;
    float strength = 0.0f;
    float smoothing = 0.0f;

    static LipSyncFields capture(const LipSyncComponent& c)
    {
        return {c.source, c.trackPath, c.loop, c.strength, c.smoothing};
    }
    void apply(LipSyncComponent& c) const
    {
        c.source = source;
        c.trackPath = trackPath;
        c.loop = loop;
        c.strength = strength;
        c.smoothing = smoothing;
    }
    bool operator==(const LipSyncFields& o) const
    {
        return source == o.source && trackPath == o.trackPath && loop == o.loop
            && strength == o.strength && smoothing == o.smoothing;
    }
};

struct JointFields
{
    ConstraintType type = ConstraintType::HINGE;
    uint32_t connectedEntityId = 0;
    glm::vec3 pivotOffset{0.0f};
    glm::vec3 axis{0.0f};
    float limitMin = 0.0f;
    float limitMax = 0.0f;
    float breakForce = 0.0f;

    static JointFields capture(const JointComponent& c)
    {
        return {c.type, c.connectedEntityId, c.pivotOffset, c.axis,
                c.limitMin, c.limitMax, c.breakForce};
    }
    void apply(JointComponent& c) const
    {
        c.type = type;
        c.connectedEntityId = connectedEntityId;
        c.pivotOffset = pivotOffset;
        c.axis = axis;
        c.limitMin = limitMin;
        c.limitMax = limitMax;
        c.breakForce = breakForce;
    }
    bool operator==(const JointFields& o) const
    {
        return type == o.type && connectedEntityId == o.connectedEntityId
            && pivotOffset == o.pivotOffset && axis == o.axis && limitMin == o.limitMin
            && limitMax == o.limitMax && breakForce == o.breakForce;
    }
};

struct IKFields
{
    IKComponent::Mode mode = IKComponent::Mode::TWO_BONE;
    std::string startJoint;
    std::string midJoint;
    std::string endJoint;
    uint32_t targetEntityId = 0;
    glm::vec3 targetPosition{0.0f};
    glm::vec3 poleVector{0.0f};
    float maxAngleDeg = 0.0f;
    float weight = 0.0f;

    static IKFields capture(const IKComponent& c)
    {
        return {c.mode, c.startJoint, c.midJoint, c.endJoint, c.targetEntityId,
                c.targetPosition, c.poleVector, c.maxAngleDeg, c.weight};
    }
    void apply(IKComponent& c) const
    {
        c.mode = mode;
        c.startJoint = startJoint;
        c.midJoint = midJoint;
        c.endJoint = endJoint;
        c.targetEntityId = targetEntityId;
        c.targetPosition = targetPosition;
        c.poleVector = poleVector;
        c.maxAngleDeg = maxAngleDeg;
        c.weight = weight;
    }
    bool operator==(const IKFields& o) const
    {
        return mode == o.mode && startJoint == o.startJoint && midJoint == o.midJoint
            && endJoint == o.endJoint && targetEntityId == o.targetEntityId
            && targetPosition == o.targetPosition && poleVector == o.poleVector
            && maxAngleDeg == o.maxAngleDeg && weight == o.weight;
    }
};

struct StateMachineFields
{
    std::vector<AnimState> states;
    std::vector<AnimTransition> transitions;

    static StateMachineFields capture(const AnimationStateMachineComponent& c)
    {
        return {c.states, c.transitions};
    }
    void apply(AnimationStateMachineComponent& c) const
    {
        c.states = states;
        c.transitions = transitions;
        c.rebuild();
    }
    bool operator==(const StateMachineFields& o) const
    {
        const auto isSameState = [](const AnimState& a, const AnimState& b)
        {
            return a.name == b.name && a.clipIndex == b.clipIndex
                && a.playbackSpeed == b.playbackSpeed && a.loop == b.loop;
        };
        // The section adds transitions and edits none, so their number tells.
        return transitions.size() == o.transitions.size()
            && std::equal(states.begin(), states.end(), o.states.begin(), o.states.end(),
                          isSameState);
    }
};

/// @brief Records a section's edit as one History step; nothing when the
///        edit changed nothing.
template <typename Comp, typename Fields>
void pushFieldsUndo(CommandHistory* history, Scene* scene, uint32_t entityId,
                    const Fields& before, const Fields& after, const char* description)
{
    if (!history || !scene || before == after)
    {
        return;
    }
    history->execute(std::make_unique<ComponentPropertyCommand<Fields>>(
        before, after, description,
        [scene, entityId](const Fields& f)
        {
            if (auto* entity = scene->findEntityById(entityId))
            {
                if (auto* comp = entity->getComponent<Comp>())
                {
                    f.apply(*comp);
                }
            }
        }));
}

/// @brief Undo bracketing for one section: one per section, as ImGui holds
///        one active widget at a time (3D_E-0722).
template <typename Comp, typename Fields>
class SectionUndo
{
public:
    /// Call before the section's widgets.
    void begin(const Comp& comp) { m_before = Fields::capture(comp); }

    /// Call after them, with the tracker the widgets reported to.
    void end(const EditTracker& tracker, const Comp& comp, uint32_t entityId,
             CommandHistory* history, Scene* scene, const char* description)
    {
        if (auto before = m_drag.commitBefore(tracker, m_before, entityId))
        {
            pushFieldsUndo<Comp>(history, scene, entityId, *before, Fields::capture(comp),
                                 description);
        }
    }

private:
    DragUndo<Fields> m_drag;
    Fields m_before{};
};

}  // namespace

/// @brief Draws a vec3 with 3 coloured drag fields (red/green/blue labels),
///        each with a reset button. @a tracker, when given, sees all six widgets.
static void drawVec3Control(const char* label, glm::vec3& values,
                            float resetValue = 0.0f, float speed = 0.1f,
                            EditTracker* tracker = nullptr)
{
    const auto track = [tracker](bool changed)
    {
        if (tracker) tracker->track(changed);
    };

    ImGui::PushID(label);

    // Label on left — use narrow column so XYZ fields have room
    ImGui::Columns(2, nullptr, false);
    ImGui::SetColumnWidth(0, isTextEnlarged() ? scaledPx(72.0f) : 60.0f);
    ImGui::Text("%s", label);
    ImGui::NextColumn();

    float lineHeight = ImGui::GetFrameHeight();
    ImVec2 buttonSize = { lineHeight, lineHeight };
    float spacing = scaledPx(4.0f);

    // Compute drag field widths dynamically: subtract button and gap space from available width
    float totalWidth = ImGui::GetContentRegionAvail().x;
    float buttonsSpace = 3.0f * lineHeight;
    float gapsSpace = 5.0f * spacing;  // 3 button-drag gaps + 2 between-group gaps
    float perDragWidth = std::max(20.0f, (totalWidth - buttonsSpace - gapsSpace) / 3.0f);

    // Enlarged numbers may not fit beside each other: then one axis to a line.
    const float numberWidth = ImGui::CalcTextSize("-00.000").x
                              + ImGui::GetStyle().FramePadding.x * 2.0f;
    const bool isStacked = isTextEnlarged() && perDragWidth < numberWidth;
    if (isStacked)
    {
        perDragWidth = std::max(numberWidth, totalWidth - lineHeight - spacing);
    }
    const auto nextAxis = [isStacked]()
    {
        if (!isStacked)
        {
            ImGui::SameLine();
        }
    };

    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(spacing, spacing));

    // --- X (red) ---
    ImGui::PushStyleColor(ImGuiCol_Button,        ImVec4(0.7f, 0.15f, 0.15f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,  ImVec4(0.85f, 0.2f, 0.2f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive,   ImVec4(0.7f, 0.15f, 0.15f, 1.0f));
    const bool resetX = ImGui::Button("X", buttonSize);
    if (resetX)
    {
        values.x = resetValue;
    }
    track(resetX);
    ImGui::PopStyleColor(3);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(perDragWidth);
    track(ImGui::DragFloat("##X", &values.x, speed));
    nextAxis();

    // --- Y (green) ---
    ImGui::PushStyleColor(ImGuiCol_Button,        ImVec4(0.15f, 0.6f, 0.15f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,  ImVec4(0.2f, 0.75f, 0.2f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive,   ImVec4(0.15f, 0.6f, 0.15f, 1.0f));
    const bool resetY = ImGui::Button("Y", buttonSize);
    if (resetY)
    {
        values.y = resetValue;
    }
    track(resetY);
    ImGui::PopStyleColor(3);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(perDragWidth);
    track(ImGui::DragFloat("##Y", &values.y, speed));
    nextAxis();

    // --- Z (blue) ---
    ImGui::PushStyleColor(ImGuiCol_Button,        ImVec4(0.15f, 0.15f, 0.7f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered,  ImVec4(0.2f, 0.2f, 0.85f, 1.0f));
    ImGui::PushStyleColor(ImGuiCol_ButtonActive,   ImVec4(0.15f, 0.15f, 0.7f, 1.0f));
    const bool resetZ = ImGui::Button("Z", buttonSize);
    if (resetZ)
    {
        values.z = resetValue;
    }
    track(resetZ);
    ImGui::PopStyleColor(3);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(isStacked ? perDragWidth
                                      : std::max(20.0f, ImGui::GetContentRegionAvail().x));
    track(ImGui::DragFloat("##Z", &values.z, speed));

    ImGui::PopStyleVar();
    ImGui::Columns(1);
    ImGui::PopID();
}

// ---------------------------------------------------------------------------
// Main draw
// ---------------------------------------------------------------------------

void InspectorPanel::initialize(const std::string& assetPath)
{
    m_assetPath = assetPath;
    m_materialPreview.initialize(assetPath);
}

void InspectorPanel::draw(Scene* scene, Selection& selection)
{
    m_currentScene = scene;

    const uint32_t drawnId =
        scene ? m_heldField.entityToDraw(*scene, selection.getPrimaryId()) : 0;
    if (drawnId == 0)
    {
        ImGui::TextWrapped("Select an entity to inspect its properties.");
        return;
    }

    Entity* entity = scene->findEntityById(drawnId);
    if (!entity)
    {
        ImGui::Text("Selected entity not found (ID %u)", drawnId);
        return;
    }

    // --- Entity header: name + active toggle ---
    {
        bool oldActive = entity->isActive();
        bool isActive = oldActive;
        if (ImGui::Checkbox("##Active", &isActive))
        {
            if (m_commandHistory)
            {
                m_commandHistory->execute(
                    std::make_unique<EntityPropertyCommand>(
                        *scene, entity->getId(),
                        EntityProperty::ACTIVE, oldActive, isActive));
            }
            else
            {
                entity->setActive(isActive);
            }
        }
        ImGui::SameLine();

        char nameBuf[256];
        std::strncpy(nameBuf, entity->getName().c_str(), sizeof(nameBuf) - 1);
        nameBuf[sizeof(nameBuf) - 1] = '\0';
        ImGui::SetNextItemWidth(-1);
        ImGui::InputText("##EntityName", nameBuf, sizeof(nameBuf));
        if (ImGui::IsItemDeactivatedAfterEdit())  // Enter, or a click elsewhere
        {
            std::string oldName = entity->getName();
            std::string newName(nameBuf);
            if (!newName.empty() && newName != oldName)
            {
                if (m_commandHistory)
                {
                    m_commandHistory->execute(
                        std::make_unique<EntityPropertyCommand>(
                            *scene, entity->getId(),
                            EntityProperty::NAME, oldName, newName));
                }
                else
                {
                    entity->setName(newName);
                }
            }
        }
    }

    ImGui::Spacing();
    ImGui::Text("ID: %u", entity->getId());
    ImGui::Separator();
    ImGui::Spacing();

    // --- Transform ---
    drawTransform(*entity);

    // --- MeshRenderer ---
    if (entity->hasComponent<MeshRenderer>())
    {
        drawMeshRenderer(*entity);
    }

    // --- Camera ---
    if (entity->hasComponent<CameraComponent>())
    {
        drawCameraComponent(*entity);
    }

    // --- Light components ---
    if (entity->hasComponent<DirectionalLightComponent>())
    {
        drawDirectionalLight(*entity);
    }
    if (entity->hasComponent<PointLightComponent>())
    {
        drawPointLight(*entity);
    }
    if (entity->hasComponent<SpotLightComponent>())
    {
        drawSpotLight(*entity);
    }
    if (entity->hasComponent<EmissiveLightComponent>())
    {
        drawEmissiveLight(*entity);
    }

    // --- Particle Emitter ---
    if (entity->hasComponent<ParticleEmitterComponent>())
    {
        drawParticleEmitter(*entity);
    }

    // --- Audio Source (Phase 10.9 W15 — closes F3's round-trip gap visibly) ---
    if (entity->hasComponent<AudioSourceComponent>())
    {
        drawAudioSource(*entity);
    }

    // --- Water Surface ---
    if (entity->hasComponent<WaterSurfaceComponent>())
    {
        drawWaterSurface(*entity);
    }

    // --- Rigid Body ---
    if (entity->hasComponent<RigidBody>())
    {
        drawRigidBody(*entity);
    }

    // --- Cloth Simulation ---
    if (entity->hasComponent<ClothComponent>())
    {
        drawClothComponent(*entity);
    }

    if (entity->hasComponent<PressurePlateComponent>())
    {
        drawPressurePlate(*entity);
    }

    if (entity->hasComponent<InteractableComponent>())
    {
        drawInteractable(*entity);
    }
    if (entity->hasComponent<FreezableComponent>())
    {
        drawFreezable(*entity);
    }
    if (entity->hasComponent<TweenManager>())
    {
        drawTween(*entity);
    }

    if (entity->hasComponent<JointComponent>())
    {
        drawJoint(*entity);
    }
    if (entity->hasComponent<BreakableComponent>())
    {
        drawBreakable(*entity);
    }
    if (entity->hasComponent<RagdollComponent>())
    {
        drawRagdoll(*entity);
    }
    if (entity->hasComponent<MotionMatchingComponent>())
    {
        drawMotionMatching(*entity);
    }
    if (entity->hasComponent<NavAgentComponent>())
    {
        drawNavAgent(*entity);
    }
    if (entity->hasComponent<MindComponent>())
    {
        drawMind(*entity);
    }
    if (entity->hasComponent<DismemberableComponent>())
    {
        drawDismemberable(*entity);
    }
    if (entity->hasComponent<IKComponent>())
    {
        drawIK(*entity);
    }
    if (const auto* animator = entity->getComponent<SkeletonAnimator>();
        animator && !animator->isWeightCarrier())
    {
        drawSkeletonAnimator(*entity);
    }
    if (entity->hasComponent<FacialAnimationComponent>())
    {
        drawFacialAnimation(*entity);
    }
    if (entity->hasComponent<LipSyncComponent>())
    {
        drawLipSync(*entity);
    }
    if (entity->hasComponent<AnimationStateMachineComponent>())
    {
        drawAnimationStateMachine(*entity);
    }

    // --- Add Component (3D_E-1055) ---
    if (m_resourceManager)
    {
        ImGui::Spacing();
        ImGui::Separator();
        if (isTextEnlarged())
        {
            ImGui::SetNextItemWidth(fittedButtonWidth("Add Component...") + ImGui::GetFrameHeight());
        }
        if (ImGui::BeginCombo("##AddComponent", "Add Component..."))
        {
            for (const std::string& name : AddComponent::addableNames(*entity, *m_resourceManager))
            {
                if (ImGui::Selectable(name.c_str()))
                {
                    if (m_commandHistory && m_currentScene)
                    {
                        AddComponent::addByNameUndoable(name, *entity, *m_resourceManager,
                                                        *m_currentScene, *m_commandHistory);
                    }
                    else
                    {
                        AddComponent::addByName(name, *entity, *m_resourceManager);
                    }
                }
            }
            ImGui::EndCombo();
        }
    }

    // --- Multi-selection info ---
    const auto& ids = selection.getSelectedIds();
    if (ids.size() > 1)
    {
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::TextDisabled("(%zu entities selected — showing primary)",
                            ids.size());
    }
    m_heldField.endEntity(drawnId);
}

// ---------------------------------------------------------------------------
// Transform
// ---------------------------------------------------------------------------

void InspectorPanel::drawTransform(Entity& entity)
{
    if (!drawComponentHeader("Transform"))
    {
        return;
    }

    if (entity.transform.hasMatrixOverride())
    {
        ImGui::TextWrapped("Transform is overridden by a direct matrix "
                           "(e.g. from glTF). Clear override to edit TRS.");
        if (ImGui::Button("Clear Matrix Override"))
        {
            if (m_commandHistory && m_currentScene)
            {
                m_commandHistory->execute(std::make_unique<ClearMatrixOverrideCommand>(
                    *m_currentScene, entity.getId(), entity.transform.getLocalMatrix()));
            }
            else
            {
                entity.transform.clearMatrixOverride();  // no history: nothing to undo into
            }
        }
        ImGui::Spacing();
        return;
    }

    const TransformValues start{entity.transform.position, entity.transform.rotation,
                                entity.transform.scale};
    EditTracker tracker;
    drawVec3Control("Position", entity.transform.position, 0.0f, 0.05f, &tracker);
    drawVec3Control("Rotation", entity.transform.rotation, 0.0f, 1.0f,  &tracker);
    drawVec3Control("Scale",    entity.transform.scale,    1.0f, 0.02f, &tracker);

    if (auto before = m_transformUndo.commitBefore(tracker, start, entity.getId()))
    {
        const TransformValues now{entity.transform.position, entity.transform.rotation,
                                  entity.transform.scale};
        if (*before != now && m_commandHistory && m_currentScene)
        {
            m_commandHistory->execute(std::make_unique<TransformCommand>(
                *m_currentScene, entity.getId(),
                before->position, before->rotation, before->scale,
                now.position, now.rotation, now.scale));
        }
    }

    // --- Dimension display (bounding box size in meters) ---
    if (auto* mr = entity.getComponent<MeshRenderer>())
    {
        if (mr->getMesh())
        {
            AABB bounds = mr->getMesh()->getLocalBounds();
            glm::vec3 size = bounds.getSize() * entity.transform.scale;
            ImGui::Separator();
            ImGui::TextColored(ImVec4(0.6f, 0.6f, 0.6f, 1.0f),
                               "Dimensions: %.2f x %.2f x %.2f m",
                               static_cast<double>(size.x),
                               static_cast<double>(size.y),
                               static_cast<double>(size.z));
        }
    }

    ImGui::Spacing();
}

// ---------------------------------------------------------------------------
// MeshRenderer
// ---------------------------------------------------------------------------

void InspectorPanel::drawMeshRenderer(Entity& entity)
{
    auto* mr = entity.getComponent<MeshRenderer>();
    if (!mr)
    {
        return;
    }

    if (!drawComponentHeader("Mesh Renderer"))
    {
        return;
    }

    // Mesh info
    if (mr->getMesh())
    {
        ImGui::Text("Mesh: loaded");
    }
    else if (!mr->getMissingMesh().empty())
    {
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "Mesh: %s could not be loaded",
                           mr->getMissingMesh().c_str());
    }
    else
    {
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "Mesh: (none)");
    }

    static SectionUndo<MeshRenderer, MeshRendererFlags> s_flagsUndo;
    s_flagsUndo.begin(*mr);
    EditTracker flagsTracker;

    // Casts shadow
    bool casts = mr->castsShadow();
    const bool castsChanged = ImGui::Checkbox("Casts Shadow", &casts);
    flagsTracker.track(castsChanged);
    if (castsChanged)
    {
        mr->setCastsShadow(casts);
    }

    // Blocks movement (collision)
    bool blocks = mr->blocksMovement();
    const bool blocksChanged = ImGui::Checkbox("Blocks Movement", &blocks);
    flagsTracker.track(blocksChanged);
    if (blocksChanged)
    {
        mr->setBlocksMovement(blocks);
    }

    // What the collider is made of: footsteps, impacts and sound occlusion.
    const char* surfaceNames[kSurfaceMaterialCount];
    for (int i = 0; i < kSurfaceMaterialCount; ++i)
    {
        surfaceNames[i] = surfaceMaterialLabel(static_cast<SurfaceMaterial>(i));
    }
    int surfaceIdx = static_cast<int>(mr->surfaceMaterial());
    const bool surfaceChanged = ImGui::Combo("Surface Material##mesh", &surfaceIdx, surfaceNames,
                                             kSurfaceMaterialCount);
    flagsTracker.track(surfaceChanged);
    if (surfaceChanged)
    {
        mr->setSurfaceMaterial(static_cast<SurfaceMaterial>(surfaceIdx));
    }
    s_flagsUndo.end(flagsTracker, *mr, entity.getId(), m_commandHistory, m_currentScene,
                    "Change Mesh Renderer property");

    // Material
    if (mr->getMaterial())
    {
        ImGui::Spacing();

        // Ed2 — bracket the drawMaterial call for undo. The sub-methods
        // call setters directly inside drawMaterialBlinnPhong / drawMaterialPbr /
        // drawMaterialTextures / drawMaterialTransparency; threading an
        // EditTracker through those signatures would touch five methods.
        // Instead snapshot before the call and detect "a widget inside it
        // just released" after — coarser than per-widget but correct for the
        // common case (one drag = one undo entry).
        auto& mat = *mr->getMaterial();
        const bool sameEntityAsLast =
            (m_materialEditingEntity == entity.getId());
        if (!m_materialWatch.active() || !sameEntityAsLast)
        {
            m_materialBefore = mat;
            m_materialEditingEntity = entity.getId();
        }

        m_materialWatch.begin();
        drawMaterial(mat);
        const bool released = m_materialWatch.end();

        // A release also comes from a click that moved nothing; recording it
        // would leave an Undo step that does nothing (3D_E-0874). The saved
        // form holds every material field (3D_E-0871), so it is compared.
        // Without a resource manager to read it through, the edit is kept.
        const bool unchanged = released && m_resourceManager
            && MaterialJson::toJson(m_materialBefore, *m_resourceManager)
                   == MaterialJson::toJson(mat, *m_resourceManager);

        if (released && !unchanged && m_commandHistory && m_currentScene)
        {
            const uint32_t editedEntityId = m_materialEditingEntity;
            Material beforeSnapshot = m_materialBefore;
            Material afterSnapshot  = mat;
            m_commandHistory->execute(
                std::make_unique<ComponentPropertyCommand<Material>>(
                    std::move(beforeSnapshot), std::move(afterSnapshot),
                    "Change Material property",
                    [scene = m_currentScene, editedEntityId](const Material& s)
                    {
                        if (auto* e = scene->findEntityById(editedEntityId))
                        {
                            if (auto* mrComp = e->getComponent<MeshRenderer>())
                            {
                                if (auto matPtr = mrComp->getMaterial())
                                {
                                    *matPtr = s;
                                }
                            }
                        }
                    }));
            m_materialBefore = mat;  // baseline for the next edit cycle
        }
    }
    else
    {
        ImGui::TextColored(ImVec4(1.0f, 0.4f, 0.4f, 1.0f), "Material: (none)");
    }

    ImGui::Spacing();
}

// ---------------------------------------------------------------------------
// Material
// ---------------------------------------------------------------------------

/// @brief Draws a texture slot with thumbnail preview.
/// Shows a 48x48 thumbnail of the texture if loaded, or a placeholder if not.
static void drawTextureSlot(const char* label,
                            const std::shared_ptr<Texture>& texture,
                            CommandHistory* history)
{
    ImGui::PushID(label);

    const float thumbSize = scaledPx(48.0f);

    if (texture && texture->isLoaded())
    {
        ImTextureID texId = static_cast<ImTextureID>(
            static_cast<uintptr_t>(texture->getId()));
        // UV flipped: OpenGL textures are bottom-up
        ImGui::Image(texId, ImVec2(thumbSize, thumbSize),
                     ImVec2(0, 1), ImVec2(1, 0));
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("%s\n%dx%d", label,
                              texture->getWidth(), texture->getHeight());
        }
    }
    else
    {
        // Draw placeholder rectangle
        ImVec2 pos = ImGui::GetCursorScreenPos();
        ImDrawList* drawList = ImGui::GetWindowDrawList();
        drawList->AddRectFilled(pos,
            ImVec2(pos.x + thumbSize, pos.y + thumbSize),
            IM_COL32(40, 40, 40, 255));
        drawList->AddRect(pos,
            ImVec2(pos.x + thumbSize, pos.y + thumbSize),
            IM_COL32(80, 80, 80, 255));

        const char* noneText = "None";
        ImVec2 textSize = ImGui::CalcTextSize(noneText);
        drawList->AddText(
            ImVec2(pos.x + (thumbSize - textSize.x) * 0.5f,
                   pos.y + (thumbSize - textSize.y) * 0.5f),
            IM_COL32(128, 128, 128, 255), noneText);

        ImGui::Dummy(ImVec2(thumbSize, thumbSize));
    }

    ImGui::SameLine();
    ImGui::Text("%s", label);

    // Texture filter mode dropdown (only when texture is loaded)
    if (texture && texture->isLoaded())
    {
        static const char* filterNames[] = {
            "Nearest", "Linear", "Trilinear",
            "Anisotropic 4x", "Anisotropic 8x", "Anisotropic 16x"
        };
        static_assert(static_cast<int>(TextureFilterMode::ANISOTROPIC_16X) + 1 == IM_ARRAYSIZE(filterNames),
                      "filterNames must list every TextureFilterMode");
        int filterIndex = static_cast<int>(texture->getFilterMode());
        ImGui::SetNextItemWidth(scaledPx(140.0f));
        char comboId[64];
        std::snprintf(comboId, sizeof(comboId), "Filter##%s", label);
        if (ImGui::Combo(comboId, &filterIndex, filterNames, IM_ARRAYSIZE(filterNames)))
        {
            // One undo step per pick (3D_E-1076). The texture is shared, so
            // the step holds it weakly and does nothing once it is gone.
            const TextureFilterMode before = texture->getFilterMode();
            const TextureFilterMode after = static_cast<TextureFilterMode>(filterIndex);
            const std::weak_ptr<Texture> weak = texture;
            const auto apply = [weak](const TextureFilterMode& mode)
            {
                if (auto tex = weak.lock())
                {
                    tex->setFilterMode(mode);
                }
            };
            if (history)
            {
                history->execute(std::make_unique<ComponentPropertyCommand<TextureFilterMode>>(
                    before, after, "Change texture filter", apply));
            }
            else
            {
                apply(after);
            }
        }
    }

    ImGui::PopID();
}

void InspectorPanel::drawMaterial(Material& material)
{
    ImGui::PushID("Material");

    if (!drawComponentHeader("Material"))
    {
        ImGui::PopID();
        return;
    }

    // Material name
    if (!material.name.empty())
    {
        ImGui::Text("Name: %s", material.name.c_str());
    }

    // --- Material library: save/load presets ---
    if (m_resourceManager && !m_assetPath.empty())
    {
        const std::string& assetPath = m_assetPath;

        // Save button with name input
        static char saveNameBuf[128] = "";
        if (m_presetsFor != m_materialEditingEntity)
        {
            saveNameBuf[0] = '\0';  // typed for the material of the entity shown before
        }
        ImGui::SetNextItemWidth(-(fittedButtonWidth("Save", 70.0f) + ImGui::GetStyle().ItemSpacing.x));
        ImGui::InputTextWithHint("##MatSaveName", "preset name", saveNameBuf, sizeof(saveNameBuf));
        ImGui::SameLine();
        if (fittedButton("Save", 70.0f))
        {
            std::string saveName(saveNameBuf);
            if (!saveName.empty())
            {
                MaterialLibrary::saveMaterial(saveName, material, *m_resourceManager, assetPath);
                m_presetsStale = true;
            }
        }

        // Load combo from existing presets. The folder is read when the
        // selection or folder changes, after Save, and when the list is
        // opened, not every frame (3D_E-1179).
        if (m_presetsStale || m_presetsFor != m_materialEditingEntity
            || m_presetsPath != assetPath)
        {
            m_presets = MaterialLibrary::listPresets(assetPath);
            m_presetsStale = false;
            m_presetsFor = m_materialEditingEntity;
            m_presetsPath = assetPath;
        }
        const std::vector<std::string>& presets = m_presets;
        if (!presets.empty())
        {
            static int selectedPreset = -1;
            std::vector<const char*> items;
            items.reserve(presets.size());
            for (const auto& p : presets)
            {
                items.push_back(p.c_str());
            }
            ImGui::SetNextItemWidth(-(fittedButtonWidth("Load", 70.0f) + ImGui::GetStyle().ItemSpacing.x));
            ImGui::Combo("##MatLoadPreset", &selectedPreset, items.data(),
                         static_cast<int>(items.size()));
            if (ImGui::IsItemActivated())
            {
                m_presetsStale = true;  // re-read for the open list
            }
            ImGui::SameLine();
            if (fittedButton("Load", 70.0f) && selectedPreset >= 0
                && selectedPreset < static_cast<int>(presets.size()))
            {
                const std::string& preset = presets[static_cast<size_t>(selectedPreset)];
                int replacedValues = 0;
                m_notice = MaterialLibrary::loadMaterial(preset, material, *m_resourceManager,
                                                         assetPath, &replacedValues)
                               ? loadNotice("Material preset '" + preset + "'", replacedValues)
                               : "Could not load material preset '" + preset
                                     + "'.\nThe Console says why.";
            }
        }
        ImGui::Spacing();
        ImGui::Separator();
    }

    // Material type selector
    const char* typeLabels[] = { "Blinn-Phong", "PBR" };
    static_assert(static_cast<int>(MaterialType::PBR) + 1 == IM_ARRAYSIZE(typeLabels),
                  "typeLabels must list every MaterialType");
    int typeIndex = static_cast<int>(material.getType());
    if (ImGui::Combo("Type", &typeIndex, typeLabels, IM_ARRAYSIZE(typeLabels)))
    {
        material.setType(static_cast<MaterialType>(typeIndex));
    }

    ImGui::Spacing();

    if (material.getType() == MaterialType::BLINN_PHONG)
    {
        drawMaterialBlinnPhong(material);
    }
    else
    {
        drawMaterialPbr(material);
    }

    drawMaterialTextures(material);
    drawMaterialTransparency(material);

    // --- Material Preview ---
    // Mark the preview dirty only while a widget in the material group is held
    // (or just released), not for a drag elsewhere in the UI. The watch holds
    // last frame's state, so the first held frame redraws one frame late.
    if (m_materialWatch.active() || ImGui::IsItemDeactivated())
    {
        m_materialPreview.markDirty();
    }

    if (ImGui::CollapsingHeader("Preview", ImGuiTreeNodeFlags_DefaultOpen))
    {
        m_materialPreview.render(material);

        GLuint previewTex = m_materialPreview.getTextureId();
        if (previewTex != 0)
        {
            float previewSize = std::min(scaledPx(128.0f), ImGui::GetContentRegionAvail().x);
            // Center the preview
            float avail = ImGui::GetContentRegionAvail().x;
            if (avail > previewSize)
            {
                ImGui::SetCursorPosX(ImGui::GetCursorPosX()
                    + (avail - previewSize) * 0.5f);
            }
            ImGui::Image(
                static_cast<ImTextureID>(static_cast<uintptr_t>(previewTex)),
                ImVec2(previewSize, previewSize),
                ImVec2(0, 1), ImVec2(1, 0));
        }
    }

    ImGui::PopID();
}

void InspectorPanel::drawMaterialBlinnPhong(Material& material)
{
    // --- Base Color section ---
    if (ImGui::CollapsingHeader("Base Color", ImGuiTreeNodeFlags_DefaultOpen))
    {
        drawTextureSlot("Diffuse", material.getDiffuseTexture(), m_commandHistory);

        glm::vec3 diffuse = material.getDiffuseColor();
        if (ImGui::ColorEdit3("Diffuse Color", &diffuse.x,
                              colourFieldFlags(3)))
        {
            material.setDiffuseColor(diffuse);
        }

        glm::vec3 specular = material.getSpecularColor();
        if (ImGui::ColorEdit3("Specular Color", &specular.x,
                              colourFieldFlags(3)))
        {
            material.setSpecularColor(specular);
        }

        float shininess = material.getShininess();
        if (ImGui::DragFloat("Shininess", &shininess, 1.0f, 1.0f, 512.0f,
                             "%.3f", ImGuiSliderFlags_AlwaysClamp))
        {
            material.setShininess(shininess);
        }
    }

    ImGui::Spacing();
}

void InspectorPanel::drawMaterialPbr(Material& material)
{
    // --- Base Color section ---
    if (ImGui::CollapsingHeader("Base Color", ImGuiTreeNodeFlags_DefaultOpen))
    {
        drawTextureSlot("Albedo", material.getDiffuseTexture(), m_commandHistory);

        glm::vec3 albedo = material.getAlbedo();
        if (ImGui::ColorEdit3("Albedo Color", &albedo.x,
                              colourFieldFlags(3)))
        {
            material.setAlbedo(albedo);
        }
    }

    // --- Surface Properties section ---
    if (ImGui::CollapsingHeader("Surface", ImGuiTreeNodeFlags_DefaultOpen))
    {
        float metallic = material.getMetallic();
        if (ImGui::SliderFloat("Metallic", &metallic, 0.0f, 1.0f,
                               "%.3f", ImGuiSliderFlags_AlwaysClamp))
        {
            material.setMetallic(metallic);
        }

        float roughness = material.getRoughness();
        if (ImGui::SliderFloat("Roughness", &roughness, 0.04f, 1.0f,
                               "%.3f", ImGuiSliderFlags_AlwaysClamp))
        {
            material.setRoughness(roughness);
        }

        drawTextureSlot("Metallic-Roughness", material.getMetallicRoughnessTexture(), m_commandHistory);

        float ao = material.getAo();
        if (ImGui::SliderFloat("AO", &ao, 0.0f, 1.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp))
        {
            material.setAo(ao);
        }

        drawTextureSlot("AO Map", material.getAoTexture(), m_commandHistory);

        // Subsurface scattering (R3): wax, leaves, skin, cloth. Strength 0
        // keeps it off, so the controls cost nothing until used.
        float subsurface = material.getSubsurfaceStrength();
        if (ImGui::SliderFloat("Subsurface Strength", &subsurface, 0.0f, 1.0f,
                               "%.3f", ImGuiSliderFlags_AlwaysClamp))
        {
            material.setSubsurfaceStrength(subsurface);
        }
        if (subsurface > 0.0f)
        {
            glm::vec3 sssColor = material.getSubsurfaceColor();
            if (ImGui::ColorEdit3("Subsurface Color", &sssColor.x,
                                  colourFieldFlags(3)))
            {
                material.setSubsurfaceColor(sssColor);
            }
            float sssThickness = material.getSubsurfaceThickness();
            if (ImGui::SliderFloat("Subsurface Thickness", &sssThickness, 0.0f, 1.0f,
                                   "%.3f", ImGuiSliderFlags_AlwaysClamp))
            {
                material.setSubsurfaceThickness(sssThickness);
            }
        }
    }

    // --- Clearcoat section ---
    float clearcoat = material.getClearcoat();
    if (clearcoat > 0.0f || ImGui::CollapsingHeader("Clearcoat"))
    {
        if (clearcoat > 0.0f)
        {
            // Auto-open if clearcoat is active — section drawn inline
        }
        if (ImGui::SliderFloat("Clearcoat", &clearcoat, 0.0f, 1.0f,
                               "%.3f", ImGuiSliderFlags_AlwaysClamp))
        {
            material.setClearcoat(clearcoat);
        }

        if (clearcoat > 0.0f)
        {
            float ccRoughness = material.getClearcoatRoughness();
            if (ImGui::SliderFloat("CC Roughness", &ccRoughness, 0.0f, 1.0f,
                                   "%.3f", ImGuiSliderFlags_AlwaysClamp))
            {
                material.setClearcoatRoughness(ccRoughness);
            }
        }
    }

    // --- Emission section ---
    if (ImGui::CollapsingHeader("Emission"))
    {
        glm::vec3 emissive = material.getEmissive();
        if (ImGui::ColorEdit3("Emissive Color", &emissive.x,
                              ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float
                              | colourFieldFlags(3, "0.000")))
        {
            material.setEmissive(emissive);
        }

        float emissiveStrength = material.getEmissiveStrength();
        if (ImGui::DragFloat("Strength", &emissiveStrength, 0.1f, 0.0f, 100.0f,
                             "%.3f", ImGuiSliderFlags_AlwaysClamp))
        {
            material.setEmissiveStrength(emissiveStrength);
        }

        drawTextureSlot("Emissive Map", material.getEmissiveTexture(), m_commandHistory);
    }

    // --- UV & Tiling ---
    if (ImGui::CollapsingHeader("UV & Tiling"))
    {
        float uvScale = material.getUvScale();
        if (ImGui::DragFloat("UV Scale", &uvScale, 0.05f, 0.01f, 100.0f,
                             "%.3f", ImGuiSliderFlags_AlwaysClamp))
        {
            material.setUvScale(uvScale);
        }

        bool stochastic = material.isStochasticTiling();
        if (ImGui::Checkbox("Stochastic Tiling", &stochastic))
        {
            material.setStochasticTiling(stochastic);
        }
    }

    ImGui::Spacing();
}

void InspectorPanel::drawMaterialTextures(Material& material)
{
    if (ImGui::CollapsingHeader("Normal & Height", ImGuiTreeNodeFlags_DefaultOpen))
    {
        drawTextureSlot("Normal Map", material.getNormalMap(), m_commandHistory);
        drawTextureSlot("Height Map", material.getHeightMap(), m_commandHistory);

        // POM settings (only relevant if height map present)
        if (material.hasHeightMap())
        {
            ImGui::Spacing();
            bool pomEnabled = material.isPomEnabled();
            if (ImGui::Checkbox("Parallax Occlusion", &pomEnabled))
            {
                material.setPomEnabled(pomEnabled);
            }

            if (pomEnabled)
            {
                float heightScale = material.getHeightScale();
                if (ImGui::SliderFloat("Height Scale", &heightScale, 0.0f, 0.2f,
                                       "%.3f", ImGuiSliderFlags_AlwaysClamp))
                {
                    material.setHeightScale(heightScale);
                }
            }
        }

        // Stochastic tiling (for Blinn-Phong — PBR has it in UV section)
        if (material.getType() == MaterialType::BLINN_PHONG)
        {
            bool stochastic = material.isStochasticTiling();
            if (ImGui::Checkbox("Stochastic Tiling", &stochastic))
            {
                material.setStochasticTiling(stochastic);
            }
        }
    }
}

void InspectorPanel::drawMaterialTransparency(Material& material)
{
    if (ImGui::CollapsingHeader("Transparency"))
    {
        const char* modeLabels[] = { "Opaque", "Mask", "Blend" };
        static_assert(static_cast<int>(AlphaMode::BLEND) + 1 == IM_ARRAYSIZE(modeLabels),
                      "modeLabels must list every AlphaMode");
        int modeIndex = static_cast<int>(material.getAlphaMode());
        if (ImGui::Combo("Alpha Mode", &modeIndex, modeLabels, IM_ARRAYSIZE(modeLabels)))
        {
            material.setAlphaMode(static_cast<AlphaMode>(modeIndex));
        }

        if (material.getAlphaMode() == AlphaMode::MASK)
        {
            float cutoff = material.getAlphaCutoff();
            if (ImGui::SliderFloat("Alpha Cutoff", &cutoff, 0.0f, 1.0f,
                                   "%.3f", ImGuiSliderFlags_AlwaysClamp))
            {
                material.setAlphaCutoff(cutoff);
            }
        }

        if (material.getAlphaMode() == AlphaMode::BLEND)
        {
            float alpha = material.getBaseColorAlpha();
            if (ImGui::SliderFloat("Opacity", &alpha, 0.0f, 1.0f,
                                   "%.3f", ImGuiSliderFlags_AlwaysClamp))
            {
                material.setBaseColorAlpha(alpha);
            }
        }

        bool doubleSided = material.isDoubleSided();
        if (ImGui::Checkbox("Double Sided", &doubleSided))
        {
            material.setDoubleSided(doubleSided);
        }
    }
}

// ---------------------------------------------------------------------------
// Light components
// ---------------------------------------------------------------------------

/// @brief Draws a light's Color, Brightness and Advanced Colors controls.
///
/// @p shown is the caller's remembered split, so a picked colour stays put
/// between frames. A Color or Brightness edit re-derives specular and ambient
/// (ambient at @p ambientRatio); otherwise Advanced Colors edits stand.
static void drawLightColorControls(LightColor& shown, glm::vec3& diffuse,
                                   glm::vec3& specular, glm::vec3& ambient,
                                   float ambientRatio)
{
    shown = reconcileLightColor(shown, diffuse);
    bool changed = ImGui::ColorEdit3("Color", &shown.color.x,
                                     colourFieldFlags(3));
    changed |= ImGui::DragFloat("Brightness", &shown.brightness, 0.05f, 0.0f, 50.0f, "%.2f",
                                ImGuiSliderFlags_AlwaysClamp);
    if (changed)
    {
        diffuse = combineLightColor(shown);
        specular = diffuse;
        ambient = diffuse * ambientRatio;
    }

    if (ImGui::TreeNode("Advanced Colors"))
    {
        ImGui::ColorEdit3("Ambient",  &ambient.x, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float
                          | colourFieldFlags(3, "0.000"));
        ImGui::ColorEdit3("Specular", &specular.x, ImGuiColorEditFlags_HDR | ImGuiColorEditFlags_Float
                          | colourFieldFlags(3, "0.000"));
        ImGui::TreePop();
    }
}

/// @brief Draws a small attenuation curve plot.
static void drawAttenuationCurve(float constant, float linear, float quadratic,
                                 float range)
{
    constexpr int SAMPLES = 64;
    float values[SAMPLES];
    for (int i = 0; i < SAMPLES; ++i)
    {
        float d = (static_cast<float>(i) / (SAMPLES - 1)) * range;
        float atten = 1.0f / (constant + linear * d + quadratic * d * d);
        values[i] = std::clamp(atten, 0.0f, 1.0f);
    }

    char overlay[64];
    std::snprintf(overlay, sizeof(overlay), "Range: %.1f m", static_cast<double>(range));
    ImGui::PlotLines("##Falloff", values, SAMPLES, 0, overlay,
                     0.0f, 1.0f, ImVec2(0, scaledPx(50.0f)));
}

/// @brief Draws the shared attenuation/range controls for point and spot lights.
/// Returns true if anything changed.
static bool drawAttenuationControls(float& constant, float& linear, float& quadratic,
                                    float& range)
{
    bool changed = false;

    // Compute range from current attenuation if it hasn't been set yet
    if (range <= 0.0f)
    {
        range = calculateLightRange(constant, linear, quadratic);
    }

    // Range slider (auto-calculates attenuation)
    if (dragOrType("Range", range, 0.1f, LIGHT_RANGE_MIN, 200.0f, ComponentLimits::MAX_EXTENT,
                   "%.1f m"))
    {
        setAttenuationFromRange(range, constant, linear, quadratic);
        changed = true;
    }
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("Distance where the light has faded to about 1%%.\n"
                          "Auto-calculates attenuation coefficients.");
    }

    // Attenuation curve visualization
    drawAttenuationCurve(constant, linear, quadratic, range);

    // Advanced section: raw attenuation coefficients
    if (ImGui::TreeNode("Advanced Attenuation"))
    {
        // The shortest range needs the largest linear and quadratic terms. At a
        // constant of LIGHT_RANGE_DIVISOR a light would have no range at all.
        constexpr float MAX_CONSTANT = LIGHT_RANGE_DIVISOR - 1.0f;
        constexpr float MAX_LINEAR = LIGHT_RANGE_LINEAR / LIGHT_RANGE_MIN;
        constexpr float MAX_QUADRATIC = LIGHT_RANGE_QUADRATIC / (LIGHT_RANGE_MIN * LIGHT_RANGE_MIN);
        if (dragOrType("Constant", constant, 0.01f, 0.0f, 10.0f, MAX_CONSTANT, "%.3f"))
        {
            range = calculateLightRange(constant, linear, quadratic);
            changed = true;
        }
        if (dragOrType("Linear", linear, 0.001f, 0.0f, 2.0f, MAX_LINEAR, "%.3f"))
        {
            range = calculateLightRange(constant, linear, quadratic);
            changed = true;
        }
        if (dragOrType("Quadratic", quadratic, 0.001f, 0.0f, 2.0f, MAX_QUADRATIC, "%.3f"))
        {
            range = calculateLightRange(constant, linear, quadratic);
            changed = true;
        }
        ImGui::TreePop();
    }

    return changed;
}

void InspectorPanel::drawCameraComponent(Entity& entity)
{
    auto* comp = entity.getComponent<CameraComponent>();
    if (!comp)
    {
        return;
    }

    if (!drawComponentHeader("Camera"))
    {
        return;
    }

    static SectionUndo<CameraComponent, CameraFields> s_undo;
    s_undo.begin(*comp);
    EditTracker tr;

    // Projection type
    int projType = static_cast<int>(comp->projectionType);
    const char* projNames[] = {"Perspective", "Orthographic"};
    static_assert(static_cast<int>(ProjectionType::ORTHOGRAPHIC) + 1 == IM_ARRAYSIZE(projNames),
                  "projNames must list every ProjectionType");
    const bool projChanged = ImGui::Combo("Projection", &projType, projNames, IM_ARRAYSIZE(projNames));
    tr.track(projChanged);
    if (projChanged)
    {
        comp->projectionType = static_cast<ProjectionType>(projType);
    }

    if (comp->projectionType == ProjectionType::PERSPECTIVE)
    {
        tr.track(limited(ImGui::SliderFloat("FOV", &comp->fov, 1.0f, 120.0f, "%.1f deg"),
                         comp->fov, ComponentLimits::MIN_FOV, ComponentLimits::MAX_FOV));
    }
    else
    {
        tr.track(limited(
            ImGui::DragFloat("Ortho Size", &comp->orthoSize, 0.1f, 0.1f, 100.0f, "%.1f m"),
            comp->orthoSize, ComponentLimits::MIN_SIZE, ComponentLimits::MAX_EXTENT));
    }

    // Each stays on its own side of the other.
    constexpr float MIN_DEPTH = 0.01f;
    tr.track(limited(
        ImGui::DragFloat("Near Plane", &comp->nearPlane, 0.01f, 0.001f, 10.0f, "%.3f m"),
        comp->nearPlane, ComponentLimits::MIN_SIZE,
        std::clamp(comp->farPlane - MIN_DEPTH, ComponentLimits::MIN_SIZE,
                   ComponentLimits::MAX_EXTENT)));
    tr.track(limited(
        ImGui::DragFloat("Far Plane (Cull)", &comp->farPlane, 10.0f, 10.0f, 10000.0f, "%.0f m"),
        comp->farPlane, std::min(comp->nearPlane + MIN_DEPTH, ComponentLimits::MAX_FAR_PLANE),
        ComponentLimits::MAX_FAR_PLANE));
    s_undo.end(tr, *comp, entity.getId(), m_commandHistory, m_currentScene,
               "Change Camera property");

    // Active camera toggle
    auto* scene = m_currentScene;
    if (scene)
    {
        bool isActive = (scene->getActiveCamera() == comp);
        if (ImGui::Checkbox("Active Camera", &isActive))
        {
            // The id of the entity whose camera is active; 0 for none.
            const CameraComponent* active = scene->getActiveCamera();
            const uint32_t before = active ? active->getOwner()->getId() : 0;
            const uint32_t after = isActive ? entity.getId() : 0;
            const auto apply = [scene](const uint32_t& id)
            {
                Entity* owner = scene->findEntityById(id);
                scene->setActiveCamera(owner ? owner->getComponent<CameraComponent>() : nullptr);
            };
            if (m_commandHistory)
            {
                m_commandHistory->execute(std::make_unique<ComponentPropertyCommand<uint32_t>>(
                    before, after, "Change active camera", apply));
            }
            else
            {
                apply(after);
            }
        }
    }

    ImGui::Spacing();
}

/// @brief Records a light inspector edit as one History step (3D_E-0783).
/// @tparam Comp A light component whose `light` member is copyable and ==.
template <typename Comp>
static void pushLightUndo(CommandHistory* history, Scene* scene, uint32_t entityId,
                          const decltype(Comp::light)& before,
                          const decltype(Comp::light)& after, const char* description)
{
    if (!history || !scene || before == after)
    {
        return;
    }
    using Light = decltype(Comp::light);
    history->execute(std::make_unique<ComponentPropertyCommand<Light>>(
        before, after, description,
        [scene, entityId](const Light& s)
        {
            if (auto* entity = scene->findEntityById(entityId))
            {
                if (auto* comp = entity->getComponent<Comp>())
                {
                    comp->light = s;
                }
            }
        }));
}

void InspectorPanel::drawDirectionalLight(Entity& entity)
{
    auto* comp = entity.getComponent<DirectionalLightComponent>();
    if (!comp)
    {
        return;
    }

    if (!drawComponentHeader("Directional Light"))
    {
        return;
    }

    auto& light = comp->light;

    // One group: the helpers below draw several widgets each (3D_E-0783).
    static GroupUndo<DirectionalLight> s_undo;
    s_undo.begin(light, entity.getId());

    drawVec3Control("Direction", light.direction, 0.0f, 0.01f);

    static LightColor s_shown;
    drawLightColorControls(s_shown, light.diffuse, light.specular, light.ambient, 0.1f);

    if (auto before = s_undo.end())
    {
        pushLightUndo<DirectionalLightComponent>(m_commandHistory, m_currentScene, entity.getId(),
            *before, light, "Change Directional Light property");
    }

    ImGui::Spacing();
}

void InspectorPanel::drawPointLight(Entity& entity)
{
    auto* comp = entity.getComponent<PointLightComponent>();
    if (!comp)
    {
        return;
    }

    if (!drawComponentHeader("Point Light"))
    {
        return;
    }

    auto& light = comp->light;

    // One group: the helpers below draw several widgets each (3D_E-0783).
    static GroupUndo<PointLight> s_undo;
    s_undo.begin(light, entity.getId());

    static LightColor s_shown;
    drawLightColorControls(s_shown, light.diffuse, light.specular, light.ambient, 0.05f);

    ImGui::Spacing();

    // Range and attenuation controls
    drawAttenuationControls(light.constant, light.linear, light.quadratic, light.range);

    ImGui::Spacing();
    ImGui::Checkbox("Casts Shadow", &light.castsShadow);

    if (auto before = s_undo.end())
    {
        pushLightUndo<PointLightComponent>(m_commandHistory, m_currentScene, entity.getId(),
            *before, light, "Change Point Light property");
    }

    ImGui::Spacing();
}

void InspectorPanel::drawSpotLight(Entity& entity)
{
    auto* comp = entity.getComponent<SpotLightComponent>();
    if (!comp)
    {
        return;
    }

    if (!drawComponentHeader("Spot Light"))
    {
        return;
    }

    auto& light = comp->light;

    // One group: the helpers below draw several widgets each (3D_E-0783).
    static GroupUndo<SpotLight> s_undo;
    s_undo.begin(light, entity.getId());

    drawVec3Control("Direction", light.direction, 0.0f, 0.01f);

    // Spot lights typically have no ambient.
    static LightColor s_shown;
    drawLightColorControls(s_shown, light.diffuse, light.specular, light.ambient, 0.0f);

    ImGui::Spacing();

    // Cone angles
    float innerDeg = glm::degrees(std::acos(std::clamp(light.innerCutoff, -1.0f, 1.0f)));
    float outerDeg = glm::degrees(std::acos(std::clamp(light.outerCutoff, -1.0f, 1.0f)));
    if (ImGui::DragFloat("Inner Angle", &innerDeg, 0.5f, 0.0f, 89.0f, "%.1f deg",
                         ImGuiSliderFlags_AlwaysClamp))
    {
        light.innerCutoff = std::cos(glm::radians(innerDeg));
    }
    if (ImGui::DragFloat("Outer Angle", &outerDeg, 0.5f, 0.0f, 89.0f, "%.1f deg",
                         ImGuiSliderFlags_AlwaysClamp))
    {
        light.outerCutoff = std::cos(glm::radians(outerDeg));
    }

    ImGui::Spacing();

    // Range and attenuation controls
    drawAttenuationControls(light.constant, light.linear, light.quadratic, light.range);

    if (auto before = s_undo.end())
    {
        pushLightUndo<SpotLightComponent>(m_commandHistory, m_currentScene, entity.getId(),
            *before, light, "Change Spot Light property");
    }

    ImGui::Spacing();
}

// ---------------------------------------------------------------------------
// Ed2 — Emissive Light: snapshot + push helper
// ---------------------------------------------------------------------------

/// @brief Snapshot of the three EmissiveLightComponent fields the inspector edits.
struct EmissiveLightSnapshot
{
    float lightRadius    = 0.0f;
    float lightIntensity = 0.0f;
    glm::vec3 overrideColor{0.0f};

    static EmissiveLightSnapshot capture(const EmissiveLightComponent& c)
    {
        return {c.lightRadius, c.lightIntensity, c.overrideColor};
    }

    static void apply(EmissiveLightComponent& c, const EmissiveLightSnapshot& s)
    {
        c.lightRadius    = s.lightRadius;
        c.lightIntensity = s.lightIntensity;
        c.overrideColor  = s.overrideColor;
    }

    bool operator==(const EmissiveLightSnapshot& other) const
    {
        return lightRadius == other.lightRadius
            && lightIntensity == other.lightIntensity
            && overrideColor == other.overrideColor;
    }
};

static void pushEmissiveLightUndo(CommandHistory* history, Scene* scene,
                                  uint32_t entityId,
                                  const EmissiveLightSnapshot& before,
                                  const EmissiveLightSnapshot& after)
{
    if (!history || !scene || before == after)
    {
        return;
    }
    history->execute(std::make_unique<ComponentPropertyCommand<EmissiveLightSnapshot>>(
        before, after, "Change Emissive Light property",
        [scene, entityId](const EmissiveLightSnapshot& s)
        {
            if (auto* entity = scene->findEntityById(entityId))
            {
                if (auto* comp = entity->getComponent<EmissiveLightComponent>())
                {
                    EmissiveLightSnapshot::apply(*comp, s);
                }
            }
        }));
}

void InspectorPanel::drawEmissiveLight(Entity& entity)
{
    auto* comp = entity.getComponent<EmissiveLightComponent>();
    if (!comp)
    {
        return;
    }

    if (!drawComponentHeader("Emissive Light"))
    {
        return;
    }

    // One per section: ImGui holds one active widget at a time (3D_E-0722).
    static DragUndo<EmissiveLightSnapshot> s_drag;
    EmissiveLightSnapshot before = EmissiveLightSnapshot::capture(*comp);
    EditTracker tr;

    tr.track(ImGui::DragFloat("Radius", &comp->lightRadius, 0.1f, 0.1f, 100.0f,
                              "%.3f", ImGuiSliderFlags_AlwaysClamp));
    tr.track(ImGui::DragFloat("Intensity", &comp->lightIntensity, 0.05f, 0.0f, 50.0f,
                              "%.3f", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_AlwaysClamp));

    tr.track(ImGui::ColorEdit3("Override Color", &comp->overrideColor.x,
                               colourFieldFlags(3)));
    ImGui::SameLine();
    ImGui::TextDisabled("(0,0,0 = derive from material)");

    if (auto dragBefore = s_drag.commitBefore(tr, before, entity.getId()))
    {
        pushEmissiveLightUndo(m_commandHistory, m_currentScene, entity.getId(),
                              *dragBefore, EmissiveLightSnapshot::capture(*comp));
    }

    ImGui::Spacing();
}

// ---------------------------------------------------------------------------
// Particle Emitter
// ---------------------------------------------------------------------------

namespace
{

bool sameGradient(const ColorGradient& a, const ColorGradient& b)
{
    if (a.stops.size() != b.stops.size())
    {
        return false;
    }
    for (size_t i = 0; i < a.stops.size(); ++i)
    {
        if (a.stops[i].position != b.stops[i].position || a.stops[i].color != b.stops[i].color)
        {
            return false;
        }
    }
    return true;
}

bool sameCurve(const AnimationCurve& a, const AnimationCurve& b)
{
    if (a.keyframes.size() != b.keyframes.size())
    {
        return false;
    }
    for (size_t i = 0; i < a.keyframes.size(); ++i)
    {
        if (a.keyframes[i].time != b.keyframes[i].time
            || a.keyframes[i].value != b.keyframes[i].value)
        {
            return false;
        }
    }
    return true;
}

/// Field-by-field equality; the config has no operator==.
bool sameParticleConfig(const ParticleEmitterConfig& a, const ParticleEmitterConfig& b)
{
    return a.emissionRate == b.emissionRate
        && a.maxParticles == b.maxParticles
        && a.looping == b.looping
        && a.duration == b.duration
        && a.startLifetimeMin == b.startLifetimeMin
        && a.startLifetimeMax == b.startLifetimeMax
        && a.startSpeedMin == b.startSpeedMin
        && a.startSpeedMax == b.startSpeedMax
        && a.startSizeMin == b.startSizeMin
        && a.startSizeMax == b.startSizeMax
        && a.startColor == b.startColor
        && a.gravity == b.gravity
        && a.shape == b.shape
        && a.shapeRadius == b.shapeRadius
        && a.shapeConeAngle == b.shapeConeAngle
        && a.shapeBoxSize == b.shapeBoxSize
        && a.useColorOverLifetime == b.useColorOverLifetime
        && sameGradient(a.colorOverLifetime, b.colorOverLifetime)
        && a.useSizeOverLifetime == b.useSizeOverLifetime
        && sameCurve(a.sizeOverLifetime, b.sizeOverLifetime)
        && a.useSpeedOverLifetime == b.useSpeedOverLifetime
        && sameCurve(a.speedOverLifetime, b.speedOverLifetime)
        && a.blendMode == b.blendMode
        && a.texturePath == b.texturePath
        && a.emitsLight == b.emitsLight
        && a.lightColor == b.lightColor
        && a.lightRange == b.lightRange
        && a.lightIntensity == b.lightIntensity
        && a.flickerSpeed == b.flickerSpeed;
}

} // namespace

/// @brief Helper that captures config before edit, then pushes an undo command if changed.
/// Usage: call before ImGui widget, then after, check if configBefore != configAfter.
void pushParticleUndo(CommandHistory* history, Scene* scene, uint32_t entityId,
                      const ParticleEmitterConfig& oldConfig,
                      const ParticleEmitterConfig& newConfig,
                      const char* propertyName)
{
    if (!history || !scene)
    {
        return;
    }
    if (sameParticleConfig(oldConfig, newConfig))
    {
        return;  // a drag that ended on its starting value
    }
    history->execute(
        std::make_unique<ParticlePropertyCommand>(
            *scene, entityId, oldConfig, newConfig, propertyName));
}

void InspectorPanel::drawParticleEmitter(Entity& entity)
{
    auto* comp = entity.getComponent<ParticleEmitterComponent>();
    if (!comp)
    {
        return;
    }

    if (!drawComponentHeader("Particle Emitter"))
    {
        return;
    }

    auto& cfg = comp->getConfig();
    // One per section: ImGui holds one active widget at a time (3D_E-0722).
    static DragUndo<ParticleEmitterConfig> s_drag;
    ParticleEmitterConfig before = cfg;  // Snapshot for undo

    // --- Playback controls ---
    {
        bool paused = comp->isPaused();
        if (paused)
        {
            if (ImGui::Button("Play"))
            {
                comp->setPaused(false);
            }
        }
        else
        {
            if (ImGui::Button("Pause"))
            {
                comp->setPaused(true);
            }
        }
        ImGui::SameLine();
        if (ImGui::Button("Restart"))
        {
            comp->restart();
        }
        ImGui::SameLine();
        ImGui::TextDisabled("(%d alive)", comp->getData().count);
    }

    ImGui::Spacing();

    // --- Emission ---
    if (ImGui::TreeNodeEx("Emission", ImGuiTreeNodeFlags_DefaultOpen))
    {
        EditTracker tr;
        tr.track(ImGui::DragFloat("Rate", &cfg.emissionRate, 1.0f, 0.0f, 10000.0f, "%.0f/s",
                                  ImGuiSliderFlags_AlwaysClamp));
        tr.track(ImGui::DragInt("Max Particles", &cfg.maxParticles, 10.0f, 1,
                                ParticleEmitterConfig::MAX_PARTICLES, "%d",
                                ImGuiSliderFlags_AlwaysClamp));
        tr.track(ImGui::Checkbox("Looping", &cfg.looping));
        if (!cfg.looping)
        {
            tr.track(ImGui::DragFloat("Duration", &cfg.duration, 0.1f, 0.1f, 60.0f, "%.1f s",
                                      ImGuiSliderFlags_AlwaysClamp));
        }

        if (auto dragBefore = s_drag.commitBefore(tr, before, entity.getId()))
        {
            pushParticleUndo(m_commandHistory, m_currentScene, entity.getId(),
                             *dragBefore, cfg, "emission");
            before = cfg;
        }
        ImGui::TreePop();
    }

    // --- Start Properties ---
    if (ImGui::TreeNodeEx("Start Properties", ImGuiTreeNodeFlags_DefaultOpen))
    {
        EditTracker tr;
        tr.track(ImGui::DragFloatRange2("Lifetime", &cfg.startLifetimeMin, &cfg.startLifetimeMax,
                                         0.05f, 0.01f, 30.0f, "%.2f s", "%.2f s",
                                         ImGuiSliderFlags_AlwaysClamp));
        tr.track(ImGui::DragFloatRange2("Speed", &cfg.startSpeedMin, &cfg.startSpeedMax,
                                         0.1f, 0.0f, 100.0f, "%.1f", "%.1f",
                                         ImGuiSliderFlags_AlwaysClamp));
        tr.track(ImGui::DragFloatRange2("Size", &cfg.startSizeMin, &cfg.startSizeMax,
                                         0.01f, 0.001f, 10.0f, "%.3f", "%.3f",
                                         ImGuiSliderFlags_AlwaysClamp));
        tr.track(ImGui::ColorEdit4("Start Color", &cfg.startColor.x,
                                   colourFieldFlags(4)));

        if (auto dragBefore = s_drag.commitBefore(tr, before, entity.getId()))
        {
            pushParticleUndo(m_commandHistory, m_currentScene, entity.getId(),
                             *dragBefore, cfg, "start properties");
            before = cfg;
        }
        ImGui::TreePop();
    }

    // --- Shape ---
    if (ImGui::TreeNodeEx("Shape", ImGuiTreeNodeFlags_DefaultOpen))
    {
        EditTracker tr;
        const char* shapeNames[] = {"Point", "Sphere", "Cone", "Box"};
        int shapeIdx = static_cast<int>(cfg.shape);
        static_assert(static_cast<int>(ParticleEmitterConfig::Shape::BOX) + 1 == IM_ARRAYSIZE(shapeNames),
                      "shapeNames must list every particle emission Shape");
        bool comboChanged = ImGui::Combo("Type", &shapeIdx, shapeNames, IM_ARRAYSIZE(shapeNames));
        if (comboChanged)
        {
            cfg.shape = static_cast<ParticleEmitterConfig::Shape>(shapeIdx);
        }
        tr.track(comboChanged);

        switch (cfg.shape)
        {
            case ParticleEmitterConfig::Shape::SPHERE:
                tr.track(ImGui::DragFloat("Radius", &cfg.shapeRadius, 0.1f, 0.0f, 50.0f, "%.3f",
                                          ImGuiSliderFlags_AlwaysClamp));
                break;
            case ParticleEmitterConfig::Shape::CONE:
                tr.track(ImGui::DragFloat("Radius", &cfg.shapeRadius, 0.1f, 0.0f, 50.0f, "%.3f",
                                          ImGuiSliderFlags_AlwaysClamp));
                tr.track(ImGui::DragFloat("Cone Angle", &cfg.shapeConeAngle, 1.0f, 1.0f, 89.0f, "%.0f deg",
                                          ImGuiSliderFlags_AlwaysClamp));
                break;
            case ParticleEmitterConfig::Shape::BOX:
                tr.track(ImGui::DragFloat3("Box Size", &cfg.shapeBoxSize.x, 0.1f, 0.0f, 50.0f, "%.3f",
                                           ImGuiSliderFlags_AlwaysClamp));
                break;
            case ParticleEmitterConfig::Shape::POINT:
            default:
                break;
        }
        cfg.clampShape();  // Ctrl+click takes any typed number

        if (auto dragBefore = s_drag.commitBefore(tr, before, entity.getId()))
        {
            pushParticleUndo(m_commandHistory, m_currentScene, entity.getId(),
                             *dragBefore, cfg, "shape");
            before = cfg;
        }
        ImGui::TreePop();
    }

    // --- Over Lifetime ---
    if (ImGui::TreeNodeEx("Over Lifetime", ImGuiTreeNodeFlags_DefaultOpen))
    {
        EditTracker tr;

        // Color over lifetime — checkbox + custom gradient widget. The
        // curve and gradient editors are tracked through a group, so one
        // drag records one step (3D_E-1110).
        tr.track(ImGui::Checkbox("Color Over Lifetime", &cfg.useColorOverLifetime));
        if (cfg.useColorOverLifetime)
        {
            ImGui::Indent();
            static GroupEditWatch s_gradientWatch;
            s_gradientWatch.begin();
            const bool edited = drawGradientEditor("Color Gradient", cfg.colorOverLifetime);
            tr.trackGroup(s_gradientWatch, s_gradientWatch.end(), edited);
            ImGui::Unindent();
        }

        ImGui::Spacing();

        // Size over lifetime
        tr.track(ImGui::Checkbox("Size Over Lifetime", &cfg.useSizeOverLifetime));
        if (cfg.useSizeOverLifetime)
        {
            ImGui::Indent();
            static GroupEditWatch s_sizeWatch;
            s_sizeWatch.begin();
            const bool edited = drawCurveEditor("Size Curve", cfg.sizeOverLifetime);
            tr.trackGroup(s_sizeWatch, s_sizeWatch.end(), edited);
            ImGui::Unindent();
        }

        ImGui::Spacing();

        // Speed over lifetime
        tr.track(ImGui::Checkbox("Speed Over Lifetime", &cfg.useSpeedOverLifetime));
        if (cfg.useSpeedOverLifetime)
        {
            ImGui::Indent();
            static GroupEditWatch s_speedWatch;
            s_speedWatch.begin();
            const bool edited = drawCurveEditor("Speed Curve", cfg.speedOverLifetime);
            tr.trackGroup(s_speedWatch, s_speedWatch.end(), edited);
            ImGui::Unindent();
        }

        if (auto dragBefore = s_drag.commitBefore(tr, before, entity.getId()))
        {
            pushParticleUndo(m_commandHistory, m_currentScene, entity.getId(),
                             *dragBefore, cfg, "over lifetime");
            before = cfg;
        }
        ImGui::TreePop();
    }

    // --- Forces ---
    if (ImGui::TreeNodeEx("Forces"))
    {
        EditTracker tr;
        tr.track(ImGui::DragFloat3("Gravity", &cfg.gravity.x, 0.1f, -50.0f, 50.0f, "%.3f",
                                   ImGuiSliderFlags_AlwaysClamp));

        if (auto dragBefore = s_drag.commitBefore(tr, before, entity.getId()))
        {
            pushParticleUndo(m_commandHistory, m_currentScene, entity.getId(),
                             *dragBefore, cfg, "gravity");
            before = cfg;
        }
        ImGui::TreePop();
    }

    // --- Renderer ---
    if (ImGui::TreeNodeEx("Renderer"))
    {
        EditTracker tr;
        const char* blendNames[] = {"Additive", "Alpha Blend"};
        int blendIdx = static_cast<int>(cfg.blendMode);
        static_assert(static_cast<int>(ParticleEmitterConfig::BlendMode::ALPHA_BLEND) + 1
                          == IM_ARRAYSIZE(blendNames),
                      "blendNames must list every particle BlendMode");
        bool comboChanged = ImGui::Combo("Blend Mode", &blendIdx, blendNames, IM_ARRAYSIZE(blendNames));
        if (comboChanged)
        {
            cfg.blendMode = static_cast<ParticleEmitterConfig::BlendMode>(blendIdx);
        }
        tr.track(comboChanged);

        // Texture path (read-only display; the inspector has no texture browser yet)
        if (!cfg.texturePath.empty())
        {
            ImGui::Text("Texture: %s", cfg.texturePath.c_str());
        }
        else
        {
            ImGui::TextDisabled("No texture (using default circle)");
        }

        if (auto dragBefore = s_drag.commitBefore(tr, before, entity.getId()))
        {
            pushParticleUndo(m_commandHistory, m_currentScene, entity.getId(),
                             *dragBefore, cfg, "renderer");
            before = cfg;
        }
        ImGui::TreePop();
    }

    // --- Light Coupling ---
    if (ImGui::TreeNodeEx("Light Coupling", ImGuiTreeNodeFlags_DefaultOpen))
    {
        EditTracker tr;
        tr.track(ImGui::Checkbox("Emits Light", &cfg.emitsLight));

        if (cfg.emitsLight)
        {
            tr.track(ImGui::ColorEdit3("Light Color", &cfg.lightColor.x,
                                       colourFieldFlags(3)));
            tr.track(ImGui::DragFloat("Light Range", &cfg.lightRange, 0.1f, 0.5f, 50.0f, "%.1f m",
                                      ImGuiSliderFlags_AlwaysClamp));
            tr.track(ImGui::DragFloat("Light Intensity", &cfg.lightIntensity, 0.05f, 0.0f, 10.0f, "%.2f",
                                      ImGuiSliderFlags_AlwaysClamp));
            tr.track(ImGui::DragFloat("Flicker Speed", &cfg.flickerSpeed, 0.5f, 1.0f, 30.0f, "%.1f",
                                      ImGuiSliderFlags_AlwaysClamp));
        }

        if (auto dragBefore = s_drag.commitBefore(tr, before, entity.getId()))
        {
            pushParticleUndo(m_commandHistory, m_currentScene, entity.getId(),
                             *dragBefore, cfg, "lightCoupling");
            before = cfg;
        }
        ImGui::TreePop();
    }

    ImGui::Spacing();
}

// ---------------------------------------------------------------------------
// Audio Source (Phase 10.9 W15 — closes F3's round-trip gap visibly)
// ---------------------------------------------------------------------------

void InspectorPanel::drawAudioSource(Entity& entity)
{
    auto* comp = entity.getComponent<AudioSourceComponent>();
    if (!comp)
    {
        return;
    }

    if (!drawComponentHeader("Audio Source"))
    {
        return;
    }

    static SectionUndo<AudioSourceComponent, AudioSourceFields> s_undo;
    s_undo.begin(*comp);
    EditTracker tr;

    // --- Clip + playback ---
    {
        char buf[512];
        std::snprintf(buf, sizeof(buf), "%s", comp->clipPath.c_str());
        const bool clipChanged = ImGui::InputText("Clip Path", buf, sizeof(buf));
        tr.track(clipChanged);
        if (clipChanged)
        {
            comp->clipPath = buf;
        }
        tr.track(ImGui::Checkbox("Auto Play", &comp->autoPlay));
        ImGui::SameLine();
        tr.track(ImGui::Checkbox("Loop", &comp->loop));
        tr.track(ImGui::Checkbox("Spatial", &comp->spatial));
    }

    ImGui::Spacing();

    // --- Bus / volume / pitch ---
    {
        static const char* busLabels[] = {
            "Master", "Music", "Voice", "Sfx", "Ambient", "Ui"
        };
        int busIdx = static_cast<int>(comp->bus);
        if (busIdx < 0 || busIdx >= IM_ARRAYSIZE(busLabels)) busIdx = 3; // Sfx default
        const bool busChanged = ImGui::Combo("Bus", &busIdx, busLabels, IM_ARRAYSIZE(busLabels));
        tr.track(busChanged);
        if (busChanged)
        {
            comp->bus = static_cast<AudioBus>(busIdx);
        }
        tr.track(ImGui::SliderFloat("Volume", &comp->volume, 0.0f, 1.0f, "%.2f",
                                    ImGuiSliderFlags_AlwaysClamp));
        tr.track(ImGui::SliderFloat("Pitch", &comp->pitch, 0.5f, 2.0f, "%.2f",
                                    ImGuiSliderFlags_AlwaysClamp));
    }

    ImGui::Spacing();

    // --- Spatialisation (only meaningful when `spatial` is on) ---
    // The checkbox above has the id "Spatial".
    if (comp->spatial && ImGui::TreeNodeEx("Spatial##settings",
                                            ImGuiTreeNodeFlags_DefaultOpen))
    {
        // A larger value that the scene already holds stays.
        tr.track(ImGui::DragFloat("Min Distance", &comp->minDistance, 0.1f, 0.0f,
                                  std::max(ComponentLimits::MAX_EXTENT, comp->minDistance), "%.2f m",
                                  ImGuiSliderFlags_AlwaysClamp));
        tr.track(ImGui::DragFloat("Max Distance", &comp->maxDistance, 0.1f, 0.0f,
                                  std::max(ComponentLimits::MAX_EXTENT, comp->maxDistance), "%.2f m",
                                  ImGuiSliderFlags_AlwaysClamp));
        tr.track(ImGui::DragFloat("Rolloff Factor", &comp->rolloffFactor, 0.05f, 0.0f, 10.0f, "%.2f",
                                  ImGuiSliderFlags_AlwaysClamp));

        static const auto attenuationLabels = attenuationModelLabels();
        int attIdx = static_cast<int>(comp->attenuationModel);
        if (attIdx < 0 || attIdx >= kAttenuationModelCount)
        {
            attIdx = static_cast<int>(AttenuationModel::InverseDistance);
        }
        const bool attChanged = ImGui::Combo("Attenuation", &attIdx, attenuationLabels.data(),
                                             kAttenuationModelCount);
        tr.track(attChanged);
        if (attChanged)
        {
            comp->attenuationModel = static_cast<AttenuationModel>(attIdx);
        }

        tr.track(ImGui::DragFloat3("Velocity (Doppler)", &comp->velocity.x, 0.05f, -100.0f, 100.0f,
                                   "%.3f", ImGuiSliderFlags_AlwaysClamp));
        ImGui::TreePop();
    }

    // --- Occlusion ---
    if (ImGui::TreeNodeEx("Occlusion"))
    {
        static const char* occLabels[] = {
            "Air", "Cloth", "Wood", "Glass", "Stone", "Concrete", "Metal", "Water"
        };
        int occIdx = static_cast<int>(comp->occlusionMaterial);
        if (occIdx < 0 || occIdx >= IM_ARRAYSIZE(occLabels)) occIdx = 0;
        const bool occChanged = ImGui::Combo("Material", &occIdx, occLabels, IM_ARRAYSIZE(occLabels));
        tr.track(occChanged);
        if (occChanged)
        {
            comp->occlusionMaterial = static_cast<AudioOcclusionMaterialPreset>(occIdx);
        }
        tr.track(ImGui::SliderFloat("Fraction", &comp->occlusionFraction, 0.0f, 1.0f, "%.2f",
                                    ImGuiSliderFlags_AlwaysClamp));
        ImGui::TreePop();
    }

    // --- Priority ---
    {
        static const char* priorityLabels[] = { "Low", "Normal", "High", "Critical" };
        int prIdx = static_cast<int>(comp->priority);
        if (prIdx < 0 || prIdx >= IM_ARRAYSIZE(priorityLabels)) prIdx = 1;
        const bool prChanged = ImGui::Combo("Priority", &prIdx, priorityLabels,
                                            IM_ARRAYSIZE(priorityLabels));
        tr.track(prChanged);
        if (prChanged)
        {
            comp->priority = static_cast<SoundPriority>(prIdx);
        }
    }

    s_undo.end(tr, *comp, entity.getId(), m_commandHistory, m_currentScene,
               "Change Audio Source property");
}

// ---------------------------------------------------------------------------
// Water Surface
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// Ed2 — Water Surface: push helper
// ---------------------------------------------------------------------------

namespace
{

/// Field-by-field equality; the config has no operator==.
bool sameWaterConfig(const WaterSurfaceConfig& a, const WaterSurfaceConfig& b)
{
    for (int i = 0; i < WaterSurfaceConfig::MAX_WAVES; ++i)
    {
        const WaterSurfaceConfig::Wave& wa = a.waves[i];
        const WaterSurfaceConfig::Wave& wb = b.waves[i];
        if (wa.amplitude != wb.amplitude || wa.wavelength != wb.wavelength
            || wa.speed != wb.speed || wa.direction != wb.direction)
        {
            return false;
        }
    }
    return a.width == b.width
        && a.depth == b.depth
        && a.gridResolution == b.gridResolution
        && a.numWaves == b.numWaves
        && a.shallowColor == b.shallowColor
        && a.deepColor == b.deepColor
        && a.depthDistance == b.depthDistance
        && a.turbidity == b.turbidity
        && a.refractionStrength == b.refractionStrength
        && a.normalStrength == b.normalStrength
        && a.dudvStrength == b.dudvStrength
        && a.flowSpeed == b.flowSpeed
        && a.specularPower == b.specularPower
        && a.windDrivenAmplitude == b.windDrivenAmplitude
        && a.causticsEnabled == b.causticsEnabled
        && a.causticsIntensity == b.causticsIntensity
        && a.causticsScale == b.causticsScale
        && a.qualityTier == b.qualityTier
        && a.reflectionMode == b.reflectionMode
        && a.reflectionResolutionScale == b.reflectionResolutionScale
        && a.refractionEnabled == b.refractionEnabled;
}

} // namespace

void pushWaterSurfaceUndo(CommandHistory* history, Scene* scene,
                          uint32_t entityId,
                          const WaterSurfaceConfig& before,
                          const WaterSurfaceConfig& after)
{
    if (!history || !scene)
    {
        return;
    }
    if (sameWaterConfig(before, after))
    {
        return;  // a drag that ended on its starting value
    }
    history->execute(std::make_unique<ComponentPropertyCommand<WaterSurfaceConfig>>(
        before, after, "Change Water Surface property",
        [scene, entityId](const WaterSurfaceConfig& s)
        {
            if (auto* entity = scene->findEntityById(entityId))
            {
                if (auto* water = entity->getComponent<WaterSurfaceComponent>())
                {
                    water->getConfig() = s;
                }
            }
        }));
}

void InspectorPanel::drawWaterSurface(Entity& entity)
{
    auto* water = entity.getComponent<WaterSurfaceComponent>();
    if (!water) return;

    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(scaledPx(4.0f), scaledPx(3.0f)));
    if (ImGui::CollapsingHeader("Water Surface", ImGuiTreeNodeFlags_DefaultOpen))
    {
        auto& config = water->getConfig();
        // One per section: ImGui holds one active widget at a time (3D_E-0722).
        static DragUndo<WaterSurfaceConfig> s_drag;
        WaterSurfaceConfig before = config;
        EditTracker tr;

        // --- Presets ---
        // The Combo shows the preset this surface holds, so each water
        // entity shows its own and a manual edit shows "Custom".
        int currentPreset = matchingWaterPreset(config);
        bool presetChanged = ImGui::Combo("Preset", &currentPreset, kWaterPresetNames.data(),
                                          static_cast<int>(kWaterPresetNames.size()));
        tr.track(presetChanged);
        if (presetChanged)
        {
            applyWaterPreset(currentPreset, config);
        }
        ImGui::Spacing();
        ImGui::Separator();

        // --- Reflection mode ---
        const char* reflModes[] = {"None", "Planar", "Cubemap"};
        int reflMode = static_cast<int>(config.reflectionMode);
        static_assert(static_cast<int>(WaterReflectionMode::CUBEMAP) + 1 == IM_ARRAYSIZE(reflModes),
                      "reflModes must list every WaterReflectionMode");
        bool reflChanged = ImGui::Combo("Reflection Mode", &reflMode, reflModes, IM_ARRAYSIZE(reflModes));
        tr.track(reflChanged);
        if (reflChanged)
        {
            config.reflectionMode = static_cast<WaterReflectionMode>(reflMode);
        }
        ImGui::SetItemTooltip("None: cheapest (a flat sky colour)\n"
                              "Planar: accurate (re-renders scene)\n"
                              "Cubemap: cheaper (reflects the sky only)");

        if (config.reflectionMode == WaterReflectionMode::PLANAR)
        {
            float resScale = config.reflectionResolutionScale;
            bool resChanged = ImGui::SliderFloat("Reflection Resolution", &resScale, 0.1f, 1.0f, "%.2f",
                                                 ImGuiSliderFlags_AlwaysClamp);
            tr.track(resChanged);
            if (resChanged)
            {
                config.reflectionResolutionScale = resScale;
            }
        }

        // --- Refraction ---
        tr.track(ImGui::Checkbox("Refraction (Beer's Law)", &config.refractionEnabled));
        ImGui::SetItemTooltip("Depth-based underwater coloring.\n"
                              "Disabling saves a full scene render pass,\n"
                              "and removes shore foam and soft shore edges.");

        tr.track(ImGui::SliderFloat("Turbidity", &config.turbidity, 0.0f, 1.0f, "%.2f",
                                    ImGuiSliderFlags_AlwaysClamp));
        ImGui::SetItemTooltip("Suspended silt and organics.\n"
                              "0 = clear water (blue, see-through);\n"
                              "higher = green-brown and opaque within a short depth.");

        ImGui::Spacing();
        ImGui::Separator();

        // --- Colors ---
        tr.track(ImGui::ColorEdit4("Shallow Color", &config.shallowColor.x,
                                   colourFieldFlags(4)));
        tr.track(ImGui::ColorEdit4("Deep Color", &config.deepColor.x,
                                   colourFieldFlags(4)));

        ImGui::Spacing();
        ImGui::Separator();

        // --- Surface detail ---
        tr.track(ImGui::SliderFloat("Normal Strength", &config.normalStrength, 0.0f, 3.0f, "%.3f",
                                    ImGuiSliderFlags_AlwaysClamp));
        tr.track(ImGui::SliderFloat("DuDv Strength", &config.dudvStrength, 0.0f, 0.1f, "%.4f",
                                    ImGuiSliderFlags_AlwaysClamp));
        tr.track(ImGui::SliderFloat("Flow Speed", &config.flowSpeed, 0.0f, 2.0f, "%.3f",
                                    ImGuiSliderFlags_AlwaysClamp));
        tr.track(ImGui::SliderFloat("Specular Power", &config.specularPower, 1.0f, 512.0f, "%.3f",
                                    ImGuiSliderFlags_AlwaysClamp));

        ImGui::Spacing();
        ImGui::Separator();

        // --- Waves ---
        tr.track(ImGui::SliderInt("Wave Count", &config.numWaves, 0, WaterSurfaceConfig::MAX_WAVES, "%d",
                                  ImGuiSliderFlags_AlwaysClamp));
        for (int i = 0; i < config.numWaves && i < WaterSurfaceConfig::MAX_WAVES; ++i)
        {
            ImGui::PushID(i);
            if (ImGui::TreeNode("Wave", "Wave %d", i + 1))
            {
                tr.track(ImGui::SliderFloat("Amplitude", &config.waves[i].amplitude, 0.0f, 0.1f, "%.4f",
                                            ImGuiSliderFlags_AlwaysClamp));
                tr.track(ImGui::SliderFloat("Wavelength", &config.waves[i].wavelength, 0.1f, 10.0f, "%.3f",
                                            ImGuiSliderFlags_AlwaysClamp));
                tr.track(ImGui::SliderFloat("Speed", &config.waves[i].speed, 0.0f, 2.0f, "%.3f",
                                            ImGuiSliderFlags_AlwaysClamp));
                tr.track(ImGui::SliderFloat("Direction", &config.waves[i].direction, 0.0f, 360.0f, "%.0f deg",
                                            ImGuiSliderFlags_AlwaysClamp));
                ImGui::TreePop();
            }
            ImGui::PopID();
        }

        // --- Caustics ---
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::TextColored(ImVec4(0.7f, 0.7f, 0.7f, 1.0f), "Caustics");
        tr.track(ImGui::Checkbox("Enable Caustics", &config.causticsEnabled));
        if (config.causticsEnabled)
        {
            tr.track(ImGui::SliderFloat("Caustics Intensity", &config.causticsIntensity, 0.0f, 1.0f, "%.3f",
                                        ImGuiSliderFlags_AlwaysClamp));
            tr.track(ImGui::SliderFloat("Caustics Scale", &config.causticsScale, 0.01f, 0.5f, "%.3f",
                                        ImGuiSliderFlags_AlwaysClamp));
        }

        // --- Quality ---
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::TextColored(ImVec4(0.7f, 0.7f, 0.7f, 1.0f), "Quality");
        const char* qualityNames[] = {"Full", "Approximate", "Simple"};
        tr.track(ImGui::Combo("Quality Tier", &config.qualityTier, qualityNames,
                              IM_ARRAYSIZE(qualityNames)));
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("Full: best visuals (6 caustic samples, 3-octave noise)\n"
                              "Approximate: balanced (2 caustic samples, 2-octave noise)\n"
                              "Simple: fastest (1 caustic sample, texture normals)");
        }

        // --- Geometry ---
        ImGui::Spacing();
        ImGui::Separator();
        tr.track(ImGui::SliderFloat("Width", &config.width, 1.0f, 100.0f, "%.3f",
                                    ImGuiSliderFlags_AlwaysClamp));
        tr.track(ImGui::SliderFloat("Depth", &config.depth, 1.0f, 100.0f, "%.3f",
                                    ImGuiSliderFlags_AlwaysClamp));
        tr.track(ImGui::SliderInt("Grid Resolution", &config.gridResolution, 16, 256, "%d",
                                  ImGuiSliderFlags_AlwaysClamp));

        if (auto dragBefore = s_drag.commitBefore(tr, before, entity.getId()))
        {
            pushWaterSurfaceUndo(m_commandHistory, m_currentScene, entity.getId(),
                                 *dragBefore, config);
        }
    }
    ImGui::PopStyleVar();
    ImGui::Spacing();
}

// ---------------------------------------------------------------------------
// Rigid Body
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// Ed2 — Rigid Body: snapshot + push helper
// ---------------------------------------------------------------------------

struct RigidBodySnapshot
{
    CollisionShapeType shapeType = CollisionShapeType::BOX;
    glm::vec3 shapeSize{1.0f};
    BodyMotionType motionType = BodyMotionType::STATIC;
    float mass = 1.0f;
    float friction = 0.5f;
    std::optional<float> restitution;
    SurfaceMaterial surfaceMaterial = SurfaceMaterial::Default;  // AX4 S9

    static RigidBodySnapshot capture(const RigidBody& rb)
    {
        return {rb.shapeType, rb.shapeSize, rb.motionType,
                rb.mass, rb.friction, rb.restitution, rb.surfaceMaterial};
    }

    static void apply(RigidBody& rb, const RigidBodySnapshot& s)
    {
        rb.shapeType       = s.shapeType;
        rb.shapeSize       = s.shapeSize;
        rb.motionType      = s.motionType;
        rb.mass            = s.mass;
        rb.friction        = s.friction;
        rb.restitution     = s.restitution;
        rb.surfaceMaterial = s.surfaceMaterial;
    }

    bool operator==(const RigidBodySnapshot& o) const
    {
        return shapeType == o.shapeType
            && shapeSize == o.shapeSize
            && motionType == o.motionType
            && mass == o.mass
            && friction == o.friction
            && restitution == o.restitution
            && surfaceMaterial == o.surfaceMaterial;
    }
};

static void pushRigidBodyUndo(CommandHistory* history, Scene* scene,
                              uint32_t entityId,
                              const RigidBodySnapshot& before,
                              const RigidBodySnapshot& after)
{
    if (!history || !scene || before == after)
    {
        return;
    }
    history->execute(std::make_unique<ComponentPropertyCommand<RigidBodySnapshot>>(
        before, after, "Change Rigid Body property",
        [scene, entityId](const RigidBodySnapshot& s)
        {
            if (auto* entity = scene->findEntityById(entityId))
            {
                if (auto* rb = entity->getComponent<RigidBody>())
                {
                    RigidBodySnapshot::apply(*rb, s);
                }
            }
        }));
}

void InspectorPanel::drawRigidBody(Entity& entity)
{
    auto* rb = entity.getComponent<RigidBody>();
    if (!rb) return;

    if (!drawComponentHeader("Rigid Body")) return;

    // One per section: ImGui holds one active widget at a time (3D_E-0722).
    static DragUndo<RigidBodySnapshot> s_drag;
    RigidBodySnapshot before = RigidBodySnapshot::capture(*rb);
    EditTracker tr;

    // --- Shape type ---
    const char* shapeNames[] = {"Box", "Sphere", "Capsule", "Convex Hull", "Mesh"};
    int shapeIdx = static_cast<int>(rb->shapeType);
    static_assert(static_cast<int>(CollisionShapeType::MESH) + 1 == IM_ARRAYSIZE(shapeNames),
                  "shapeNames must list every CollisionShapeType");
    bool shapeChanged = ImGui::Combo("Shape", &shapeIdx, shapeNames, IM_ARRAYSIZE(shapeNames));
    tr.track(shapeChanged);
    if (shapeChanged)
    {
        rb->shapeType = static_cast<CollisionShapeType>(shapeIdx);
    }

    // --- Shape size (only for primitive shapes) ---
    const auto sized = [&tr](bool changed, float& size)
    {
        tr.track(limited(changed, size, ComponentLimits::MIN_SHAPE_SIZE,
                         ComponentLimits::MAX_SHAPE_SIZE));
    };
    switch (rb->shapeType)
    {
    case CollisionShapeType::BOX:
    {
        const bool changed =
            ImGui::DragFloat3("Half Extents", &rb->shapeSize.x, 0.01f, 0.01f, 100.0f, "%.2f");
        for (int axis = 0; axis < 3; ++axis)
        {
            limited(changed, rb->shapeSize[axis], ComponentLimits::MIN_SHAPE_SIZE,
                    ComponentLimits::MAX_SHAPE_SIZE);
        }
        tr.track(changed);
        break;
    }
    case CollisionShapeType::SPHERE:
        sized(ImGui::DragFloat("Radius", &rb->shapeSize.x, 0.01f, 0.01f, 100.0f, "%.2f"),
              rb->shapeSize.x);
        break;
    case CollisionShapeType::CAPSULE:
        sized(ImGui::DragFloat("Radius##cap", &rb->shapeSize.x, 0.01f, 0.01f, 50.0f, "%.2f"),
              rb->shapeSize.x);
        sized(ImGui::DragFloat("Half Height", &rb->shapeSize.y, 0.01f, 0.01f, 50.0f, "%.2f"),
              rb->shapeSize.y);
        break;
    case CollisionShapeType::CONVEX_HULL:
    case CollisionShapeType::MESH:
        if (rb->usesOwnMesh())
        {
            ImGui::TextDisabled("Taken from the object's own mesh");
            break;
        }
        ImGui::Text("Vertices: %zu", rb->collisionVertices.size());
        if (rb->shapeType == CollisionShapeType::MESH)
        {
            ImGui::Text("Triangles: %zu", rb->collisionIndices.size() / 3);
        }
        break;
    }

    // --- Motion type ---
    const char* motionNames[] = {"Static", "Dynamic", "Kinematic"};
    int motionIdx = static_cast<int>(rb->motionType);
    static_assert(static_cast<int>(BodyMotionType::KINEMATIC) + 1 == IM_ARRAYSIZE(motionNames),
                  "motionNames must list every BodyMotionType");
    bool motionChanged = ImGui::Combo("Motion Type", &motionIdx, motionNames, IM_ARRAYSIZE(motionNames));
    tr.track(motionChanged);
    if (motionChanged)
    {
        rb->motionType = static_cast<BodyMotionType>(motionIdx);
    }

    if (rb->shapeType == CollisionShapeType::MESH && rb->motionType != BodyMotionType::STATIC)
    {
        ImGui::TextColored(ImVec4(1.0f, 0.6f, 0.0f, 1.0f), "Mesh shapes must be Static");
    }

    // --- Physics properties ---
    if (rb->motionType == BodyMotionType::DYNAMIC)
    {
        tr.track(limited(ImGui::DragFloat("Mass", &rb->mass, 0.1f, 0.01f, 10000.0f, "%.2f kg"),
                         rb->mass, ComponentLimits::MIN_MASS, ComponentLimits::MAX_MASS));
    }
    tr.track(limited(ImGui::DragFloat("Friction", &rb->friction, 0.01f, 0.0f, 2.0f, "%.2f"),
                     rb->friction, 0.0f, ComponentLimits::MAX_FRICTION));
    float restitution = rb->effectiveRestitution();
    const bool isRestitutionEdited = ImGui::DragFloat(
        "Restitution", &restitution, 0.01f, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    tr.track(isRestitutionEdited);
    if (isRestitutionEdited)
    {
        rb->restitution = restitution;  // from now on its own, whatever the motion type
    }

    // --- Surface material (AX4 S9) — what this body is made of when struck;
    //     selects the procedural footstep / impact sound bank. Labels come
    //     from surfaceMaterialLabel so the picker can't drift from the enum.
    const char* materialNames[kSurfaceMaterialCount];
    for (int i = 0; i < kSurfaceMaterialCount; ++i)
    {
        materialNames[i] = surfaceMaterialLabel(static_cast<SurfaceMaterial>(i));
    }
    int materialIdx = static_cast<int>(rb->surfaceMaterial);
    bool materialChanged = ImGui::Combo("Surface Material", &materialIdx,
                                        materialNames, kSurfaceMaterialCount);
    tr.track(materialChanged);
    if (materialChanged)
    {
        rb->surfaceMaterial = static_cast<SurfaceMaterial>(materialIdx);
    }
    ImGui::SameLine();
    ImGui::TextDisabled("(?)");
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip(
            "Material this body is made of. Drives the synthesised footstep\n"
            "and collision-impact sound when something walks on or hits it.");
    }

    if (auto dragBefore = s_drag.commitBefore(tr, before, entity.getId()))
    {
        pushRigidBodyUndo(m_commandHistory, m_currentScene, entity.getId(),
                          *dragBefore, RigidBodySnapshot::capture(*rb));
    }

    // --- Status ---
    if (rb->hasBody())
    {
        ImGui::TextColored(ImVec4(0.3f, 0.8f, 0.3f, 1.0f), "Body active");
    }
    else
    {
        ImGui::TextDisabled("No body: switched off, or its shape is not usable (see the console)");
    }

    ImGui::Spacing();
}

// ---------------------------------------------------------------------------
// Cloth Simulation
// ---------------------------------------------------------------------------

// ---------------------------------------------------------------------------
// Ed2 — Cloth: snapshot + push helper
// ---------------------------------------------------------------------------

struct ClothInspectorSnapshot
{
    ClothPresetType presetType = ClothPresetType::CUSTOM;
    float particleMass    = 0.0f;
    int substeps          = 1;
    float damping         = 0.0f;
    float stretchCompliance = 0.0f;
    float shearCompliance   = 0.0f;
    float bendCompliance    = 0.0f;
    glm::vec3 windDir{0.0f};
    float windStrength    = 0.0f;
    float dragCoefficient = 0.0f;
    ClothWindQuality windQuality = ClothWindQuality::FULL;

    static ClothInspectorSnapshot capture(const ClothComponent& cloth)
    {
        const auto& sim = cloth.getSimulator();
        const auto& cfg = sim.getConfig();
        ClothInspectorSnapshot s;
        s.presetType        = cloth.getPresetType();
        s.particleMass      = cfg.particleMass;
        s.substeps          = cfg.substeps;
        s.damping           = cfg.damping;
        s.stretchCompliance = cfg.stretchCompliance;
        s.shearCompliance   = cfg.shearCompliance;
        s.bendCompliance    = cfg.bendCompliance;
        s.windDir           = sim.getWindDirection();
        s.windStrength      = sim.getWindStrength();
        s.dragCoefficient   = sim.getDragCoefficient();
        s.windQuality       = sim.getWindQuality();
        return s;
    }

    static void apply(ClothComponent& cloth, const ClothInspectorSnapshot& s)
    {
        auto& sim = cloth.getSimulator();
        sim.setParticleMass(s.particleMass);
        sim.setSubsteps(s.substeps);
        sim.setDamping(s.damping);
        sim.setStretchCompliance(s.stretchCompliance);
        sim.setShearCompliance(s.shearCompliance);
        sim.setBendCompliance(s.bendCompliance);
        sim.setWind(s.windDir, s.windStrength);
        sim.setDragCoefficient(s.dragCoefficient);
        sim.setWindQuality(s.windQuality);
        cloth.setPresetType(s.presetType);
    }

    bool operator==(const ClothInspectorSnapshot& o) const
    {
        return presetType == o.presetType
            && particleMass == o.particleMass
            && substeps == o.substeps
            && damping == o.damping
            && stretchCompliance == o.stretchCompliance
            && shearCompliance == o.shearCompliance
            && bendCompliance == o.bendCompliance
            && windDir == o.windDir
            && windStrength == o.windStrength
            && dragCoefficient == o.dragCoefficient
            && windQuality == o.windQuality;
    }
};

static void pushClothUndo(CommandHistory* history, Scene* scene,
                          uint32_t entityId,
                          const ClothInspectorSnapshot& before,
                          const ClothInspectorSnapshot& after)
{
    if (!history || !scene || before == after)
    {
        return;
    }
    history->execute(std::make_unique<ComponentPropertyCommand<ClothInspectorSnapshot>>(
        before, after, "Change Cloth property",
        [scene, entityId](const ClothInspectorSnapshot& s)
        {
            if (auto* entity = scene->findEntityById(entityId))
            {
                if (auto* cloth = entity->getComponent<ClothComponent>())
                {
                    if (cloth->isReady())
                    {
                        ClothInspectorSnapshot::apply(*cloth, s);
                    }
                }
            }
        }));
}

void InspectorPanel::drawClothComponent(Entity& entity)
{
    auto* cloth = entity.getComponent<ClothComponent>();
    if (!cloth || !cloth->isReady()) return;

    if (!drawComponentHeader("Cloth Simulation")) return;

    auto& sim = cloth->getSimulator();
    const auto& config = sim.getConfig();

    // One per section: ImGui holds one active widget at a time (3D_E-0722).
    static DragUndo<ClothInspectorSnapshot> s_drag;
    ClothInspectorSnapshot before = ClothInspectorSnapshot::capture(*cloth);
    EditTracker tr;

    // --- Preset selector ---
    ClothPresetType currentPreset = cloth->getPresetType();
    int presetIdx = static_cast<int>(currentPreset);

    const char* presetNames[] = {
        "Custom", "Linen Curtain", "Tent Fabric", "Banner", "Heavy Drape", "Stiff Fence"
    };
    static_assert(static_cast<int>(ClothPresetType::COUNT) == 6,
                  "Update presetNames if ClothPresetType changes");

    bool presetChanged = ImGui::Combo("Preset", &presetIdx, presetNames,
                                       static_cast<int>(ClothPresetType::COUNT));
    tr.track(presetChanged);
    if (presetChanged)
    {
        auto type = static_cast<ClothPresetType>(presetIdx);
        cloth->applyPreset(type);
    }

    // --- Fabric material selector ---
    if (ImGui::TreeNode("Fabric Material"))
    {
        int fabricCount = FabricDatabase::getCount();

        // Common fabrics
        ImGui::TextDisabled("Common:");
        for (int i = 0; i < static_cast<int>(FabricType::FINE_LINEN); ++i)
        {
            auto ftype = static_cast<FabricType>(i);
            const auto& mat = FabricDatabase::get(ftype);
            bool fabricClicked = ImGui::Selectable(mat.name);
            tr.track(fabricClicked);
            if (fabricClicked)
            {
                auto presetCfg = FabricDatabase::toPresetConfig(ftype);
                sim.setParticleMass(presetCfg.solver.particleMass);
                sim.setSubsteps(presetCfg.solver.substeps);
                sim.setStretchCompliance(presetCfg.solver.stretchCompliance);
                sim.setShearCompliance(presetCfg.solver.shearCompliance);
                sim.setBendCompliance(presetCfg.solver.bendCompliance);
                sim.setDamping(presetCfg.solver.damping);
                sim.setDragCoefficient(presetCfg.dragCoefficient);
                sim.setFriction(presetCfg.staticFriction, presetCfg.kineticFriction);
                cloth->setPresetType(ClothPresetType::CUSTOM);
            }
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("%s\n%.0f GSM, friction %.2f",
                                  mat.description, static_cast<double>(mat.densityGSM),
                                  static_cast<double>(mat.friction));
            }
        }

        // Biblical fabrics
        ImGui::Spacing();
        ImGui::TextDisabled("Biblical:");
        for (int i = static_cast<int>(FabricType::FINE_LINEN); i < fabricCount; ++i)
        {
            auto ftype = static_cast<FabricType>(i);
            const auto& mat = FabricDatabase::get(ftype);
            bool fabricClicked = ImGui::Selectable(mat.name);
            tr.track(fabricClicked);
            if (fabricClicked)
            {
                auto presetCfg = FabricDatabase::toPresetConfig(ftype);
                sim.setParticleMass(presetCfg.solver.particleMass);
                sim.setSubsteps(presetCfg.solver.substeps);
                sim.setStretchCompliance(presetCfg.solver.stretchCompliance);
                sim.setShearCompliance(presetCfg.solver.shearCompliance);
                sim.setBendCompliance(presetCfg.solver.bendCompliance);
                sim.setDamping(presetCfg.solver.damping);
                sim.setDragCoefficient(presetCfg.dragCoefficient);
                sim.setFriction(presetCfg.staticFriction, presetCfg.kineticFriction);
                cloth->setPresetType(ClothPresetType::CUSTOM);
            }
            if (ImGui::IsItemHovered())
            {
                ImGui::SetTooltip("%s\n%.0f GSM, friction %.2f",
                                  mat.description, static_cast<double>(mat.densityGSM),
                                  static_cast<double>(mat.friction));
            }
        }
        ImGui::TreePop();
    }

    // --- Reset button ---
    // Reset Simulation is a transient action (zeros velocities, repins) — not
    // a parameter mutation. Excluded from undo on purpose: tracking it would
    // need to snapshot all particle positions/velocities, which is a far
    // bigger lift than the rest of Ed2.
    if (ImGui::Button("Reset Simulation"))
    {
        cloth->reset();
    }

    ImGui::Spacing();
    ImGui::Separator();

    // Track whether user manually edits any parameter (switches preset to Custom)
    bool paramChanged = false;

    // --- Solver section ---
    if (ImGui::TreeNodeEx("Solver", ImGuiTreeNodeFlags_DefaultOpen))
    {
        // Read-only grid info
        ImGui::Text("Grid: %u x %u", sim.getGridWidth(), sim.getGridHeight());
        ImGui::Text("Spacing: %.3f m", static_cast<double>(config.spacing));

        // Editable parameters
        float mass = config.particleMass;
        bool massChanged = ImGui::DragFloat("Mass", &mass, 0.001f, 0.001f, 1.0f, "%.3f kg",
                                            ImGuiSliderFlags_AlwaysClamp);
        tr.track(massChanged);
        if (massChanged)
        {
            sim.setParticleMass(mass);
            paramChanged = true;
        }

        int substeps = config.substeps;
        bool subChanged = ImGui::SliderInt("Substeps", &substeps, 1, MAX_SUBSTEPS,
                                           "%d", ImGuiSliderFlags_AlwaysClamp);
        tr.track(subChanged);
        if (subChanged)
        {
            sim.setSubsteps(substeps);
            paramChanged = true;
        }

        float damping = config.damping;
        bool dampChanged = ImGui::DragFloat("Damping", &damping, 0.001f, 0.0f, 1.0f, "%.3f",
                                            ImGuiSliderFlags_AlwaysClamp);
        tr.track(dampChanged);
        if (dampChanged)
        {
            sim.setDamping(damping);
            paramChanged = true;
        }

        ImGui::TreePop();
    }

    // --- Compliance section ---
    if (ImGui::TreeNodeEx("Compliance", ImGuiTreeNodeFlags_DefaultOpen))
    {
        float stretch = config.stretchCompliance;
        bool stretchChanged = dragOrType("Stretch", stretch, 0.00001f, 0.0f, 0.01f,
                                 ComponentLimits::MAX_EXTENT, "%.5f");
        tr.track(stretchChanged);
        if (stretchChanged)
        {
            sim.setStretchCompliance(stretch);
            paramChanged = true;
        }

        float shear = config.shearCompliance;
        bool shearChanged = dragOrType("Shear", shear, 0.0001f, 0.0f, 0.1f,
                               ComponentLimits::MAX_EXTENT, "%.4f");
        tr.track(shearChanged);
        if (shearChanged)
        {
            sim.setShearCompliance(shear);
            paramChanged = true;
        }

        float bend = config.bendCompliance;
        bool bendChanged = dragOrType("Bend", bend, 0.01f, 0.0f, 2.0f,
                              ComponentLimits::MAX_EXTENT, "%.3f");
        tr.track(bendChanged);
        if (bendChanged)
        {
            sim.setBendCompliance(bend);
            paramChanged = true;
        }

        ImGui::TreePop();
    }

    // --- Wind section ---
    if (ImGui::TreeNodeEx("Wind", ImGuiTreeNodeFlags_DefaultOpen))
    {
        glm::vec3 windDir = sim.getWindDirection();
        float windStrength = sim.getWindStrength();

        bool dirChanged = ImGui::DragFloat3("Direction", &windDir.x, 0.01f, -1.0f, 1.0f, "%.2f",
                                            ImGuiSliderFlags_AlwaysClamp);
        tr.track(dirChanged);
        if (dirChanged)
        {
            float dirLen = glm::length(windDir);
            if (dirLen > 0.001f)
            {
                windDir /= dirLen;
            }
            sim.setWind(windDir, windStrength);
            paramChanged = true;
        }

        bool strengthChanged = dragOrType("Strength", windStrength, 0.1f, 0.0f, 30.0f,
                                  ComponentLimits::MAX_EXTENT, "%.1f");
        tr.track(strengthChanged);
        if (strengthChanged)
        {
            sim.setWind(windDir, windStrength);
            paramChanged = true;
        }

        float drag = sim.getDragCoefficient();
        bool dragChanged = dragOrType("Drag", drag, 0.1f, 0.0f, 10.0f,
                              ComponentLimits::MAX_EXTENT, "%.1f");
        tr.track(dragChanged);
        if (dragChanged)
        {
            sim.setDragCoefficient(drag);
            paramChanged = true;
        }

        const char* windQualityItems[] = { "Full", "Approximate", "Simple" };
        int windQuality = static_cast<int>(sim.getWindQuality());
        static_assert(static_cast<int>(ClothWindQuality::SIMPLE) + 1 == IM_ARRAYSIZE(windQualityItems),
                      "windQualityItems must list every ClothWindQuality");
        bool wqChanged = ImGui::Combo("Wind Quality", &windQuality, windQualityItems,
                                      IM_ARRAYSIZE(windQualityItems));
        tr.track(wqChanged);
        if (wqChanged)
        {
            sim.setWindQuality(static_cast<ClothWindQuality>(windQuality));
        }
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("Full: per-particle noise + per-triangle drag (best quality)\n"
                              "Approximate: uniform wind + per-triangle drag (good quality)\n"
                              "Simple: no wind simulation (fastest)");
        }

        ImGui::TreePop();
    }

    // --- Info section ---
    if (ImGui::TreeNode("Info"))
    {
        ImGui::Text("Particles: %u", sim.getParticleCount());
        ImGui::Text("Constraints: %u", sim.getConstraintCount());
        ImGui::Text("Pinned: %u", sim.getPinnedCount());
        ImGui::TreePop();
    }

    // If any parameter was manually changed, switch preset to Custom
    if (paramChanged && cloth->getPresetType() != ClothPresetType::CUSTOM)
    {
        cloth->setPresetType(ClothPresetType::CUSTOM);
    }

    if (auto dragBefore = s_drag.commitBefore(tr, before, entity.getId()))
    {
        pushClothUndo(m_commandHistory, m_currentScene, entity.getId(),
                      *dragBefore, ClothInspectorSnapshot::capture(*cloth));
    }

    ImGui::Spacing();
}

void InspectorPanel::drawPressurePlate(Entity& entity)
{
    auto* plate = entity.getComponent<PressurePlateComponent>();
    if (!plate) return;

    if (!drawComponentHeader("Pressure Plate")) return;

    static SectionUndo<PressurePlateComponent, PressurePlateFields> s_undo;
    s_undo.begin(*plate);
    EditTracker tr;
    tr.track(limited(
        ImGui::DragFloat("Detection Radius", &plate->detectionRadius, 0.05f, 0.1f, 20.0f, "%.2f m"),
        plate->detectionRadius, ComponentLimits::MIN_SIZE, ComponentLimits::MAX_EXTENT));
    tr.track(limited(
        ImGui::DragFloat("Detection Height", &plate->detectionHeight, 0.05f, 0.0f, 5.0f, "%.2f m"),
        plate->detectionHeight, -ComponentLimits::MAX_EXTENT, ComponentLimits::MAX_EXTENT));
    tr.track(limited(
        ImGui::DragFloat("Query Interval", &plate->queryInterval, 0.01f, 0.02f, 1.0f, "%.2f s"),
        plate->queryInterval, 0.0f, ComponentLimits::MAX_SECONDS));
    tr.track(ImGui::Checkbox("Inverted", &plate->inverted));
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("When inverted, plate activates when NO bodies are present");
    }
    s_undo.end(tr, *plate, entity.getId(), m_commandHistory, m_currentScene,
               "Change Pressure Plate property");

    ImGui::Separator();
    if (plate->isActivated())
    {
        ImGui::TextColored(ImVec4(0.3f, 1.0f, 0.3f, 1.0f), "ACTIVATED (%zu bodies)",
                           plate->getOverlapCount());
    }
    else
    {
        ImGui::TextDisabled("Inactive");
    }

    ImGui::Spacing();
}

// ---------------------------------------------------------------------------
// Interactable and Freezable: what the player can grab, throw and freeze
// ---------------------------------------------------------------------------

namespace
{
/// Both sections act on a moving body, so they say when there is none.
void drawDynamicBodyHint(const Entity& entity)
{
    const auto* body = entity.getComponent<RigidBody>();
    if (!body || body->motionType != BodyMotionType::DYNAMIC)
    {
        ImGui::TextDisabled("Needs a RigidBody with Motion Type Dynamic");
    }
}
}  // namespace

void InspectorPanel::drawInteractable(Entity& entity)
{
    auto* comp = entity.getComponent<InteractableComponent>();
    if (!comp || !drawComponentHeader("Interactable"))
    {
        return;
    }
    static SectionUndo<InteractableComponent, InteractableFields> s_undo;
    s_undo.begin(*comp);
    EditTracker tr;

    static const char* kTypes[] = {"Grab", "Push", "Toggle"};
    static_assert(static_cast<int>(InteractionType::TOGGLE) + 1 == IM_ARRAYSIZE(kTypes),
                  "kTypes must list every InteractionType");
    int type = static_cast<int>(comp->type);
    const bool typeChanged = ImGui::Combo("Interaction", &type, kTypes, IM_ARRAYSIZE(kTypes));
    tr.track(typeChanged);
    if (typeChanged)
    {
        comp->type = static_cast<InteractionType>(type);
    }

    if (comp->type == InteractionType::GRAB)
    {
        constexpr ImGuiSliderFlags kClamp = ImGuiSliderFlags_AlwaysClamp;
        tr.track(ImGui::DragFloat("Max Grab Mass", &comp->maxGrabMass, 0.5f, 0.0f, 1.0e6f, "%.1f kg", kClamp));
        tr.track(ImGui::DragFloat("Throw Impulse", &comp->throwForce, 0.5f, 0.0f, 1.0e6f, "%.1f N s", kClamp));
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("Throw speed in m/s is this divided by the body's mass in kg");
        }
        tr.track(ImGui::DragFloat("Grab Distance", &comp->grabDistance, 0.05f, 0.0f,
                                  InteractableComponent::MAX_REACH, "%.2f m", kClamp));
        tr.track(ImGui::DragFloat("Hold Distance", &comp->holdDistance, 0.05f, 0.1f,
                                  InteractableComponent::MAX_HOLD_DISTANCE, "%.2f m", kClamp));
        tr.track(ImGui::DragFloat("Hold Stiffness", &comp->holdSpringFrequency, 0.1f, 0.1f, 30.0f, "%.1f Hz", kClamp));
        tr.track(ImGui::DragFloat("Hold Damping", &comp->holdSpringDamping, 0.01f, 0.0f, 10.0f, "%.2f", kClamp));

        char buf[128];
        std::snprintf(buf, sizeof(buf), "%s", comp->promptText.c_str());
        const bool promptChanged = ImGui::InputText("Prompt", buf, sizeof(buf));
        tr.track(promptChanged);
        if (promptChanged)
        {
            comp->promptText = buf;
        }
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("Completes \"Press [key] to ...\". A string-table key is translated;\n"
                              "other words show as written. Empty shows no prompt.");
        }
        drawDynamicBodyHint(entity);
    }
    else
    {
        ImGui::TextDisabled("Only Grab has an action in the game so far");
    }
    s_undo.end(tr, *comp, entity.getId(), m_commandHistory, m_currentScene,
               "Change Interactable property");
    ImGui::Spacing();
}

void InspectorPanel::drawFreezable(Entity& entity)
{
    auto* comp = entity.getComponent<FreezableComponent>();
    if (!comp || !drawComponentHeader("Freezable"))
    {
        return;
    }
    static SectionUndo<FreezableComponent, FreezableFields> s_undo;
    s_undo.begin(*comp);
    EditTracker tr;
    tr.track(ImGui::DragFloat("Freeze Duration", &comp->duration, 0.1f, 0.0f, 86400.0f, "%.1f s",
                              ImGuiSliderFlags_AlwaysClamp));
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("0 = until the player releases it");
    }
    tr.track(ImGui::SliderFloat("Time Scale", &comp->timeScale, 0.0f, 1.0f, "%.2f",
                                ImGuiSliderFlags_AlwaysClamp));
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("How fast time runs while frozen: 0 stops it, 0.1 is ten times slower");
    }
    drawDynamicBodyHint(entity);
    s_undo.end(tr, *comp, entity.getId(), m_commandHistory, m_currentScene,
               "Change Freezable property");
    ImGui::Spacing();
}

void InspectorPanel::drawTween(Entity& entity)
{
    auto* comp = entity.getComponent<TweenManager>();
    if (!comp || !drawComponentHeader("Tween"))
    {
        return;
    }
    static SectionUndo<TweenManager, TweenFields> s_undo;
    s_undo.begin(*comp);
    EditTracker tr;
    TransformTweenSettings& s = comp->startTween;

    static const char* kProperties[] = {"Position", "Rotation", "Scale"};
    int property = static_cast<int>(s.property);
    tr.track(ImGui::Combo("Animates", &property, kProperties, IM_ARRAYSIZE(kProperties)));
    s.property = static_cast<TransformProperty>(property);
    tr.track(ImGui::DragFloat3("Change", &s.change.x, 0.05f, -1.0e6f, 1.0e6f, "%.2f",
                               ImGuiSliderFlags_AlwaysClamp));
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("How far it moves, turns (degrees) or grows, from when the scene "
                          "plays. All zero = no tween");
    }
    tr.track(ImGui::DragFloat("Tween Duration", &s.duration, 0.05f, 0.0f, 86400.0f, "%.2f s",
                              ImGuiSliderFlags_AlwaysClamp));
    int ease = static_cast<int>(s.ease);
    const auto easeName = [](void*, int index)
    {
        return easeTypeName(static_cast<EaseType>(index));
    };
    tr.track(ImGui::Combo("Ease", &ease, easeName, nullptr, static_cast<int>(EaseType::COUNT)));
    s.ease = static_cast<EaseType>(ease);
    static const char* kLoops[] = {"Once", "Loop", "Back and forth"};
    int playback = static_cast<int>(s.playback);
    tr.track(ImGui::Combo("Repeat", &playback, kLoops, IM_ARRAYSIZE(kLoops)));
    s.playback = static_cast<TweenPlayback>(playback);
    if (entity.transform.hasMatrixOverride())
    {
        ImGui::TextWrapped("Clear the matrix override above: it holds the entity in place.");
    }
    s_undo.end(tr, *comp, entity.getId(), m_commandHistory, m_currentScene,
               "Change Tween property");
    ImGui::Spacing();
}

} // namespace Vestige

namespace Vestige
{

// ---------------------------------------------------------------------------
// Joint, IK and animation state machine (3D_E-1054)
// ---------------------------------------------------------------------------

void InspectorPanel::drawJoint(Entity& entity)
{
    auto* joint = entity.getComponent<JointComponent>();
    if (!joint || !drawComponentHeader("Joint"))
    {
        return;
    }
    static SectionUndo<JointComponent, JointFields> s_undo;
    s_undo.begin(*joint);
    EditTracker tr;
    static const char* kTypes[] = {"Hinge", "Fixed", "Distance", "Point", "Slider"};
    int type = static_cast<int>(joint->type);
    tr.track(ImGui::Combo("Type", &type, kTypes, IM_ARRAYSIZE(kTypes)));
    joint->type = static_cast<ConstraintType>(type);
    int other = static_cast<int>(joint->connectedEntityId);
    const bool otherChanged =
        ImGui::InputInt("Connected entity ID (0 = world, -1 = missing)", &other);
    tr.track(otherChanged);
    if (otherChanged)
    {
        joint->connectedEntityId = static_cast<uint32_t>(std::max(other, 0));
    }
    tr.track(ImGui::DragFloat3("Pivot offset", &joint->pivotOffset.x, 0.05f));
    tr.track(ImGui::DragFloat3("Axis", &joint->axis.x, 0.01f));
    constexpr float NO_LIMIT = std::numeric_limits<float>::max();
    tr.track(limited(
        ImGui::DragFloat("Limit min (0 or less)", &joint->limitMin, 1.0f, -10000.0f, 0.0f),
        joint->limitMin, -NO_LIMIT, 0.0f));
    tr.track(limited(
        ImGui::DragFloat("Limit max (0 or more)", &joint->limitMax, 1.0f, 0.0f, 10000.0f),
        joint->limitMax, 0.0f, NO_LIMIT));
    tr.track(limited(
        ImGui::DragFloat("Break force (N, 0 = never)", &joint->breakForce, 10.0f, 0.0f, 1.0e7f),
        joint->breakForce, 0.0f, NO_LIMIT));
    s_undo.end(tr, *joint, entity.getId(), m_commandHistory, m_currentScene,
               "Change Joint property");
    ImGui::TextDisabled(joint->isBroken()    ? "Broken. Edit the joint to mend it."
                        : joint->isCreated() ? "Joint active"
                                             : "Needs a RigidBody here (and on the other entity)");
    ImGui::Spacing();
}

/// Lets the author give cut faces a material of their own.
static void drawInsideMaterial(EditTracker& tr, std::shared_ptr<Material>& material)
{
    bool ownInside = material != nullptr;
    const bool insideToggled = ImGui::Checkbox("Different material inside", &ownInside);
    tr.track(insideToggled);
    if (insideToggled)
    {
        material = ownInside ? std::make_shared<Material>() : nullptr;
        if (ownInside)
        {
            material->name = "Inside";
            material->setType(MaterialType::PBR);
        }
    }
    if (material)
    {
        glm::vec3 colour = material->getAlbedo();
        const bool colourChanged = ImGui::ColorEdit3("Inside colour", &colour.x,
                                                     colourFieldFlags(3));
        tr.track(colourChanged);
        if (colourChanged)
        {
            material->setAlbedo(colour);
        }
        float roughness = material->getRoughness();
        const bool roughnessChanged =
            ImGui::SliderFloat("Inside roughness", &roughness, 0.04f, 1.0f,
                               "%.3f", ImGuiSliderFlags_AlwaysClamp);
        tr.track(roughnessChanged);
        if (roughnessChanged)
        {
            material->setRoughness(roughness);
        }
    }
}

/// Says why a component does nothing yet.
static void drawProblem(const char* problem)
{
    ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.6f, 0.0f, 1.0f));
    ImGui::TextWrapped("%s", problem);
    ImGui::PopStyleColor();
}

/// Breakable (3D_E-1255), with undo.
void InspectorPanel::drawBreakable(Entity& entity)
{
    auto* breakable = entity.getComponent<BreakableComponent>();
    if (!breakable || !drawComponentHeader("Breakable"))
    {
        return;
    }
    static SectionUndo<BreakableComponent, BreakableFields> s_undo;
    s_undo.begin(*breakable);
    EditTracker tr;
    tr.track(ImGui::DragFloat("Hit to break (N s)", &breakable->breakImpulse, 1.0f, 0.0f,
                              BreakableComponent::MAX_BREAK_IMPULSE, "%.1f",
                              ImGuiSliderFlags_AlwaysClamp));
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("The weakest hit that breaks it: mass times speed.\n"
                          "A 10 kg ball at 5 m/s hits a heavy object with 50.");
    }
    tr.track(ImGui::SliderInt("Pieces", &breakable->fragmentCount, BreakableComponent::MIN_PIECES,
                              BreakableComponent::MAX_PIECES, "%d",
                              ImGuiSliderFlags_AlwaysClamp));
    tr.track(ImGui::DragFloat("Pieces last (s)", &breakable->fragmentLifetime, 0.1f,
                              BreakableComponent::MIN_LIFETIME, BreakableComponent::MAX_LIFETIME,
                              "%.1f", ImGuiSliderFlags_AlwaysClamp));
    tr.track(ImGui::DragFloat("Density (kg/m3)", &breakable->fragmentMassDensity, 10.0f,
                              BreakableComponent::MIN_DENSITY, BreakableComponent::MAX_DENSITY,
                              "%.0f", ImGuiSliderFlags_AlwaysClamp));
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("How heavy the pieces are when the Rigid Body is Static or Kinematic.\n"
                          "The pieces of a Dynamic object share out its own mass.");
    }

    drawInsideMaterial(tr, breakable->insideMaterial);
    s_undo.end(tr, *breakable, entity.getId(), m_commandHistory, m_currentScene,
               "Change Breakable property");

    if (const char* problem = breakableProblem(entity))
    {
        drawProblem(problem);
    }
    else
    {
        ImGui::TextColored(ImVec4(0.3f, 0.8f, 0.3f, 1.0f), "Ready to break: %zu pieces",
                           breakable->getPieces().size());
    }
    ImGui::Spacing();
}

/// Ragdoll (3D_E-1251), with undo.
void InspectorPanel::drawRagdoll(Entity& entity)
{
    auto* ragdoll = entity.getComponent<RagdollComponent>();
    if (!ragdoll || !drawComponentHeader("Ragdoll"))
    {
        return;
    }
    static SectionUndo<RagdollComponent, RagdollFields> s_undo;
    s_undo.begin(*ragdoll);
    EditTracker tr;
    tr.track(ImGui::DragFloat("Hit to fall (N s)", &ragdoll->knockdownImpulse, 1.0f, 0.0f,
                              RagdollComponent::MAX_KNOCKDOWN_IMPULSE, "%.1f",
                              ImGuiSliderFlags_AlwaysClamp));
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("The weakest hit that knocks it over: mass times speed.\n"
                          "A 10 kg ball at 5 m/s hits with 50.");
    }
    tr.track(ImGui::DragFloat("Body mass (kg)", &ragdoll->bodyMass, 1.0f,
                              RagdollComponent::MIN_MASS, RagdollComponent::MAX_MASS, "%.1f",
                              ImGuiSliderFlags_AlwaysClamp));
    tr.track(ImGui::SliderFloat("Stiffness", &ragdoll->stiffness, 0.0f, 1.0f, "%.2f",
                                ImGuiSliderFlags_AlwaysClamp));
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("How hard it holds the pose it fell in: 0 is fully limp.");
    }
    tr.track(ImGui::Checkbox("Gets up by itself", &ragdoll->getsUp));
    ImGui::BeginDisabled(!ragdoll->getsUp);
    tr.track(ImGui::DragFloat("Lies still for (s)", &ragdoll->getUpDelay, 0.1f, 0.0f,
                              RagdollComponent::MAX_SECONDS, "%.1f",
                              ImGuiSliderFlags_AlwaysClamp));
    ImGui::EndDisabled();
    tr.track(ImGui::DragFloat("Gets up in (s)", &ragdoll->getUpTime, 0.05f, 0.0f,
                              RagdollComponent::MAX_SECONDS, "%.2f",
                              ImGuiSliderFlags_AlwaysClamp));
    s_undo.end(tr, *ragdoll, entity.getId(), m_commandHistory, m_currentScene,
               "Change Ragdoll property");
    if (const char* problem = ragdoll->problem())
    {
        drawProblem(problem);
    }
    ImGui::Spacing();
}

/// The points a character walks to, each with its place and speed.
static void editRoute(EditTracker& tr, MotionMatchingComponent& character)
{
    using C = MotionMatchingComponent;
    ImGui::TextUnformatted("Route (metres from where it starts)");
    int removed = -1;
    for (int i = 0; i < static_cast<int>(character.route.size()); ++i)
    {
        MotionRoutePoint& point = character.route[static_cast<size_t>(i)];
        ImGui::PushID(i);
        tr.track(ImGui::DragFloat2("Left, ahead", &point.offset.x, 0.1f, -C::MAX_OFFSET,
                                   C::MAX_OFFSET, "%.1f", ImGuiSliderFlags_AlwaysClamp));
        tr.track(ImGui::DragFloat("Speed (m/s)", &point.speed, 0.05f, 0.0f, C::MAX_SPEED, "%.2f",
                                  ImGuiSliderFlags_AlwaysClamp));
        if (ImGui::SmallButton("Remove point"))
        {
            removed = i;
        }
        ImGui::Separator();
        ImGui::PopID();
    }
    if (removed >= 0)
    {
        character.route.erase(character.route.begin() + removed);
    }
    ImGui::BeginDisabled(character.route.size() >= C::MAX_ROUTE_POINTS);
    const bool added = ImGui::Button("Add point");
    ImGui::EndDisabled();
    if (added)
    {
        // Two metres on from the last, so that a new point is somewhere to go.
        MotionRoutePoint next = character.route.empty() ? MotionRoutePoint{} : character.route.back();
        next.offset.y += 2.0f;
        character.route.push_back(next);
    }
    tr.track(added || removed >= 0);
    tr.track(ImGui::Checkbox("Start again after the last point", &character.loopRoute));
}

/// Motion Matching (3D_E-1248), with undo.
void InspectorPanel::drawMotionMatching(Entity& entity)
{
    auto* character = entity.getComponent<MotionMatchingComponent>();
    if (!character || !drawComponentHeader("Motion Matching"))
    {
        return;
    }
    static SectionUndo<MotionMatchingComponent, MotionMatchingFields> s_undo;
    s_undo.begin(*character);
    EditTracker tr;
    ImGui::PushID("MotionMatching");
    editRoute(tr, *character);

    const auto* animator = entity.getComponent<SkeletonAnimator>();
    if (animator && animator->getClipCount() > 0 && ImGui::TreeNode("Clips it may play"))
    {
        auto& excluded = character->excludedClips;
        for (int i = 0; i < animator->getClipCount(); ++i)
        {
            const std::string& name = animator->getClip(i)->getName();
            const auto found = std::find(excluded.begin(), excluded.end(), name);
            bool used = found == excluded.end();
            ImGui::PushID(i);
            const bool changed = ImGui::Checkbox(name.c_str(), &used);
            ImGui::PopID();
            tr.track(changed);
            if (changed && used)
            {
                excluded.erase(found);
            }
            else if (changed && excluded.size() < MotionMatchingComponent::MAX_EXCLUDED_CLIPS)
            {
                excluded.push_back(name);
            }
        }
        ImGui::TreePop();
    }
    ImGui::PopID();
    s_undo.end(tr, *character, entity.getId(), m_commandHistory, m_currentScene,
               "Change Motion Matching property");
    if (const char* problem = character->problem())
    {
        drawProblem(problem);
    }
    ImGui::Spacing();
}

/// The places a character goes to by itself. A new one is put 2 m on from the last,
/// the first 2 m from where the character stands.
static void editRounds(EditTracker& tr, NavAgentComponent& agent)
{
    using C = NavAgentComponent;
    ImGui::TextUnformatted("Rounds (places in the world, one after another)");
    int removed = -1;
    for (int i = 0; i < static_cast<int>(agent.rounds.size()); ++i)
    {
        ImGui::PushID(i);
        tr.track(ImGui::DragFloat3("Place", &agent.rounds[static_cast<size_t>(i)].x, 0.1f,
                                   -C::MAX_COORDINATE, C::MAX_COORDINATE, "%.1f",
                                   ImGuiSliderFlags_AlwaysClamp));
        if (ImGui::SmallButton("Remove place"))
        {
            removed = i;
        }
        ImGui::PopID();
    }
    if (removed >= 0)
    {
        agent.rounds.erase(agent.rounds.begin() + removed);
    }
    ImGui::BeginDisabled(agent.rounds.size() >= C::MAX_ROUNDS);
    const bool added = ImGui::Button("Add place");
    ImGui::EndDisabled();
    if (added)
    {
        const glm::vec3 last =
            agent.rounds.empty() ? agent.getOwner()->getWorldPosition() : agent.rounds.back();
        agent.rounds.push_back(last + glm::vec3(0.0f, 0.0f, 2.0f));
    }
    tr.track(added || removed >= 0);
}

/// Nav Agent (3D_E-1843), with undo.
void InspectorPanel::drawNavAgent(Entity& entity)
{
    auto* agent = entity.getComponent<NavAgentComponent>();
    if (!agent || !drawComponentHeader("Nav Agent"))
    {
        return;
    }
    using Body = NavWalkerBody;
    static SectionUndo<NavAgentComponent, NavAgentFields> s_undo;
    s_undo.begin(*agent);
    EditTracker tr;
    ImGui::PushID("NavAgent");
    tr.track(ImGui::DragFloat("Radius", &agent->radius, 0.01f, Body::MIN_RADIUS, Body::MAX_RADIUS,
                              "%.2f", ImGuiSliderFlags_AlwaysClamp));
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("Keeps people apart. How close it passes to walls is set\n"
                          "by the radius the navmesh was baked with.");
    }
    tr.track(ImGui::DragFloat("Height", &agent->height, 0.01f, Body::MIN_HEIGHT, Body::MAX_HEIGHT,
                              "%.2f", ImGuiSliderFlags_AlwaysClamp));
    tr.track(ImGui::DragFloat("Top speed (m/s)", &agent->maxSpeed, 0.05f, 0.0f, Body::MAX_SPEED,
                              "%.2f", ImGuiSliderFlags_AlwaysClamp));
    tr.track(ImGui::DragFloat("Acceleration (m/s2)", &agent->maxAcceleration, 0.1f, 0.0f,
                              Body::MAX_ACCELERATION, "%.1f", ImGuiSliderFlags_AlwaysClamp));
    editRounds(tr, *agent);
    tr.track(ImGui::DragFloat("Rests at each (s)", &agent->restSeconds, 0.1f, 0.0f,
                              NavAgentComponent::MAX_REST, "%.1f", ImGuiSliderFlags_AlwaysClamp));
    ImGui::PopID();
    s_undo.end(tr, *agent, entity.getId(), m_commandHistory, m_currentScene,
               "Change Nav Agent property");
    if (!entity.hasComponent<MotionMatchingComponent>())
    {
        drawProblem("Will not walk: it needs a Motion Matching component as well.");
    }
    ImGui::Spacing();
}

/// Says what a person lacks to show what is in its mind.
static void drawWhatAMindLacks(const Entity& entity)
{
    if (!entity.hasComponent<NavAgentComponent>())
    {
        drawProblem("Notices and remembers, but cannot walk: it needs a Nav Agent component"
                    " as well.");
    }
    if (!entity.hasComponent<MotionMatchingComponent>())
    {
        drawProblem("Cannot walk or turn: it needs a Motion Matching component as well.");
    }
    const auto* ik = entity.getComponent<IKComponent>();
    if (!ik || ik->mode != IKComponent::Mode::LOOK_AT)
    {
        ImGui::TextWrapped("Does not turn its head: that takes an IK component in"
                           " Look-at mode.");
    }
}

/// Mind (3D_E-1843), with undo.
void InspectorPanel::drawMind(Entity& entity)
{
    auto* mind = entity.getComponent<MindComponent>();
    if (!mind || !drawComponentHeader("Mind"))
    {
        return;
    }
    static constexpr const char* ORDINARY = "(ordinary)";
    static const std::vector<Personality> NONE;
    const std::vector<Personality>& kinds = m_people ? m_people->getPersonalities() : NONE;
    const bool isKnown =
        mind->personality.empty()
        || std::any_of(kinds.begin(), kinds.end(), [mind](const Personality& kind)
                       { return kind.name == mind->personality; });

    static SectionUndo<MindComponent, MindFields> s_undo;
    s_undo.begin(*mind);
    EditTracker tr;
    ImGui::PushID("Mind");
    const std::string shown = mind->personality.empty() ? ORDINARY : mind->personality;
    if (ImGui::BeginCombo("Personality", shown.c_str()))
    {
        // -1 is the ordinary person, who has no name.
        for (int i = -1; i < static_cast<int>(kinds.size()); ++i)
        {
            const std::string name = i < 0 ? std::string() : kinds[static_cast<size_t>(i)].name;
            ImGui::PushID(i);
            const bool picked =
                ImGui::Selectable(i < 0 ? ORDINARY : name.c_str(), name == mind->personality);
            tr.track(picked);
            ImGui::PopID();
            if (picked)
            {
                mind->personality = name;
            }
        }
        ImGui::EndCombo();
    }
    ImGui::PopID();
    s_undo.end(tr, *mind, entity.getId(), m_commandHistory, m_currentScene, "Change personality");
    if (!isKnown)
    {
        drawProblem("people.json has no such personality: acts as an ordinary person.");
    }
    drawWhatAMindLacks(entity);
    ImGui::Spacing();
}

/// Dismemberable (3D_E-1254), with undo.
void InspectorPanel::drawDismemberable(Entity& entity)
{
    auto* dismemberable = entity.getComponent<DismemberableComponent>();
    if (!dismemberable || !drawComponentHeader("Dismemberable"))
    {
        return;
    }
    static SectionUndo<DismemberableComponent, DismemberableFields> s_undo;
    s_undo.begin(*dismemberable);
    EditTracker tr;
    tr.track(ImGui::DragFloat("Toughness", &dismemberable->toughness, 0.05f,
                              DismemberableComponent::MIN_TOUGHNESS,
                              DismemberableComponent::MAX_TOUGHNESS, "%.2f",
                              ImGuiSliderFlags_AlwaysClamp));
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("At 1, hits that add up to 40 N s take a hand off,\n"
                          "and 120 N s the head. At 2 they need twice that.");
    }
    tr.track(ImGui::DragFloat("Weakest hit (N s)", &dismemberable->minimumImpulse, 1.0f, 0.0f,
                              DismemberableComponent::MAX_IMPULSE, "%.1f",
                              ImGuiSliderFlags_AlwaysClamp));
    if (ImGui::IsItemHovered())
    {
        ImGui::SetTooltip("Hits weaker than this do no harm: mass times speed.");
    }
    tr.track(ImGui::DragFloat("Limbs last (s)", &dismemberable->limbLifetime, 0.1f,
                              DismemberableComponent::MIN_LIFETIME,
                              DismemberableComponent::MAX_LIFETIME, "%.1f",
                              ImGuiSliderFlags_AlwaysClamp));
    drawInsideMaterial(tr, dismemberable->insideMaterial);
    s_undo.end(tr, *dismemberable, entity.getId(), m_commandHistory, m_currentScene,
               "Change Dismemberable property");
    if (const char* problem = dismemberable->problem())
    {
        drawProblem(problem);
    }
    ImGui::Spacing();
}

void InspectorPanel::drawIK(Entity& entity)
{
    auto* ik = entity.getComponent<IKComponent>();
    if (!ik || !drawComponentHeader("IK"))
    {
        return;
    }
    static SectionUndo<IKComponent, IKFields> s_undo;
    s_undo.begin(*ik);
    EditTracker tr;
    int mode = static_cast<int>(ik->mode);
    static const char* kModes[] = {"Two-bone", "Look-at"};
    static_assert(static_cast<int>(IKComponent::Mode::LOOK_AT) + 1 == IM_ARRAYSIZE(kModes),
                  "kModes must list every IKComponent::Mode");
    tr.track(ImGui::Combo("Mode", &mode, kModes, IM_ARRAYSIZE(kModes)));
    ik->mode = static_cast<IKComponent::Mode>(mode);
    const auto text = [&tr](const char* label, std::string& value)
    {
        char buf[128];
        std::strncpy(buf, value.c_str(), sizeof(buf) - 1);
        buf[sizeof(buf) - 1] = '\0';
        const bool changed = ImGui::InputText(label, buf, sizeof(buf));
        tr.track(changed);
        if (changed)
        {
            value = buf;
        }
    };
    text("Start joint", ik->startJoint);
    if (ik->mode == IKComponent::Mode::TWO_BONE)
    {
        text("Mid joint", ik->midJoint);
        text("End joint", ik->endJoint);
        tr.track(ImGui::DragFloat3("Pole vector", &ik->poleVector.x, 0.01f));
    }
    else
    {
        tr.track(ImGui::DragFloat("Max angle", &ik->maxAngleDeg, 1.0f, 1.0f,
                                  ComponentLimits::MAX_IK_ANGLE, "%.3f",
                                  ImGuiSliderFlags_AlwaysClamp));
    }
    int target = static_cast<int>(ik->targetEntityId);
    const bool targetChanged =
        ImGui::InputInt("Target entity ID (0 = fixed point, -1 = missing)", &target);
    tr.track(targetChanged);
    if (targetChanged)
    {
        ik->targetEntityId = static_cast<uint32_t>(std::max(target, 0));
    }
    if (ik->targetEntityId == 0)
    {
        tr.track(ImGui::DragFloat3("Target position", &ik->targetPosition.x, 0.05f));
    }
    tr.track(ImGui::SliderFloat("Weight", &ik->weight, 0.0f, 1.0f, "%.3f",
                                ImGuiSliderFlags_AlwaysClamp));
    s_undo.end(tr, *ik, entity.getId(), m_commandHistory, m_currentScene, "Change IK property");
    ImGui::TextDisabled("Needs a SkeletonAnimator on this entity");
    ImGui::Spacing();
}

namespace
{

/// Gives @a animator the model at @a path. It keeps its clip and settings when
/// the new model has a clip of that name, and else plays the first one.
void changeAnimatorModel(SkeletonAnimator& animator, const std::string& path,
                         ResourceManager* resources)
{
    const AnimatorPlayback playback = animator.getPlayback();
    const auto model = (path.empty() || !resources) ? nullptr : resources->loadModel(path);
    if (!model)
    {
        animator.setModel(path, nullptr, {});
        animator.setPlayback(playback);
        return;
    }
    animator.setModel(model->m_assetPath, model->m_skeleton, model->m_animationClips);
    animator.setPlayback(playback);
    if (animator.getActiveClipIndex() < 0 && animator.getClipCount() > 0)
    {
        animator.playIndex(0);
        animator.applyPose();
    }
}

/// Why the animator moves nothing, or null when it can.
const char* skeletonAnimatorProblem(const SkeletonAnimator& animator)
{
    if (animator.getModelPath().empty())
    {
        return animator.getSkeleton() ? nullptr
            : "Type the path of an animated model, from the asset folder: models/CesiumMan.glb";
    }
    if (!PathSandbox::isSafeRelativeAsset(animator.getModelPath()))
    {
        return "This model is outside the asset folder, so a saved scene cannot load it. "
               "Copy it into the asset folder.";
    }
    if (animator.getClipCount() == 0)
    {
        return animator.getSkeleton() ? "This model has no animation clips."
                                      : "This model could not be loaded, or nothing in it is animated.";
    }
    return nullptr;
}

/// Root motion: what becomes of the walk a clip gives its root joint, and which
/// joint that is.
/// @param edited Called after each widget with whether it changed @a playback.
template <typename Edited>
void editRootMotion(AnimatorPlayback& playback, const Skeleton* skeleton, const Edited& edited)
{
    static const char* kRootMotion[] = {"Ignore", "Hand to game code"};
    static_assert(static_cast<int>(RootMotionMode::APPLY_TO_TRANSFORM) + 1
                      == IM_ARRAYSIZE(kRootMotion),
                  "kRootMotion must list every RootMotionMode");
    int mode = static_cast<int>(playback.rootMotionMode);
    edited(ImGui::Combo("Root motion", &mode, kRootMotion, IM_ARRAYSIZE(kRootMotion)));
    playback.rootMotionMode = static_cast<RootMotionMode>(mode);
    if (!skeleton || playback.rootMotionMode == RootMotionMode::IGNORE)
    {
        return;
    }
    const auto& joints = skeleton->m_joints;
    const auto bone = static_cast<size_t>(playback.rootMotionBone);
    if (!ImGui::BeginCombo("Root joint", bone < joints.size() ? joints[bone].name.c_str() : ""))
    {
        return;
    }
    for (size_t i = 0; i < joints.size(); ++i)
    {
        ImGui::PushID(static_cast<int>(i));
        const bool picked = ImGui::Selectable(joints[i].name.c_str(), i == bone);
        edited(picked);
        if (picked)
        {
            playback.rootMotionBone = static_cast<int>(i);
        }
        ImGui::PopID();
    }
    ImGui::EndCombo();
}

} // namespace

void InspectorPanel::drawSkeletonAnimator(Entity& entity)
{
    auto* animator = entity.getComponent<SkeletonAnimator>();
    if (!animator || !drawComponentHeader("Skeleton Animator"))
    {
        return;
    }
    static SectionUndo<SkeletonAnimator, SkeletonAnimatorFields> s_undo;
    s_undo.begin(*animator);
    EditTracker tr;
    // ImGui keeps the text of the field being typed in by the field's id: with
    // one id for all, it would hand that text to the entity selected next.
    ImGui::PushID(static_cast<int>(entity.getId()));

    // The model loads when the field is left, not at every letter typed.
    static std::string s_typedPath;
    static uint32_t s_typingFor = 0;  // the entity whose path is being typed
    static int s_typedFrame = 0;      // when a path field was last drawn
    if (s_typingFor != entity.getId() || s_typedFrame + 1 != ImGui::GetFrameCount())
    {
        s_typingFor = 0;  // another entity was selected meanwhile: drop the text
    }
    s_typedFrame = ImGui::GetFrameCount();
    char path[512];
    std::snprintf(path, sizeof(path), "%s",
                  s_typingFor == entity.getId() ? s_typedPath.c_str()
                                                : animator->getModelPath().c_str());
    const bool pathTyped = ImGui::InputText("Model file", path, sizeof(path));
    tr.track(pathTyped);
    if (pathTyped)
    {
        s_typedPath = path;
        s_typingFor = entity.getId();
    }
    if (ImGui::IsItemDeactivated() && s_typingFor == entity.getId())
    {
        s_typingFor = 0;
        if (s_typedPath != animator->getModelPath())
        {
            changeAnimatorModel(*animator, s_typedPath, m_resourceManager);
        }
    }

    AnimatorPlayback playback = animator->getPlayback();
    bool playbackChanged = false;
    const bool clipMissing = !playback.clip.empty() && animator->getActiveClipIndex() < 0;
    const std::string shownClip = playback.clip.empty() ? "None"
        : playback.clip + (clipMissing ? " (not in this model)" : "");
    if (ImGui::BeginCombo("Clip", shownClip.c_str()))
    {
        // -1 is "None".
        for (int i = -1; i < animator->getClipCount(); ++i)
        {
            ImGui::PushID(i);
            const std::string name = i < 0 ? std::string() : animator->getClip(i)->getName();
            const bool picked = ImGui::Selectable(i < 0 ? "None" : name.c_str(),
                                                  i == playback.clipIndex);
            tr.track(picked);
            if (picked)
            {
                playback.clip = name;
                playback.clipIndex = i;
                playback.time = 0.0f;
                playback.playing = i >= 0;
                playback.paused = false;
                playbackChanged = true;
            }
            ImGui::PopID();
        }
        ImGui::EndCombo();
    }
    const auto edited = [&tr, &playbackChanged](bool changed)
    {
        tr.track(changed);
        playbackChanged = playbackChanged || changed;
    };
    if (!playback.clip.empty())
    {
        edited(ImGui::Checkbox("Plays##animator", &playback.playing));
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("The clip runs while the scene plays. In Edit mode the model\n"
                              "holds the clip's first pose.");
        }
        edited(ImGui::Checkbox("Loop##animator", &playback.looping));
        edited(ImGui::DragFloat("Speed##animator", &playback.speed, 0.01f, -10.0f, 10.0f, "%.2f",
                                ImGuiSliderFlags_AlwaysClamp));
    }
    editRootMotion(playback, animator->getSkeleton().get(), edited);
    if (playbackChanged)
    {
        animator->setPlayback(playback);
    }
    s_undo.end(tr, *animator, entity.getId(), m_commandHistory, m_currentScene,
               "Change Skeleton Animator property");
    ImGui::PopID();

    if (const char* problem = skeletonAnimatorProblem(*animator))
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.6f, 0.0f, 1.0f));
        ImGui::TextWrapped("%s", problem);
        ImGui::PopStyleColor();
    }
    ImGui::Spacing();
}

void InspectorPanel::drawFacialAnimation(Entity& entity)
{
    auto* face = entity.getComponent<FacialAnimationComponent>();
    if (!face || !drawComponentHeader("Facial Animation"))
    {
        return;
    }
    static SectionUndo<FacialAnimationComponent, FacialAnimationFields> s_undo;
    s_undo.begin(*face);
    EditTracker tr;

    if (ImGui::BeginCombo("Expression", emotionName(face->expression)))
    {
        for (int i = 0; i < static_cast<int>(Emotion::COUNT); ++i)
        {
            const Emotion option = static_cast<Emotion>(i);
            const bool picked = ImGui::Selectable(emotionName(option), option == face->expression);
            tr.track(picked);
            if (picked)
            {
                face->expression = option;
            }
        }
        ImGui::EndCombo();
    }
    tr.track(ImGui::SliderFloat("Strength##face", &face->intensity, 0.0f, 1.0f, "%.2f",
                                ImGuiSliderFlags_AlwaysClamp));
    tr.track(ImGui::DragFloat("Change takes (s)", &face->transitionSeconds, 0.01f, 0.0f, 10.0f,
                              "%.2f", ImGuiSliderFlags_AlwaysClamp));

    tr.track(ImGui::Checkbox("Blink", &face->blink));
    if (face->blink)
    {
        tr.track(ImGui::DragFloatRange2("Every (s)", &face->blinkMinSeconds, &face->blinkMaxSeconds,
                                        0.05f, FacialAnimationComponent::MIN_BLINK_WAIT, 60.0f,
                                        "%.1f", "%.1f", ImGuiSliderFlags_AlwaysClamp));
    }
    tr.track(ImGui::Checkbox("Small eye movements", &face->eyeJitter));

    const auto text = [&tr](const char* label, std::string& value)
    {
        char buf[128];
        std::snprintf(buf, sizeof(buf), "%s", value.c_str());
        const bool changed = ImGui::InputText(label, buf, sizeof(buf));
        tr.track(changed);
        if (changed)
        {
            value = buf;
        }
    };
    static const char* kGazeModes[] = {"Straight ahead", "The camera", "An entity"};
    static_assert(static_cast<int>(FacialAnimationComponent::GazeMode::ENTITY) + 1
                      == IM_ARRAYSIZE(kGazeModes),
                  "kGazeModes must list every GazeMode");
    int gaze = static_cast<int>(face->gaze);
    const bool gazeChanged = ImGui::Combo("Look at", &gaze, kGazeModes, IM_ARRAYSIZE(kGazeModes));
    tr.track(gazeChanged);
    if (gazeChanged)
    {
        face->gaze = static_cast<FacialAnimationComponent::GazeMode>(gaze);
    }
    if (face->gaze == FacialAnimationComponent::GazeMode::ENTITY)
    {
        text("Entity name", face->gazeTarget);
    }
    if (face->gaze != FacialAnimationComponent::GazeMode::AHEAD)
    {
        const bool eyesMoved = ImGui::DragFloat3("Eye position", &face->eyePosition.x, 0.005f);
        for (int axis = 0; axis < 3; ++axis)
        {
            limited(eyesMoved, face->eyePosition[axis], -ComponentLimits::MAX_EYE_DISTANCE,
                    ComponentLimits::MAX_EYE_DISTANCE);
        }
        tr.track(eyesMoved);
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("The point between the eyes, measured from this entity.\n"
                              "The model faces +Z.");
        }
        text("Head joint", face->headJoint);
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("The skeleton joint the head turns with.\n"
                              "Leave empty when the head does not move on its own.");
        }
    }
    s_undo.end(tr, *face, entity.getId(), m_commandHistory, m_currentScene,
               "Change Facial Animation property");

    if (!face->hasFace())
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.6f, 0.0f, 1.0f));
        ImGui::TextWrapped("No mesh with blend shapes here or below. Put this on a model "
                           "whose face has them (ARKit names, such as jawOpen).");
        ImGui::PopStyleColor();
    }
    ImGui::Spacing();
}

void InspectorPanel::drawLipSync(Entity& entity)
{
    auto* lips = entity.getComponent<LipSyncComponent>();
    if (!lips || !drawComponentHeader("Lip Sync"))
    {
        return;
    }
    static SectionUndo<LipSyncComponent, LipSyncFields> s_undo;
    s_undo.begin(*lips);
    EditTracker tr;

    static const char* kSources[] = {"A mouth-cue track", "The sound's loudness"};
    static_assert(static_cast<int>(LipSyncComponent::Source::LOUDNESS) + 1
                      == IM_ARRAYSIZE(kSources),
                  "kSources must list every LipSyncComponent::Source");
    int source = static_cast<int>(lips->source);
    const bool sourceChanged = ImGui::Combo("Follow", &source, kSources, IM_ARRAYSIZE(kSources));
    tr.track(sourceChanged);
    if (sourceChanged)
    {
        lips->source = static_cast<LipSyncComponent::Source>(source);
    }
    const bool hasSound = entity.hasComponent<AudioSourceComponent>();
    if (lips->source == LipSyncComponent::Source::TRACK)
    {
        char buf[512];
        std::snprintf(buf, sizeof(buf), "%s", lips->trackPath.c_str());
        const bool pathChanged = ImGui::InputText("Track Path", buf, sizeof(buf));
        tr.track(pathChanged);
        if (pathChanged)
        {
            lips->trackPath = buf;
        }
        if (ImGui::IsItemHovered())
        {
            ImGui::SetTooltip("A Rhubarb Lip Sync .json or .tsv file, from the asset folder.");
        }
        if (!hasSound)
        {
            tr.track(ImGui::Checkbox("Loop##lips", &lips->loop));
        }
    }
    tr.track(ImGui::SliderFloat("Strength##lips", &lips->strength, 0.0f, 1.0f, "%.2f",
                                ImGuiSliderFlags_AlwaysClamp));
    tr.track(ImGui::SliderFloat("Crispness", &lips->smoothing, LipSyncComponent::MIN_SMOOTHING,
                                1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp));
    s_undo.end(tr, *lips, entity.getId(), m_commandHistory, m_currentScene,
               "Change Lip Sync property");

    if (!entity.hasComponent<FacialAnimationComponent>())
    {
        ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.6f, 0.0f, 1.0f));
        ImGui::TextWrapped("Add a FacialAnimation component too: it holds the mouth this moves.");
        ImGui::PopStyleColor();
    }
    else if (hasSound)
    {
        ImGui::TextWrapped("Follows this entity's Audio Source. A sound that a script node plays "
                           "does not move the mouth.");
    }
    else if (lips->source == LipSyncComponent::Source::LOUDNESS)
    {
        ImGui::TextDisabled("Needs an Audio Source on this entity");
    }
    ImGui::Spacing();
}

void InspectorPanel::drawAnimationStateMachine(Entity& entity)
{
    auto* sm = entity.getComponent<AnimationStateMachineComponent>();
    if (!sm || !drawComponentHeader("Animation State Machine"))
    {
        return;
    }
    static SectionUndo<AnimationStateMachineComponent, StateMachineFields> s_undo;
    s_undo.begin(*sm);
    EditTracker tr;
    for (size_t i = 0; i < sm->states.size(); ++i)
    {
        ImGui::PushID(static_cast<int>(i));
        AnimState& s = sm->states[i];
        char buf[64];
        std::strncpy(buf, s.name.c_str(), sizeof(buf) - 1);
        buf[sizeof(buf) - 1] = '\0';
        const bool nameChanged = ImGui::InputText("State", buf, sizeof(buf));
        tr.track(nameChanged);
        if (nameChanged)
        {
            s.name = buf;
        }
        tr.track(ImGui::InputInt("Clip index", &s.clipIndex));
        tr.track(limited(ImGui::DragFloat("Speed", &s.playbackSpeed, 0.01f, 0.0f, 10.0f),
                         s.playbackSpeed, 0.0f, ComponentLimits::MAX_STATE_SPEED));
        tr.track(ImGui::Checkbox("Loop", &s.loop));
        ImGui::PopID();
    }
    ImGui::BeginDisabled(sm->states.size() >= ComponentLimits::MAX_ANIM_STATES);
    const bool addState = ImGui::Button("Add state");
    tr.track(addState);
    ImGui::EndDisabled();
    if (addState)
    {
        AnimState s;
        s.name = "State " + std::to_string(sm->states.size());
        s.clipIndex = static_cast<int>(sm->states.size());
        sm->states.push_back(s);
        if (sm->states.size() > 1)
        {
            AnimTransition t;
            t.fromState = static_cast<int>(sm->states.size()) - 2;
            t.toState = static_cast<int>(sm->states.size()) - 1;
            t.exitTime = 1.0f;  // plays each clip through, then moves on
            sm->transitions.push_back(t);
        }
    }
    if (tr.changed)
    {
        sm->rebuild();
    }
    s_undo.end(tr, *sm, entity.getId(), m_commandHistory, m_currentScene,
               "Change Animation State Machine");
    ImGui::TextDisabled("%s", sm->machine().isRunning()
        ? ("Playing: " + sm->machine().getCurrentStateName()).c_str()
        : "Needs a SkeletonAnimator on this entity");
    ImGui::Spacing();
}

} // namespace Vestige
