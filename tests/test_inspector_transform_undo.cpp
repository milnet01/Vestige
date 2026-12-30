// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_inspector_transform_undo.cpp
/// @brief 3D_E-0872 — the inspector's Transform section records undo like
///        every other section: a click that edits nothing leaves no open
///        entry behind. 3D_E-0874 lane 14: the Material section likewise
///        records nothing for a click that edits nothing.
///
/// Drives the real InspectorPanel headlessly. Widgets are found by hovering
/// a grid and asking ImGui which item is under the mouse, so no stray click
/// lands anywhere.
#include <gtest/gtest.h>

#include "animation/motion_matching_component.h"
#include "animation/skeleton_animator.h"
#include "editor/command_history.h"
#include "editor/panels/hierarchy_panel.h"
#include "editor/panels/inspector_panel.h"
#include "editor/selection.h"
#include "mind/mind_component.h"
#include "mind/people_library.h"
#include "navigation/nav_agent_component.h"
#include "physics/breakable_component.h"
#include "physics/dismemberable_component.h"
#include "physics/ragdoll_component.h"
#include "renderer/material.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "scene/pressure_plate_component.h"
#include "scene/interactable_component.h"
#include "scene/freezable_component.h"
#include "scene/scene.h"
#include "imgui_panel_helpers.h"
#include "skeleton_test_helpers.h"

#include <imgui.h>
#include <imgui_internal.h>
#include <nlohmann/json.hpp>

#include <optional>

namespace Vestige::Test
{

class InspectorTransformUndoTest : public ::testing::Test
{
protected:
    Scene m_scene{"Undo"};
    Selection m_selection;
    CommandHistory m_history;
    InspectorPanel m_panel;
    Entity* m_entity = nullptr;
    float m_windowHeight = 400.0f;  ///< Taller for a section far down the panel.

    void SetUp() override
    {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(640.0f, 480.0f);
        io.DeltaTime = 1.0f / 60.0f;
        io.ConfigInputTrickleEventQueue = false;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.Fonts->AddFontDefault();

        m_entity = m_scene.createEntity("Box");
        m_entity->transform.position = glm::vec3(3.0f, 4.0f, 5.0f);
        m_selection.select(m_entity->getId());
        m_panel.setCommandHistory(&m_history);
    }

    void TearDown() override { ImGui::DestroyContext(); }

    void frame()
    {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
        ImGui::SetNextWindowSize(ImVec2(400.0f, m_windowHeight));
        ImGui::Begin("inspector");
        m_panel.draw(&m_scene, m_selection);
        ImGui::End();
        ImGui::Render();
    }

    void idle(int frames)
    {
        for (int i = 0; i < frames; ++i) frame();
    }

    /// The ID drawVec3Control gives a widget in its row.
    static ImGuiID widgetId(const char* row, const char* widget)
    {
        ImGuiWindow* window = ImGui::FindWindowByName("inspector");
        const ImGuiID rowId = ImHashStr(row, 0, window->ID);
        return ImHashStr(widget, 0, rowId);
    }

    /// A point over the widget, found by hovering only.
    std::optional<ImVec2> locate(ImGuiID id)
    {
        for (float y = 2.0f; y < 300.0f; y += 3.0f)
        {
            for (float x = 2.0f; x < 398.0f; x += 4.0f)
            {
                ImGui::GetIO().AddMousePosEvent(x, y);
                frame();
                if (ImGui::GetHoveredID() == id) return ImVec2(x, y);
            }
        }
        return std::nullopt;
    }

    void click(ImVec2 at)
    {
        ImGui::GetIO().AddMousePosEvent(at.x, at.y);
        frame();
        ImGui::GetIO().AddMouseButtonEvent(0, true);
        frame();
        ImGui::GetIO().AddMouseButtonEvent(0, false);
        frame();
        idle(60);  // past the double-click window
    }
};

TEST_F(InspectorTransformUndoTest, ResetAfterAClickThatEditedNothingIsUndoable)
{
    frame();
    const auto field = locate(widgetId("Position", "##X"));
    const auto reset = locate(widgetId("Position", "X"));
    ASSERT_TRUE(field.has_value()) << "Position X field not found";
    ASSERT_TRUE(reset.has_value()) << "Position X reset button not found";

    click(*field);  // focus the field, change nothing
    ASSERT_FALSE(m_history.canUndo());
    ASSERT_FLOAT_EQ(m_entity->transform.position.x, 3.0f);

    click(*reset);  // X back to 0
    ASSERT_FLOAT_EQ(m_entity->transform.position.x, 0.0f);
    ASSERT_TRUE(m_history.canUndo()) << "reset was not recorded";

    m_history.undo();
    EXPECT_FLOAT_EQ(m_entity->transform.position.x, 3.0f);
    EXPECT_FALSE(m_history.canUndo()) << "more than one entry recorded";
}

TEST_F(InspectorTransformUndoTest, DragIsOneStepBackToTheStart)
{
    frame();
    const auto field = locate(widgetId("Position", "##X"));
    ASSERT_TRUE(field.has_value()) << "Position X field not found";

    ImGuiIO& io = ImGui::GetIO();
    io.AddMousePosEvent(field->x, field->y);
    frame();
    io.AddMouseButtonEvent(0, true);
    frame();
    for (int i = 1; i <= 10; ++i)
    {
        io.AddMousePosEvent(field->x + 5.0f * static_cast<float>(i), field->y);
        frame();
    }
    io.AddMouseButtonEvent(0, false);
    frame();
    frame();
    ASSERT_GT(m_entity->transform.position.x, 3.0f);

    m_history.undo();
    EXPECT_FLOAT_EQ(m_entity->transform.position.x, 3.0f);
    EXPECT_FALSE(m_history.canUndo()) << "the drag took more than one entry";
}

// The Material section records an undo step when a widget inside it is
// released. Clicking a slider without moving it released one too, so it left
// a step that changed nothing: the next Undo seemed to do nothing.
// 3D_E-1062: subsurface scattering (R3) had no editor control; the three
// material values it reads were only reachable from a hand-written JSON.
TEST_F(InspectorTransformUndoTest, MaterialPanelOffersSubsurfaceStrength)
{
    auto material = std::make_shared<Material>();
    material->setType(MaterialType::PBR);
    ASSERT_FLOAT_EQ(material->getSubsurfaceStrength(), 0.0f);
    m_entity->addComponent<MeshRenderer>(nullptr, material);
    ResourceManager resources;
    m_panel.setResourceManager(&resources);
    m_windowHeight = 1600.0f;
    ImGui::GetIO().DisplaySize = ImVec2(640.0f, m_windowHeight);

    frame();
    ImGuiWindow* window = ImGui::FindWindowByName("inspector");
    const ImGuiID id = ImHashStr("Subsurface Strength", 0, ImHashStr("Material", 0, window->ID));
    std::optional<ImVec2> slider;
    for (float y = 2.0f; y < m_windowHeight && !slider; y += 3.0f)
    {
        ImGui::GetIO().AddMousePosEvent(100.0f, y);
        frame();
        if (ImGui::GetHoveredID() == id) slider = ImVec2(100.0f, y);
    }
    ASSERT_TRUE(slider.has_value()) << "Subsurface Strength slider not found";

    click(*slider);
    EXPECT_GT(material->getSubsurfaceStrength(), 0.0f);
}

TEST_F(InspectorTransformUndoTest, MaterialClickThatEditedNothingRecordsNothing)
{
    auto material = std::make_shared<Material>();
    material->setType(MaterialType::PBR);
    material->setMetallic(0.25f);
    m_entity->addComponent<MeshRenderer>(nullptr, material);
    ResourceManager resources;  // what a material's saved form is read through
    m_panel.setResourceManager(&resources);
    m_windowHeight = 1600.0f;
    ImGui::GetIO().DisplaySize = ImVec2(640.0f, m_windowHeight);

    frame();
    ImGuiWindow* window = ImGui::FindWindowByName("inspector");
    const ImGuiID metallicId = ImHashStr("Metallic", 0, ImHashStr("Material", 0, window->ID));
    std::optional<ImVec2> slider;
    for (float y = 2.0f; y < m_windowHeight && !slider; y += 3.0f)
    {
        ImGui::GetIO().AddMousePosEvent(100.0f, y);
        frame();
        if (ImGui::GetHoveredID() == metallicId) slider = ImVec2(100.0f, y);
    }
    ASSERT_TRUE(slider.has_value()) << "Metallic slider not found";

    // Press and release on the spot. A slider jumps to the clicked value, so
    // first set the value to the one under the cursor, as a still click gives.
    ImGuiIO& io = ImGui::GetIO();
    io.AddMousePosEvent(slider->x, slider->y);
    io.AddMouseButtonEvent(0, true);
    frame();
    io.AddMouseButtonEvent(0, false);
    frame();
    idle(60);
    m_history.clear();
    const float before = material->getMetallic();

    io.AddMouseButtonEvent(0, true);
    frame();
    io.AddMouseButtonEvent(0, false);
    frame();
    idle(60);
    ASSERT_FLOAT_EQ(material->getMetallic(), before) << "the click moved the value";
    EXPECT_FALSE(m_history.canUndo()) << "a click that changed nothing was recorded";

    // A real change is still recorded.
    io.AddMousePosEvent(slider->x + 60.0f, slider->y);
    io.AddMouseButtonEvent(0, true);
    frame();
    io.AddMouseButtonEvent(0, false);
    frame();
    idle(60);
    ASSERT_NE(material->getMetallic(), before);
    EXPECT_TRUE(m_history.canUndo()) << "a real change was not recorded";
}

// 3D_E-0874 lane 14: "Clear Matrix Override" cleared the override straight
// away, outside the command history, so Undo could not bring back the
// imported matrix.
TEST_F(InspectorTransformUndoTest, ClearMatrixOverrideIsUndoable)
{
    const glm::mat4 imported = glm::translate(glm::mat4(1.0f), glm::vec3(7.0f, 8.0f, 9.0f));
    m_entity->transform.setLocalMatrix(imported);
    frame();
    ImGuiWindow* window = ImGui::FindWindowByName("inspector");
    const auto button = locate(ImHashStr("Clear Matrix Override", 0, window->ID));
    ASSERT_TRUE(button.has_value()) << "Clear Matrix Override button not found";

    click(*button);
    ASSERT_FALSE(m_entity->transform.hasMatrixOverride());
    ASSERT_TRUE(m_history.canUndo()) << "the clear was not recorded";

    m_history.undo();
    EXPECT_TRUE(m_entity->transform.hasMatrixOverride());
    EXPECT_EQ(m_entity->transform.getLocalMatrix(), imported);

    m_history.redo();
    EXPECT_FALSE(m_entity->transform.hasMatrixOverride());
}

// 3D_E-1242: Dear ImGui stores a typed number when its field loses the
// keyboard. A click on another entity in the hierarchy ends the typing and
// changes the selection, and the number must reach the entity it was typed for.
TEST(InspectorTypedNumber, StaysWithItsEntityWhenAnotherIsClicked_1242)
{
    Scene scene{"Typing"};
    Entity* typedFor = scene.createEntity("Typed for");
    Entity* clicked = scene.createEntity("Clicked");
    typedFor->transform.position.x = 3.0f;
    clicked->transform.position.x = 5.0f;
    Selection selection;
    selection.select(typedFor->getId());
    CommandHistory history;
    HierarchyPanel hierarchy;
    InspectorPanel inspector;
    inspector.setCommandHistory(&history);

    PanelDriver driver([&]()
    {
        // The editor's order: the hierarchy first, then the inspector.
        ImGui::SetNextWindowSize(ImVec2(500.0f, 200.0f));
        ImGui::Begin("hierarchy");
        hierarchy.draw(&scene, selection);
        ImGui::End();
        ImGui::SetNextWindowPos(ImVec2(0.0f, 200.0f));
        ImGui::SetNextWindowSize(ImVec2(500.0f, 600.0f));
        ImGui::Begin("inspector");
        inspector.draw(&scene, selection);
        ImGui::End();
    });
    driver.frames(2);

    const void* rowKey = reinterpret_cast<const void*>(static_cast<uintptr_t>(clicked->getId()));
    const auto row = driver.find(ImGui::FindWindowByName("hierarchy")->GetID(rowKey));
    ASSERT_TRUE(row.has_value()) << "the other entity's row was not found";
    const ImGuiID positionRow = PanelDriver::idIn("inspector", "Position");
    const auto field = driver.find(ImHashStr("##X", 0, positionRow));
    ASSERT_TRUE(field.has_value()) << "the Position X field was not found";

    ImGuiIO& io = ImGui::GetIO();
    io.AddKeyEvent(ImGuiMod_Ctrl, true);  // Ctrl+click turns the field into a text box
    io.AddMouseButtonEvent(0, true);
    driver.frames();
    io.AddMouseButtonEvent(0, false);
    io.AddKeyEvent(ImGuiMod_Ctrl, false);
    driver.frames(30);
    ASSERT_TRUE(io.WantTextInput) << "the field did not become a text box";
    io.AddInputCharactersUTF8("7");
    driver.frames(2);

    io.AddMousePosEvent(row->x, row->y);
    driver.frames();
    io.AddMouseButtonEvent(0, true);
    driver.frames();
    io.AddMouseButtonEvent(0, false);
    driver.frames(3);

    ASSERT_EQ(selection.getPrimaryId(), clicked->getId()) << "the click selected nothing";
    EXPECT_FLOAT_EQ(clicked->transform.position.x, 5.0f)
        << "the number went to the entity that was clicked";
    EXPECT_FLOAT_EQ(typedFor->transform.position.x, 7.0f) << "the typed number was lost";
    ASSERT_TRUE(history.canUndo()) << "the typed number was not recorded";
    history.undo();
    EXPECT_FLOAT_EQ(typedFor->transform.position.x, 3.0f);
}

// 3D_E-1076: sections that wrote straight to their component record undo
// too: a Pressure Plate drag and a Mesh Renderer checkbox are one step each.
class InspectorSectionUndoTest : public InspectorTransformUndoTest
{
protected:
    std::optional<ImVec2> locateAnywhere(ImGuiID id)
    {
        for (float y = 2.0f; y < m_windowHeight - 2.0f; y += 3.0f)
        {
            for (float x = 2.0f; x < 398.0f; x += 4.0f)
            {
                ImGui::GetIO().AddMousePosEvent(x, y);
                frame();
                if (ImGui::GetHoveredID() == id) return ImVec2(x, y);
            }
        }
        return std::nullopt;
    }

    static ImGuiID itemId(const char* label)
    {
        return ImGui::FindWindowByName("inspector")->GetID(label);
    }

    /// A widget of @a entity's Skeleton Animator section.
    static ImGuiID animatorItemId(const Entity& entity, const char* label)
    {
        ImGuiWindow* window = ImGui::FindWindowByName("inspector");
        return ImHashStr(label, 0, window->GetID(static_cast<int>(entity.getId())));
    }

    /// Replaces the text of the field at @a at, and goes on typing in it.
    void typeInto(ImVec2 at, const char* text)
    {
        click(at);
        ImGuiIO& io = ImGui::GetIO();
        io.AddKeyEvent(ImGuiMod_Ctrl, true);
        io.AddKeyEvent(ImGuiKey_A, true);
        frame();
        io.AddKeyEvent(ImGuiKey_A, false);
        io.AddKeyEvent(ImGuiMod_Ctrl, false);
        frame();
        io.AddInputCharactersUTF8(text);
        frame();
    }

    void pressEnter()
    {
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, true);
        frame();
        ImGui::GetIO().AddKeyEvent(ImGuiKey_Enter, false);
        idle(3);
    }
};

TEST_F(InspectorSectionUndoTest, PressurePlateDragIsOneUndoStep_1076)
{
    m_windowHeight = 470.0f;
    auto* plate = m_entity->addComponent<PressurePlateComponent>();
    const float radius = plate->detectionRadius;
    frame();
    const auto field = locateAnywhere(itemId("Detection Radius"));
    ASSERT_TRUE(field.has_value()) << "Detection Radius not found";

    ImGuiIO& io = ImGui::GetIO();
    io.AddMousePosEvent(field->x, field->y); frame();
    io.AddMouseButtonEvent(0, true); frame();
    for (int i = 1; i <= 10; ++i)
    {
        io.AddMousePosEvent(field->x + 4.0f * static_cast<float>(i), field->y);
        frame();
    }
    io.AddMouseButtonEvent(0, false); frame();
    idle(3);

    ASSERT_NE(plate->detectionRadius, radius) << "the drag did not change the radius";
    ASSERT_TRUE(m_history.canUndo()) << "the drag was not recorded";
    m_history.undo();
    EXPECT_FLOAT_EQ(plate->detectionRadius, radius);
    EXPECT_FALSE(m_history.canUndo()) << "more than one step recorded";
}

// 3D_E-1252, 3D_E-1253: both sections are drawn and record their edits.
TEST_F(InspectorSectionUndoTest, InteractableAndFreezableDragsAreUndoSteps)
{
    m_windowHeight = 470.0f;
    auto* interactable = m_entity->addComponent<InteractableComponent>();
    auto* freezable = m_entity->addComponent<FreezableComponent>();
    const auto checkDrag = [this](const char* label, const float& value)
    {
        const float before = value;
        frame();
        const auto field = locateAnywhere(itemId(label));
        ASSERT_TRUE(field.has_value()) << label << " not found";
        ImGuiIO& io = ImGui::GetIO();
        io.AddMousePosEvent(field->x, field->y); frame();
        io.AddMouseButtonEvent(0, true); frame();
        for (int i = 1; i <= 10; ++i)
        {
            io.AddMousePosEvent(field->x + 4.0f * static_cast<float>(i), field->y);
            frame();
        }
        io.AddMouseButtonEvent(0, false); frame();
        idle(3);
        ASSERT_NE(value, before) << label << ": the drag changed nothing";
        ASSERT_TRUE(m_history.canUndo()) << label << ": the drag was not recorded";
        m_history.undo();
        EXPECT_FLOAT_EQ(value, before) << label;
        EXPECT_FALSE(m_history.canUndo()) << label << ": more than one step recorded";
    };
    checkDrag("Throw Impulse", interactable->throwForce);
    checkDrag("Freeze Duration", freezable->duration);
}

TEST_F(InspectorSectionUndoTest, MeshRendererCheckboxIsUndoable_1076)
{
    m_windowHeight = 470.0f;
    auto* mr = m_entity->addComponent<MeshRenderer>();
    const bool casts = mr->castsShadow();
    frame();
    const auto box = locateAnywhere(itemId("Casts Shadow"));
    ASSERT_TRUE(box.has_value()) << "Casts Shadow not found";

    click(*box);
    ASSERT_NE(mr->castsShadow(), casts);
    ASSERT_TRUE(m_history.canUndo()) << "the checkbox was not recorded";
    m_history.undo();
    EXPECT_EQ(mr->castsShadow(), casts);
}

// 3D_E-1255: the Breakable section is there, and its edits can be undone.
TEST_F(InspectorSectionUndoTest, BreakableInsideMaterialIsUndoable_1255)
{
    m_windowHeight = 470.0f;
    auto* breakable = m_entity->addComponent<BreakableComponent>();
    frame();
    const auto box = locateAnywhere(itemId("Different material inside"));
    ASSERT_TRUE(box.has_value()) << "the Breakable section is not drawn";

    click(*box);
    ASSERT_NE(breakable->insideMaterial, nullptr);
    ASSERT_TRUE(m_history.canUndo()) << "the checkbox was not recorded";
    m_history.undo();
    EXPECT_EQ(breakable->insideMaterial, nullptr);
    EXPECT_FALSE(m_history.canUndo()) << "more than one step recorded";
}

TEST_F(InspectorSectionUndoTest, RagdollEditsAreUndoable_1251)
{
    m_windowHeight = 470.0f;
    auto* ragdoll = m_entity->addComponent<RagdollComponent>();
    frame();
    const auto box = locateAnywhere(itemId("Gets up by itself"));
    ASSERT_TRUE(box.has_value()) << "the Ragdoll section is not drawn";
    click(*box);
    ASSERT_FALSE(ragdoll->getsUp);
    ASSERT_TRUE(m_history.canUndo()) << "the checkbox was not recorded";
    m_history.undo();
    EXPECT_TRUE(ragdoll->getsUp);
    EXPECT_FALSE(m_history.canUndo()) << "more than one step recorded";
}

TEST_F(InspectorSectionUndoTest, MotionMatchingEditsAreUndoable_1248)
{
    m_windowHeight = 470.0f;
    auto* walker = m_entity->addComponent<MotionMatchingComponent>();
    frame();
    const auto idOf = [](const char* label)
    {
        return ImHashStr(label, 0, itemId("MotionMatching"));
    };
    const auto box = locateAnywhere(idOf("Start again after the last point"));
    ASSERT_TRUE(box.has_value()) << "the Motion Matching section is not drawn";
    click(*box);
    ASSERT_FALSE(walker->loopRoute);
    ASSERT_TRUE(m_history.canUndo()) << "the checkbox was not recorded";
    m_history.undo();
    EXPECT_TRUE(walker->loopRoute);
    ASSERT_FALSE(m_history.canUndo()) << "more than one step recorded";

    const auto add = locateAnywhere(idOf("Add point"));
    ASSERT_TRUE(add.has_value());
    click(*add);
    ASSERT_EQ(walker->route.size(), 1u);
    EXPECT_GT(walker->route[0].offset.y, 0.5f);
    m_history.undo();
    EXPECT_TRUE(walker->route.empty());
    EXPECT_FALSE(m_history.canUndo()) << "more than one step recorded";
}

TEST_F(InspectorSectionUndoTest, NavAgentRoundsAreUndoable_1843)
{
    m_windowHeight = 470.0f;
    auto* agent = m_entity->addComponent<NavAgentComponent>();
    frame();
    const auto idOf = [this](const char* label)
    {
        return ImHashStr(label, 0, itemId("NavAgent"));
    };
    const auto add = locateAnywhere(idOf("Add place"));
    ASSERT_TRUE(add.has_value()) << "the Nav Agent section is not drawn";
    click(*add);
    ASSERT_EQ(agent->rounds.size(), 1u);
    EXPECT_NE(agent->rounds[0], m_entity->getWorldPosition());
    ASSERT_TRUE(m_history.canUndo()) << "the button was not recorded";
    m_history.undo();
    EXPECT_TRUE(agent->rounds.empty());
    EXPECT_FALSE(m_history.canUndo()) << "more than one step recorded";
}

TEST_F(InspectorSectionUndoTest, APersonalityIsPickedFromTheListAndUndoable_1843)
{
    m_windowHeight = 470.0f;
    PeopleLibrary people;
    ASSERT_TRUE(people.loadFromJson(nlohmann::json::parse(
        R"({"personalities": [{"name": "timid"}, {"name": "proud"}]})")));
    m_panel.setPeople(&people);
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;  // as in the editor
    auto* mind = m_entity->addComponent<MindComponent>();
    frame();
    const ImGuiID combo = ImHashStr("Personality", 0, itemId("Mind"));
    const auto place = locateAnywhere(combo);
    ASSERT_TRUE(place.has_value()) << "the Mind section is not drawn";
    click(*place);
    // The entry below "(ordinary)", by keyboard.
    for (const ImGuiKey key : {ImGuiKey_DownArrow, ImGuiKey_Enter})
    {
        ImGui::GetIO().AddKeyEvent(key, true);
        idle(2);
        ImGui::GetIO().AddKeyEvent(key, false);
        idle(2);
    }
    ASSERT_EQ(mind->personality, "timid");
    ASSERT_TRUE(m_history.canUndo()) << "the choice was not recorded";
    m_history.undo();
    EXPECT_EQ(mind->personality, "");
    EXPECT_FALSE(m_history.canUndo()) << "more than one step recorded";
}

TEST_F(InspectorSectionUndoTest, DismemberableInsideMaterialIsUndoable_1254)
{
    m_windowHeight = 470.0f;
    auto* dismemberable = m_entity->addComponent<DismemberableComponent>();
    frame();
    const auto box = locateAnywhere(itemId("Different material inside"));
    ASSERT_TRUE(box.has_value()) << "the Dismemberable section is not drawn";
    click(*box);
    ASSERT_NE(dismemberable->insideMaterial, nullptr);
    ASSERT_TRUE(m_history.canUndo()) << "the checkbox was not recorded";
    m_history.undo();
    EXPECT_EQ(dismemberable->insideMaterial, nullptr);
    EXPECT_FALSE(m_history.canUndo()) << "more than one step recorded";
}

// 3D_E-1425: the Skeleton Animator section takes a model path when the field is
// left, and its edits can be undone, the model with them.
TEST_F(InspectorSectionUndoTest, SkeletonAnimatorEditsAreUndoable_1425)
{
    m_windowHeight = 470.0f;
    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = "Walk";
    auto* animator = m_entity->addComponent<SkeletonAnimator>();
    const auto skeleton = Testing::makeJointChainSkeleton(2);
    animator->setModel("old.glb", skeleton, {clip});
    animator->playIndex(0);
    ResourceManager resources;
    m_panel.setResourceManager(&resources);
    frame();

    const auto loop = locateAnywhere(animatorItemId(*m_entity, "Loop##animator"));
    ASSERT_TRUE(loop.has_value()) << "the Skeleton Animator section is not drawn";
    click(*loop);
    EXPECT_FALSE(animator->isLooping());
    ASSERT_TRUE(m_history.canUndo()) << "the checkbox was not recorded";
    m_history.undo();
    EXPECT_TRUE(animator->isLooping());
    ASSERT_FALSE(m_history.canUndo()) << "more than one step recorded";

    const auto field = locateAnywhere(animatorItemId(*m_entity, "Model file"));
    ASSERT_TRUE(field.has_value()) << "Model file not found";
    typeInto(*field, "none.glb");
    EXPECT_EQ(animator->getModelPath(), "old.glb") << "a model was looked for at a letter typed";
    pressEnter();
    EXPECT_EQ(animator->getModelPath(), "none.glb");
    EXPECT_EQ(animator->getSkeleton(), nullptr);

    ASSERT_TRUE(m_history.canUndo()) << "the new model was not recorded";
    m_history.undo();
    EXPECT_EQ(animator->getModelPath(), "old.glb");
    EXPECT_EQ(animator->getSkeleton(), skeleton);
    EXPECT_EQ(animator->getActiveClipIndex(), 0);
    EXPECT_FALSE(m_history.canUndo()) << "more than one step recorded";
}

// A click in the Hierarchy changes the selection while a path is still being
// typed. The text was the first entity's, and it stays with it as one step.
TEST_F(InspectorSectionUndoTest, ATypedModelPathNeverReachesAnotherEntity_1425)
{
    m_windowHeight = 470.0f;
    ResourceManager resources;
    m_panel.setResourceManager(&resources);
    auto* first = m_entity->addComponent<SkeletonAnimator>();
    first->setModel("first.glb", nullptr, {});
    Entity* other = m_scene.createEntity("Other");
    auto* second = other->addComponent<SkeletonAnimator>();
    second->setModel("second.glb", nullptr, {});
    Entity* plain = m_scene.createEntity("Plain");
    frame();
    const auto field = locateAnywhere(animatorItemId(*m_entity, "Model file"));
    ASSERT_TRUE(field.has_value()) << "Model file not found";

    typeInto(*field, "typed.glb");
    m_selection.select(other->getId());
    idle(3);
    pressEnter();
    EXPECT_EQ(second->getModelPath(), "second.glb");
    EXPECT_EQ(first->getModelPath(), "typed.glb");
    ASSERT_TRUE(m_history.canUndo()) << "the path was not recorded";
    m_history.undo();
    EXPECT_EQ(first->getModelPath(), "first.glb");
    EXPECT_FALSE(m_history.canUndo()) << "more than one step recorded";

    // By way of an entity without an animator, and back.
    m_selection.select(m_entity->getId());
    idle(3);
    typeInto(*field, "typed.glb");
    m_selection.select(plain->getId());
    idle(3);
    EXPECT_EQ(first->getModelPath(), "typed.glb");
    m_history.undo();
    m_selection.select(m_entity->getId());
    idle(3);
    click(*field);
    pressEnter();
    EXPECT_EQ(first->getModelPath(), "first.glb") << "the old text came back";
    EXPECT_FALSE(m_history.canUndo());
}

// A face without an animator is given one by the engine, for its weights only.
TEST_F(InspectorSectionUndoTest, AnAnimatorAddedForAFaceIsNotShown_1425)
{
    m_windowHeight = 470.0f;
    auto* animator = m_entity->addComponent<SkeletonAnimator>();
    frame();
    const ImGuiID field = animatorItemId(*m_entity, "Model file");
    EXPECT_TRUE(locateAnywhere(field).has_value()) << "one the user added";
    animator->setWeightCarrier();
    frame();  // GetHoveredID() falls back to the frame before, which had the field
    EXPECT_FALSE(locateAnywhere(field).has_value());
}

}  // namespace Vestige::Test
