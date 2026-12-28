// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_architectural_tools.cpp
/// @brief Unit tests for architectural tool state machines (Wall, Room, Cutout, Roof, Stair).
///
/// The four lifecycle contracts shared by every architectural tool —
/// starts-inactive, activate-makes-active, cancel-after-activate-resets,
/// cancel-when-inactive-is-noop — are exercised once via a TYPED_TEST
/// suite parametrised over a `ToolTraits<T>` table. Adding a new tool
/// only needs a new traits specialisation; all four contracts apply
/// automatically. Tool-specific tests (default parameters, modifiable
/// fields, mode variants) remain as ordinary `TEST` blocks below.

#include "editor/editor.h"
#include "editor/tools/wall_tool.h"
#include "editor/tools/room_tool.h"
#include "editor/tools/cutout_tool.h"
#include "editor/tools/roof_tool.h"
#include "editor/tools/stair_tool.h"
#include "editor/command_history.h"
#include "editor/entity_factory.h"
#include "gl_test_fixture.h"
#include "environment/terrain.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"
#include "utils/wall_mesh.h"

#include <glad/gl.h>
#include <GLFW/glfw3.h>
#include <glm/glm.hpp>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <string>

#include <gtest/gtest.h>

using namespace Vestige;

// =============================================================================
// Shared lifecycle contract — TYPED_TEST over all architectural tools
// =============================================================================

namespace {

/// @brief Per-tool traits: how to canonically activate the tool and what
///        state is expected before / after.
///
/// `RoomTool` has no plain `activate()` — it has `activateClickMode()` and
/// `activateDimensionMode()`. The traits pick `activateClickMode()` as the
/// canonical activation for the shared contract; `activateDimensionMode()`
/// is exercised by a tool-specific TEST below.
template <typename T>
struct ToolTraits;

template <>
struct ToolTraits<WallTool>
{
    static void activate(WallTool& t) { t.activate(); }
    static auto activeState() { return WallTool::State::WAITING_START; }
    static auto inactiveState() { return WallTool::State::INACTIVE; }
};

template <>
struct ToolTraits<RoomTool>
{
    static void activate(RoomTool& t) { t.activateClickMode(); }
    static auto activeState() { return RoomTool::State::WAITING_CORNER; }
    static auto inactiveState() { return RoomTool::State::INACTIVE; }
};

template <>
struct ToolTraits<CutoutTool>
{
    static void activate(CutoutTool& t) { t.activate(); }
    static auto activeState() { return CutoutTool::State::SELECT_WALL; }
    static auto inactiveState() { return CutoutTool::State::INACTIVE; }
};

template <>
struct ToolTraits<RoofTool>
{
    static void activate(RoofTool& t) { t.activate(); }
    static auto activeState() { return RoofTool::State::CONFIGURE; }
    static auto inactiveState() { return RoofTool::State::INACTIVE; }
};

template <>
struct ToolTraits<StairTool>
{
    static void activate(StairTool& t) { t.activate(); }
    static auto activeState() { return StairTool::State::CONFIGURE; }
    static auto inactiveState() { return StairTool::State::INACTIVE; }
};

template <typename T>
class ArchitecturalToolLifecycle : public ::testing::Test {};

using AllArchitecturalTools = ::testing::Types<
    WallTool, RoomTool, CutoutTool, RoofTool, StairTool>;

}  // namespace

TYPED_TEST_SUITE(ArchitecturalToolLifecycle, AllArchitecturalTools);

TYPED_TEST(ArchitecturalToolLifecycle, StartsInactive)
{
    TypeParam tool;
    EXPECT_EQ(tool.getState(), ToolTraits<TypeParam>::inactiveState());
    EXPECT_FALSE(tool.isActive());
}

TYPED_TEST(ArchitecturalToolLifecycle, ActivateMakesActive)
{
    TypeParam tool;
    ToolTraits<TypeParam>::activate(tool);
    EXPECT_EQ(tool.getState(), ToolTraits<TypeParam>::activeState());
    EXPECT_TRUE(tool.isActive());
}

TYPED_TEST(ArchitecturalToolLifecycle, CancelAfterActivateResetsToInactive)
{
    TypeParam tool;
    ToolTraits<TypeParam>::activate(tool);
    EXPECT_TRUE(tool.isActive());

    tool.cancel();
    EXPECT_EQ(tool.getState(), ToolTraits<TypeParam>::inactiveState());
    EXPECT_FALSE(tool.isActive());
}

TYPED_TEST(ArchitecturalToolLifecycle, CancelWhenInactiveIsNoOp)
{
    TypeParam tool;
    tool.cancel();
    EXPECT_EQ(tool.getState(), ToolTraits<TypeParam>::inactiveState());
    EXPECT_FALSE(tool.isActive());
}

// =============================================================================
// WallTool — tool-specific tests
// =============================================================================

TEST(WallToolTest, DefaultParameters)
{
    WallTool tool;
    EXPECT_FLOAT_EQ(tool.height, 3.0f);
    EXPECT_FLOAT_EQ(tool.thickness, 0.2f);
}

TEST(WallToolTest, DoubleActivateStaysInWaitingStart)
{
    WallTool tool;
    tool.activate();
    tool.activate();
    EXPECT_EQ(tool.getState(), WallTool::State::WAITING_START);
    EXPECT_TRUE(tool.isActive());
}

// A placed wall runs from the first click to the second and stands on the
// clicked ground: its bottom-edge ends land on the two click points, whatever
// the drag direction. Mesh upload needs a GL context.
class WallToolPlacementTest : public Vestige::Test::GLTestFixture
{
};

TEST_F(WallToolPlacementTest, WallSpansTheTwoClicksAndStandsOnTheGround)
{
    Scene scene;
    ResourceManager resources;
    CommandHistory history;
    WallTool tool;
    tool.activate();

    // Ground at y = 0.5. First wall dragged along +X, second along +Z.
    const glm::vec3 a(0.0f, 0.5f, 0.0f);
    const glm::vec3 b(4.0f, 0.5f, 0.0f);
    const glm::vec3 c(4.0f, 0.5f, 3.0f);
    ASSERT_TRUE(tool.processClick(a, scene, resources, history));
    ASSERT_TRUE(tool.processClick(b, scene, resources, history));
    ASSERT_TRUE(tool.processClick(c, scene, resources, history));

    scene.update(0.0f);  // refreshes the cached world matrices

    const auto& walls = scene.getRoot()->getChildren();
    ASSERT_EQ(walls.size(), 2u);

    const glm::vec3 starts[] = {a, b};
    const glm::vec3 ends[] = {b, c};
    for (size_t i = 0; i < 2; ++i)
    {
        const float halfWidth = glm::length(ends[i] - starts[i]) * 0.5f;
        const glm::mat4 world = walls[i]->getWorldMatrix();
        const glm::vec3 lowEnd = glm::vec3(world * glm::vec4(-halfWidth, 0.0f, 0.0f, 1.0f));
        const glm::vec3 highEnd = glm::vec3(world * glm::vec4(halfWidth, 0.0f, 0.0f, 1.0f));
        SCOPED_TRACE("wall " + std::to_string(i));
        EXPECT_NEAR(glm::length(lowEnd - starts[i]), 0.0f, 1e-3f);
        EXPECT_NEAR(glm::length(highEnd - ends[i]), 0.0f, 1e-3f);
    }
}

// 3D_E-1798: on uneven ground a wall leaves no gap under it, and at both ends
// it is as high above the ground as asked.
class WallOnTerrainTest : public Vestige::Test::GLTestFixture
{
protected:
    /// A 32 m square of ground, one height sample per metre, centred on 0, 0.
    void shapeGround(float (*heightAt)(float x, float z))
    {
        TerrainConfig config;
        config.width = 33;
        config.depth = 33;
        config.spacingX = 1.0f;
        config.spacingZ = 1.0f;
        config.origin = glm::vec3(-16.0f, 0.0f, -16.0f);
        ASSERT_TRUE(terrain.initialize(config));
        for (int z = 0; z < 33; ++z)
        {
            for (int x = 0; x < 33; ++x)
            {
                const float height = heightAt(static_cast<float>(x - 16), static_cast<float>(z - 16));
                terrain.setRawHeight(x, z, height / config.heightScale);
            }
        }
    }

    glm::vec3 ground(float x, float z) const { return {x, terrain.getHeight(x, z), z}; }

    void checkWall(const glm::vec3& start, const glm::vec3& end)
    {
        WallTool tool;
        tool.activate();
        ASSERT_TRUE(tool.processClick(start, scene, resources, history, &terrain));
        ASSERT_TRUE(tool.processClick(end, scene, resources, history, &terrain));
        scene.update(0.0f);
        Entity* wall = scene.findEntity("Wall");
        ASSERT_NE(wall, nullptr);
        const MeshRecipe* recipe = wall->getComponent<MeshRenderer>()->getMesh()->getRecipe();
        ASSERT_NE(recipe, nullptr);
        const ProceduralMeshData mesh = generateWallMesh(*recipe);
        const glm::mat4 world = wall->getWorldMatrix();

        // The four corners of the foot, and the top at each end.
        float footAt[2] = {1e9f, 1e9f};
        float topAt[2] = {-1e9f, -1e9f};
        glm::vec3 endOf[2] = {start, end};
        for (const Vertex& vertex : mesh.vertices)
        {
            const glm::vec3 point(world * glm::vec4(vertex.position, 1.0f));
            const int side = vertex.position.x < 0.0f ? 0 : 1;
            footAt[side] = std::min(footAt[side], point.y);
            topAt[side] = std::max(topAt[side], point.y);
        }
        for (int side = 0; side < 2; ++side)
        {
            EXPECT_NEAR(topAt[side] - endOf[side].y, tool.height, 1e-3f) << "end " << side;
        }

        // The foot runs straight between the two ends; the ground is above it.
        const glm::vec3 along = end - start;
        const glm::vec3 across =
            glm::normalize(glm::vec3(-along.z, 0.0f, along.x)) * (tool.thickness * 0.5f);
        for (int i = 0; i <= 200; ++i)
        {
            const float t = static_cast<float>(i) / 200.0f;
            const float foot = footAt[0] + (footAt[1] - footAt[0]) * t;
            for (const float side : {-1.0f, 0.0f, 1.0f})
            {
                const glm::vec3 at = start + along * t + across * side;
                ASSERT_LE(foot, terrain.getHeight(at.x, at.z) + 1e-3f)
                    << "a gap at " << t << " of the wall, face " << side;
            }
        }
    }

    Terrain terrain;
    Scene scene{"Walls"};
    ResourceManager resources;
    CommandHistory history;
};

TEST_F(WallOnTerrainTest, UphillAndAcrossASlope_1798)
{
    shapeGround([](float x, float) { return x + 32.0f; });
    checkWall(ground(-4.0f, 0.0f), ground(5.0f, 5.0f));
    ASSERT_TRUE(scene.removeEntity(scene.findEntity("Wall")->getId()));
    checkWall(ground(3.0f, -4.0f), ground(3.0f, 5.0f));
}

TEST_F(WallOnTerrainTest, AcrossAValley_1798)
{
    shapeGround([](float x, float) { return std::abs(x) * 0.6f + 0.5f; });
    checkWall(ground(-3.0f, 0.0f), ground(3.0f, 1.0f));
}

// A door cut in such a wall starts at the ground line and keeps the rest.
TEST(WallMesh, ADoorLeavesTheRiseAndTheFooting_1798)
{
    MeshRecipe wall;
    wall.width = 4.0f;
    wall.height = 3.0f;
    wall.thickness = 0.2f;
    wall.rise = 1.0f;
    wall.footing = 0.5f;
    wall.openings.push_back({1.5f, 0.0f, 1.0f, 2.0f});
    const ProceduralMeshData mesh = generateWallMesh(wall);
    bool hasThreshold = false;
    float lowest = 0.0f;
    float highest = 0.0f;
    for (const Vertex& vertex : mesh.vertices)
    {
        const float aboveLine = vertex.position.y - vertex.position.x * 0.25f;
        lowest = std::min(lowest, aboveLine);
        highest = std::max(highest, aboveLine);
        hasThreshold = hasThreshold || std::abs(aboveLine) < 1e-4f;
        EXPECT_NEAR(glm::length(vertex.normal), 1.0f, 1e-4f);
    }
    EXPECT_NEAR(lowest, -0.5f, 1e-4f);
    EXPECT_NEAR(highest, 3.0f, 1e-4f);
    EXPECT_TRUE(hasThreshold);
}

// =============================================================================
// RoomTool — tool-specific tests (mode variants + parameters)
// =============================================================================

TEST(RoomToolTest, ActivateDimensionModeShowsDialog)
{
    RoomTool tool;
    tool.activateDimensionMode();
    EXPECT_EQ(tool.getState(), RoomTool::State::DIMENSION_INPUT);
    EXPECT_TRUE(tool.isActive());
    EXPECT_TRUE(tool.showingDialog());
}

TEST(RoomToolTest, ActivateClickModeDoesNotShowDialog)
{
    RoomTool tool;
    tool.activateClickMode();
    EXPECT_FALSE(tool.showingDialog());
}

TEST(RoomToolTest, StartsWithNoDialog)
{
    RoomTool tool;
    EXPECT_FALSE(tool.showingDialog());
}

TEST(RoomToolTest, DefaultParameters)
{
    RoomTool tool;
    EXPECT_FLOAT_EQ(tool.roomWidth, 4.0f);
    EXPECT_FLOAT_EQ(tool.roomDepth, 4.0f);
    EXPECT_FLOAT_EQ(tool.roomHeight, 3.0f);
    EXPECT_FLOAT_EQ(tool.wallThickness, 0.2f);
    EXPECT_TRUE(tool.includeFloor);
    EXPECT_FALSE(tool.includeCeiling);
}

// =============================================================================
// CutoutTool — tool-specific tests
// =============================================================================

TEST(CutoutToolTest, StartsWithNoDialog)
{
    CutoutTool tool;
    EXPECT_FALSE(tool.showingDialog());
}

TEST(CutoutToolTest, DefaultParameters)
{
    CutoutTool tool;
    EXPECT_EQ(tool.openingType, CutoutTool::OpeningType::DOOR);
    EXPECT_FLOAT_EQ(tool.openingWidth, 0.9f);
    EXPECT_FLOAT_EQ(tool.openingHeight, 2.1f);
    EXPECT_FLOAT_EQ(tool.sillHeight, 0.0f);
    EXPECT_FLOAT_EQ(tool.xPosition, 0.5f);
}

class CutoutToolDialogTest : public Vestige::Test::GLTestFixture
{
};

TEST_F(CutoutToolDialogTest, ShowingDialogOnlyInConfigureState_T04)
{
    ResourceManager resources;
    Scene scene;
    Entity* wall = EntityFactory::createWall(scene, resources, glm::vec3(0.0f));
    ASSERT_NE(wall, nullptr);

    CutoutTool tool;
    EXPECT_FALSE(tool.showingDialog());

    tool.activate();
    EXPECT_FALSE(tool.showingDialog()); // SELECT_WALL, not CONFIGURE

    tool.selectWall(wall->getId(), scene);
    ASSERT_EQ(tool.getState(), CutoutTool::State::CONFIGURE);
    EXPECT_TRUE(tool.showingDialog());

    tool.cancel();
    EXPECT_FALSE(tool.showingDialog());
}

// =============================================================================
// RoofTool — tool-specific tests
// =============================================================================

TEST(RoofToolTest, StartsWithNoPanel)
{
    RoofTool tool;
    EXPECT_FALSE(tool.showingPanel());
}

TEST(RoofToolTest, ActivateShowsPanel)
{
    RoofTool tool;
    tool.activate();
    EXPECT_TRUE(tool.showingPanel());
}

TEST(RoofToolTest, CancelHidesPanel)
{
    RoofTool tool;
    tool.activate();
    tool.cancel();
    EXPECT_FALSE(tool.showingPanel());
}

TEST(RoofToolTest, DefaultParameters)
{
    RoofTool tool;
    EXPECT_EQ(tool.roofType, RoofType::GABLE);
    EXPECT_FLOAT_EQ(tool.roofWidth, 4.0f);
    EXPECT_FLOAT_EQ(tool.roofDepth, 4.0f);
    EXPECT_FLOAT_EQ(tool.peakHeight, 1.5f);
    EXPECT_FLOAT_EQ(tool.overhang, 0.3f);
}

// =============================================================================
// StairTool — tool-specific tests
// =============================================================================

TEST(StairToolTest, StartsWithNoPanel)
{
    StairTool tool;
    EXPECT_FALSE(tool.showingPanel());
}

TEST(StairToolTest, ActivateShowsPanel)
{
    StairTool tool;
    tool.activate();
    EXPECT_TRUE(tool.showingPanel());
}

TEST(StairToolTest, CancelHidesPanel)
{
    StairTool tool;
    tool.activate();
    tool.cancel();
    EXPECT_FALSE(tool.showingPanel());
}

TEST(StairToolTest, DefaultParameters)
{
    StairTool tool;
    EXPECT_EQ(tool.stairType, StairType::STRAIGHT);
    EXPECT_FLOAT_EQ(tool.totalHeight, 3.0f);
    EXPECT_FLOAT_EQ(tool.stepHeight, 0.18f);
    EXPECT_FLOAT_EQ(tool.stepDepth, 0.28f);
    EXPECT_FLOAT_EQ(tool.width, 1.0f);
    EXPECT_FLOAT_EQ(tool.innerRadius, 0.3f);
    EXPECT_FLOAT_EQ(tool.outerRadius, 1.5f);
    EXPECT_FLOAT_EQ(tool.totalAngle, 360.0f);
}

// 3D_E-0874: the panel's step count is the count the builder makes.
// 3.0 m / 0.178 m = 16.85: the builder rounds to 17 steps.
TEST(StairToolTest, StepCountMatchesTheBuiltStairs)
{
    StairTool tool;
    tool.totalHeight = 3.0f;
    tool.stepHeight = 0.178f;
    EXPECT_EQ(tool.getStepCount(), 17);
}

// 3D_E-1797: Escape turns off the tool in hand; only then would it start Play.
TEST(EditorModeTools, EscapeTurnsOffTheToolInHandFirst_1797)
{
    Editor editor;
    EXPECT_FALSE(editor.cancelPlacementTool()) << "with no tool on, Escape plays";
    editor.getWallTool().activate();
    EXPECT_TRUE(editor.cancelPlacementTool());
    EXPECT_FALSE(editor.getWallTool().isActive());
    EXPECT_FALSE(editor.cancelPlacementTool());
}

// 3D_E-1797: the real editor, drawing a frame in Play mode, passes Ctrl+Q on.
class EditorShortcutsGlTest : public Vestige::Test::GLTestFixture
{
};

TEST_F(EditorShortcutsGlTest, CtrlQInPlayModeAsksTheEngineToQuit_1797)
{
    Editor editor;
    const std::string assets = std::filesystem::path(VESTIGE_FONT_DIR).parent_path().string();
    ASSERT_TRUE(editor.initialize(glfwGetCurrentContext(), assets));
    editor.setMode(EditorMode::PLAY);
    const auto frames = [&editor](int count)
    {
        for (int i = 0; i < count; ++i)
        {
            editor.prepareFrame();
            editor.drawPanels(nullptr, nullptr, nullptr, nullptr, nullptr);
            editor.endFrame();
        }
    };
    frames(3);
    EXPECT_FALSE(editor.takeQuitRequest());
    ImGui::GetIO().AddKeyEvent(ImGuiMod_Ctrl, true);
    ImGui::GetIO().AddKeyEvent(ImGuiKey_Q, true);
    frames(5);
    EXPECT_TRUE(editor.takeQuitRequest()) << "nobody passed Ctrl+Q on";
    EXPECT_FALSE(editor.takeQuitRequest()) << "once is enough";
}

// 3D_E-1137: leaving edit mode closes the tool dialogs, which edit a scene
// that play mode does not hand the editor.
TEST(EditorModeTools, EnteringPlayModeClosesTheToolDialogs_1137)
{
    Editor editor;
    editor.getRoomTool().activateDimensionMode();
    ASSERT_TRUE(editor.getRoomTool().showingDialog());
    editor.getStairTool().activate();
    ASSERT_TRUE(editor.getStairTool().showingPanel());

    editor.toggleMode();
    ASSERT_EQ(editor.getMode(), EditorMode::PLAY);
    EXPECT_FALSE(editor.getRoomTool().showingDialog());
    EXPECT_FALSE(editor.getStairTool().showingPanel());
}
