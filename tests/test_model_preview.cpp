// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_model_preview.cpp
/// @brief 3D_E-1592 — the Model Viewer shows a model's parts where its nodes
///        put them, moves them when a clip plays, hides what is behind, and
///        zooms to the size of the model. The material ball hides its far
///        side the same way.

#include "gl_test_fixture.h"
#include "imgui_panel_helpers.h"
#include "lsan_guard.h"
#include "skeleton_test_helpers.h"

#include "animation/animation_clip.h"
#include "editor/material_preview.h"
#include "editor/panels/model_viewer_panel.h"
#include "renderer/debug_draw.h"
#include "renderer/material.h"
#include "renderer/mesh.h"
#include "resource/model.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

using namespace Vestige;

namespace
{

/// A box of half-size @a half whose every vertex follows joint 1 with weight
/// @a weight, coloured @a color through its own material.
int addBox(Model& model, const glm::vec3& half, const glm::vec3& color, float weight = 0.0f)
{
    std::vector<Vertex> vertices;
    std::vector<uint32_t> indices;
    for (int axis = 0; axis < 3; ++axis)
    {
        for (const float side : {-1.0f, 1.0f})
        {
            const auto first = static_cast<uint32_t>(vertices.size());
            const int u = (axis + 1) % 3;
            const int v = (axis + 2) % 3;
            for (const glm::vec2 corner : {glm::vec2(-1, -1), glm::vec2(1, -1), glm::vec2(1, 1),
                                           glm::vec2(-1, 1)})
            {
                Vertex vertex{};
                vertex.position[axis] = side * half[axis];
                vertex.position[u] = side * corner.x * half[u];
                vertex.position[v] = corner.y * half[v];
                vertex.normal = glm::vec3(0.0f);
                vertex.normal[axis] = side;
                vertex.boneIds = glm::ivec4(1, 0, 0, 0);
                vertex.boneWeights = glm::vec4(weight, 0.0f, 0.0f, 0.0f);
                vertices.push_back(vertex);
            }
            for (const uint32_t i : {0u, 1u, 2u, 0u, 2u, 3u})
            {
                indices.push_back(first + i);
            }
        }
    }
    ModelPrimitive primitive;
    primitive.mesh = std::make_shared<Mesh>();
    primitive.mesh->upload(vertices, indices);
    primitive.bounds = {-half, half};
    auto material = std::make_shared<Material>();
    material->setType(MaterialType::PBR);
    material->setAlbedo(color);
    primitive.materialIndex = static_cast<int>(model.m_materials.size());
    model.m_materials.push_back(material);
    model.m_primitives.push_back(primitive);
    return static_cast<int>(model.m_primitives.size()) - 1;
}

int addNode(Model& model, const glm::vec3& translation, int primitive, bool isRoot = true)
{
    ModelNode node;
    node.translation = translation;
    if (primitive >= 0)
    {
        node.primitiveIndices = {primitive};
    }
    model.m_nodes.push_back(node);
    const int index = static_cast<int>(model.m_nodes.size()) - 1;
    if (isRoot)
    {
        model.m_rootNodes.push_back(index);
    }
    return index;
}

struct Counts
{
    int red = 0;
    int green = 0;
    double redX = 0.0;    ///< Mean column of the red pixels.
    double greenX = 0.0;
};

Counts countColours(GLuint texture)
{
    GLint width = 0;
    GLint height = 0;
    glGetTextureLevelParameteriv(texture, 0, GL_TEXTURE_WIDTH, &width);
    glGetTextureLevelParameteriv(texture, 0, GL_TEXTURE_HEIGHT, &height);
    std::vector<unsigned char> px(static_cast<std::size_t>(width) * static_cast<std::size_t>(height)
                                  * 4);
    glGetTextureImage(texture, 0, GL_RGBA, GL_UNSIGNED_BYTE, static_cast<GLsizei>(px.size()),
                      px.data());
    Counts counts;
    for (std::size_t i = 0; i < px.size(); i += 4)
    {
        const double x = static_cast<double>((i / 4) % static_cast<std::size_t>(width));
        if (px[i] > 2 * px[i + 1] && px[i] > 40)
        {
            ++counts.red;
            counts.redX += x;
        }
        // The bounds box is a paler green, with red in it.
        else if (px[i + 1] > 3 * px[i] && px[i + 1] > 40)
        {
            ++counts.green;
            counts.greenX += x;
        }
    }
    counts.redX /= std::max(counts.red, 1);
    counts.greenX /= std::max(counts.green, 1);
    return counts;
}

class ModelPreview : public Vestige::Test::GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped() || HasFatalFailure())
        {
            return;
        }
        // Lines an earlier test queued and never drew would land in the first picture.
        DebugDraw().flush(glm::mat4(1.0f));
        ASSERT_TRUE(m_panel.initialize(std::string(VESTIGE_FONT_DIR) + "/.."));
        m_driver = std::make_unique<Vestige::Test::PanelDriver>([this]() { m_panel.draw(nullptr, nullptr, 0.0f); },
                                                       ImVec2(600.0f, 600.0f));
        // The engine's depth state while the editor draws (Renderer).
        glEnable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
        glClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE);
        glDepthFunc(GL_GEQUAL);
        glClearDepth(0.0);
    }

    void TearDown() override
    {
        if (!Vestige::Test::GLTestEnvironment::wasInitialized())
        {
            return;
        }
        m_driver.reset();
        m_panel.cleanup();
        glClipControl(GL_LOWER_LEFT, GL_NEGATIVE_ONE_TO_ONE);
        glDepthFunc(GL_LESS);
        glClearDepth(1.0);
        glDisable(GL_DEPTH_TEST);
    }

    Counts show(int frames = 2)
    {
        Vestige::Test::ScopedLeakCheckDisable noLeakTracking;  // llvmpipe JIT
        m_driver->frames(frames);
        return countColours(m_panel.getPreviewTexture());
    }

    ModelViewerPanel m_panel;
    std::unique_ptr<Vestige::Test::PanelDriver> m_driver;
    const glm::vec3 kRed{0.9f, 0.02f, 0.02f};
    const glm::vec3 kGreen{0.02f, 0.9f, 0.02f};
};

} // namespace

TEST(ModelBounds, FollowTheNodes_1592)
{
    Model model;
    ModelPrimitive unit;
    unit.bounds = {glm::vec3(-1.0f), glm::vec3(1.0f)};
    model.m_primitives = {unit};
    const int parent = addNode(model, {10.0f, 0.0f, 0.0f}, 0);
    const int child = addNode(model, {0.0f, 5.0f, 0.0f}, 0, false);
    model.m_nodes[static_cast<std::size_t>(parent)].childIndices = {child};
    model.m_nodes[static_cast<std::size_t>(child)].childIndices = {parent};  // a bad file's loop

    const AABB bounds = model.getBounds();
    EXPECT_EQ(bounds.min, glm::vec3(9.0f, -1.0f, -1.0f));
    EXPECT_EQ(bounds.max, glm::vec3(11.0f, 6.0f, 1.0f));

    Model bare;  // no nodes: where it was modelled
    bare.m_primitives = {unit};
    EXPECT_EQ(bare.getBounds().max, glm::vec3(1.0f));
}

TEST_F(ModelPreview, PartsStandWhereTheirNodesPutThem_1592)
{
    auto model = std::make_shared<Model>();
    addNode(*model, {-4.0f, 0.0f, 0.0f}, addBox(*model, glm::vec3(1.0f), kRed));
    addNode(*model, {4.0f, 0.0f, 0.0f}, addBox(*model, glm::vec3(1.0f), kGreen));
    m_panel.openModel(model, "two.glb");
    const Counts seen = show();
    ASSERT_GT(seen.red, 200);
    ASSERT_GT(seen.green, 200);
    EXPECT_GT(seen.greenX, seen.redX + 60.0) << "the two boxes are drawn on top of each other";
}

TEST_F(ModelPreview, ThePartBehindIsHidden_1592)
{
    // The camera looks down on the +Z side: the green wall hides the red box.
    auto model = std::make_shared<Model>();
    addNode(*model, {0.0f, 0.0f, 0.0f}, addBox(*model, {4.0f, 4.0f, 0.1f}, kGreen));
    addNode(*model, {-0.6f, -0.4f, -1.2f}, addBox(*model, glm::vec3(0.6f), kRed));
    for (const bool redFirst : {false, true})
    {
        if (redFirst)
        {
            std::swap(model->m_rootNodes[0], model->m_rootNodes[1]);
        }
        m_panel.openModel(model, "wall.glb");
        const Counts seen = show();
        EXPECT_GT(seen.green, 1000);
        EXPECT_LT(seen.red, 5) << "the box shows through the wall";
    }
}

TEST_F(ModelPreview, PlayingAClipMovesTheModel_1592)
{
    auto model = std::make_shared<Model>();
    addNode(*model, glm::vec3(0.0f), addBox(*model, glm::vec3(1.0f), kRed, 1.0f));
    // Unweighted: it belongs to no joint, so no clip may move or lose it.
    addNode(*model, {0.0f, 4.0f, 0.0f}, addBox(*model, glm::vec3(1.0f), kGreen, 0.0f));
    // Joint 1, because a clip's travel of the root joint is taken out.
    model->m_skeleton = Testing::makeJointChainSkeleton(2);
    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = "slide";
    AnimationChannel channel;
    channel.jointIndex = 1;
    channel.targetPath = AnimTargetPath::TRANSLATION;
    channel.timestamps = {0.0f, 1.0f};
    channel.values = {1.5f, 0.0f, 0.0f, 1.5f, 0.0f, 0.0f};
    clip->m_channels.push_back(channel);
    clip->computeDuration();
    model->m_animationClips.push_back(clip);

    m_panel.openModel(model, "slide.glb");
    const Counts still = show();
    ASSERT_GT(still.red, 200);
    ASSERT_GT(still.green, 200);
    m_panel.playClip(0);
    const Counts playing = show(5);
    EXPECT_GT(playing.redX, still.redX + 40.0) << "the clip did not move the mesh";
    EXPECT_NEAR(playing.greenX, still.greenX, 1.0);
    EXPECT_GT(playing.green, 200);
}

// A face may be a model of blend shapes with clips and no skeleton at all.
TEST_F(ModelPreview, BlendShapesShowAndPlayWithoutASkeleton_1426)
{
    auto model = std::make_shared<Model>();
    addNode(*model, glm::vec3(0.0f), addBox(*model, glm::vec3(1.0f), kRed));
    // The green box's file shows its shape, and no clip moves it.
    addNode(*model, {0.0f, 4.0f, 0.0f}, addBox(*model, glm::vec3(1.0f), kGreen));
    const auto giveShapes = [&model](std::size_t part, const std::vector<float>& defaults)
    {
        MorphTargetData shapes;
        shapes.vertexCount = 24;
        shapes.targets.resize(2);
        shapes.targets[0].positionDeltas.assign(24, glm::vec3(0.0f, 0.0f, 0.0f));
        shapes.targets[1].positionDeltas.assign(24, glm::vec3(1.5f, 0.0f, 0.0f));
        shapes.defaultWeights = defaults;
        model->m_primitives[part].mesh->uploadMorphTargets(shapes);
        model->m_primitives[part].mesh->setMorphSet(part + 1);
    };
    m_panel.openModel(model, "face.glb");
    const Counts plain = show();
    ASSERT_GT(plain.red, 200);
    ASSERT_GT(plain.green, 200);
    giveShapes(0, {});
    giveShapes(1, {0.0f, 1.0f});
    auto clip = std::make_shared<AnimationClip>();
    clip->m_name = "smile";
    AnimationChannel channel;
    channel.targetPath = AnimTargetPath::WEIGHTS;
    channel.morphSet = 1;
    channel.timestamps = {0.0f, 1.0f};
    channel.values = {0.0f, 1.0f, 0.0f, 1.0f};
    clip->m_channels.push_back(channel);
    clip->computeDuration();
    model->m_animationClips.push_back(clip);

    m_panel.openModel(model, "face.glb");
    const Counts still = show();
    EXPECT_NEAR(still.redX, plain.redX, 3.0);
    EXPECT_GT(still.greenX, plain.greenX + 30.0) << "the file's own weights do not show";
    m_panel.playClip(0);
    const Counts playing = show(5);
    EXPECT_GT(playing.redX, still.redX + 30.0) << "the clip did not move the shape";
    EXPECT_NEAR(playing.greenX, still.greenX, 1.0);
}

TEST_F(ModelPreview, ZoomSuitsTheModelsSize_1592)
{
    for (const float size : {0.002f, 1.0f, 300.0f})
    {
        SCOPED_TRACE(size);
        auto model = std::make_shared<Model>();
        addNode(*model, glm::vec3(0.0f), addBox(*model, glm::vec3(size), kRed));
        m_panel.openModel(model, "box.glb");
        const float fit = m_panel.getOrbitDistance();
        EXPECT_NEAR(fit / size, 3.0f * std::sqrt(3.0f), 0.01f) << "the view does not fit the model";
        EXPECT_GT(show().red, 5000) << "the model is cut off or too small to see";

        const ImVec2 middle(300.0f, 330.0f);
        ImGui::GetIO().AddMousePosEvent(middle.x, middle.y);
        m_driver->frames(2);
        for (int i = 0; i < 60; ++i)
        {
            ImGui::GetIO().AddMouseWheelEvent(0.0f, -1.0f);
            show(1);
        }
        EXPECT_GT(m_panel.getOrbitDistance(), 2.0f * fit) << "cannot zoom out";
        EXPECT_GT(show().red, 50) << "the model is cut off when zoomed out";
        for (int i = 0; i < 100; ++i)
        {
            ImGui::GetIO().AddMouseWheelEvent(0.0f, 1.0f);
            show(1);
        }
        EXPECT_LT(m_panel.getOrbitDistance(), 0.1f * fit) << "cannot zoom in";
    }
}

// The light comes from the camera's right, so the near side of the ball is
// bright and the far side dark.
TEST_F(ModelPreview, TheMaterialBallShowsItsNearSide_1592)
{
    MaterialPreview ball;
    ASSERT_TRUE(ball.initialize(std::string(VESTIGE_FONT_DIR) + "/.."));
    Material material;
    material.setType(MaterialType::PBR);
    material.setAlbedo(glm::vec3(0.8f));
    material.setRoughness(0.9f);
    const auto centreBrightness = [&]()
    {
        ball.markDirty();
        {
            Vestige::Test::ScopedLeakCheckDisable noLeakTracking;  // llvmpipe JIT
            ball.render(material);
        }
        GLint side = 0;
        glGetTextureLevelParameteriv(ball.getTextureId(), 0, GL_TEXTURE_WIDTH, &side);
        std::vector<unsigned char> px(static_cast<std::size_t>(side * side * 4));
        glGetTextureImage(ball.getTextureId(), 0, GL_RGBA, GL_UNSIGNED_BYTE,
                          static_cast<GLsizei>(px.size()), px.data());
        return static_cast<int>(px[static_cast<std::size_t>((side / 2 * side + side / 2) * 4)]);
    };
    const int underEngineDepth = centreBrightness();
    glClipControl(GL_LOWER_LEFT, GL_NEGATIVE_ONE_TO_ONE);
    glDepthFunc(GL_LESS);
    glClearDepth(1.0);
    EXPECT_NEAR(underEngineDepth, centreBrightness(), 2);
}
