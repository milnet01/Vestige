// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_editor_viewers.cpp
/// @brief Tests for Phase 9D editor viewer panels and game templates.
#include <gtest/gtest.h>

#include "editor/command_history.h"
#include "editor/panels/import_dialog.h"
#include "editor/selection.h"
#include "editor/panels/texture_viewer_panel.h"
#include "editor/panels/hdri_viewer_panel.h"
#include "editor/panels/model_viewer_panel.h"
#include "editor/panels/template_dialog.h"
#include "core/event_bus.h"
#include "renderer/renderer.h"
#include "resource/resource_manager.h"
#include "scene/scene.h"
#include "gl_test_fixture.h"
#include "test_helpers.h"

#include <cmath>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>

using namespace Vestige;

// ==========================================================================
// TextureViewerPanel tests
// ==========================================================================

TEST(TextureViewerTest, DefaultStateIsClosed)
{
    TextureViewerPanel panel;
    EXPECT_FALSE(panel.isOpen());
}

TEST(TextureViewerTest, OpenCloseToggle)
{
    TextureViewerPanel panel;
    panel.setOpen(true);
    EXPECT_TRUE(panel.isOpen());
    panel.setOpen(false);
    EXPECT_FALSE(panel.isOpen());
}

TEST(TextureViewerTest, ChannelModeCycle)
{
    TextureViewerPanel panel;
    EXPECT_EQ(panel.getChannelMode(), ChannelMode::RGB);
    panel.setChannelMode(ChannelMode::R);
    EXPECT_EQ(panel.getChannelMode(), ChannelMode::R);
    panel.setChannelMode(ChannelMode::G);
    EXPECT_EQ(panel.getChannelMode(), ChannelMode::G);
    panel.setChannelMode(ChannelMode::B);
    EXPECT_EQ(panel.getChannelMode(), ChannelMode::B);
    panel.setChannelMode(ChannelMode::A);
    EXPECT_EQ(panel.getChannelMode(), ChannelMode::A);
}

TEST(TextureViewerTest, ZoomClamp)
{
    TextureViewerPanel panel;
    panel.setZoom(0.01f);
    EXPECT_GE(panel.getZoom(), 0.1f);
    panel.setZoom(100.0f);
    EXPECT_LE(panel.getZoom(), 32.0f);
    panel.setZoom(5.0f);
    EXPECT_FLOAT_EQ(panel.getZoom(), 5.0f);
}

TEST(TextureViewerTest, TileCountValues)
{
    TextureViewerPanel panel;
    EXPECT_EQ(panel.getTileCount(), 1);
    panel.setTileCount(2);
    EXPECT_EQ(panel.getTileCount(), 2);
    panel.setTileCount(3);
    EXPECT_EQ(panel.getTileCount(), 3);
    panel.setTileCount(0);
    EXPECT_EQ(panel.getTileCount(), 1);
    panel.setTileCount(5);
    EXPECT_EQ(panel.getTileCount(), 3);
}

TEST(TextureViewerTest, MipLevelClamp)
{
    TextureViewerPanel panel;
    EXPECT_EQ(panel.getMipLevel(), -1);  // Default: auto
    panel.setMipLevel(0);
    EXPECT_EQ(panel.getMipLevel(), 0);
    panel.setMipLevel(-2);
    EXPECT_EQ(panel.getMipLevel(), -1);
    // Max mip is 0 by default (no texture loaded)
    panel.setMipLevel(100);
    EXPECT_LE(panel.getMipLevel(), panel.getMaxMipLevel());
}

// Slice 18 Ts1 cleanup: renamed from `PbrGroupDetection` — the body
// only walks the no-directory branch. A real PBR-group fixture test
// would need a temp dir with albedo/normal/roughness textures planted
// in it and is exercised at editor launch.
TEST(TextureViewerTest, PbrGroupDetectionEmptyDirReturnsNoGroups)
{
    auto groups = TextureViewerPanel::detectPbrGroups("/nonexistent/path");
    EXPECT_TRUE(groups.empty());
}

// 3D_E-0874 lane-14: opening a texture with no path kept the PBR sets
// found beside the previous texture, so the panel listed another
// folder's sets.
TEST(TextureViewerTest, OpeningATextureWithNoPathClearsPbrSets)
{
    const auto dir = std::filesystem::temp_directory_path()
        / ("vestige_pbr_sets_test_" + Vestige::Testing::vestigeTestStamp());
    std::filesystem::create_directories(dir);
    for (const char* name : {"brick_albedo.png", "brick_normal.png"})
    {
        std::ofstream(dir / name) << "x";
    }

    TextureViewerPanel panel;
    panel.openTexture(nullptr, (dir / "brick_albedo.png").string());
    const std::size_t foundBeside = panel.getPbrGroups().size();
    panel.openTexture(nullptr, "");
    const std::size_t afterNoPath = panel.getPbrGroups().size();
    std::filesystem::remove_all(dir);

    ASSERT_EQ(foundBeside, 1u);
    EXPECT_EQ(afterNoPath, 0u);
}

// ==========================================================================
// HdriViewerPanel tests
// ==========================================================================

TEST(HdriViewerTest, DefaultStateIsClosed)
{
    HdriViewerPanel panel;
    EXPECT_FALSE(panel.isOpen());
}

TEST(HdriViewerTest, ExposureClamp)
{
    HdriViewerPanel panel;
    panel.setExposure(-15.0f);
    EXPECT_GE(panel.getExposure(), -10.0f);
    panel.setExposure(15.0f);
    EXPECT_LE(panel.getExposure(), 10.0f);
    panel.setExposure(2.5f);
    EXPECT_FLOAT_EQ(panel.getExposure(), 2.5f);
}

TEST(HdriViewerTest, PreviewOrbitAngles)
{
    HdriViewerPanel panel;
    panel.setPreviewAngles(0.0f, 0.0f);
    EXPECT_FLOAT_EQ(panel.getPreviewYaw(), 0.0f);
    EXPECT_FLOAT_EQ(panel.getPreviewPitch(), 0.0f);

    // Yaw wraps (it does not clamp)
    panel.setPreviewAngles(370.0f, 0.0f);
    EXPECT_FLOAT_EQ(panel.getPreviewYaw(), 10.0f);

    panel.setPreviewAngles(-10.0f, 0.0f);
    EXPECT_FLOAT_EQ(panel.getPreviewYaw(), 350.0f);

    // Pitch clamps
    panel.setPreviewAngles(0.0f, 100.0f);
    EXPECT_LE(panel.getPreviewPitch(), 90.0f);

    panel.setPreviewAngles(0.0f, -100.0f);
    EXPECT_GE(panel.getPreviewPitch(), -90.0f);
}

// 3D_E-0874 lane-14: dragging the cubemap preview to straight up or down
// pointed the view along its own up vector. In float, cos(90 degrees) is
// a tiny negative number, so lookAt's right axis flipped and the preview
// turned upside down at the limit. The view at the limit must keep the
// right axis it has a degree short of it.
TEST(HdriViewerTest, PreviewDoesNotFlipAtThePitchLimits)
{
    HdriViewerPanel panel;
    for (const float pull : {100.0f, -100.0f})
    {
        panel.setPreviewAngles(30.0f, pull);
        const float limit = panel.getPreviewPitch();
        const float shy = limit - std::copysign(1.0f, limit);
        const glm::mat4 atLimit = HdriViewerPanel::previewView(30.0f, limit);
        const glm::mat4 nearLimit = HdriViewerPanel::previewView(30.0f, shy);
        // lookAt stores the right axis in the first row.
        const glm::vec3 right(atLimit[0][0], atLimit[1][0], atLimit[2][0]);
        const glm::vec3 rightNear(nearLimit[0][0], nearLimit[1][0], nearLimit[2][0]);
        EXPECT_GT(glm::dot(right, rightNear), 0.99f) << "pitch limit " << limit;
    }
}

// ==========================================================================
// ModelViewerPanel tests
// ==========================================================================

TEST(ModelViewerTest, DefaultStateIsClosed)
{
    ModelViewerPanel panel;
    EXPECT_FALSE(panel.isOpen());
}

TEST(ModelViewerTest, OrbitCameraDefaults)
{
    ModelViewerPanel panel;
    EXPECT_GT(panel.getOrbitDistance(), 0.0f);
    EXPECT_GE(panel.getOrbitYaw(), -180.0f);
    EXPECT_LE(panel.getOrbitYaw(), 360.0f);
}

TEST(ModelViewerTest, PlaybackSpeedClamp)
{
    ModelViewerPanel panel;
    panel.setPlaybackSpeed(-1.0f);
    EXPECT_GE(panel.getPlaybackSpeed(), 0.0f);
    panel.setPlaybackSpeed(20.0f);
    EXPECT_LE(panel.getPlaybackSpeed(), 10.0f);
    panel.setPlaybackSpeed(1.5f);
    EXPECT_FLOAT_EQ(panel.getPlaybackSpeed(), 1.5f);
}

// ==========================================================================
// TemplateDialog / GameTemplateConfig tests
// ==========================================================================

namespace
{
// Ts20-PA4: the per-type *Config tests below each walked getTemplates() to
// find the entry matching a GameTemplateType. That find-loop was the only
// shared boilerplate (the asserted fields differ per template), so it
// extracts here. Returns an owned copy — getTemplates() hands back a
// by-value vector, so a pointer into it would dangle.
std::optional<GameTemplateConfig> findTemplate(GameTemplateType type)
{
    for (const auto& t : TemplateDialog::getTemplates())
    {
        if (t.type == type) return t;
    }
    return std::nullopt;
}
} // namespace

class GameTemplateTest : public ::testing::Test {};

TEST_F(GameTemplateTest, TemplateCount)
{
    auto templates = TemplateDialog::getTemplates();
    // 6 3D templates + 2 2D templates (Phase 9F-6).
    EXPECT_EQ(templates.size(), 8u);
}

TEST_F(GameTemplateTest, AllTemplatesHaveNames)
{
    auto templates = TemplateDialog::getTemplates();
    for (const auto& t : templates)
    {
        EXPECT_FALSE(t.displayName.empty()) << "Template missing display name";
    }
}

TEST_F(GameTemplateTest, AllTemplatesHaveDescriptions)
{
    auto templates = TemplateDialog::getTemplates();
    for (const auto& t : templates)
    {
        EXPECT_FALSE(t.description.empty()) << "Template missing description: " << t.displayName;
    }
}

TEST_F(GameTemplateTest, TemplateTypesUnique)
{
    auto templates = TemplateDialog::getTemplates();
    std::set<int> types;
    for (const auto& t : templates)
    {
        types.insert(static_cast<int>(t.type));
    }
    EXPECT_EQ(types.size(), templates.size());
}

TEST_F(GameTemplateTest, FirstPersonConfig)
{
    auto fps = findTemplate(GameTemplateType::FIRST_PERSON_3D);
    ASSERT_TRUE(fps.has_value());
    EXPECT_EQ(fps->projectionType, ProjectionType::PERSPECTIVE);
    EXPECT_FLOAT_EQ(fps->fov, 90.0f);
    EXPECT_TRUE(fps->enableGravity);
    EXPECT_TRUE(fps->createSkybox);
}

TEST_F(GameTemplateTest, IsometricConfig)
{
    auto iso = findTemplate(GameTemplateType::ISOMETRIC);
    ASSERT_TRUE(iso.has_value());
    EXPECT_EQ(iso->projectionType, ProjectionType::ORTHOGRAPHIC);
    EXPECT_GT(iso->orthoSize, 0.0f);
}

TEST_F(GameTemplateTest, TopDownConfig)
{
    auto td = findTemplate(GameTemplateType::TOP_DOWN);
    ASSERT_TRUE(td.has_value());
    EXPECT_EQ(td->projectionType, ProjectionType::ORTHOGRAPHIC);
    EXPECT_GT(td->cameraPosition.y, 10.0f);
}

TEST_F(GameTemplateTest, ThirdPersonConfig)
{
    auto tps = findTemplate(GameTemplateType::THIRD_PERSON_3D);
    ASSERT_TRUE(tps.has_value());
    EXPECT_EQ(tps->projectionType, ProjectionType::PERSPECTIVE);
    EXPECT_TRUE(tps->createPlayerEntity);
}

TEST_F(GameTemplateTest, TwoPointFiveDConfig)
{
    auto tpfd = findTemplate(GameTemplateType::TWO_POINT_FIVE_D);
    ASSERT_TRUE(tpfd.has_value());
    EXPECT_EQ(tpfd->projectionType, ProjectionType::PERSPECTIVE);
}

TEST_F(GameTemplateTest, PointAndClickConfig)
{
    auto pac = findTemplate(GameTemplateType::POINT_AND_CLICK);
    ASSERT_TRUE(pac.has_value());
    EXPECT_EQ(pac->projectionType, ProjectionType::PERSPECTIVE);
}

// 3D_E-0874 lane-14: applyTemplate only ever turned the skybox on, so a
// template without one (and every 2D template, which returns before the
// skybox step) kept the previous scene's sky. Every template now leaves
// the skybox as it says.
class TemplateSkyboxTest : public Test::GLTestFixture {};

TEST_F(TemplateSkyboxTest, EachTemplateSetsTheSkyboxItAsksFor)
{
    EventBus bus;
    Renderer renderer(bus);
    ResourceManager resources;
    Scene scene;
    for (const auto& config : TemplateDialog::getTemplates())
    {
        // The previous scene's state is the opposite of what the template asks.
        renderer.setSkyboxEnabled(!config.createSkybox);
        TemplateDialog::applyTemplate(config, &scene, &resources, &renderer);
        EXPECT_EQ(renderer.isSkyboxEnabled(), config.createSkybox) << config.displayName;
    }
}

// 3D_E-1109: an import is an undo step, so it marks the scene changed and
// quitting prompts to save it.
class ImportUndoTest : public Test::GLTestFixture {};

TEST_F(ImportUndoTest, ImportIsUndoableAndMarksTheSceneChanged_1109)
{
    const std::filesystem::path dir = std::filesystem::temp_directory_path()
        / ("vestige_test_import_" + Testing::vestigeTestStamp());
    std::filesystem::create_directories(dir);
    const std::filesystem::path obj = dir / "tri.obj";
    {
        std::ofstream out(obj);
        out << "v 0 0 0\nv 1 0 0\nv 0 1 0\nvn 0 0 1\nf 1//1 2//1 3//1\n";
    }

    Scene scene("Imports");
    ResourceManager resources;
    Selection selection;
    CommandHistory history;
    ImportDialog dialog;
    dialog.setCommandHistory(&history);

    dialog.importFile(scene, resources, selection, obj, glm::vec3(0.0f));
    ASSERT_TRUE(selection.hasSelection()) << "the import made no entity";
    const uint32_t id = selection.getPrimaryId();
    ASSERT_NE(scene.findEntityById(id), nullptr);
    EXPECT_TRUE(history.isDirty());

    ASSERT_TRUE(history.canUndo());
    history.undo();
    EXPECT_EQ(scene.findEntityById(id), nullptr);

    std::error_code ec;
    std::filesystem::remove_all(dir, ec);
}
