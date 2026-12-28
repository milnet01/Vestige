// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_review_b5_l4.cpp
/// @brief Review 2026-12-03 batch 5, lane L4: editor tools, widgets, the
///        scene serializer's side-file sweep and the terrain commands.
///
/// Each test names its finding (C289 is 3D_E-1270 C-289, and so on).

#include "editor/command_history.h"
#include "editor/commands/terrain_sculpt_command.h"
#include "editor/entity_factory.h"
#include "editor/material_preview.h"
#include "editor/scene_serializer.h"
#include "editor/tools/brush_preview.h"
#include "editor/tools/cutout_tool.h"
#include "editor/tools/roof_tool.h"
#include "editor/tools/room_tool.h"
#include "editor/tools/terrain_brush.h"
#include "editor/widgets/animation_curve.h"
#include "editor/widgets/color_gradient.h"
#include "editor/widgets/curve_editor_widget.h"
#include "editor/widgets/gradient_editor_widget.h"
#include "editor/widgets/node_editor_widget.h"
#include "environment/terrain.h"
#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "renderer/material.h"
#include "renderer/shader.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"
#include "test_helpers.h"
#include "utils/atomic_write.h"
#include "utils/mesh_recipe.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <gtest/gtest.h>
#include <imgui.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

namespace Vestige
{
bool nodeEditorWidget_saveSettings(const char* data, size_t size,
                                   ax::NodeEditor::SaveReasonFlags reason,
                                   void* userPointer);
}

using namespace Vestige;
using Vestige::Test::GLTestFixture;
namespace fs = std::filesystem;

namespace
{

class ReviewB5Gl : public GLTestFixture
{
};

std::string assetDir()
{
    std::string shaders = VESTIGE_SHADER_DIR;
    return shaders.substr(0, shaders.rfind('/'));
}

TerrainConfig smallTerrain()
{
    TerrainConfig config;
    config.width = 65;
    config.depth = 65;
    config.maxLodLevels = 3;
    return config;
}

const MeshRecipe* recipeOf(const Entity& e)
{
    const auto* mr = e.getComponent<MeshRenderer>();
    return (mr && mr->getMesh()) ? mr->getMesh()->getRecipe() : nullptr;
}

} // namespace

// ---------------------------------------------------------------------------
// C-289: the brush already applied the stroke; pushing the command must not
// redo it.
// ---------------------------------------------------------------------------

TEST_F(ReviewB5Gl, SculptCommandFirstExecuteDoesNotReapplyTheStroke_C289)
{
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(smallTerrain()));

    const std::vector<float> before(16, 0.0f);
    const std::vector<float> after(16, 0.5f);
    for (int z = 0; z < 4; ++z)
    {
        for (int x = 0; x < 4; ++x)
        {
            terrain.setRawHeight(x, z, 0.5f);  // what the brush already wrote
        }
    }

    TerrainSculptCommand cmd(terrain, 0, 0, 4, 4, before, after, true);
    const std::uint64_t revision = terrain.getHeightRevision();
    cmd.execute();
    EXPECT_EQ(terrain.getHeightRevision(), revision) << "the stroke was uploaded again";
    EXPECT_FLOAT_EQ(terrain.getRawHeight(1, 1), 0.5f);

    cmd.undo();
    EXPECT_FLOAT_EQ(terrain.getRawHeight(1, 1), 0.0f);
    const std::uint64_t afterUndo = terrain.getHeightRevision();
    EXPECT_GT(afterUndo, revision);

    cmd.execute();  // a redo applies in full
    EXPECT_FLOAT_EQ(terrain.getRawHeight(1, 1), 0.5f);
    EXPECT_GT(terrain.getHeightRevision(), afterUndo);

    terrain.shutdown();
}

TEST_F(ReviewB5Gl, EndingATerrainStrokeDoesNotApplyItASecondTime_C289)
{
    Terrain terrain;
    ASSERT_TRUE(terrain.initialize(smallTerrain()));
    CommandHistory history;

    TerrainBrush brush;
    brush.setEnabled(true);
    brush.radius = 5.0f;
    const Ray ray{glm::vec3(32.0f, 20.0f, 32.0f), glm::vec3(0.0f, -1.0f, 0.0f)};

    brush.processInput(ray, true, 0.1f, terrain, history);
    const std::uint64_t duringStroke = terrain.getHeightRevision();
    ASSERT_GT(terrain.getRawHeight(32, 32), 0.0f) << "the brush raised nothing";

    brush.processInput(ray, false, 0.1f, terrain, history);
    EXPECT_TRUE(history.canUndo());
    EXPECT_EQ(terrain.getHeightRevision(), duringStroke)
        << "pushing the stroke's command re-uploaded the heights";

    terrain.shutdown();
}

// ---------------------------------------------------------------------------
// C-441: the side-file sweep leaves another scene's files alone.
// ---------------------------------------------------------------------------

TEST(ReviewB5SceneSweep, AnotherScenesFilesSurviveTheSweep_C441)
{
    const fs::path dir = fs::temp_directory_path()
        / ("vestige_b5_sweep_" + Testing::vestigeTestStamp());
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir);
    const auto touch = [&](const char* name) { std::ofstream(dir / name) << "x"; };

    touch("a.heightmap.1000-0.r32");                    // kept: this save's
    touch("a.splatmap.1000-0.splat");
    touch("a.heightmap.500-0.r32");                     // stale: swept
    touch("a.splatmap.500-0.splat");
    touch("a.heightmap.5.heightmap.1000-0.r32");        // scene "a.heightmap.5": not ours
    touch("a.splatmap.7.splatmap.9-9.splat");           // scene "a.splatmap.7": not ours

    SceneSerializer::garbageCollectEpochFiles(dir, "a", dir / "a.heightmap.1000-0.r32",
                                              dir / "a.splatmap.1000-0.splat");

    EXPECT_FALSE(fs::exists(dir / "a.heightmap.500-0.r32"));
    EXPECT_FALSE(fs::exists(dir / "a.splatmap.500-0.splat"));
    EXPECT_TRUE(fs::exists(dir / "a.heightmap.5.heightmap.1000-0.r32"));
    EXPECT_TRUE(fs::exists(dir / "a.splatmap.7.splatmap.9-9.splat"));

    fs::remove_all(dir, ec);
}

// ---------------------------------------------------------------------------
// C-443: the brush ring lies on the surface.
// ---------------------------------------------------------------------------

TEST(ReviewB5BrushPreview, RingFollowsTheSurfaceNormal_C443)
{
    const glm::vec3 center(1.0f, 2.0f, 3.0f);

    const glm::mat4 side = BrushPreviewRenderer::buildModelMatrix(
        center, glm::vec3(1.0f, 0.0f, 0.0f), 2.0f);
    const glm::vec3 ringUp = glm::vec3(side * glm::vec4(0.0f, 1.0f, 0.0f, 0.0f));
    EXPECT_NEAR(ringUp.x, 2.0f, 1e-4f);
    EXPECT_NEAR(ringUp.y, 0.0f, 1e-4f);
    EXPECT_NEAR(ringUp.z, 0.0f, 1e-4f);
    EXPECT_EQ(glm::vec3(side[3]), center);

    const glm::mat4 flat = BrushPreviewRenderer::buildModelMatrix(
        center, glm::vec3(0.0f, 1.0f, 0.0f), 2.0f);
    EXPECT_NEAR(glm::vec3(flat * glm::vec4(1.0f, 0.0f, 0.0f, 0.0f)).x, 2.0f, 1e-4f);

    const glm::mat4 down = BrushPreviewRenderer::buildModelMatrix(
        center, glm::vec3(0.0f, -1.0f, 0.0f), 2.0f);
    EXPECT_NEAR(glm::vec3(down * glm::vec4(0.0f, 1.0f, 0.0f, 0.0f)).y, -2.0f, 1e-4f);
}

// ---------------------------------------------------------------------------
// C-444: an opening is never wider than its wall.
// ---------------------------------------------------------------------------

TEST_F(ReviewB5Gl, OpeningWiderThanTheWallIsCutToTheWall_C444)
{
    ResourceManager resources;
    Scene scene;
    CommandHistory history;
    Entity* wall = EntityFactory::createWall(scene, resources, glm::vec3(0.0f));
    ASSERT_NE(wall, nullptr);
    const MeshRecipe* before = recipeOf(*wall);
    ASSERT_NE(before, nullptr);
    const float wallWidth = before->width;
    ASSERT_LT(wallWidth, 8.0f);

    CutoutTool tool;
    tool.activate();
    tool.selectWall(wall->getId(), scene);
    tool.openingWidth = 8.0f;
    tool.applyOpening(scene, history);

    const MeshRecipe* after = recipeOf(*wall);
    ASSERT_NE(after, nullptr);
    ASSERT_EQ(after->openings.size(), 1u);
    EXPECT_LE(after->openings[0].width, wallWidth);
}

// ---------------------------------------------------------------------------
// C-445: typed negative sizes never reach the builders.
// ---------------------------------------------------------------------------

TEST_F(ReviewB5Gl, RoomWithTypedNegativeSizesStillBuildsLoadableWalls_C445)
{
    ResourceManager resources;
    Scene scene;
    CommandHistory history;
    RoomTool tool;
    tool.roomWidth = -5.0f;
    tool.roomDepth = 0.0f;
    tool.roomHeight = -1.0f;
    tool.wallThickness = -0.2f;
    tool.activateClickMode();
    ASSERT_TRUE(tool.processClick(glm::vec3(0.0f), scene, resources, history));

    const Entity& room = *scene.getRoot()->getChildren().back();
    ASSERT_FALSE(room.getChildren().empty());
    const MeshRecipe* wall = recipeOf(*room.getChildren().front());
    ASSERT_NE(wall, nullptr);
    EXPECT_GT(wall->width, 0.0f);
    EXPECT_GT(wall->height, 0.0f);
    EXPECT_GT(wall->thickness, 0.0f);
}

TEST_F(ReviewB5Gl, RoofWithTypedNegativeSizesStillBuildsALoadableRoof_C445)
{
    ResourceManager resources;
    Scene scene;
    CommandHistory history;
    RoofTool tool;
    tool.roofWidth = -4.0f;
    tool.roofDepth = -4.0f;
    tool.peakHeight = -1.0f;
    tool.overhang = -2.0f;
    tool.activate();
    tool.beginPlacing();
    ASSERT_TRUE(tool.processClick(glm::vec3(0.0f), scene, resources, history));

    const MeshRecipe* roof = recipeOf(*scene.getRoot()->getChildren().back());
    ASSERT_NE(roof, nullptr);
    EXPECT_GT(roof->width, 0.0f);
    EXPECT_GT(roof->depth, 0.0f);
    EXPECT_GE(roof->peakHeight, 0.0f);
    EXPECT_GE(roof->overhang, 0.0f);
}

// ---------------------------------------------------------------------------
// C-447: out-of-range gradient colours do not bleed into other channels.
// ---------------------------------------------------------------------------

TEST(ReviewB5Gradient, OutOfRangeColoursAreClampedBeforePacking_C447)
{
    EXPECT_EQ(gradientColorToU32(glm::vec4(2.0f, -1.0f, 0.5f, 3.0f)),
              IM_COL32(255, 0, 127, 255));
    EXPECT_EQ(gradientColorToU32(glm::vec4(0.0f, 0.0f, 0.0f, 0.2f), true),
              IM_COL32(0, 0, 0, 255));
    EXPECT_EQ(gradientColorToU32(glm::vec4(1.0f, 1.0f, 1.0f, 0.0f)),
              IM_COL32(255, 255, 255, 0));
}

// ---------------------------------------------------------------------------
// C-446: a right-click delete during a drag leaves the neighbour alone.
// ---------------------------------------------------------------------------

class ReviewB5Widgets : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(1000.0f, 800.0f);
        io.DeltaTime = 1.0f / 60.0f;
        io.ConfigInputTrickleEventQueue = false;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.Fonts->AddFontDefault();
    }

    void TearDown() override { ImGui::DestroyContext(); }

    template <typename Draw>
    ImVec2 frame(Draw draw)
    {
        ImGui::NewFrame();
        ImGui::SetNextWindowPos(ImVec2(50.0f, 50.0f));
        ImGui::SetNextWindowSize(ImVec2(500.0f, 400.0f));
        ImGui::Begin("w", nullptr,
                     ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize
                         | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoScrollbar
                         | ImGuiWindowFlags_NoSavedSettings);
        const ImVec2 origin = ImGui::GetCursorScreenPos();
        draw();
        ImGui::End();
        ImGui::Render();
        return origin;
    }

    /// Warm up, press the left button on (x, y) in the grab, then press the
    /// right button there as well. Returns after the right-click frame.
    template <typename Draw>
    void dragThenRightClick(Draw draw, float idleX, float idleY, float grabX, float grabY)
    {
        ImGuiIO& io = ImGui::GetIO();
        io.AddMousePosEvent(idleX, idleY);
        frame(draw);
        frame(draw);
        io.AddMousePosEvent(grabX, grabY);
        io.AddMouseButtonEvent(0, true);
        frame(draw);
        io.AddMouseButtonEvent(1, true);
        frame(draw);
    }
};

TEST_F(ReviewB5Widgets, DeletingAPointMidDragDoesNotDragItsNeighbour_C446)
{
    AnimationCurve curve;
    curve.keyframes = {{0.0f, 0.5f}, {0.3f, 0.5f}, {0.6f, 0.5f}, {1.0f, 0.5f}};
    const auto draw = [&] { drawCurveEditor("c", curve, 300.0f, 100.0f); };

    const ImVec2 o = frame(draw);
    dragThenRightClick(draw, o.x + 150.0f, o.y + 90.0f,
                       o.x + 0.3f * 300.0f, o.y + 0.5f * 100.0f);

    ASSERT_EQ(curve.keyframes.size(), 3u) << "the right-click did not delete the point";
    EXPECT_NEAR(curve.keyframes[1].time, 0.6f, 1e-3f)
        << "the next point was dragged to the mouse";
}

TEST_F(ReviewB5Widgets, DeletingAStopMidDragDoesNotDragItsNeighbour_C446)
{
    ColorGradient gradient;
    gradient.stops = {{0.0f, {1, 0, 0, 1}}, {0.3f, {0, 1, 0, 1}},
                      {0.6f, {0, 0, 1, 1}}, {1.0f, {1, 1, 1, 1}}};
    const auto draw = [&] { drawGradientEditor("g", gradient, 300.0f, 30.0f); };

    const ImVec2 o = frame(draw);
    // The marker's hit area sits 48 px below the widget's top edge.
    dragThenRightClick(draw, o.x + 150.0f, o.y + 20.0f,
                       o.x + 0.3f * 300.0f, o.y + 48.0f);

    ASSERT_EQ(gradient.stops.size(), 3u) << "the right-click did not delete the stop";
    EXPECT_NEAR(gradient.stops[1].position, 0.6f, 1e-3f)
        << "the next stop was dragged to the mouse";
}

// ---------------------------------------------------------------------------
// C-448: the node-editor layout is saved atomically.
// ---------------------------------------------------------------------------

#ifdef VESTIGE_TEST_HOOKS
TEST(ReviewB5NodeEditor, AFailedSaveLeavesTheOldLayoutFile_C448)
{
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = ImVec2(1000.0f, 800.0f);
    io.Fonts->AddFontDefault();

    const fs::path file = fs::temp_directory_path()
        / ("vestige_b5_node_editor_" + Testing::vestigeTestStamp() + ".json");
    {
        std::ofstream out(file, std::ios::binary);
        out << "{\"nodes\":{}}";
    }
    const auto readAll = [&]
    {
        std::ifstream in(file, std::ios::binary);
        std::ostringstream buf;
        buf << in.rdbuf();
        return buf.str();
    };

    {
        NodeEditorWidget widget;
        widget.initialize(file.string());
        const std::string payload = "{\"nodes\":{\"node:7\":{}}}";
        const auto reason = static_cast<ax::NodeEditor::SaveReasonFlags>(0u);

        // Up to the process id: the same for every write of this file.
        const std::string temp = AtomicWrite::TestHooks::nextTempPath(file).filename().string();
        const std::string tempStart = temp.substr(0, temp.rfind('-'));

        AtomicWrite::TestHooks::forceNextWriteFailure(AtomicWrite::Status::TempWriteFailed);
        EXPECT_FALSE(nodeEditorWidget_saveSettings(payload.data(), payload.size(), reason, &widget));
        EXPECT_EQ(readAll(), "{\"nodes\":{}}") << "a failed save clobbered the old file";
        AtomicWrite::TestHooks::clearForcedFailure();

        EXPECT_TRUE(nodeEditorWidget_saveSettings(payload.data(), payload.size(), reason, &widget));
        EXPECT_EQ(readAll(), payload);
        for (const auto& entry : fs::directory_iterator(file.parent_path()))
        {
            const std::string name = entry.path().filename().string();
            EXPECT_TRUE(name.rfind(tempStart, 0) != 0) << "a temp file was left behind: " << name;
        }

        widget.shutdown();
    }
    ImGui::DestroyContext();
    std::error_code ec;
    fs::remove(file, ec);
}
#endif

// ---------------------------------------------------------------------------
// C-639: the material preview leaves the caller's GL state.
// ---------------------------------------------------------------------------

TEST_F(ReviewB5Gl, MaterialPreviewRestoresClearColourProgramAndTexture_C639)
{
    MaterialPreview preview;
    ASSERT_TRUE(preview.initialize(assetDir(), 64));

    Shader callerShader;
    ASSERT_TRUE(callerShader.loadFromFiles(assetDir() + "/shaders/brush_preview.vert.glsl",
                                           assetDir() + "/shaders/brush_preview.frag.glsl"));
    callerShader.use();
    GLint program = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &program);
    ASSERT_NE(program, 0);

    GLuint texture = 0;
    glCreateTextures(GL_TEXTURE_2D, 1, &texture);
    glTextureStorage2D(texture, 1, GL_RGBA8, 1, 1);
    glActiveTexture(GL_TEXTURE0);
    glBindTextureUnit(0, texture);
    glClearColor(0.31f, 0.62f, 0.93f, 1.0f);

    Material material;
    {
        // llvmpipe keeps process-lifetime pipe state from the first draw: not ours.
        Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
        preview.render(material);
    }

    GLfloat clear[4] = {};
    glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
    EXPECT_FLOAT_EQ(clear[0], 0.31f);
    EXPECT_FLOAT_EQ(clear[1], 0.62f);
    EXPECT_FLOAT_EQ(clear[2], 0.93f);

    GLint nowProgram = 0;
    glGetIntegerv(GL_CURRENT_PROGRAM, &nowProgram);
    EXPECT_EQ(nowProgram, program) << "the caller's shader program was left unbound";

    glActiveTexture(GL_TEXTURE0);
    GLint nowTexture = 0;
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &nowTexture);
    EXPECT_EQ(static_cast<GLuint>(nowTexture), texture) << "unit 0's texture was replaced";

    glBindTextureUnit(0, 0);
    glDeleteTextures(1, &texture);
    glUseProgram(0);
    glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
    preview.cleanup();
}

// ---------------------------------------------------------------------------
// R-12-14: the room tool previews its outline.
// ---------------------------------------------------------------------------

TEST(ReviewB5RoomTool, PreviewOutlineHasTheRoomsFootprintAndHeight_R1214)
{
    RoomTool tool;
    tool.roomWidth = 6.0f;
    tool.roomDepth = 2.0f;
    tool.roomHeight = 3.0f;

    const std::vector<glm::vec3> segments = tool.getPreviewSegments(glm::vec3(10.0f, 1.0f, 20.0f));
    ASSERT_EQ(segments.size(), 24u);  // 12 edges, two points each

    glm::vec3 lo(1e9f);
    glm::vec3 hi(-1e9f);
    for (const glm::vec3& p : segments)
    {
        lo = glm::min(lo, p);
        hi = glm::max(hi, p);
    }
    EXPECT_NEAR(lo.x, 7.0f, 1e-4f);
    EXPECT_NEAR(hi.x, 13.0f, 1e-4f);
    EXPECT_NEAR(lo.z, 19.0f, 1e-4f);
    EXPECT_NEAR(hi.z, 21.0f, 1e-4f);
    EXPECT_NEAR(lo.y, 1.0f, 1e-4f);
    EXPECT_NEAR(hi.y, 4.0f, 1e-4f);
}
