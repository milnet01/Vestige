// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_edit_left_by_selecting.cpp
/// @brief 3D_E-1429: a value typed for one entity and left by clicking another
///        stays with the first, as one undo step.
#include "imgui_panel_helpers.h"

#include "animation/animation_state_machine_component.h"
#include "animation/ik_component.h"
#include "editor/command_history.h"
#include "editor/panels/inspector_panel.h"
#include "editor/panels/tilemap_panel.h"
#include "editor/selection.h"
#include "physics/joint_component.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/tilemap_component.h"

#include <gtest/gtest.h>

#include <functional>
#include <string>

using namespace Vestige;
using Vestige::Test::PanelDriver;

namespace
{

/// Two like entities, the first one selected, and a list to click them in that
/// is drawn before the panel, as the Hierarchy is.
class EditLeftBySelecting : public ::testing::Test
{
protected:
    void SetUp() override
    {
        for (Entity** entity : {&m_first, &m_second})
        {
            *entity = m_scene.createEntity(entity == &m_first ? "First" : "Second");
            (*entity)->addComponent<IKComponent>();
            (*entity)->addComponent<JointComponent>();
            (*entity)->addComponent<AnimationStateMachineComponent>()->states.resize(1);
            (*entity)->addComponent<TilemapComponent>()->addLayer("Ground", 4, 4);
        }
        m_inspector.setCommandHistory(&m_history);
        m_tilemapPanel.setVisible(true);
        m_selection.select(m_first->getId());
        m_driver.frames(2);
    }

    void draw()
    {
        ImGui::SetNextWindowPos(ImVec2(420.0f, 0.0f));
        ImGui::SetNextWindowSize(ImVec2(100.0f, 100.0f));
        ImGui::Begin("list");
        ImGui::Selectable("Second");
        if (ImGui::IsItemClicked(0))
        {
            m_selection.select(m_second->getId());
        }
        ImGui::End();
        ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
        ImGui::SetNextWindowSize(ImVec2(400.0f, 1300.0f));
        if (m_isTilemapShown)
        {
            m_tilemapPanel.draw(&m_scene, &m_selection, &m_history);
            return;
        }
        ImGui::Begin("inspector");
        m_inspector.draw(&m_scene, m_selection);
        ImGui::End();
    }

    /// Types over the field's value and leaves the field in use.
    void typeWithoutEnter(ImGuiID field, const char* text)
    {
        const auto at = m_driver.find(field);
        ASSERT_TRUE(at.has_value()) << "field not found";
        ImGuiIO& io = ImGui::GetIO();
        io.AddKeyEvent(ImGuiMod_Ctrl, true);
        io.AddMouseButtonEvent(0, true);
        m_driver.frames();
        io.AddMouseButtonEvent(0, false);
        m_driver.frames();
        io.AddKeyEvent(ImGuiKey_A, true);
        m_driver.frames();
        io.AddKeyEvent(ImGuiKey_A, false);
        io.AddKeyEvent(ImGuiMod_Ctrl, false);
        m_driver.frames();
        io.AddInputCharactersUTF8(text);
        m_driver.frames(2);
        ASSERT_NE(ImGui::GetActiveID(), 0u) << "the field is no longer in use";
    }

    /// Types @a text for the first entity, selects the second with a click and
    /// without one, and expects the first to have @a typed as one step.
    template <typename Value>
    void expectStaysWithTheFirst(ImGuiID field, const char* text, const Value& typed,
                                 const std::function<Value(Entity&)>& read)
    {
        SCOPED_TRACE(text);
        for (const bool isClicked : {true, false})
        {
            SCOPED_TRACE(isClicked ? "clicked" : "selected without a click");
            m_selection.select(m_first->getId());
            m_driver.frames(2);
            m_history.clear();
            const Value firstBefore = read(*m_first);
            const Value secondBefore = read(*m_second);
            typeWithoutEnter(field, text);
            if (isClicked)
            {
                ASSERT_TRUE(m_driver.click(PanelDriver::idIn("list", "Second")));
            }
            else
            {
                m_selection.select(m_second->getId());
                m_driver.frames(5);
            }
            ASSERT_EQ(m_selection.getPrimaryId(), m_second->getId());
            EXPECT_EQ(read(*m_second), secondBefore) << "the value went to the other entity";
            EXPECT_EQ(read(*m_first), typed) << "the value is lost";
            ASSERT_EQ(m_history.getCommands().size(), 1u);
            m_history.undo();
            EXPECT_EQ(read(*m_first), firstBefore);
        }
    }

    static ImGuiID field(const char* label) { return PanelDriver::idIn("inspector", label); }

    Scene m_scene{"Two"};
    Selection m_selection;
    CommandHistory m_history;
    InspectorPanel m_inspector;
    TilemapPanel m_tilemapPanel;
    bool m_isTilemapShown = false;
    Entity* m_first = nullptr;
    Entity* m_second = nullptr;
    PanelDriver m_driver{[this]() { draw(); }, ImVec2(530.0f, 1300.0f)};
};

} // namespace

TEST_F(EditLeftBySelecting, NameAndNumberFields_1429)
{
    expectStaysWithTheFirst<std::string>(field("##EntityName"), "Pillar", "Pillar",
                                         [](Entity& e) { return e.getName(); });
    ImGuiWindow* inspector = ImGui::FindWindowByName("inspector");
    ASSERT_NE(inspector, nullptr);
    expectStaysWithTheFirst<float>(ImHashStr("##X", 0, inspector->GetID("Position")), "12.5", 12.5f,
                                   [](Entity& e) { return e.transform.position.x; });
}

TEST_F(EditLeftBySelecting, JointIkAndStateMachine_1429)
{
    expectStaysWithTheFirst<float>(
        field("Break force (N, 0 = never)"), "250", 250.0f,
        [](Entity& e) { return e.getComponent<JointComponent>()->breakForce; });
    expectStaysWithTheFirst<uint32_t>(
        field("Connected entity ID (0 = world, -1 = missing)"), "7", 7u,
        [](Entity& e) { return e.getComponent<JointComponent>()->connectedEntityId; });
    expectStaysWithTheFirst<std::string>(
        field("Start joint"), "hip", "hip",
        [](Entity& e) { return e.getComponent<IKComponent>()->startJoint; });
    expectStaysWithTheFirst<float>(
        field("Weight"), "0.5", 0.5f,
        [](Entity& e) { return e.getComponent<IKComponent>()->weight; });
    const ImGuiID firstState = ImGui::FindWindowByName("inspector")->GetID(0);
    expectStaysWithTheFirst<std::string>(
        ImHashStr("State", 0, firstState), "Walk", "Walk", [](Entity& e)
        { return e.getComponent<AnimationStateMachineComponent>()->states[0].name; });
}

TEST_F(EditLeftBySelecting, ALayerSize_1429)
{
    m_isTilemapShown = true;
    m_driver.frames(2);
    expectStaysWithTheFirst<int>(PanelDriver::idIn("Tilemap", "Height"), "9", 9, [](Entity& e)
                                 { return e.getComponent<TilemapComponent>()->layers[0].height; });
}

TEST_F(EditLeftBySelecting, ACollapsedSectionStaysCollapsed_1429)
{
    ASSERT_TRUE(m_driver.click(field("IK")));
    ASSERT_FALSE(m_driver.find(field("Weight")).has_value());
    ASSERT_TRUE(m_driver.click(PanelDriver::idIn("list", "Second")));
    EXPECT_FALSE(m_driver.find(field("Weight")).has_value());
}
