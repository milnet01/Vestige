// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_inspector_typed_limits.cpp
/// @brief 3D_E-1585 — a value typed into a water or particle field stops at the
///        field's limits, as a dragged one does. Ctrl+click on a slider or
///        drag field turns it into a text box that took any number; five
///        waves then read past the end of the wave list. 3D_E-1089 — whatever
///        is typed, the saved scene loads without a warning.

#include "imgui_panel_helpers.h"

#include "editor/command_history.h"
#include "editor/panels/inspector_panel.h"
#include "editor/selection.h"
#include "audio/audio_source_component.h"
#include "animation/animation_state_machine_component.h"
#include "animation/facial_animation_component.h"
#include "animation/ik_component.h"
#include "animation/motion_matching_component.h"
#include "navigation/nav_agent_component.h"
#include "physics/joint_component.h"
#include "physics/rigid_body.h"
#include "renderer/light_utils.h"
#include "renderer/material.h"
#include "resource/resource_manager.h"
#include "scene/camera_component.h"
#include "scene/entity.h"
#include "scene/light_component.h"
#include "scene/mesh_renderer.h"
#include "scene/particle_emitter.h"
#include "scene/scene.h"
#include "scene/water_surface.h"
#include "utils/component_serializer_registry.h"
#include "utils/entity_serializer.h"
#include "utils/json_field.h"

#include <gtest/gtest.h>
#include <imgui.h>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <functional>
#include <string>
#include <vector>

using namespace Vestige;

namespace
{

class InspectorTypedLimits : public ::testing::Test
{
protected:
    void SetUp() override
    {
        m_entity = m_scene.createEntity("Host");
        m_selection.select(m_entity->getId());
        m_panel.setCommandHistory(&m_history);
    }

    void type(ImGuiID field, const char* text)
    {
        ASSERT_TRUE(m_driver.type(field, text)) << "field not found";
    }

    static ImGuiID item(const char* label) { return Vestige::Test::PanelDriver::idIn("inspector", label); }

    Scene m_scene{"Limits"};
    Selection m_selection;
    CommandHistory m_history;
    InspectorPanel m_panel;
    Entity* m_entity = nullptr;
    Vestige::Test::PanelDriver m_driver{[this]()
                               {
                                   ImGui::Begin("inspector");
                                   m_panel.draw(&m_scene, m_selection);
                                   ImGui::End();
                               },
                               ImVec2(400.0f, 1400.0f)};
};

TEST_F(InspectorTypedLimits, WaveCount_1585)
{
    WaterSurfaceConfig& config = m_entity->addComponent<WaterSurfaceComponent>()->getConfig();
    m_driver.frames(2);
    type(item("Wave Count"), "5");
    EXPECT_EQ(config.numWaves, WaterSurfaceConfig::MAX_WAVES);
    type(item("Wave Count"), "-3");
    EXPECT_EQ(config.numWaves, 0);
}

TEST_F(InspectorTypedLimits, WaterGridResolution_1585)
{
    WaterSurfaceConfig& config = m_entity->addComponent<WaterSurfaceComponent>()->getConfig();
    m_driver.frames(2);
    type(item("Grid Resolution"), "100000");
    EXPECT_EQ(config.gridResolution, 256);
}

TEST_F(InspectorTypedLimits, ParticleCountAndRate_1585)
{
    ParticleEmitterConfig& config = m_entity->addComponent<ParticleEmitterComponent>()->getConfig();
    m_driver.frames(2);
    const ImGuiID emission = item("Emission");
    type(ImHashStr("Max Particles", 0, emission), "2000000000");
    EXPECT_EQ(config.maxParticles, ParticleEmitterConfig::MAX_PARTICLES);
    type(ImHashStr("Max Particles", 0, emission), "-5");
    EXPECT_EQ(config.maxParticles, 1);
    type(ImHashStr("Rate", 0, emission), "-20");
    EXPECT_FLOAT_EQ(config.emissionRate, 0.0f);
}

TEST_F(InspectorTypedLimits, LightRange_1773)
{
    const PointLight& light = m_entity->addComponent<PointLightComponent>()->light;
    m_driver.frames(2);
    type(item("Range"), "5000");
    EXPECT_FLOAT_EQ(light.range, 5000.0f);
    EXPECT_FLOAT_EQ(calculateLightRange(light.constant, light.linear, light.quadratic), 5000.0f);
    type(item("Range"), "-5");
    EXPECT_FLOAT_EQ(light.range, LIGHT_RANGE_MIN);
}

TEST_F(InspectorTypedLimits, LightFalloffReachesThatOfTheShortestRange_1835)
{
    const PointLight& light = m_entity->addComponent<PointLightComponent>()->light;
    m_driver.frames(2);
    ASSERT_TRUE(m_driver.click(item("Advanced Attenuation")));
    const ImGuiID advanced = item("Advanced Attenuation");
    type(ImHashStr("Linear", 0, advanced), "4.5");
    type(ImHashStr("Quadratic", 0, advanced), "75");
    EXPECT_FLOAT_EQ(light.linear, 4.5f);
    EXPECT_FLOAT_EQ(light.quadratic, 75.0f);
    EXPECT_NEAR(light.range, 1.0f, 1.0e-3f);
    // A light always has a range.
    for (const char* label : {"Constant", "Linear", "Quadratic"})
    {
        type(ImHashStr(label, 0, advanced), "1e30");
        EXPECT_GT(light.range, 0.0f) << label;
    }
}

TEST_F(InspectorTypedLimits, TheSpatialBoxAndGroupAreTwoControls_1835)
{
    const auto* sound = m_entity->addComponent<AudioSourceComponent>();
    m_driver.frames(2);
    ASSERT_TRUE(sound->spatial);
    ASSERT_TRUE(m_driver.click(item("Spatial##settings"))) << "the group has no id of its own";
    EXPECT_TRUE(sound->spatial);
    ASSERT_TRUE(m_driver.click(item("Spatial")));
    EXPECT_FALSE(sound->spatial);
}

TEST_F(InspectorTypedLimits, UvScaleReachesTheMaterialsLimit_1773)
{
    const auto material = std::make_shared<Material>();
    material->setType(MaterialType::PBR);
    m_entity->addComponent<MeshRenderer>()->setMaterial(material);
    m_driver.frames(2);
    const ImGuiID section = item("Material");
    ASSERT_TRUE(m_driver.click(ImHashStr("UV & Tiling", 0, section)));
    type(ImHashStr("UV Scale", 0, section), "80");
    EXPECT_FLOAT_EQ(material->getUvScale(), 80.0f);
}

TEST_F(InspectorTypedLimits, ALongHearingDistanceIsNotCut_1773)
{
    const auto* sound = m_entity->addComponent<AudioSourceComponent>();
    m_driver.frames(2);
    type(ImHashStr("Max Distance", 0, item("Spatial##settings")), "8000");
    EXPECT_FLOAT_EQ(sound->maxDistance, 8000.0f);
}

/// One component the user edits: a field is the labels that lead to it, and
/// "$1" in them stands for the number 1.
struct EditedComponent
{
    const char* name;
    std::function<void(Entity&)> prepare;
    std::vector<std::vector<std::string>> fields;
};

std::vector<EditedComponent> editedComponents()
{
    const auto asIs = [](Entity&) {};
    const auto shape = [](CollisionShapeType type)
    {
        return [type](Entity& e) { e.getComponent<RigidBody>()->shapeType = type; };
    };
    const auto joint = [](ConstraintType type)
    {
        return [type](Entity& e) { e.getComponent<JointComponent>()->type = type; };
    };
    const auto emitter = [](ParticleEmitterConfig::Shape type)
    {
        return [type](Entity& e)
        { e.getComponent<ParticleEmitterComponent>()->getConfig().shape = type; };
    };
    const std::vector<std::vector<std::string>> jointFields = {
        {"Limit min (0 or less)"}, {"Limit max (0 or more)"}, {"Break force (N, 0 = never)"}};
    return {
        {"Camera", asIs, {{"FOV"}, {"Near Plane"}, {"Far Plane (Cull)"}}},
        {"Camera", [](Entity& e)
         { e.getComponent<CameraComponent>()->projectionType = ProjectionType::ORTHOGRAPHIC; },
         {{"Ortho Size"}}},
        {"RigidBody", [](Entity& e)
         { e.getComponent<RigidBody>()->motionType = BodyMotionType::DYNAMIC; },
         {{"Half Extents", "$0", ""}, {"Half Extents", "$1", ""}, {"Half Extents", "$2", ""},
          {"Mass"}, {"Friction"}, {"Restitution"}}},
        {"RigidBody", shape(CollisionShapeType::SPHERE), {{"Radius"}}},
        {"RigidBody", shape(CollisionShapeType::CAPSULE), {{"Radius##cap"}, {"Half Height"}}},
        {"PressurePlate", asIs, {{"Detection Radius"}, {"Detection Height"}, {"Query Interval"}}},
        {"Joint", joint(ConstraintType::HINGE), jointFields},
        {"Joint", joint(ConstraintType::SLIDER), jointFields},
        {"Joint", joint(ConstraintType::DISTANCE), jointFields},
        {"Joint", [](Entity& e) { e.getComponent<JointComponent>()->axis = glm::vec3(0.0f); }, {}},
        {"IK", asIs, {{"Weight"}}},
        {"IK", [](Entity& e)
         { e.getComponent<IKComponent>()->mode = IKComponent::Mode::LOOK_AT; },
         {{"Max angle"}}},
        {"Breakable", asIs, {{"Hit to break (N s)"}, {"Pieces"}, {"Pieces last (s)"},
                             {"Density (kg/m3)"}}},
        {"Ragdoll", asIs, {{"Hit to fall (N s)"}, {"Body mass (kg)"}, {"Stiffness"},
                           {"Lies still for (s)"}, {"Gets up in (s)"}}},
        {"Dismemberable", asIs, {{"Toughness"}, {"Weakest hit (N s)"}, {"Limbs last (s)"}}},
        {"MotionMatching", [](Entity& e)
         { e.getComponent<MotionMatchingComponent>()->route.resize(1); },
         {{"MotionMatching", "$0", "Left, ahead", "$0", ""}, {"MotionMatching", "$0", "Speed (m/s)"}}},
        {"NavAgent", [](Entity& e) { e.getComponent<NavAgentComponent>()->rounds.resize(1); },
         {{"NavAgent", "Radius"}, {"NavAgent", "Height"}, {"NavAgent", "Top speed (m/s)"},
          {"NavAgent", "Acceleration (m/s2)"}, {"NavAgent", "Rests at each (s)"},
          {"NavAgent", "$0", "Place", "$1", ""}}},
        {"Mind", asIs, {}},
        {"Interactable", asIs, {{"Max Grab Mass"}, {"Throw Impulse"}, {"Grab Distance"},
                                {"Hold Distance"}, {"Hold Stiffness"}, {"Hold Damping"}}},
        {"Freezable", asIs, {{"Freeze Duration"}, {"Time Scale"}}},
        {"Tween", asIs, {{"Change", "$0", ""}, {"Tween Duration"}}},
        {"AnimationStateMachine", [](Entity& e)
         { e.getComponent<AnimationStateMachineComponent>()->states.resize(1); },
         {{"$0", "Speed"}}},
        {"FacialAnimation", [](Entity& e)
         {
             e.getComponent<FacialAnimationComponent>()->gaze =
                 FacialAnimationComponent::GazeMode::CAMERA;
         },
         {{"Strength##face"}, {"Change takes (s)"}, {"Every (s)", "##min"}, {"Every (s)", "##max"},
          {"Eye position", "$0", ""}, {"Eye position", "$2", ""}}},
        {"LipSync", asIs, {{"Strength##lips"}, {"Crispness"}}},
        {"ParticleEmitter", emitter(ParticleEmitterConfig::Shape::CONE),
         {{"Emission", "Rate"}, {"Emission", "Max Particles"}, {"Shape", "Radius"},
          {"Shape", "Cone Angle"}}},
        {"ParticleEmitter", emitter(ParticleEmitterConfig::Shape::BOX),
         {{"Shape", "Box Size", "$1", ""}}},
        {"WaterSurface", asIs, {{"Wave Count"}, {"Grid Resolution"}, {"Width"}, {"Depth"}}},
    };
}

// The widest a user can make each field is what the loader accepts: a scene the
// editor wrote loads as it was, with nothing to report.
TEST(InspectorTypedValues, TheWidestOnesLoadAsTheyWereSaved_1089)
{
    EntitySerializer::ensureBuiltinsRegistered();
    ResourceManager resources;
    for (const EditedComponent& edited : editedComponents())
    {
        Scene scene("Edited");
        Entity* entity = scene.createEntity("Host");
        const auto& entries = ComponentSerializerRegistry::instance().entries();
        const auto entry = std::find_if(entries.begin(), entries.end(), [&edited](const auto& known)
                                        { return known.typeName == edited.name; });
        ASSERT_NE(entry, entries.end()) << edited.name;
        entry->deserialize(nlohmann::json::object(), *entity, resources);
        edited.prepare(*entity);
        Selection selection;
        selection.select(entity->getId());
        InspectorPanel panel;
        Vestige::Test::PanelDriver driver{[&]()
                                 {
                                     ImGui::Begin("inspector");
                                     panel.draw(&scene, selection);
                                     ImGui::End();
                                 },
                                 ImVec2(400.0f, 1400.0f)};
        driver.frames(2);

        std::vector<bool> tookText(edited.fields.size(), false);
        for (const char* text : {"-1e30", "1e30"})
        {
            for (size_t i = 0; i < edited.fields.size(); ++i)
            {
                ImGuiID id = ImGui::FindWindowByName("inspector")->ID;
                for (const std::string& label : edited.fields[i])
                {
                    const int number = label[0] == '$' ? label[1] - '0' : 0;
                    id = label[0] == '$' ? ImHashData(&number, sizeof(number), id)
                                         : ImHashStr(label.c_str(), 0, id);
                }
                const auto before = EntitySerializer::serializeEntity(*entity, resources);
                driver.typeDirectly(id, text);
                tookText[i] = tookText[i]
                    || before != EntitySerializer::serializeEntity(*entity, resources);
            }
            const auto saved = EntitySerializer::serializeEntity(*entity, resources);
            Scene reopened("Reopened");
            const JsonField::Scope scope("the reopened scene");
            const Entity* loaded = EntitySerializer::deserializeEntity(saved, reopened, resources);
            ASSERT_NE(loaded, nullptr);
            EXPECT_EQ(scope.warnings(), 0) << edited.name << " after " << text;
            // An axis is loaded with length 1.
            if (!edited.fields.empty())
            {
                EXPECT_EQ(EntitySerializer::serializeEntity(*loaded, resources)["components"],
                          saved["components"])
                    << edited.name << " after " << text;
            }
        }
        for (size_t i = 0; i < edited.fields.size(); ++i)
        {
            EXPECT_TRUE(tookText[i]) << edited.name << ": nothing typed into "
                                     << edited.fields[i][0] << " reached the component";
        }
    }
}

} // namespace
