// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_fog_panel_undo.cpp
/// @brief 3D_E-1671: an edit in the Fog panel marks the scene unsaved and is one
///        undo step.
#include "alloc_counter.h"
#include "gl_test_fixture.h"
#include "imgui_panel_helpers.h"

#include "core/event_bus.h"
#include "editor/command_history.h"
#include "editor/panels/fog_panel.h"
#include "renderer/renderer.h"

#include <gtest/gtest.h>

#include <memory>

namespace Vestige::Test
{
namespace
{

class FogPanelUndoTest : public GLTestFixture
{
protected:
    EventBus m_bus;
    std::unique_ptr<Renderer> m_renderer;
    CommandHistory m_history;
    FogPanel m_panel;
    std::unique_ptr<PanelDriver> m_ui;

    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        m_renderer = std::make_unique<Renderer>(m_bus);
        m_panel.setOpen(true);
        m_ui = std::make_unique<PanelDriver>(
            [this]() { m_panel.draw(m_renderer.get(), &m_history); });
        m_ui->frames(2);
    }

    static ImGuiID tab(const char* name) { return PanelDriver::tabId("Fog", "FogTabs", name); }
    static ImGuiID item(const char* inTab, const char* label)
    {
        return ImHashStr(label, 0, tab(inTab));
    }
};

TEST_F(FogPanelUndoTest, ADragIsOneStepAndMarksTheSceneUnsaved_1671)
{
    const float before = m_renderer->getFogParams().density;
    ASSERT_FALSE(m_history.isDirty());
    ASSERT_TRUE(m_ui->drag(item("Distance", "Density")));
    const float dragged = m_renderer->getFogParams().density;
    ASSERT_NE(dragged, before);
    EXPECT_TRUE(m_history.isDirty());
    ASSERT_EQ(m_history.getCommands().size(), 1u);

    m_history.undo();
    EXPECT_FLOAT_EQ(m_renderer->getFogParams().density, before);
    EXPECT_FALSE(m_history.isDirty());
    m_history.redo();
    EXPECT_FLOAT_EQ(m_renderer->getFogParams().density, dragged);
}

TEST_F(FogPanelUndoTest, AModePickedByKeyboardIsAStep_1671)
{
    ASSERT_EQ(m_renderer->getFogMode(), FogMode::None);
    ASSERT_TRUE(m_ui->pickNextByKeyboard(item("Distance", "Mode")));
    ASSERT_EQ(m_renderer->getFogMode(), FogMode::Linear);
    EXPECT_TRUE(m_history.isDirty());
    ASSERT_EQ(m_history.getCommands().size(), 1u);
    m_history.undo();
    EXPECT_EQ(m_renderer->getFogMode(), FogMode::None);
}

TEST_F(FogPanelUndoTest, TheOtherTabsAreRecordedToo_1671)
{
    ASSERT_TRUE(m_ui->click(tab("Height")));
    ASSERT_TRUE(m_ui->click(item("Height", "Height fog")));
    ASSERT_TRUE(m_ui->click(item("Height", "Sun inscatter lobe")));
    ASSERT_EQ(m_history.getCommands().size(), 2u);
    m_history.undo();
    EXPECT_FALSE(m_renderer->isSunInscatterEnabled());
    EXPECT_TRUE(m_renderer->isHeightFogEnabled());
    m_history.undo();
    EXPECT_FALSE(m_renderer->isHeightFogEnabled());

    ASSERT_TRUE(m_ui->click(tab("Volumetric")));
    ASSERT_TRUE(m_ui->click(item("Volumetric", "Add Box")));
    EXPECT_EQ(m_panel.selectedVolume(), 0) << "recording the step lost the selection";
    ASSERT_TRUE(m_ui->drag(item("Volumetric", "Density (1/m)")));
    EXPECT_EQ(m_panel.selectedVolume(), 0);
    ASSERT_EQ(m_history.getCommands().size(), 2u);
    m_history.undo();
    m_history.undo();
    EXPECT_TRUE(m_renderer->fogVolumes().empty());
    m_ui->frames(2);
    EXPECT_TRUE(m_panel.volumes().empty()) << "the panel kept the volume undo took away";
    EXPECT_FALSE(m_history.isDirty());
}

// The fog shader loops once per octave, so a huge count typed here would stall
// the graphics card.
TEST_F(FogPanelUndoTest, ATypedOctaveCountStaysInsideItsLimits_1585)
{
    ASSERT_TRUE(m_ui->click(tab("Volumetric")));
    if (!m_renderer->getVolumetricFogParams().noise.enabled)
    {
        ASSERT_TRUE(m_ui->click(item("Volumetric", "Noise enabled")));
    }
    ASSERT_TRUE(m_ui->type(item("Volumetric", "Octaves"), "100000"));
    EXPECT_EQ(m_renderer->getVolumetricFogParams().noise.octaves, 5);
}

TEST_F(FogPanelUndoTest, ATypedDensityStaysInsideItsLimits_1773)
{
    ASSERT_TRUE(m_ui->type(item("Distance", "Density"), "50"));
    EXPECT_FLOAT_EQ(m_renderer->getFogParams().density, 1.0f);
    ASSERT_TRUE(m_ui->type(item("Distance", "Density"), "-3"));
    EXPECT_FLOAT_EQ(m_renderer->getFogParams().density, 0.0f);
}

// Closed by the Window menu while a widget is held.
TEST_F(FogPanelUndoTest, ClosingThePanelInTheMiddleOfAnEditKeepsIt_1671)
{
    const float before = m_renderer->getFogParams().density;
    const auto at = m_ui->find(item("Distance", "Density"));
    ASSERT_TRUE(at.has_value());
    ImGui::GetIO().AddMouseButtonEvent(0, true);
    m_ui->frames();
    ImGui::GetIO().AddMousePosEvent(at->x + 40.0f, at->y);
    m_ui->frames(2);
    ASSERT_NE(m_renderer->getFogParams().density, before);
    ASSERT_FALSE(m_history.isDirty()) << "recorded before the drag ended";
    m_panel.setOpen(false);
    m_ui->frames();
    EXPECT_TRUE(m_history.isDirty());
    ASSERT_EQ(m_history.getCommands().size(), 1u);
    m_history.undo();
    EXPECT_FLOAT_EQ(m_renderer->getFogParams().density, before);
}

// Looking at the panel is no edit, and costs no memory.
TEST_F(FogPanelUndoTest, AnOpenPanelRecordsNothingAndAllocatesNothing_1671)
{
    m_renderer->setFogVolumes(std::vector<FogVolume>(3));
    m_ui->frames(10);
    std::size_t allocations = 0;
    {
        const AllocationCounter counter;
        m_ui->frames(10);
        allocations = counter.count();
    }
    EXPECT_EQ(allocations, 0u);
    EXPECT_TRUE(m_history.getCommands().empty());
}

} // namespace
} // namespace Vestige::Test
