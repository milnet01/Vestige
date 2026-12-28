// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_gizmo_drag.cpp
/// @brief 3D_E-1796 and 3D_E-1799: drags the real gizmo with a headless mouse.
#include "editor/command_history.h"
#include "editor/commands/delete_entity_command.h"
#include "editor/gizmo_drag.h"
#include "renderer/camera.h"
#include "scene/camera_2d_component.h"
#include "scene/entity.h"
#include "scene/scene.h"
#include "scene/sprite_component.h"
#include "systems/scene_2d_runtime.h"

#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>
#include <imgui.h>
#include <ImGuizmo.h>

#include <cfloat>
#include <cmath>
#include <memory>
#include <utility>

using namespace Vestige;

namespace
{

constexpr float SIZE = 900.0f;  ///< The square view's side, in pixels.
constexpr float PANEL = 300.0f; ///< The width of the panel right of the view.

/// An entity in the middle of a view, and a mouse to drag its gizmo with.
class GizmoDragTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        ImGui::CreateContext();
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.DisplaySize = ImVec2(SIZE + PANEL, SIZE);
        io.DeltaTime = 1.0f / 60.0f;
        io.BackendFlags |= ImGuiBackendFlags_RendererHasTextures;
        io.Fonts->AddFontDefault();
        ImGui::GetStyle().WindowBorderSize = 0.0f;
    }
    void TearDown() override { ImGui::DestroyContext(); }

    void frame()
    {
        scene.update(0.0f);
        ImGui::NewFrame();
        ImGuizmo::BeginFrame();
        ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
        ImGui::SetNextWindowSize(ImVec2(SIZE, SIZE));
        ImGui::Begin("View", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);
        gizmo.draw(scene, *target, camera, ImVec2(0.0f, 0.0f), ImVec2(SIZE, SIZE), operation,
                   ImGuizmo::WORLD, nullptr, history);
        ImGui::End();
        ImGui::SetNextWindowPos(ImVec2(SIZE, 0.0f));
        ImGui::SetNextWindowSize(ImVec2(PANEL, SIZE));
        ImGui::Begin("Panel", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);
        ImGui::End();
        ImGui::Render();
    }

    GizmoView view() const { return gizmoViewOf(scene, *target, camera, 1.0f); }

    /// Where a world point shows on the screen.
    ImVec2 pixel(const glm::vec3& point) const
    {
        const GizmoView seenIn = view();
        const glm::vec4 clip = seenIn.projection * seenIn.view * glm::vec4(point, 1.0f);
        return ImVec2((clip.x / clip.w * 0.5f + 0.5f) * SIZE,
                      (0.5f - clip.y / clip.w * 0.5f) * SIZE);
    }

    /// The length in the world of a gizmo arrow at the entity: a tenth of the
    /// clip space's width (ImGuizmo's default size).
    float arrowLength() const
    {
        const GizmoView seenIn = view();
        const float distance = seenIn.isOrthographic ? 1.0f : glm::length(
            camera.getPosition() - glm::vec3(target->getWorldMatrix()[3]));
        return 0.1f * distance / seenIn.projection[0][0];
    }

    void press(const ImVec2& at)
    {
        ImGui::GetIO().AddMousePosEvent(at.x, at.y);
        frame();
        frame();
        ImGui::GetIO().AddMouseButtonEvent(0, true);
        frame();
        ASSERT_TRUE(gizmo.isDragging()) << "no handle under the mouse";
    }

    /// The mouse arrives at @a to and lets go within one frame.
    void flickTo(const ImVec2& to)
    {
        ImGui::GetIO().AddMousePosEvent(to.x, to.y);
        ImGui::GetIO().AddMouseButtonEvent(0, false);
        frame();
        frame();
        ASSERT_FALSE(gizmo.isDragging());
    }

    /// Puts the entity back in the middle and presses the @a op handle.
    /// @return What the entity holds then.
    Transform pressHandleOf(ImGuizmo::OPERATION op)
    {
        operation = op;
        target->transform = Transform{};
        scene.update(0.0f);
        const float arrow = arrowLength();
        const float half = std::sqrt(0.5f) * 1.2f * arrow;
        press(pixel(op == ImGuizmo::ROTATE ? glm::vec3(0.0f, half, half)
                                           : glm::vec3(arrow * 0.8f, 0.0f, 0.0f)));
        frame();
        return target->transform;
    }

    void dragSlowly(const ImVec2& from, const ImVec2& to, int steps)
    {
        for (int i = 1; i <= steps; ++i)
        {
            const float t = static_cast<float>(i) / static_cast<float>(steps);
            ImGui::GetIO().AddMousePosEvent(from.x + (to.x - from.x) * t,
                                            from.y + (to.y - from.y) * t);
            frame();
        }
        ImGui::GetIO().AddMouseButtonEvent(0, false);
        frame();
        frame();
    }

    const Camera camera{glm::vec3(5.0f), -135.0f, -35.2644f};  ///< Looks at the origin.
    ImGuizmo::OPERATION operation = ImGuizmo::TRANSLATE;
    Scene scene{"Gizmo"};
    Entity* target = scene.createEntity("Box");
    CommandHistory history;
    GizmoDrag gizmo;
};

}  // namespace

TEST_F(GizmoDragTest, AFlickLandsWhereTheMouseLetGo_1796)
{
    scene.update(0.0f);
    const float arrow = arrowLength();
    const ImVec2 from = pixel(glm::vec3(arrow * 0.8f, 0.0f, 0.0f));
    const ImVec2 to = pixel(glm::vec3(arrow * 0.8f + 0.5f, 0.0f, 0.0f));

    press(from);
    flickTo(to);
    EXPECT_NEAR(target->transform.position.x, 0.5f, 0.02f) << "the last movement was dropped";
    EXPECT_NEAR(target->transform.position.y, 0.0f, 1e-3f);
    ASSERT_TRUE(history.canUndo());
    history.undo();
    EXPECT_EQ(target->transform.position, glm::vec3(0.0f));
    EXPECT_FALSE(history.canUndo()) << "one drag is one undo step";
}

// 3D_E-1780: the handles of a 2D object were drawn with the 3D camera.
TEST_F(GizmoDragTest, TheHandlesSitOnA2DObjectAndMoveItUnderTheMouse_1780)
{
    Entity* cameraObject = scene.createEntity("Camera2D");
    cameraObject->addComponent<Camera2DComponent>()->orthoHalfHeight = 5.0f;
    cameraObject->transform.position = glm::vec3(10.0f, 2.0f, -10.0f);
    target->addComponent<SpriteComponent>();

    for (const float depth : {0.0f, 3.0f})
    {
        SCOPED_TRACE(depth);
        target->transform.position = glm::vec3(12.0f, 3.0f, depth);
        scene.update(0.0f);

        // The picture is 10 units high, with (10, 2) in its middle.
        const ImVec2 middle = pixel(target->transform.position);
        EXPECT_NEAR(middle.x, SIZE * 0.7f, 0.5f);
        EXPECT_NEAR(middle.y, SIZE * 0.4f, 0.5f);

        const float onArrow = 0.8f * arrowLength();
        press(pixel(glm::vec3(12.0f + onArrow, 3.0f, depth)));
        flickTo(pixel(glm::vec3(13.5f + onArrow, 3.0f, depth)));
        EXPECT_NEAR(target->transform.position.x, 13.5f, 0.02f);
        press(pixel(glm::vec3(13.5f, 3.0f + onArrow, depth)));
        flickTo(pixel(glm::vec3(13.5f, 1.0f + onArrow, depth)));
        EXPECT_NEAR(target->transform.position.x, 13.5f, 0.02f);
        EXPECT_NEAR(target->transform.position.y, 1.0f, 0.02f);
        EXPECT_NEAR(target->transform.position.z, depth, 1e-3f);
    }
}

// The view follows the 2D camera's object. When it did so during a drag of that
// object, the object ran away from the mouse, a step further on every frame.
TEST_F(GizmoDragTest, TheDragged2DCameraStaysUnderTheMouse_1780)
{
    Entity* level = scene.createEntity("Level");
    level->transform.position = glm::vec3(9.0f, 1.0f, 0.0f);
    Entity* cameraObject = level->addChild(std::make_unique<Entity>("Camera2D"));
    cameraObject->addComponent<Camera2DComponent>()->orthoHalfHeight = 5.0f;
    cameraObject->transform.position = glm::vec3(1.0f, 1.0f, -10.0f);
    scene.rebuildEntityIndex();

    for (Entity* dragged : {cameraObject, level})
    {
        SCOPED_TRACE(dragged->getName());
        target = dragged;
        scene.update(0.0f);
        const glm::vec3 start = target->getWorldPosition();
        const glm::vec3 onArrow = start + glm::vec3(0.8f * arrowLength(), 0.0f, 0.0f);
        const ImVec2 from = pixel(onArrow);
        const ImVec2 to = pixel(onArrow + glm::vec3(1.0f, 0.0f, 0.0f));
        glm::mat4 before;
        ASSERT_TRUE(computeCamera2DViewProj(scene, 1.0f, before));

        press(from);
        for (int i = 0; i < 10; ++i)
        {
            ImGui::GetIO().AddMousePosEvent(to.x, to.y);
            frame();
        }
        glm::mat4 during;
        ASSERT_TRUE(computeCamera2DViewProj(scene, 1.0f, during));
        EXPECT_EQ(during, before) << "the picture moved below the mouse";
        flickTo(to);
        EXPECT_NEAR(target->getWorldPosition().x, start.x + 1.0f, 0.02f);
        EXPECT_NEAR(target->getWorldPosition().y, start.y, 1e-3f);

        glm::mat4 after;
        ASSERT_TRUE(computeCamera2DViewProj(scene, 1.0f, after));
        EXPECT_NEAR(after[3][0], before[3][0] - 0.2f, 0.005f) << "the camera is not where it was put";
    }

    // The selection is dropped in the middle of a drag.
    scene.update(0.0f);
    press(pixel(target->getWorldPosition() + glm::vec3(0.8f * arrowLength(), 0.0f, 0.0f)));
    gizmo.selectionLost();
    glm::mat4 before;
    ASSERT_TRUE(computeCamera2DViewProj(scene, 1.0f, before));
    level->transform.position.x += 1.0f;
    scene.update(0.0f);
    glm::mat4 after;
    ASSERT_TRUE(computeCamera2DViewProj(scene, 1.0f, after));
    EXPECT_NE(after, before) << "the picture stays held";
}

// The command keeps a deleted object for the undo, so what the drag did to the
// camera came back with it.
TEST_F(GizmoDragTest, A2DCameraDeletedDuringItsDragIsFollowedAgainAfterUndo_1780)
{
    Entity* cameraObject = scene.createEntity("Camera2D");
    cameraObject->addComponent<Camera2DComponent>()->orthoHalfHeight = 5.0f;
    target = cameraObject;
    scene.update(0.0f);
    const glm::vec3 onArrow(0.8f * arrowLength(), 0.0f, 0.0f);
    const ImVec2 to = pixel(onArrow + glm::vec3(1.0f, 0.0f, 0.0f));
    press(pixel(onArrow));
    ImGui::GetIO().AddMousePosEvent(to.x, to.y);
    frame();

    const uint32_t id = cameraObject->getId();
    history.execute(std::make_unique<DeleteEntityCommand>(scene, id));
    ASSERT_EQ(scene.findEntityById(id), nullptr);
    gizmo.selectionLost();  // the editor does this when nothing is selected
    history.undo();
    target = scene.findEntityById(id);
    ASSERT_NE(target, nullptr);

    target->transform.position = glm::vec3(7.0f, 3.0f, 0.0f);
    scene.update(0.0f);
    EXPECT_EQ(camera2DCentre(*target->getComponent<Camera2DComponent>()), glm::vec2(7.0f, 3.0f))
        << "the picture stays where the drag held it";
}

// ImGuizmo goes on calling a handle held when the drag's own operation is not
// drawn at the release, and then no other handle can be taken.
TEST_F(GizmoDragTest, ADragCutShortLeavesTheNextHandleFree_1780)
{
    Entity* other = target;
    for (const bool isDeleted : {true, false})
    {
        SCOPED_TRACE(isDeleted ? "deleted" : "another operation");
        target = scene.createEntity("Cut short");
        operation = ImGuizmo::TRANSLATE;
        scene.update(0.0f);
        const glm::vec3 onArrow(0.8f * arrowLength(), 0.0f, 0.0f);
        press(pixel(onArrow));
        const ImVec2 to = pixel(onArrow + glm::vec3(1.0f, 0.0f, 0.0f));
        ImGui::GetIO().AddMousePosEvent(to.x, to.y);
        frame();
        if (isDeleted)
        {
            history.execute(std::make_unique<DeleteEntityCommand>(scene, target->getId()));
            gizmo.selectionLost();
            target = other;
        }
        operation = ImGuizmo::ROTATE;
        ImGui::GetIO().AddMouseButtonEvent(0, false);
        frame();
        frame();
        EXPECT_FALSE(gizmo.isDragging()) << "a handle is held though the mouse is up";

        target = other;
        const Transform before = pressHandleOf(ImGuizmo::ROTATE);
        dragSlowly(ImGui::GetIO().MousePos, ImVec2(SIZE * 0.7f, SIZE * 0.7f), 10);
        EXPECT_NE(target->transform.rotation, before.rotation) << "the turn handle is dead";
    }
}

TEST_F(GizmoDragTest, Only2DObjectsUseThe2DCamera_1780)
{
    target->addComponent<SpriteComponent>();
    scene.update(0.0f);
    EXPECT_FALSE(view().isOrthographic) << "no 2D camera";

    Entity* group = scene.createEntity("2D world");
    auto cameraObject = std::make_unique<Entity>("Camera2D");
    cameraObject->addComponent<Camera2DComponent>();
    group->addChild(std::move(cameraObject));
    scene.update(0.0f);
    EXPECT_TRUE(view().isOrthographic);
    EXPECT_TRUE(gizmoViewOf(scene, *group, camera, 1.0f).isOrthographic);

    const Entity* lamp = scene.createEntity("Lamp");
    const GizmoView seenIn = gizmoViewOf(scene, *lamp, camera, 1.0f);
    EXPECT_FALSE(seenIn.isOrthographic);
    EXPECT_EQ(seenIn.view, camera.getViewMatrix());
}

TEST_F(GizmoDragTest, AClickWithoutMovementRecordsNothing_1796)
{
    Entity* parent = scene.createEntity("Parent");
    parent->transform.position = glm::vec3(-0.3f, 0.1f, 0.2f);
    parent->transform.rotation = glm::vec3(11.0f, 23.0f, 37.0f);
    target = parent->addChild(std::make_unique<Entity>("Child"));
    target->transform.position = glm::vec3(0.123f, 0.077f, -0.21f);
    target->transform.rotation = glm::vec3(10.0f, 20.0f, 30.0f);
    scene.rebuildEntityIndex();
    scene.update(0.0f);
    const glm::vec3 origin(target->getWorldMatrix()[3]);
    const glm::vec3 position = target->transform.position;

    for (int click = 0; click < 5; ++click)
    {
        const ImVec2 handle = pixel(origin + glm::vec3(arrowLength() * 0.8f, 0.0f, 0.0f));
        press(handle);
        frame();
        frame();
        flickTo(handle);
    }
    EXPECT_FALSE(history.canUndo()) << "a click recorded an undo step";
    EXPECT_EQ(target->transform.position, position);
}

TEST_F(GizmoDragTest, ATurnUnderAStretchedParentKeepsTheScale_1799)
{
    Entity* parent = scene.createEntity("Parent");
    parent->transform.scale = glm::vec3(2.0f, 1.0f, 1.0f);
    target = parent->addChild(std::make_unique<Entity>("Child"));
    target->transform.rotation = glm::vec3(10.0f, 40.0f, 25.0f);
    target->transform.scale = glm::vec3(1.0f, 1.5f, 1.0f);
    scene.rebuildEntityIndex();
    scene.update(0.0f);
    Transform before = target->transform;
    before.scale = glm::vec3(1.0f);

    // A point on the ring round the world's Y axis, across the stretch, and one
    // 28 degrees on.
    operation = ImGuizmo::ROTATE;
    const float radius = 1.2f * arrowLength();
    const auto onRing = [&](float degrees)
    {
        const float angle = glm::radians(degrees);
        return pixel(radius * glm::vec3(std::sin(angle), 0.0f, std::cos(angle)));
    };
    press(onRing(30.0f));
    dragSlowly(onRing(30.0f), onRing(58.0f), 40);

    EXPECT_EQ(target->transform.scale, glm::vec3(1.0f, 1.5f, 1.0f));
    Transform after = target->transform;
    after.scale = glm::vec3(1.0f);
    const glm::mat4 turn = after.getLocalMatrix() * glm::inverse(before.getLocalMatrix());
    const glm::mat4 asked =
        glm::rotate(glm::mat4(1.0f), glm::radians(28.0f), glm::vec3(0.0f, 1.0f, 0.0f));
    for (int column = 0; column < 3; ++column)
    {
        EXPECT_NEAR(glm::length(glm::vec3(turn[column] - asked[column])), 0.0f, 0.01f)
            << "column " << column;
    }
}

// Let go over another panel, a turn or a scale used to go on until the mouse
// came back, and then took one more step to where it came back. Outside the
// program's window, whose edge the mouse may cross while a button is held,
// they did not follow it at all.
TEST_F(GizmoDragTest, ADragLetGoOutsideTheViewEndsThere_1796)
{
    const ImVec2 overThePanel(SIZE + PANEL * 0.5f, SIZE * 0.6f);
    const ImVec2 outsideTheProgram(-60.0f, SIZE * 0.4f);
    for (const auto& [op, to] : {std::pair{ImGuizmo::TRANSLATE, overThePanel},
                                 std::pair{ImGuizmo::ROTATE, overThePanel},
                                 std::pair{ImGuizmo::SCALE, overThePanel},
                                 std::pair{ImGuizmo::TRANSLATE, outsideTheProgram},
                                 std::pair{ImGuizmo::ROTATE, outsideTheProgram},
                                 std::pair{ImGuizmo::SCALE, outsideTheProgram}})
    {
        SCOPED_TRACE(op);
        SCOPED_TRACE(to.x);
        const Transform pressed = pressHandleOf(op);
        flickTo(to);  // fails while the drag goes on
        const Transform letGo = target->transform;
        EXPECT_NE(letGo.getLocalMatrix(), pressed.getLocalMatrix()) << "the movement was dropped";

        ImGui::GetIO().AddMousePosEvent(SIZE * 0.2f, SIZE * 0.2f);
        frame();
        frame();
        EXPECT_EQ(target->transform.getLocalMatrix(), letGo.getLocalMatrix()) << "it moved after";
        ASSERT_TRUE(history.canUndo());
        history.undo();
        EXPECT_FALSE(history.canUndo());
    }
}

// ImGui puts the mouse at -FLT_MAX when it leaves the program's window or the
// window loses the focus, and lets the button go in the second case. That is no
// place to move an entity to.
TEST_F(GizmoDragTest, LosingTheWindowLeavesTheEntityWhereItWas_1796)
{
    for (const ImGuizmo::OPERATION op : {ImGuizmo::TRANSLATE, ImGuizmo::ROTATE, ImGuizmo::SCALE})
    {
        SCOPED_TRACE(op);
        const Transform pressed = pressHandleOf(op);
        ImGui::GetIO().AddMousePosEvent(SIZE * 0.6f, SIZE * 0.6f);
        frame();
        frame();
        const glm::mat4 held = target->transform.getLocalMatrix();
        ASSERT_NE(held, pressed.getLocalMatrix());
        const auto expectHeld = [&](const char* when)
        {
            const glm::mat4 now = target->transform.getLocalMatrix();
            for (int column = 0; column < 4; ++column)
            {
                // Written so that a NaN fails too.
                EXPECT_TRUE(glm::length(now[column] - held[column]) < 1e-3f)
                    << when << ", column " << column << ": " << now[column].x << ", "
                    << now[column].y << ", " << now[column].z;
            }
        };

        ImGui::GetIO().AddMousePosEvent(-FLT_MAX, -FLT_MAX);
        frame();
        EXPECT_TRUE(gizmo.isDragging()) << "the button is still down";
        expectHeld("the mouse left");
        ImGui::GetIO().AddFocusEvent(false);
        frame();
        frame();
        EXPECT_FALSE(gizmo.isDragging());
        expectHeld("the focus went");
        ImGui::GetIO().AddFocusEvent(true);
        ImGui::GetIO().AddMousePosEvent(SIZE * 0.2f, SIZE * 0.2f);
        frame();
        expectHeld("the mouse came back");

        ASSERT_TRUE(history.canUndo());
        history.undo();
        EXPECT_FALSE(history.canUndo());
    }
}
