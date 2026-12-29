// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_editor_viewport_tools.cpp
/// @brief 3D_E-1567 and 3D_E-1666: brushes and placement tools act where the
///        user points and only there. A press that starts on a panel does
///        nothing, a stroke leaves the selection alone, one tool is on at a
///        time, and the door tool and the ruler use what is drawn under the
///        click.
///
/// Drives the real Editor through an ImGui context with no window: a
/// "Viewport" window beside a "Panel" window, and a mouse over both.
#include "gl_test_fixture.h"
#include "lsan_guard.h"

#include "core/event_bus.h"
#include "editor/editor.h"
#include "environment/foliage_manager.h"
#include "environment/terrain.h"
#include "renderer/camera.h"
#include "renderer/material.h"
#include "renderer/renderer.h"
#include "resource/resource_manager.h"
#include "scene/entity.h"
#include "scene/mesh_renderer.h"
#include "scene/scene.h"
#include "scene/tilemap_component.h"
#include "utils/procedural_mesh.h"

#include <gtest/gtest.h>
#include <imgui.h>
#include <ImGuizmo.h>

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Vestige::Test
{
namespace
{

constexpr int kWidth = 400;
constexpr int kHeight = 300;
const glm::vec2 kOnPanel(500.0f, 150.0f);
const glm::vec2 kInViewport(200.0f, 200.0f);

class EditorViewportToolsTest : public GLTestFixture
{
protected:
    Editor m_editor;
    FoliageManager m_foliage;
    Terrain m_terrain;
    ResourceManager m_resources;
    Scene m_scene{"Test"};
    // Above and in front of the origin, looking down at it.
    Camera m_camera{glm::vec3(0.0f, 20.0f, 20.0f), -90.0f, -45.0f};
    Terrain* m_shownTerrain = nullptr;
    std::function<void()> m_afterRender;

    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(700.0f, 400.0f);
        io.DeltaTime = 1.0f / 60.0f;
        io.ConfigInputTrickleEventQueue = false;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.Fonts->AddFontDefault();

        m_editor.setFoliageManager(&m_foliage);
        m_editor.setResourceManager(&m_resources);
        moveTo(kInViewport);
        frame();
        frame();
    }

    void TearDown() override
    {
        if (ImGui::GetCurrentContext() != nullptr)
        {
            ImGui::DestroyContext();
        }
    }

    /// One editor frame, in the order Engine::run() has it.
    void frame()
    {
        ImGui::NewFrame();
        ImGuizmo::BeginFrame();
        m_editor.processViewportClick(kWidth, kHeight, m_shownTerrain);
        m_editor.processTools(m_camera, &m_scene, m_shownTerrain, 1.0f / 60.0f);
        if (m_afterRender)
        {
            m_afterRender();
        }

        const ImGuiWindowFlags flags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove;
        const ImVec2 size(static_cast<float>(kWidth), static_cast<float>(kHeight));
        ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
        ImGui::SetNextWindowSize(size);
        ImGui::Begin("Viewport", nullptr, flags);
        m_editor.setViewportArea(glm::vec2(0.0f), glm::vec2(size.x, size.y),
                                 ImGui::IsWindowHovered());
        m_editor.drawGizmo(&m_camera, &m_scene);
        ImGui::End();
        ImGui::SetNextWindowPos(ImVec2(size.x, 0.0f));
        ImGui::SetNextWindowSize(ImVec2(300.0f, size.y));
        ImGui::Begin("Panel", nullptr, flags);
        ImGui::End();
        ImGui::Render();
    }

    static void moveTo(const glm::vec2& at) { ImGui::GetIO().AddMousePosEvent(at.x, at.y); }

    void press(const glm::vec2& at)
    {
        moveTo(at);
        frame();
        ImGui::GetIO().AddMouseButtonEvent(0, true);
        frame();
    }

    void release()
    {
        ImGui::GetIO().AddMouseButtonEvent(0, false);
        frame();
    }

    void drag(const glm::vec2& from, const glm::vec2& to)
    {
        for (int i = 1; i <= 10; ++i)
        {
            moveTo(from + (to - from) * (static_cast<float>(i) / 10.0f));
            frame();
        }
    }

    /// Where the camera shows a world point, in screen pixels.
    glm::vec2 onScreen(const glm::vec3& world) const
    {
        const float aspect = static_cast<float>(kWidth) / static_cast<float>(kHeight);
        const glm::vec4 clip = m_camera.getProjectionMatrix(aspect) * m_camera.getViewMatrix()
                             * glm::vec4(world, 1.0f);
        return glm::vec2((clip.x / clip.w * 0.5f + 0.5f) * static_cast<float>(kWidth),
                         (0.5f - clip.y / clip.w * 0.5f) * static_cast<float>(kHeight));
    }

    void showFlatTerrain()
    {
        TerrainConfig config;
        config.width = 65;
        config.depth = 65;
        config.origin = glm::vec3(-32.0f, 0.0f, -32.0f);
        ASSERT_TRUE(m_terrain.initialize(config));
        m_shownTerrain = &m_terrain;
    }

    void turnOnPlantBrush()
    {
        m_editor.getBrushTool().setEnabled(true, m_foliage, m_editor.getCommandHistory());
        frame();
    }
};

} // namespace

// --- 3D_E-1567, part 1 ---

TEST_F(EditorViewportToolsTest, APanelDragPaintsNothing_1567)
{
    showFlatTerrain();
    const std::vector<float> flat = m_terrain.getHeights();

    const auto dragOnThePanelAndBackOverTheViewport = [this]()
    {
        press(kOnPanel);
        drag(kOnPanel, glm::vec2(600.0f, 250.0f));
        drag(glm::vec2(600.0f, 250.0f), kInViewport);  // still held
        release();
    };

    turnOnPlantBrush();
    dragOnThePanelAndBackOverTheViewport();
    EXPECT_EQ(m_foliage.getTotalFoliageCount(), 0);

    m_editor.getTerrainBrush().setEnabled(true);
    frame();
    dragOnThePanelAndBackOverTheViewport();
    EXPECT_EQ(m_terrain.getHeights(), flat);

    m_editor.getWallTool().activate();
    frame();
    dragOnThePanelAndBackOverTheViewport();
    EXPECT_EQ(m_editor.getWallTool().getState(), WallTool::State::WAITING_START);
    EXPECT_FALSE(m_editor.getCommandHistory().canUndo());

    // The same brush does paint when the press starts in the viewport.
    m_editor.getTerrainBrush().setEnabled(true);
    frame();
    press(kInViewport);
    release();
    EXPECT_NE(m_terrain.getHeights(), flat);
}

// A stroke dragged off the viewport paints nothing out there, carries on when
// the mouse comes back, and is one undo step wherever the button is let go.
TEST_F(EditorViewportToolsTest, AStrokePausesOutsideTheViewport_1567)
{
    turnOnPlantBrush();
    m_editor.getBrushTool().radius = 1.0f;
    press(kInViewport);
    const int first = m_foliage.getTotalFoliageCount();
    ASSERT_GT(first, 0);

    const glm::vec2 edge(kInViewport.x + 190.0f, kInViewport.y);
    drag(kInViewport, edge);
    const int atEdge = m_foliage.getTotalFoliageCount();
    EXPECT_GT(atEdge, first);
    drag(kOnPanel, glm::vec2(690.0f, 250.0f));
    EXPECT_EQ(m_foliage.getTotalFoliageCount(), atEdge) << "painted under the panel";

    drag(glm::vec2(100.0f, 250.0f), glm::vec2(20.0f, 250.0f));
    EXPECT_GT(m_foliage.getTotalFoliageCount(), atEdge) << "the stroke did not carry on";

    moveTo(kOnPanel);
    frame();
    release();
    ASSERT_TRUE(m_editor.getCommandHistory().canUndo());
    m_editor.getCommandHistory().undo();
    EXPECT_EQ(m_foliage.getTotalFoliageCount(), 0);
    EXPECT_FALSE(m_editor.getCommandHistory().canUndo()) << "more than one step";
}

// --- 3D_E-1567, part 2 ---

TEST_F(EditorViewportToolsTest, AStrokeOrPlacementSelectsNothing_1567)
{
    m_editor.getSelection().select(77);
    int x0 = 0;
    int y0 = 0;
    int x1 = 0;
    int y1 = 0;
    const auto selectsAnything = [&]()
    {
        press(kInViewport);
        drag(kInViewport, glm::vec2(100.0f, 100.0f));
        release();
        const bool isBox = m_editor.consumeBoxSelect(x0, y0, x1, y1);
        press(kInViewport);
        release();
        return isBox || m_editor.isPickRequested();
    };
    ASSERT_TRUE(selectsAnything()) << "with no tool on, a click selects";

    turnOnPlantBrush();
    EXPECT_FALSE(selectsAnything()) << "plant brush";
    m_editor.getWallTool().activate();
    frame();
    EXPECT_FALSE(selectsAnything()) << "wall tool";
    m_editor.getCutoutTool().activate();
    frame();
    EXPECT_FALSE(selectsAnything()) << "door and window tool";
    m_editor.getRulerTool().startMeasurement();
    frame();
    EXPECT_FALSE(selectsAnything()) << "ruler";
    EXPECT_EQ(m_editor.getSelection().getPrimaryId(), 77u);

    // A tool showing only its settings leaves clicks to selecting.
    m_editor.getRoofTool().activate();
    frame();
    EXPECT_TRUE(selectsAnything()) << "roof settings panel";
}

// --- 3D_E-1666, part 3 ---

TEST_F(EditorViewportToolsTest, TurningAToolOnTurnsTheOthersOff_1666)
{
    showFlatTerrain();
    struct Tool
    {
        const char* name;
        std::function<void()> turnOn;
        std::function<bool()> isOn;
    };
    Editor& e = m_editor;
    const std::vector<Tool> tools = {
        {"plants", [this, &e]() { e.getBrushTool().setEnabled(true, m_foliage, e.getCommandHistory()); },
         [&e]() { return e.getBrushTool().isActive(); }},
        {"terrain", [&e]() { e.getTerrainBrush().setEnabled(true); },
         [&e]() { return e.getTerrainBrush().isActive(); }},
        {"ruler", [&e]() { e.getRulerTool().startMeasurement(); },
         [&e]() { return e.getRulerTool().isActive(); }},
        {"wall", [&e]() { e.getWallTool().activate(); },
         [&e]() { return e.getWallTool().isActive(); }},
        {"room", [&e]() { e.getRoomTool().activateClickMode(); },
         [&e]() { return e.getRoomTool().isActive(); }},
        {"cutout", [&e]() { e.getCutoutTool().activate(); },
         [&e]() { return e.getCutoutTool().isActive(); }},
        {"roof", [&e]() { e.getRoofTool().activate(); },
         [&e]() { return e.getRoofTool().isActive(); }},
        {"stair", [&e]() { e.getStairTool().activate(); },
         [&e]() { return e.getStairTool().isActive(); }},
        {"path", [&e]() { e.getPathTool().activate(); },
         [&e]() { return e.getPathTool().showingPanel(); }},
    };
    for (const Tool& before : tools)
    {
        for (const Tool& chosen : tools)
        {
            before.turnOn();
            frame();
            chosen.turnOn();
            frame();
            for (const Tool& tool : tools)
            {
                EXPECT_EQ(tool.isOn(), tool.name == chosen.name)
                    << tool.name << " after " << before.name << " then " << chosen.name;
            }
        }
    }
}

// Switching tools with the button held still records the sculpting so far.
TEST_F(EditorViewportToolsTest, ASculptStrokeCutShortCanBeUndone_1666)
{
    showFlatTerrain();
    const std::vector<float> flat = m_terrain.getHeights();
    m_editor.getTerrainBrush().setEnabled(true);
    frame();
    press(kInViewport);
    ASSERT_NE(m_terrain.getHeights(), flat);

    m_editor.getPathTool().activate();
    frame();
    release();
    ASSERT_TRUE(m_editor.getCommandHistory().canUndo());
    m_editor.getCommandHistory().undo();
    EXPECT_EQ(m_terrain.getHeights(), flat);
    glm::vec3 point;
    glm::vec3 normal;
    EXPECT_FALSE(m_editor.getTerrainBrush().getHitPoint(point, normal)) << "its ring stays drawn";
}

// --- 3D_E-1666, parts 1 and 2: with the real renderer ---

namespace
{

class EditorToolPickTest : public EditorViewportToolsTest
{
protected:
    EventBus m_bus;
    std::unique_ptr<Renderer> m_renderer;
    SceneRenderData m_renderData;

    void SetUp() override
    {
        EditorViewportToolsTest::SetUp();
        if (IsSkipped())
        {
            return;
        }
        const ScopedLeakCheckDisable noLeakTracking;  // llvmpipe JIT
        const std::string shaders = VESTIGE_SHADER_DIR;
        m_renderer = std::make_unique<Renderer>(m_bus);
        ASSERT_TRUE(m_renderer->loadShaders(shaders.substr(0, shaders.rfind('/'))));
        m_renderer->initFramebuffers(kWidth, kHeight, 4);
        // Level with the walls, looking along -Z.
        m_camera = Camera(glm::vec3(0.0f, 1.5f, 8.0f), -90.0f, 0.0f);
        m_afterRender = [this]()
        {
            const ScopedLeakCheckDisable noLeakTracking2;
            m_scene.update(0.0f);
            m_scene.collectRenderData(m_renderData);
            const float aspect = static_cast<float>(kWidth) / static_cast<float>(kHeight);
            m_renderer->beginFrame();
            m_renderer->renderScene(m_renderData, m_camera, aspect);
            m_renderer->endFrame();
            m_editor.resolveToolPick(*m_renderer, m_renderData, m_camera, m_scene);
        };
    }

    void TearDown() override
    {
        m_afterRender = nullptr;
        m_renderer.reset();
        EditorViewportToolsTest::TearDown();
    }

    Entity* addWall(const std::string& name, float x)
    {
        Entity* wall = m_scene.createEntity(name);
        wall->transform.position = glm::vec3(x, 0.0f, 0.0f);
        wall->addComponent<MeshRenderer>(
            std::make_shared<Mesh>(ProceduralMeshBuilder::createWall(2.0f, 3.0f, 0.2f)),
            m_resources.createMaterial(name));
        return wall;
    }
};

} // namespace

TEST_F(EditorToolPickTest, TheFirstClickPicksTheWallUnderIt_1666)
{
    addWall("Left", -2.0f);
    Entity* right = addWall("Right", 2.0f);
    frame();

    m_editor.getCutoutTool().activate();
    frame();
    press(onScreen(glm::vec3(2.0f, 1.0f, 0.1f)));
    release();
    ASSERT_EQ(m_editor.getCutoutTool().getState(), CutoutTool::State::CONFIGURE);

    m_editor.getCutoutTool().applyOpening(m_scene, m_editor.getCommandHistory());
    EXPECT_EQ(right->getName(), "Wall with Door");
    EXPECT_NE(m_scene.findEntity("Left"), nullptr);
}

// --- 3D_E-1361 ---

TEST_F(EditorViewportToolsTest, ADragPaintsTilesAsOneUndoStep_1361)
{
    Entity* map = m_scene.createEntity("Map");
    map->transform.position = glm::vec3(-4.0f, 1.0f, -1.0f);
    m_scene.update(0.0f);
    auto* tilemap = map->addComponent<TilemapComponent>();
    tilemap->addLayer("Ground", 8, 4);
    tilemap->tileDefs.resize(3);
    m_editor.getSelection().select(map->getId());

    TilemapPanel& panel = m_editor.getTilemapPanel();
    panel.setVisible(true);
    m_afterRender = [&]()
    { panel.draw(&m_scene, &m_editor.getSelection(), &m_editor.getCommandHistory()); };
    const auto cell = [this](int col, int row)
    { return onScreen(glm::vec3(-3.5f + static_cast<float>(col), 1.5f + static_cast<float>(row), -1.0f)); };
    const auto painted = [tilemap]()
    {
        const auto& tiles = tilemap->layers[0].tiles;
        return tiles.size() - static_cast<size_t>(std::count(tiles.begin(), tiles.end(), kEmptyTile));
    };

    panel.setActiveTileId(2);
    frame();
    ImGui::SetWindowPos("Tilemap", ImVec2(410.0f, 0.0f));  // off the viewport
    ImGui::SetWindowSize("Tilemap", ImVec2(280.0f, 390.0f));
    frame();
    press(cell(1, 1));
    release();
    EXPECT_EQ(painted(), 0u) << "the brush is off, so a click only selects";
    m_editor.getSelection().select(map->getId());

    panel.setPainting(true);
    frame();
    frame();
    press(cell(1, 1));
    moveTo(cell(6, 1));  // in one jump, as a fast hand does
    frame();
    release();
    for (int col = 1; col <= 6; ++col)
    {
        EXPECT_EQ(tilemap->layers[0].get(col, 1), 2) << "column " << col;
    }
    EXPECT_EQ(painted(), 6u);
    EXPECT_EQ(m_editor.getSelection().getPrimaryId(), map->getId()) << "painting also selected";
    CommandHistory& history = m_editor.getCommandHistory();
    EXPECT_EQ(history.getCommands().size(), 1u);
    EXPECT_TRUE(history.isDirty());

    panel.setActiveTileId(kEmptyTile);  // the palette's Erase
    press(cell(3, 1));
    release();
    EXPECT_EQ(painted(), 5u);
    history.undo();
    EXPECT_EQ(tilemap->layers[0].get(3, 1), 2);
    history.undo();
    EXPECT_EQ(painted(), 0u);
    history.redo();
    EXPECT_EQ(painted(), 6u);

    // Outside the map nothing happens, and Escape puts the brush away.
    press(onScreen(glm::vec3(-6.0f, 2.0f, -1.0f)));
    release();
    EXPECT_EQ(painted(), 6u);
    EXPECT_TRUE(m_editor.cancelPlacementTool());
    EXPECT_FALSE(panel.isPainting());
}

// The selected map's handles stand on its corner, over cell (0, 0).
TEST_F(EditorViewportToolsTest, AStrokeFromTheFirstCellPaintsInsteadOfMovingTheMap_1361)
{
    const glm::vec3 corner(-4.0f, 1.0f, -1.0f);
    Entity* map = m_scene.createEntity("Map");
    map->transform.position = corner;
    m_scene.update(0.0f);
    auto* tilemap = map->addComponent<TilemapComponent>();
    tilemap->addLayer("Ground", 8, 4);
    tilemap->tileDefs.resize(3);
    m_editor.getSelection().select(map->getId());

    TilemapPanel& panel = m_editor.getTilemapPanel();
    panel.setVisible(true);
    m_afterRender = [&]()
    { panel.draw(&m_scene, &m_editor.getSelection(), &m_editor.getCommandHistory()); };
    panel.setActiveTileId(2);
    panel.setPainting(true);
    frame();
    ImGui::SetWindowPos("Tilemap", ImVec2(410.0f, 0.0f));  // off the viewport
    ImGui::SetWindowSize("Tilemap", ImVec2(280.0f, 390.0f));
    frame();
    frame();

    const glm::vec2 first = onScreen(corner + glm::vec3(0.3f, 0.3f, 0.0f));
    const glm::vec2 last = onScreen(corner + glm::vec3(5.3f, 0.3f, 0.0f));
    press(first);
    drag(first, last);
    release();
    EXPECT_EQ(map->transform.position, corner) << "the map moved";
    for (int col = 0; col <= 5; ++col)
    {
        EXPECT_EQ(tilemap->layers[0].get(col, 0), 2) << "column " << col;
    }

    // With the brush away, the same drag does move the map.
    panel.setPainting(false);
    frame();
    press(first);
    drag(first, last);
    release();
    EXPECT_NE(map->transform.position, corner);
}

TEST_F(EditorViewportToolsTest, AToolGetsTheClicksOnTheSelectedThingsHandles_1361)
{
    showFlatTerrain();
    const std::vector<float> flat = m_terrain.getHeights();
    const glm::vec3 middle(0.0f, 0.0f, 0.0f);
    Entity* thing = m_scene.createEntity("Thing");
    m_scene.update(0.0f);
    m_editor.getSelection().select(thing->getId());
    const glm::vec2 onHandle = onScreen(middle) + glm::vec2(2.0f, -2.0f);
    const auto dragHandle = [&]()
    {
        frame();
        press(onHandle);
        drag(onHandle, onHandle + glm::vec2(40.0f, 0.0f));
        release();
    };

    turnOnPlantBrush();
    dragHandle();
    EXPECT_GT(m_foliage.getTotalFoliageCount(), 0) << "the plant brush";
    EXPECT_EQ(thing->transform.position, middle) << "the plant brush";

    m_editor.getTerrainBrush().setEnabled(true);
    dragHandle();
    EXPECT_NE(m_terrain.getHeights(), flat) << "the terrain brush";
    EXPECT_EQ(thing->transform.position, middle) << "the terrain brush";

    m_editor.getWallTool().activate();
    dragHandle();
    EXPECT_NE(m_editor.getWallTool().getState(), WallTool::State::WAITING_START);
    EXPECT_EQ(thing->transform.position, middle) << "the wall tool";

    ASSERT_TRUE(m_editor.cancelPlacementTool());
    dragHandle();
    EXPECT_NE(thing->transform.position, middle) << "the handles are back";
}

TEST_F(EditorToolPickTest, TheRulerReadsAWallsHeight_1666)
{
    Entity* wall = addWall("Wall", 0.0f);
    wall->setLocked(true);  // cannot be selected, but can be measured
    frame();

    RulerTool& ruler = m_editor.getRulerTool();
    ruler.startMeasurement();
    frame();
    // One pixel is about 2 cm here: just inside the top and the foot.
    press(onScreen(glm::vec3(0.3f, 2.98f, 0.1f)));
    release();
    press(onScreen(glm::vec3(0.3f, 0.02f, 0.1f)));
    release();
    ASSERT_TRUE(ruler.hasMeasurement());
    EXPECT_NEAR(ruler.getDistance(), 3.0f, 0.08f);
    EXPECT_NEAR(ruler.getPointA().z, 0.1f, 0.01f) << "not on the wall's face";

    // Beside the wall nothing is drawn, so the point is on the ground plane.
    press(onScreen(glm::vec3(3.0f, 0.0f, 2.0f)));
    release();
    EXPECT_NEAR(glm::distance(ruler.getPointA(), glm::vec3(3.0f, 0.0f, 2.0f)), 0.0f, 0.1f);
}

} // namespace Vestige::Test
