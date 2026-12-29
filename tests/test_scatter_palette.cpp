// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_scatter_palette.cpp
/// @brief 3D_E-1554: painted scatter objects reach the screen.
#include "core/event_bus.h"
#include "environment/foliage_manager.h"
#include "environment/scatter_palette.h"
#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "renderer/camera.h"
#include "renderer/debug_draw.h"
#include "renderer/renderer.h"
#include "resource/resource_manager.h"
#include "scene/scene.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <gtest/gtest.h>

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

using namespace Vestige;
using Vestige::Test::GLTestFixture;

namespace
{

constexpr int kRes = 128;

/// The assets directory: VESTIGE_SHADER_DIR is <source>/assets/shaders.
std::string assetDir()
{
    std::string shaders = VESTIGE_SHADER_DIR;
    return shaders.substr(0, shaders.rfind('/'));
}

ScatterInstance objectAt(const glm::vec3& position, uint32_t meshIndex, float scale)
{
    ScatterInstance object;
    object.position = position;
    object.meshIndex = meshIndex;
    object.scale = scale;
    return object;
}

class ScatterPaletteTest : public GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        m_resources = std::make_unique<ResourceManager>();
        m_palette.loadBuiltInTypes(*m_resources, assetDir());
    }

    void TearDown() override
    {
        if (!Vestige::Test::GLTestEnvironment::wasInitialized())
        {
            return;  // skipped: there are no GL functions to call
        }
        m_palette.clear();
        m_resources.reset();
        // The GL context is shared by every test: leave GL's defaults.
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glUseProgram(0);
        glClipControl(GL_LOWER_LEFT, GL_NEGATIVE_ONE_TO_ONE);
        glDepthFunc(GL_LESS);
        glClearDepth(1.0);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
    }

    std::vector<SceneRenderData::RenderItem> itemsFor(const ScatterInstance& object,
                                                      const glm::vec3& cameraPos)
    {
        FoliageManager manager;
        manager.addScatterDirect(0, 0, object);
        std::vector<SceneRenderData::RenderItem> items;
        m_palette.appendRenderItems(manager.getAllChunks(), cameraPos, items);
        return items;
    }

    std::unique_ptr<ResourceManager> m_resources;
    ScatterPalette m_palette;
};

} // namespace

TEST_F(ScatterPaletteTest, EveryTypeOfThePanelHasAModelOfASensibleSize_1554)
{
    std::vector<const Mesh*> meshes;
    for (uint32_t type = 0; type < 4; ++type)
    {
        const auto items = itemsFor(objectAt(glm::vec3(4.0f, 2.0f, 4.0f), type, 2.0f),
                                    glm::vec3(4.0f, 2.0f, 6.0f));
        ASSERT_FALSE(items.empty()) << "type " << type << " has no model";
        AABB bounds = items[0].worldBounds;
        for (const auto& item : items)
        {
            bounds.min = glm::min(bounds.min, item.worldBounds.min);
            bounds.max = glm::max(bounds.max, item.worldBounds.max);
        }
        const glm::vec3 size = bounds.getSize();
        const float longest = std::max({size.x, size.y, size.z});
        EXPECT_GT(longest, 0.2f) << "type " << type;
        EXPECT_LT(longest, 4.5f) << "type " << type;
        // It rests on its spot: neither buried nor afloat.
        EXPECT_LT(bounds.min.y, 2.0f + 0.1f * longest) << "type " << type;
        EXPECT_GT(bounds.max.y, 2.0f + 0.05f * longest) << "type " << type;
        EXPECT_EQ(std::count(meshes.begin(), meshes.end(), items[0].mesh), 0)
            << "type " << type << " looks like an earlier one";
        meshes.push_back(items[0].mesh);
    }
}

TEST_F(ScatterPaletteTest, FarObjectsAreLeftOutBySizeAndUnknownTypesAreDrawn_1554)
{
    const glm::vec3 spot(4.0f, 0.0f, 4.0f);
    EXPECT_FALSE(itemsFor(objectAt(spot, 0, 1.0f), spot + glm::vec3(0.0f, 0.0f, 90.0f)).empty());
    EXPECT_TRUE(itemsFor(objectAt(spot, 0, 1.0f), spot + glm::vec3(0.0f, 0.0f, 200.0f)).empty());
    EXPECT_FALSE(itemsFor(objectAt(spot, 0, 4.0f), spot + glm::vec3(0.0f, 0.0f, 200.0f)).empty());
    EXPECT_FALSE(itemsFor(objectAt(spot, 99, 1.0f), spot).empty());
}

TEST_F(ScatterPaletteTest, FarObjectsAreSimplerAndShrinkAwayAtTheEnd_1554)
{
    const glm::vec3 spot(4.0f, 0.0f, 4.0f);
    // The longest side at scale 1 of a small rock, a large rock and debris.
    const float sizes[] = {0.4f, 1.6f, 1.0f};
    for (uint32_t type = 0; type < 3; ++type)
    {
        SCOPED_TRACE("type " + std::to_string(type));
        const auto seenFrom = [&](float distanceInSizes)
        {
            const auto items = itemsFor(objectAt(spot, type, 1.0f),
                                        spot + glm::vec3(0.0f, 0.0f, sizes[type] * distanceInSizes));
            EXPECT_EQ(items.size(), 1u);
            return items.at(0);
        };
        const auto longestSide = [](const SceneRenderData::RenderItem& item)
        {
            const glm::vec3 size = item.worldBounds.getSize();
            return std::max({size.x, size.y, size.z});
        };

        const auto full = seenFrom(1.0f);
        uint32_t before = full.mesh->getIndexCount();
        for (const float distance : {10.0f, 30.0f, 100.0f})
        {
            const auto item = seenFrom(distance);
            EXPECT_LT(item.mesh->getIndexCount(), before / 3) << "at " << distance << " sizes";
            before = item.mesh->getIndexCount();
            // The same object: as large, in the same place.
            EXPECT_NEAR(longestSide(item), longestSide(full), 0.2f * sizes[type]);
            EXPECT_LT(glm::distance(item.worldBounds.getCenter(), full.worldBounds.getCenter()),
                      0.15f * sizes[type]);
            EXPECT_TRUE(item.castsShadow);
        }
        EXPECT_FALSE(seenFrom(200.0f).castsShadow) << "shadows end before the picture";
        float last = longestSide(seenFrom(180.0f));
        for (const float distance : {200.0f, 220.0f, 240.0f, 249.0f})
        {
            const float now = longestSide(seenFrom(distance));
            EXPECT_LT(now, last) << "at " << distance << " sizes";
            last = now;
        }
        EXPECT_LT(last, 0.05f * longestSide(full)) << "it pops out of sight";
    }
}

TEST_F(ScatterPaletteTest, EqualRocksAreOneDrawAndSmallOnesStayOutOfReflections_1554)
{
    Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
    DebugDraw().flush(glm::mat4(1.0f));  // lines an earlier test queued
    EventBus bus;
    Renderer renderer(bus);
    ASSERT_TRUE(renderer.loadShaders(assetDir()));
    renderer.initFramebuffers(kRes, kRes, 1);

    FoliageManager manager;
    for (int i = 0; i < 50; ++i)
    {
        const float x = 6.0f + 0.08f * static_cast<float>(i);
        manager.addScatterDirect(0, 0, objectAt(glm::vec3(x, 0.0f, 4.0f), 0, 1.0f));
        manager.addScatterDirect(0, 0, objectAt(glm::vec3(x, 0.0f, 2.0f), 1, 1.0f));
    }
    const Camera camera(glm::vec3(8.0f, 3.0f, 14.0f), -90.0f, -10.0f);
    SceneRenderData data;
    m_palette.appendRenderItems(manager.getAllChunks(), camera.getPosition(), data.renderItems);
    ASSERT_EQ(data.renderItems.size(), 100u);

    renderer.beginFrame();
    renderer.renderScene(data, camera, 1.0f);
    EXPECT_EQ(renderer.getCullingStats().culledItems, 100);
    EXPECT_GE(renderer.getCullingStats().instanceBatches, 2);
    EXPECT_LE(renderer.getCullingStats().drawCalls, 4) << "each rock is its own draw";

    // The view into the water shows the small rocks on its bed.
    renderer.renderScene(data, camera, 1.0f, glm::vec4(0.0f), true);
    EXPECT_EQ(renderer.getCullingStats().culledItems, 100) << "small rocks fade under water";
    // The reflection and the light probes hold the large rocks only.
    renderer.renderScene(data, camera, 1.0f, glm::vec4(0.0f), true, glm::mat4(0.0f),
                         glm::mat4(0.0f), true);
    EXPECT_EQ(renderer.getCullingStats().culledItems, 50);
    renderer.endFrame(1.0f / 60.0f);
}

TEST_F(ScatterPaletteTest, APaintedRockAppearsOnScreen_1554)
{
    Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
    DebugDraw().flush(glm::mat4(1.0f));  // lines an earlier test queued
    EventBus bus;
    Renderer renderer(bus);
    ASSERT_TRUE(renderer.loadShaders(assetDir()));
    renderer.initFramebuffers(kRes, kRes, 1);

    FoliageManager manager;
    manager.paintScatter(ScatterTypeConfig{}, 1, glm::vec3(8.0f, 0.0f, 8.0f), 1.0f, 2.0f, 0.0f);
    const Camera camera(glm::vec3(8.0f, 1.0f, 12.0f), -90.0f, -10.0f);

    const auto draw = [&](const FoliageManager& plants)
    {
        SceneRenderData data;
        data.hasDirectionalLight = true;
        data.directionalLight.direction = glm::normalize(glm::vec3(0.2f, -1.0f, -0.3f));
        m_palette.appendRenderItems(plants.getAllChunks(), camera.getPosition(), data.renderItems);
        renderer.beginFrame();
        renderer.renderScene(data, camera, 1.0f);
        GLint fbo = 0;
        GLint colour = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fbo);
        glGetNamedFramebufferAttachmentParameteriv(static_cast<GLuint>(fbo), GL_COLOR_ATTACHMENT0,
                                                   GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &colour);
        std::vector<glm::vec4> pixels(static_cast<size_t>(kRes) * kRes);
        glGetTextureImage(static_cast<GLuint>(colour), 0, GL_RGBA, GL_FLOAT,
                          static_cast<GLsizei>(pixels.size() * sizeof(glm::vec4)), pixels.data());
        renderer.endFrame(1.0f / 60.0f);
        return pixels;
    };
    const auto withRock = draw(manager);
    const auto without = draw(FoliageManager{});
    int changed = 0;
    for (size_t i = 0; i < withRock.size(); ++i)
    {
        changed += withRock[i] != without[i];
    }
    EXPECT_GT(changed, kRes * kRes / 100) << "the painted rock is not in the picture";
}
