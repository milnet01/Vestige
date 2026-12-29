// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_terrain_shadow_cast.cpp
/// @brief 3D_E-1630: hills throw shadows, and ground without a hill keeps its
///        light: it does not shade itself or the grass on it, in the main view,
///        in the water passes and while the camera moves. Ground that cannot
///        shade anything is not drawn into the shadow map.
#include "core/event_bus.h"
#include "environment/grass_config.h"
#include "environment/terrain.h"
#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "renderer/camera.h"
#include "renderer/cascaded_shadow_map.h"
#include "renderer/debug_draw.h"
#include "renderer/grass_renderer.h"
#include "renderer/renderer.h"
#include "renderer/terrain_renderer.h"
#include "scene/scene.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace Vestige;
using Vestige::Test::GLTestFixture;

namespace
{

constexpr int kRes = 256;
using Image = std::vector<glm::vec4>;

/// The assets directory: VESTIGE_SHADER_DIR is <source>/assets/shaders.
std::string assetDir()
{
    std::string shaders = VESTIGE_SHADER_DIR;
    return shaders.substr(0, shaders.rfind('/'));
}

class TerrainShadowCastTest : public GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        DebugDraw().flush(glm::mat4(1.0f));  // lines an earlier test queued
        m_renderer = std::make_unique<Renderer>(m_bus);
        ASSERT_TRUE(m_renderer->loadShaders(assetDir()));
        m_renderer->initFramebuffers(kRes, kRes, 1);
        ASSERT_TRUE(m_terrainRenderer.init(assetDir()));

        ASSERT_TRUE(m_terrain.initialize(groundConfig()));

        // A sun 20 degrees above the horizon, shining towards +x.
        m_data.hasDirectionalLight = true;
        m_data.directionalLight.direction =
            glm::vec3(std::cos(glm::radians(20.0f)), -std::sin(glm::radians(20.0f)), 0.0f);
    }

    void TearDown() override
    {
        if (!Vestige::Test::GLTestEnvironment::wasInitialized())
        {
            return;  // skipped: there are no GL functions to call
        }
        m_grass.shutdown();
        m_terrainRenderer.shutdown();
        m_terrain.shutdown();
        m_renderer.reset();
        // The GL context is shared by every test: leave GL's defaults.
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glUseProgram(0);
        glClipControl(GL_LOWER_LEFT, GL_NEGATIVE_ONE_TO_ONE);
        glDepthFunc(GL_LESS);
        glClearDepth(1.0);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_CULL_FACE);
    }

    static TerrainConfig groundConfig()
    {
        TerrainConfig config;
        config.width = 257;
        config.depth = 257;
        config.gridResolution = 33;
        config.heightScale = 40.0f;
        return config;
    }

    /// Sets the ground's height, in meters, from a function of world x and z.
    template <typename HeightAt> void shapeGround(HeightAt heightAt)
    {
        for (int z = 0; z < m_terrain.getDepth(); ++z)
        {
            for (int x = 0; x < m_terrain.getWidth(); ++x)
            {
                m_terrain.setRawHeight(x, z, heightAt(static_cast<float>(x), static_cast<float>(z))
                                                 / m_terrain.getConfig().heightScale);
            }
        }
        m_terrain.updateHeightmapRegion(0, 0, m_terrain.getWidth(), m_terrain.getDepth());
        m_terrain.updateNormalMapRegion(0, 0, m_terrain.getWidth(), m_terrain.getDepth());
        m_terrain.buildQuadtree();
    }

    /// Draws @a count frames of the shadow map. Four rebuild every cascade at
    /// least once.
    void drawShadowMap(const Camera& camera, bool terrainCasts, int count)
    {
        m_renderer->setTerrainShadowCaster(terrainCasts ? &m_terrainRenderer : nullptr, &m_terrain);
        for (int frame = 0; frame < count; ++frame)
        {
            m_renderer->beginFrame();
            m_renderer->renderScene(m_data, camera, 1.0f);
        }
    }

    /// What @a drawGround draws into an empty picture.
    template <typename Draw> Image picture(Draw drawGround)
    {
        GLint fbo = 0;
        GLint colour = 0;
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fbo);
        glGetNamedFramebufferAttachmentParameteriv(static_cast<GLuint>(fbo), GL_COLOR_ATTACHMENT0,
                                                   GL_FRAMEBUFFER_ATTACHMENT_OBJECT_NAME, &colour);
        const glm::vec4 clear(0.0f);
        glClearNamedFramebufferfv(static_cast<GLuint>(fbo), GL_COLOR, 0, &clear.x);

        drawGround();
        Image pixels(static_cast<size_t>(kRes) * kRes);
        glGetTextureImage(static_cast<GLuint>(colour), 0, GL_RGBA, GL_FLOAT,
                          static_cast<GLsizei>(pixels.size() * sizeof(glm::vec4)), pixels.data());
        return pixels;
    }

    /// The lit ground, and the grass on it if a field was built. A fresh shadow
    /// pass comes first, with or without the terrain in it.
    Image draw(const Camera& camera, bool terrainCasts)
    {
        Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
        drawShadowMap(camera, terrainCasts, 4);
        return picture([&]()
        {
            const glm::mat4 projection = camera.getProjectionMatrix(1.0f);
            CascadedShadowMap* shadows = m_renderer->getCascadedShadowMap();
            m_terrainRenderer.render(m_terrain, camera, 1.0f, projection, m_data, shadows);
            if (m_grass.hasField())
            {
                m_grass.render(projection * camera.getViewMatrix(), camera.getViewMatrix(),
                               camera.getPosition(), 0.0f, &m_data.directionalLight, shadows);
            }
        });
    }

    /// Whether the ground blocks a sun @a degrees up, seen from a point on it.
    bool isBlocked(const glm::vec3& point, float degrees) const
    {
        const float rise = std::tan(glm::radians(degrees));
        for (float s = 0.5f; s < 60.0f; s += 0.25f)
        {
            if (m_terrain.getHeight(point.x - s, point.z) > point.y + 0.05f + s * rise)
            {
                return true;
            }
        }
        return false;
    }

    /// Ground whose shading the height map decides without doubt.
    struct Verdict
    {
        int lit = 0;          ///< Pixels the sun reaches, even 6 degrees lower.
        int falselyDark = 0;  ///< Of those, the ones the picture shows in shadow.
        int shaded = 0;       ///< Pixels out of the sun, even 4 degrees higher.
        int falselyLit = 0;
    };

    /// Checks a picture of the ground against the height map.
    /// @param open,shadowed The same view without and with shadows.
    /// @param clipY Ground below this is cut away, as in a reflection.
    /// @param reach Pixels showing ground farther than this are left out.
    Verdict judge(const Image& open, const Image& shadowed, const Camera& camera, float clipY,
                  float reach) const
    {
        Verdict verdict;
        const glm::mat4 toWorld = glm::inverse(camera.getCullingProjectionMatrix(1.0f)
                                               * camera.getViewMatrix());
        const glm::vec3 eye = camera.getPosition();
        for (int y = 1; y < kRes; y += 2)
        {
            for (int x = 1; x < kRes; x += 2)
            {
                const glm::vec2 ndc = (glm::vec2(x, y) + 0.5f) / static_cast<float>(kRes) * 2.0f - 1.0f;
                glm::vec4 through = toWorld * glm::vec4(ndc, 0.5f, 1.0f);
                const glm::vec3 direction = glm::normalize(glm::vec3(through) / through.w - eye);
                float t = 0.5f;
                if (eye.y < clipY)
                {
                    if (direction.y <= 0.0f)
                    {
                        continue;
                    }
                    t = (clipY - eye.y) / direction.y;
                }
                glm::vec3 at = eye + t * direction;
                if (t > reach || m_terrain.getHeight(at.x, at.z) > at.y)
                {
                    continue;
                }
                while (t < reach && m_terrain.getHeight(at.x, at.z) < at.y)
                {
                    t += 0.25f;
                    at = eye + t * direction;
                }
                const size_t i = static_cast<size_t>(y) * kRes + static_cast<size_t>(x);
                const glm::vec3 sun = -m_data.directionalLight.direction;
                if (t >= reach || open[i].g <= 0.0f
                    || glm::dot(m_terrain.getNormal(at.x, at.z), sun) < 0.25f)
                {
                    continue;
                }
                at.y = m_terrain.getHeight(at.x, at.z);
                const bool isDark = shadowed[i].g < 0.9f * open[i].g;
                if (!isBlocked(at, 14.0f))
                {
                    ++verdict.lit;
                    verdict.falselyDark += isDark;
                }
                else if (isBlocked(at, 24.0f))
                {
                    ++verdict.shaded;
                    verdict.falselyLit += !isDark;
                }
            }
        }
        return verdict;
    }

    /// A slope across the light, level beyond 60 m from the middle.
    static float slopeAt(float slope, float x)
    {
        return 20.0f + slope * glm::clamp(x - 128.0f, -60.0f, 60.0f);
    }

    /// Knolls 7 m high and 20 to 28 m apart, standing on a plain 20 m up.
    static float hills(float x, float z)
    {
        return 20.0f + 7.0f * std::pow(0.5f + 0.5f * std::sin(x * 0.224f) * std::cos(z * 0.224f), 4.0f);
    }

    struct Darkened
    {
        int drawn = 0;
        int darker = 0;
    };

    /// Pixels that lost more than a tenth of their light.
    static Darkened compare(const Image& before, const Image& after)
    {
        Darkened result;
        for (size_t i = 0; i < before.size(); ++i)
        {
            result.drawn += before[i].g > 0.0f;
            result.darker += after[i].g < 0.9f * before[i].g;
        }
        return result;
    }

    EventBus m_bus;
    std::unique_ptr<Renderer> m_renderer;
    TerrainRenderer m_terrainRenderer;
    Terrain m_terrain;
    GrassRenderer m_grass;
    SceneRenderData m_data;
};

} // namespace

TEST_F(TerrainShadowCastTest, AHillShadesTheGroundBehindIt_1630)
{
    // A ridge 12 m high along x = 110. At 20 degrees its shadow is 33 m long.
    shapeGround([](float x, float)
                { return 12.0f * std::max(0.0f, 1.0f - std::abs(x - 110.0f) / 10.0f); });
    // From above, looking down on x = 122 to 142, inside the shadow.
    const Camera inShadow(glm::vec3(132.0f, 14.0f, 128.0f), -90.0f, -89.0f);
    const Darkened behind = compare(draw(inShadow, false), draw(inShadow, true));
    EXPECT_GT(behind.drawn, kRes * kRes * 9 / 10);
    EXPECT_GT(behind.darker, behind.drawn * 9 / 10) << "the hill throws no shadow";

    // 60 m beyond the ridge the sun is clear of it.
    const Camera inSun(glm::vec3(180.0f, 14.0f, 128.0f), -90.0f, -89.0f);
    const Darkened beyond = compare(draw(inSun, false), draw(inSun, true));
    EXPECT_GT(beyond.drawn, kRes * kRes * 9 / 10);
    EXPECT_EQ(beyond.darker, 0);
}

// The terrain samples the shadow map it is drawn into: with too little margin
// it shades itself in stripes, worst under a low sun and in the far cascades.
TEST_F(TerrainShadowCastTest, OpenGroundDoesNotShadeItself_1630)
{
    for (const float slope : {0.0f, 0.1f, 0.3f, -0.1f, -0.3f})
    {
        shapeGround([slope](float x, float) { return slopeAt(slope, x); });
        const float ground = m_terrain.getHeight(128.0f, 250.0f);
        for (const float yaw : {-90.0f, -120.0f})  // across the light, and towards it
        {
            const Camera camera(glm::vec3(128.0f, ground + 6.0f, 250.0f), yaw, -8.0f);
            const Darkened result = compare(draw(camera, false), draw(camera, true));
            EXPECT_GT(result.drawn, kRes * kRes / 3);
            EXPECT_LT(result.darker, result.drawn / 1000) << "slope " << slope << ", yaw " << yaw;
        }
    }
}

TEST_F(TerrainShadowCastTest, OpenGroundDoesNotShadeItsGrass_1630)
{
    ASSERT_TRUE(m_grass.init(assetDir()));
    for (const float slope : {0.0f, 0.3f, -0.1f, -0.3f})  // the last lies 3 degrees under the sun
    {
        shapeGround([slope](float x, float) { return slopeAt(slope, x); });
        m_grass.buildField(m_terrain, GrassConfig{});
        ASSERT_TRUE(m_grass.hasField());
        const Camera camera(glm::vec3(128.0f, 23.0f, 250.0f), -90.0f, -8.0f);
        const Darkened result = compare(draw(camera, false), draw(camera, true));
        EXPECT_GT(result.drawn, kRes * kRes / 3);
        EXPECT_LT(result.darker, result.drawn / 100) << "slope " << slope;
    }
}

// A pond among bumpy hills. The water passes draw the ground once more, for the
// reflection with a camera under the water, and read the main view's shadow map.
TEST_F(TerrainShadowCastTest, TheWaterPassesShowNoFalseShadow_1630)
{
    Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
    const glm::vec2 pond(128.0f, 172.0f);
    shapeGround([pond](float x, float z)
                {
                    const float shore = glm::distance(glm::vec2(x, z), pond);
                    // Rising beyond the pond, so that the ground between the
                    // knolls is in view.
                    const float rise = 0.3f * glm::clamp(155.0f - z, 0.0f, 40.0f);
                    return glm::mix(17.0f, hills(x, z) + rise, glm::smoothstep(10.0f, 24.0f, shore));
                });
    constexpr float WATER_Y = 19.0f;
    const Camera camera(glm::vec3(128.0f, 23.0f, 182.0f), -90.0f, -4.0f);
    const Camera mirrored(glm::vec3(128.0f, 2.0f * WATER_Y - 23.0f, 182.0f), -90.0f, 4.0f);
    drawShadowMap(camera, true, 4);

    const auto check = [&](const Camera& view, const glm::vec4& clipPlane, float clipY)
    {
        const auto drawn = [&](CascadedShadowMap* shadows)
        {
            return picture([&]()
            {
                glEnable(GL_CLIP_DISTANCE0);
                m_terrainRenderer.setReducedDetail(true);
                m_terrainRenderer.render(m_terrain, view, 1.0f, view.getProjectionMatrix(1.0f),
                                         m_data, shadows, clipPlane);
                m_terrainRenderer.setReducedDetail(false);
                glDisable(GL_CLIP_DISTANCE0);
            });
        };
        const Verdict result = judge(drawn(nullptr), drawn(m_renderer->getCascadedShadowMap()),
                                     view, clipY, 130.0f);
        std::cout << "lit " << result.lit << " falsely dark " << result.falselyDark << ", shaded "
                  << result.shaded << " falsely lit " << result.falselyLit << std::endl;
        EXPECT_GT(result.lit, 300);
        EXPECT_LT(result.falselyDark, result.lit / 100) << "false shadow";
        EXPECT_GT(result.shaded, 10);
        EXPECT_LT(result.falselyLit, result.shaded / 10) << "real shadow lost";
    };
    {
        SCOPED_TRACE("refraction");
        check(camera, glm::vec4(0.0f), -1.0f);
    }
    {
        SCOPED_TRACE("reflection");
        check(mirrored, glm::vec4(0.0f, 1.0f, 0.0f, -WATER_Y + 0.1f), WATER_Y - 0.1f);
    }
}

// The far cascades are redrawn every fourth frame, while the ground's detail
// follows the camera in every frame.
TEST_F(TerrainShadowCastTest, FarHillsDoNotFlickerUnderAMovingCamera_1630)
{
    Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
    shapeGround([](float x, float z) { return hills(x, z); });
    const auto cameraAt = [](int frame)
    {
        // 0.25 m a frame: 15 m a second.
        const float step = 0.25f * static_cast<float>(frame);
        return Camera(glm::vec3(128.0f + step, 31.0f, 240.0f - step), -90.0f, -6.0f);
    };
    drawShadowMap(cameraAt(0), true, 4);
    Verdict sum;
    int worst = 0;
    for (int frame = 1; frame <= 8; ++frame)
    {
        const Camera camera = cameraAt(frame);
        drawShadowMap(camera, true, 1);
        const auto drawn = [&](CascadedShadowMap* shadows)
        {
            return picture([&]()
            {
                m_terrainRenderer.render(m_terrain, camera, 1.0f, camera.getProjectionMatrix(1.0f),
                                         m_data, shadows);
            });
        };
        const Verdict result = judge(drawn(nullptr), drawn(m_renderer->getCascadedShadowMap()),
                                     camera, -1.0f, 140.0f);
        sum.lit += result.lit;
        sum.falselyDark += result.falselyDark;
        sum.shaded += result.shaded;
        sum.falselyLit += result.falselyLit;
        worst = std::max(worst, result.falselyDark);
    }
    std::cout << "lit " << sum.lit << " falsely dark " << sum.falselyDark << " (worst frame "
              << worst << "), shaded " << sum.shaded << " falsely lit " << sum.falselyLit
              << std::endl;
    EXPECT_GT(sum.lit, 8 * 300);
    EXPECT_LT(sum.falselyDark, sum.lit / 200) << "false shadow";
    EXPECT_GT(sum.shaded, 8 * 20);
    EXPECT_LT(sum.falselyLit, sum.shaded / 10) << "real shadow lost";
}

TEST_F(TerrainShadowCastTest, OnlyGroundSteeperThanTheSunIsDrawnIntoTheShadowMap_1630)
{
    // Covers the whole map, seen from above.
    const glm::mat4 everything = glm::ortho(-1000.0f, 1000.0f, -1000.0f, 1000.0f, -1000.0f, 1000.0f)
                               * glm::lookAt(glm::vec3(128.0f, 100.0f, 128.0f), glm::vec3(128.0f, 0.0f, 128.0f),
                                             glm::vec3(0.0f, 0.0f, 1.0f));
    const auto nodes = [&](const glm::vec3& lightDirection)
    {
        std::vector<TerrainDrawNode> selected;
        m_terrain.selectShadowNodes(glm::vec3(128.0f, 25.0f, 128.0f), everything, lightDirection,
                                    selected);
        return selected;
    };
    const glm::vec3 lowSun = m_data.directionalLight.direction;
    const glm::vec3 setSun(lowSun.x, 0.1f, 0.0f);  // shining up from below the horizon

    shapeGround([](float, float) { return 0.0f; });
    EXPECT_TRUE(nodes(lowSun).empty()) << "a flat map shades nothing";
    EXPECT_FALSE(nodes(setSun).empty()) << "a set sun is behind the ground";

    // One 45 degree ridge along x = 30, on ground that rises more gently than
    // the 20 degree sun.
    shapeGround([](float x, float)
                { return 0.1f * (x - 256.0f)
                         + 5.0f * std::max(0.0f, 1.0f - std::abs(x - 30.0f) / 5.0f); });
    const auto selected = nodes(lowSun);
    EXPECT_FALSE(selected.empty());
    for (const TerrainDrawNode& node : selected)
    {
        EXPECT_LT(node.worldOffset.x, 35.0f) << "a gentle slope is drawn";
    }
    EXPECT_TRUE(nodes(glm::normalize(glm::vec3(0.1f, -1.0f, 0.0f))).empty())
        << "no ground is steeper than a sun overhead";
}

// Ground beyond the map lies at y = 0, so a plateau's cut edge shades it.
TEST_F(TerrainShadowCastTest, APlateauShadesTheGroundBeyondTheMap_1630)
{
    static constexpr float TOP = 20.0f;
    shapeGround([](float, float) { return TOP; });
    const glm::mat4 everything = glm::ortho(-1000.0f, 1000.0f, -1000.0f, 1000.0f, -1000.0f, 1000.0f)
                               * glm::lookAt(glm::vec3(128.0f, 100.0f, 128.0f), glm::vec3(128.0f, 0.0f, 128.0f),
                                             glm::vec3(0.0f, 0.0f, 1.0f));
    const float climb = std::tan(glm::radians(20.0f));
    const float end = m_terrain.getWorldWidth();
    const glm::vec2 suns[] = {{1.0f, 0.0f}, {-1.0f, 0.0f}, {0.0f, 1.0f}, {0.6f, -0.8f}};
    for (const glm::vec2& travel : suns)
    {
        std::vector<TerrainDrawNode> selected;
        m_terrain.selectShadowNodes(glm::vec3(128.0f, 25.0f, 128.0f), everything,
                                    glm::vec3(travel.x, -climb, travel.y), selected);
        int throughTheTop = 0;
        for (float x = -60.0f; x <= end + 60.0f; x += 7.0f)
        {
            for (float z = -60.0f; z <= end + 60.0f; z += 7.0f)
            {
                const auto isOnMap = [end](const glm::vec2& at)
                { return at.x >= 0.0f && at.x <= end && at.y >= 0.0f && at.y <= end; };
                if (isOnMap(glm::vec2(x, z)))
                {
                    continue;
                }
                // Where a ray from the ground out here to the sun passes the top's height.
                const glm::vec2 top = glm::vec2(x, z) - travel * (TOP / climb);
                if (!isOnMap(top))
                {
                    continue;
                }
                ++throughTheTop;
                const bool isDrawn = std::any_of(selected.begin(), selected.end(),
                    [&top](const TerrainDrawNode& node)
                    {
                        const glm::vec2 from(node.worldOffset);
                        return top.x >= from.x && top.x <= from.x + node.scale
                            && top.y >= from.y && top.y <= from.y + node.scale;
                    });
                EXPECT_TRUE(isDrawn) << "no shadow at " << x << ", " << z;
            }
        }
        EXPECT_GT(throughTheTop, 50);
        float area = 0.0f;
        for (const TerrainDrawNode& node : selected)
        {
            area += node.scale * node.scale;
        }
        EXPECT_LT(area, 0.75f * end * end) << "the middle of the plateau is drawn too";
    }
}
