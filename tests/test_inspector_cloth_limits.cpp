// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_inspector_cloth_limits.cpp
/// @brief 3D_E-1835 — a number typed into a cloth field may go past the end of
///        its drag, as the cloth solver takes it. A cloth's mesh needs OpenGL.

#include "gl_test_fixture.h"
#include "imgui_panel_helpers.h"

#include "editor/panels/inspector_panel.h"
#include "editor/selection.h"
#include "physics/cloth_component.h"
#include "physics/cloth_simulator.h"
#include "scene/component_limits.h"
#include "scene/entity.h"
#include "scene/scene.h"

#include <gtest/gtest.h>
#include <imgui.h>
#include <imgui_internal.h>

using namespace Vestige;

namespace
{

class InspectorClothLimits : public Vestige::Test::GLTestFixture
{
protected:
    /// Types @p text into the field @p label of the cloth group @p group.
    void type(const char* group, const char* label, const char* text)
    {
        const ImGuiID in = Vestige::Test::PanelDriver::idIn("inspector", group);
        ASSERT_TRUE(m_driver.type(ImHashStr(label, 0, in), text)) << label << " not found";
    }

    Scene m_scene{"Cloth"};
    Selection m_selection;
    InspectorPanel m_panel;
    Vestige::Test::PanelDriver m_driver{[this]()
                                        {
                                            ImGui::Begin("inspector");
                                            m_panel.draw(&m_scene, m_selection);
                                            ImGui::End();
                                        },
                                        ImVec2(400.0f, 1400.0f)};
};

TEST_F(InspectorClothLimits, TypedNumbersReachTheCloth_1835)
{
    Entity* entity = m_scene.createEntity("Curtain");
    auto* cloth = entity->addComponent<ClothComponent>();
    cloth->setBackendPolicy(ClothBackendPolicy::FORCE_CPU);
    cloth->initialize(ClothConfig{}, nullptr);
    ASSERT_TRUE(cloth->isReady());
    m_selection.select(entity->getId());
    m_driver.frames(2);

    const auto& sim = cloth->getSimulator();
    type("Compliance", "Stretch", "0.5");
    EXPECT_FLOAT_EQ(sim.getConfig().stretchCompliance, 0.5f);
    type("Compliance", "Shear", "0.75");
    EXPECT_FLOAT_EQ(sim.getConfig().shearCompliance, 0.75f);
    type("Compliance", "Bend", "12");
    EXPECT_FLOAT_EQ(sim.getConfig().bendCompliance, 12.0f);
    type("Wind", "Strength", "45");
    EXPECT_FLOAT_EQ(sim.getWindStrength(), 45.0f);
    type("Wind", "Drag", "25");
    EXPECT_FLOAT_EQ(sim.getDragCoefficient(), 25.0f);

    type("Wind", "Drag", "-3");
    EXPECT_FLOAT_EQ(sim.getDragCoefficient(), 0.0f);
    type("Wind", "Drag", "1e99");  // reads as infinity
    EXPECT_FLOAT_EQ(sim.getDragCoefficient(), ComponentLimits::MAX_EXTENT);
}

} // namespace
