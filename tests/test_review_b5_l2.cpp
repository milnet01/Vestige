// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_review_b5_l2.cpp
/// @brief Review 2026-12-03, batch 5, lane L2 — editor panel fixes.
///
/// Locks: state shown as text as well as colour (C-221, C-222), button
/// tooltips (C-426), the brush density bound (C-220), no-op particle and
/// water edits leaving no undo step (C-427), the frame-cap label (R-11-21),
/// the History panel building only visible rows (C-644), and the Settings
/// panel helpers (C-428, U-B13-4, R-08-7).
#include <gtest/gtest.h>

#include "editor/command_history.h"
#include "editor/commands/editor_command.h"
#include "editor/panels/environment_panel.h"
#include "editor/panels/hierarchy_panel.h"
#include "editor/panels/history_panel.h"
#include "editor/panels/inspector_panel.h"
#include "editor/panels/performance_panel.h"
#include "editor/panels/settings_editor_panel.h"
#include "profiler/memory_tracker.h"
#include "scene/entity.h"
#include "scene/particle_emitter.h"
#include "scene/scene.h"
#include "scene/water_surface.h"
#include "test_helpers.h"

#include <imgui.h>
#include <imgui_internal.h>

#include <cstring>
#include <memory>
#include <string>

namespace Vestige::Test
{
namespace
{

/// A command that counts how often its description is read.
class CountingCommand : public EditorCommand
{
public:
    explicit CountingCommand(int* reads) : m_reads(reads) {}
    void execute() override {}
    void undo() override {}
    std::string getDescription() const override
    {
        ++*m_reads;
        return "Counted";
    }

private:
    int* m_reads;
};

} // namespace

// ---------------------------------------------------------------------------
// C-221 / C-426 — Hierarchy
// ---------------------------------------------------------------------------

TEST(ReviewB5L2Hierarchy, StateIsWrittenAsText_C221)
{
    EXPECT_STREQ(HierarchyPanel::entityStateTag(false, true, true, true, true), "[off] ");
    EXPECT_STREQ(HierarchyPanel::entityStateTag(true, false, true, true, true), "[hidden] ");
    EXPECT_STREQ(HierarchyPanel::entityStateTag(true, true, true, false, true), "[light] ");
    EXPECT_STREQ(HierarchyPanel::entityStateTag(true, true, false, true, true), "[emissive] ");
    EXPECT_STREQ(HierarchyPanel::entityStateTag(true, true, false, false, true), "[mesh] ");
    EXPECT_STREQ(HierarchyPanel::entityStateTag(true, true, false, false, false), "");
}

TEST(ReviewB5L2Hierarchy, ToggleButtonsHaveTooltips_C426)
{
    EXPECT_GT(std::strlen(HierarchyPanel::visibilityTooltip(true)), 0u);
    EXPECT_GT(std::strlen(HierarchyPanel::lockTooltip(false)), 0u);
    EXPECT_STRNE(HierarchyPanel::visibilityTooltip(true), HierarchyPanel::visibilityTooltip(false));
    EXPECT_STRNE(HierarchyPanel::lockTooltip(true), HierarchyPanel::lockTooltip(false));
}

// ---------------------------------------------------------------------------
// C-220 — Environment brush density
// ---------------------------------------------------------------------------

TEST(ReviewB5L2Environment, BrushDensityHasAnUpperBound_C220)
{
    EXPECT_FLOAT_EQ(EnvironmentPanel::clampBrushDensity(1.0e9f), EnvironmentPanel::MAX_BRUSH_DENSITY);
    EXPECT_FLOAT_EQ(EnvironmentPanel::clampBrushDensity(-5.0f), 0.1f);
    EXPECT_FLOAT_EQ(EnvironmentPanel::clampBrushDensity(3.5f), 3.5f);
}

// ---------------------------------------------------------------------------
// R-11-21 — Performance frame-cap label
// ---------------------------------------------------------------------------

TEST(ReviewB5L2Performance, FrameCapLabelFollowsTheRealCap_R1121)
{
    EXPECT_EQ(PerformancePanel::frameCapLabel(0, false), "[Uncapped]");
    EXPECT_EQ(PerformancePanel::frameCapLabel(60, false), "[60 FPS cap]");
    EXPECT_EQ(PerformancePanel::frameCapLabel(30, false), "[30 FPS cap]");
    EXPECT_EQ(PerformancePanel::frameCapLabel(144, true), "[VSync]");
}

// A card whose size the driver does not publish (Intel on Linux) still shows
// what Vestige uses of it.
TEST(ReviewB5L2Performance, UsedVideoMemoryShowsWithoutTheCardsSize)
{
    const Testing::ScopedTempDir noCards("no_cards");
    MemoryTracker memory;
    EXPECT_EQ(PerformancePanel::videoMemoryLabel(memory),
              "GPU VRAM data unavailable on this system");

    DrmClient client;
    client.pdev = "0000:03:00.0";
    client.engineNs = 1000;
    client.vramBytes = 700ULL * 1024ULL * 1024ULL;
    memory.readCard({client}, noCards.path().string());
    EXPECT_EQ(PerformancePanel::videoMemoryLabel(memory), "700 MB used");
}

// ---------------------------------------------------------------------------
// C-222 / C-644 — History panel
// ---------------------------------------------------------------------------

TEST(ReviewB5L2History, CurrentAndRedoRowsAreMarkedInText_C222)
{
    EXPECT_EQ(HistoryPanel::entryLabel(2, 2, "Move"), "> 3. Move");
    EXPECT_EQ(HistoryPanel::entryLabel(1, 2, "Move"), "  2. Move");
    EXPECT_EQ(HistoryPanel::entryLabel(3, 2, "Move"), "  4. Move (redo)");
}

class ReviewB5L2HistoryDraw : public ::testing::Test
{
protected:
    CommandHistory m_history;
    HistoryPanel m_panel;
    int m_reads = 0;

    void SetUp() override
    {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(640.0f, 480.0f);
        io.DeltaTime = 1.0f / 60.0f;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.Fonts->AddFontDefault();
        for (int i = 0; i < 200; ++i)
        {
            m_history.execute(std::make_unique<CountingCommand>(&m_reads));
        }
        m_reads = 0;
    }

    void TearDown() override { ImGui::DestroyContext(); }

    void frame(bool collapsed)
    {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
        ImGui::SetNextWindowSize(ImVec2(300.0f, 200.0f));
        ImGui::SetNextWindowCollapsed(collapsed);
        ImGui::Begin("History");
        m_panel.draw(m_history);
        ImGui::End();
        ImGui::Render();
    }
};

TEST_F(ReviewB5L2HistoryDraw, HiddenWindowReadsNoDescriptions_C644)
{
    frame(true);
    frame(true);
    EXPECT_EQ(m_reads, 0) << "a collapsed History window still built its rows";
}

TEST_F(ReviewB5L2HistoryDraw, OnlyVisibleRowsAreBuilt_C644)
{
    frame(false);
    frame(false);
    EXPECT_GT(m_reads, 0);
    EXPECT_LT(m_reads, 100) << "rows outside the window were built";
}

// ---------------------------------------------------------------------------
// C-427 — no-op edits leave no undo step
// ---------------------------------------------------------------------------

TEST(ReviewB5L2Inspector, UnchangedParticleEditPushesNoStep_C427)
{
    Scene scene("Particles");
    Entity* e = scene.createEntity("Emitter");
    e->addComponent<ParticleEmitterComponent>();
    CommandHistory history;

    const ParticleEmitterConfig before;
    pushParticleUndo(&history, &scene, e->getId(), before, before, "Emission rate");
    EXPECT_EQ(history.getCommands().size(), 0u);

    ParticleEmitterConfig after = before;
    after.emissionRate = before.emissionRate + 5.0f;
    pushParticleUndo(&history, &scene, e->getId(), before, after, "Emission rate");
    EXPECT_EQ(history.getCommands().size(), 1u);

    ParticleEmitterConfig gradient = before;
    gradient.colorOverLifetime.stops.back().color.a = 0.5f;
    pushParticleUndo(&history, &scene, e->getId(), before, gradient, "Colour over lifetime");
    EXPECT_EQ(history.getCommands().size(), 2u);
}

TEST(ReviewB5L2Inspector, UnchangedWaterEditPushesNoStep_C427)
{
    Scene scene("Water");
    Entity* e = scene.createEntity("Pond");
    e->addComponent<WaterSurfaceComponent>();
    CommandHistory history;

    const WaterSurfaceConfig before;
    pushWaterSurfaceUndo(&history, &scene, e->getId(), before, before);
    EXPECT_EQ(history.getCommands().size(), 0u);

    WaterSurfaceConfig after = before;
    after.waves[1].amplitude += 0.01f;
    pushWaterSurfaceUndo(&history, &scene, e->getId(), before, after);
    EXPECT_EQ(history.getCommands().size(), 1u);
}

// ---------------------------------------------------------------------------
// C-428 / U-B13-4 / R-08-7 — Settings panel helpers
// ---------------------------------------------------------------------------

TEST(ReviewB5L2Settings, FailedSaveHasAFooterMessage_C428)
{
    EXPECT_STREQ(saveStatusMessage(SaveStatus::Ok), "");
    EXPECT_NE(std::string(saveStatusMessage(SaveStatus::WriteError)).find("Save failed"),
              std::string::npos);
    EXPECT_NE(std::string(saveStatusMessage(SaveStatus::SerializationError)).find("Save failed"),
              std::string::npos);
}

TEST(ReviewB5L2Settings, KeyHeldOnOpeningFrameIsNotCaptured_UB134)
{
    bool seen = false;
    EXPECT_TRUE(isFirstCaptureFrame(seen)) << "the opening frame must be skipped";
    EXPECT_FALSE(isFirstCaptureFrame(seen));
    EXPECT_FALSE(isFirstCaptureFrame(seen));
}

TEST(ReviewB5L2Settings, QualityComboListsEveryPreset_R087)
{
    const auto labels = qualityPresetComboLabels();
    ASSERT_EQ(labels.size(), static_cast<size_t>(QualityPreset::Custom) + 1);
    for (size_t i = 0; i < labels.size(); ++i)
    {
        EXPECT_STREQ(labels[i], qualityPresetLabel(static_cast<QualityPreset>(i)));
    }
}

} // namespace Vestige::Test
