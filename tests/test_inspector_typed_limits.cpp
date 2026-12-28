// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_inspector_typed_limits.cpp
/// @brief 3D_E-1585 — a value typed into a water or particle field stops at the
///        field's limits, as a dragged one does. Ctrl+click on a slider or
///        drag field turns it into a text box that took any number; five
///        waves then read past the end of the wave list.

#include "imgui_panel_helpers.h"

#include "editor/command_history.h"
#include "editor/panels/inspector_panel.h"
#include "editor/selection.h"
#include "scene/entity.h"
#include "scene/particle_emitter.h"
#include "scene/scene.h"
#include "scene/water_surface.h"

#include <gtest/gtest.h>
#include <imgui.h>
#include <imgui_internal.h>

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

} // namespace
