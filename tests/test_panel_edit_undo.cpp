// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_panel_edit_undo.cpp
/// @brief 3D_E-1766: an edit in the Sprite and Tilemap panels, and in the
///        Inspector's IK, state machine and active camera controls, marks the
///        scene unsaved and is one undo step.
#include "imgui_panel_helpers.h"
#include "sprite_test_helpers.h"

#include "animation/animation_state_machine_component.h"
#include "animation/ik_component.h"
#include "editor/command_history.h"
#include "editor/panels/inspector_panel.h"
#include "editor/panels/sprite_panel.h"
#include "editor/panels/tilemap_panel.h"
#include "editor/selection.h"
#include "renderer/sprite_atlas.h"
#include "scene/camera_component.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/sprite_component.h"
#include "scene/tilemap_component.h"

#include <gtest/gtest.h>

#include <cstring>
#include <functional>
#include <string>

using namespace Vestige;
using Vestige::Test::PanelDriver;

namespace
{

/// A scene with one selected object, and the history its edits go into.
class PanelEditUndo : public ::testing::Test
{
protected:
    PanelEditUndo()
    {
        m_entity = m_scene.createEntity("Host");
        m_selection.select(m_entity->getId());
        m_inspector.setCommandHistory(&m_history);
    }

    /// Fails unless @a edit is one step that marks the scene unsaved, takes
    /// @a read from its value now to @a after, and can be undone and redone.
    template <typename Value>
    void expectOneStep(const std::function<Value()>& read, const Value& after,
                       const std::function<bool()>& edit)
    {
        m_history.clear();
        m_history.markSaved();
        const Value before = read();
        ASSERT_TRUE(edit()) << "control not found";
        EXPECT_EQ(read(), after);
        EXPECT_TRUE(m_history.isDirty()) << "the scene does not count as changed";
        ASSERT_EQ(m_history.getCommands().size(), 1u);
        m_history.undo();
        EXPECT_EQ(read(), before);
        EXPECT_FALSE(m_history.isDirty());
        m_history.redo();
        EXPECT_EQ(read(), after);
    }

    PanelDriver inspectorDriver()
    {
        return PanelDriver([this]()
        {
            ImGui::Begin("inspector");
            m_inspector.draw(&m_scene, m_selection);
            ImGui::End();
        }, ImVec2(500.0f, 1200.0f));
    }

    static ImGuiID inInspector(const char* label) { return PanelDriver::idIn("inspector", label); }

    Scene m_scene{"Edits"};
    Selection m_selection;
    CommandHistory m_history;
    InspectorPanel m_inspector;
    Entity* m_entity = nullptr;
};

} // namespace

TEST_F(PanelEditUndo, Ik_1766)
{
    auto* ik = m_entity->addComponent<IKComponent>();
    PanelDriver driver = inspectorDriver();
    driver.frames(2);
    expectOneStep<std::string>([ik]() { return ik->startJoint; }, "shoulder",
                               [&]() { return driver.type(inInspector("Start joint"), "shoulder"); });
    expectOneStep<float>([ik]() { return ik->weight; }, 0.25f,
                         [&]() { return driver.type(inInspector("Weight"), "0.25"); });
    expectOneStep<uint32_t>([ik]() { return ik->targetEntityId; }, 7u, [&]()
    { return driver.type(inInspector("Target entity ID (0 = fixed point, -1 = missing)"), "7"); });
    expectOneStep<int>([ik]() { return static_cast<int>(ik->mode); },
                       static_cast<int>(IKComponent::Mode::LOOK_AT),
                       [&]() { return driver.pickNextByKeyboard(inInspector("Mode")); });
}

TEST_F(PanelEditUndo, AnimationStateMachine_1766)
{
    auto* machine = m_entity->addComponent<AnimationStateMachineComponent>();
    machine->states.resize(1);
    machine->states[0].name = "Idle";
    PanelDriver driver = inspectorDriver();
    driver.frames(2);
    const ImGuiID seed = ImGui::FindWindowByName("inspector")->GetID(0);  // the first state
    expectOneStep<std::string>([machine]() { return machine->states[0].name; }, "Rest",
                               [&]() { return driver.type(ImHashStr("State", 0, seed), "Rest"); });
    expectOneStep<bool>([machine]() { return machine->states[0].loop; }, false,
                        [&]() { return driver.click(ImHashStr("Loop", 0, seed)); });
    expectOneStep<size_t>([machine]() { return machine->states.size() + machine->transitions.size(); },
                          3u, [&]() { return driver.click(inInspector("Add state")); });
}

TEST_F(PanelEditUndo, ActiveCamera_1766)
{
    m_scene.setActiveCamera(m_scene.createEntity("Other")->addComponent<CameraComponent>());
    m_entity->addComponent<CameraComponent>();
    PanelDriver driver = inspectorDriver();
    driver.frames(2);
    const auto activeOwner = [this]() -> std::string
    {
        const CameraComponent* active = m_scene.getActiveCamera();
        return active ? active->getOwner()->getName() : "none";
    };
    const auto click = [&]() { return driver.click(inInspector("Active Camera")); };
    expectOneStep<std::string>(activeOwner, "Host", click);
    expectOneStep<std::string>(activeOwner, "none", click);
}

TEST_F(PanelEditUndo, SpritePanel_1766)
{
    auto* sprite = m_entity->addComponent<SpriteComponent>();
    SpritePanel panel;
    panel.setVisible(true);
    ASSERT_TRUE(panel.loadAtlasFromPath(Testing::writeAtlasJsonScratch(
        "panel_edit_undo", "atlas.json",
        R"JSON({"frames": [
            {"filename":"idle","frame":{"x":0,"y":0,"w":8,"h":8},"sourceSize":{"w":8,"h":8}},
            {"filename":"walk","frame":{"x":8,"y":0,"w":8,"h":8},"sourceSize":{"w":8,"h":8}}],
            "meta": {"image":"none.png","size":{"w":16,"h":8}}})JSON")));
    PanelDriver driver([&]() { panel.draw(&m_scene, &m_selection, &m_history); });
    driver.frames(2);
    const auto item = [](const char* label) { return PanelDriver::idIn("Sprite Atlas", label); };

    expectOneStep<SpriteAtlas*>([sprite]() { return sprite->atlas.get(); },
                                panel.getLoadedAtlas().get(),
                                [&]() { return driver.click(item("Assign atlas to selected")); });
    EXPECT_FALSE(sprite->frameName.empty());

    sprite->frameName = "idle";
    ImGuiID walk = 0;
    for (ImGuiWindow* window : ImGui::GetCurrentContext()->Windows)
    {
        walk = std::strstr(window->Name, "##framelist") ? window->GetID("walk") : walk;
    }
    ASSERT_TRUE(driver.click(walk));
    expectOneStep<std::string>([sprite]() { return sprite->frameName; }, "walk",
                               [&]() { return driver.click(item("Use selected frame")); });
}

TEST_F(PanelEditUndo, TilemapPanel_1766)
{
    auto* tilemap = m_entity->addComponent<TilemapComponent>();
    tilemap->addLayer("Ground", 4, 4);
    tilemap->layers[0].set(3, 3, 5);
    TilemapPanel panel;
    panel.setVisible(true);
    PanelDriver driver([&]() { panel.draw(&m_scene, &m_selection, &m_history); });
    driver.frames(2);
    const auto item = [](const char* label) { return PanelDriver::idIn("Tilemap", label); };

    expectOneStep<size_t>([tilemap]() { return tilemap->layers.size(); }, 2u,
                          [&]() { return driver.click(item("Add Layer")); });
    expectOneStep<int>([tilemap]() { return tilemap->layers[0].width; }, 2,
                       [&]() { return driver.type(item("Width"), "2"); });
    EXPECT_EQ(tilemap->layers[0].get(3, 3), 0);
    m_history.undo();
    EXPECT_EQ(tilemap->layers[0].get(3, 3), 5) << "undo must bring back the tiles cut off";
}
