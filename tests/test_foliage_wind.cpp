// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_foliage_wind.cpp
/// @brief 3D_E-1558: each foliage type sways by its own wind settings, in the
///        picture and in the shadow, and a scene keeps them.
#include "environment/foliage_manager.h"
#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "renderer/camera.h"
#include "renderer/foliage_renderer.h"

#include <glad/gl.h>
#include <glm/glm.hpp>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <map>
#include <string>
#include <vector>

using namespace Vestige;
using Vestige::Test::GLTestFixture;

namespace
{

constexpr int kRes = 128;
using Image = std::vector<glm::vec4>;

/// The assets directory: VESTIGE_SHADER_DIR is <source>/assets/shaders.
std::string assetDir()
{
    std::string shaders = VESTIGE_SHADER_DIR;
    return shaders.substr(0, shaders.rfind('/'));
}

/// A plant of type 0 on the left of the picture and one of type 1 on the right.
class FoliageWindTest : public GLTestFixture
{
protected:
    void SetUp() override
    {
        GLTestFixture::SetUp();
        if (IsSkipped())
        {
            return;
        }
        ASSERT_TRUE(m_renderer.init(assetDir()));
        for (uint32_t type : {0u, 1u})
        {
            FoliageInstance plant;
            plant.position = glm::vec3(type == 0 ? 7.0f : 9.0f, 0.0f, 8.0f);
            plant.scale = 3.0f;
            m_chunk.addFoliage(type, plant);
        }
        glCreateTextures(GL_TEXTURE_2D, 1, &m_colour);
        glTextureStorage2D(m_colour, 1, GL_RGBA32F, kRes, kRes);
        glCreateFramebuffers(1, &m_fbo);
        glNamedFramebufferTexture(m_fbo, GL_COLOR_ATTACHMENT0, m_colour, 0);
    }

    void TearDown() override
    {
        if (!Vestige::Test::GLTestEnvironment::wasInitialized())
        {
            return;  // skipped: there are no GL functions to call
        }
        m_renderer.shutdown();
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glDeleteFramebuffers(1, &m_fbo);
        glDeleteTextures(1, &m_colour);
    }

    /// The picture, or the shadow pass seen from the camera, half a second in.
    Image draw(bool shadowPass)
    {
        Vestige::Test::ScopedLeakCheckDisable noLeakTracking;
        const glm::vec4 clear(0.0f);
        glClearNamedFramebufferfv(m_fbo, GL_COLOR, 0, &clear.x);
        glBindFramebuffer(GL_FRAMEBUFFER, m_fbo);
        glViewport(0, 0, kRes, kRes);
        glDisable(GL_DEPTH_TEST);
        const std::vector<const FoliageChunk*> chunks = {&m_chunk};
        // Looking along -z, so the wind along x moves the plants sideways.
        const Camera camera(glm::vec3(8.0f, 0.6f, 11.0f), -90.0f, 0.0f);
        const glm::mat4 viewProjection =
            camera.getCullingProjectionMatrix(1.0f) * camera.getViewMatrix();
        if (shadowPass)
        {
            m_renderer.prepareShadowCasters(chunks, camera);
            m_renderer.renderShadow(viewProjection, 0.5f, glm::vec3(1.0f),
                                    glm::vec3(0.0f, -1.0f, 0.0f));
        }
        else
        {
            m_renderer.render(chunks, camera, viewProjection, 0.5f);
        }
        Image pixels(static_cast<size_t>(kRes) * kRes);
        glGetTextureImage(m_colour, 0, GL_RGBA, GL_FLOAT,
                          static_cast<GLsizei>(pixels.size() * sizeof(glm::vec4)), pixels.data());
        return pixels;
    }

    /// Pixels that differ in the left or the right half.
    static int differing(const Image& a, const Image& b, bool rightHalf)
    {
        int count = 0;
        for (size_t i = 0; i < a.size(); ++i)
        {
            const bool isRight = i % static_cast<size_t>(kRes) >= static_cast<size_t>(kRes) / 2;
            count += isRight == rightHalf && a[i] != b[i];
        }
        return count;
    }

    FoliageRenderer m_renderer;
    FoliageChunk m_chunk{0, 0};
    GLuint m_colour = 0;
    GLuint m_fbo = 0;
};

} // namespace

TEST_F(FoliageWindTest, OnlyTheTypeThatWasSetSwaysMore_1558)
{
    for (const bool shadowPass : {false, true})
    {
        m_renderer.typeWinds = nullptr;
        const Image standard = draw(shadowPass);
        ASSERT_GT(differing(standard, Image(standard.size(), glm::vec4(0.0f)), false), 50);
        ASSERT_GT(differing(standard, Image(standard.size(), glm::vec4(0.0f)), true), 50);

        const std::map<uint32_t, FoliageWind> winds = {{1u, FoliageWind{0.5f, 2.0f}}};
        m_renderer.typeWinds = &winds;
        const Image stronger = draw(shadowPass);
        EXPECT_GT(differing(standard, stronger, true), 50)
            << (shadowPass ? "the shadow" : "the picture") << " ignores the type's amplitude";
        EXPECT_EQ(differing(standard, stronger, false), 0) << "the other type moved too";

        const std::map<uint32_t, FoliageWind> quick = {{1u, FoliageWind{0.5f, 5.0f}}};
        m_renderer.typeWinds = &quick;
        EXPECT_GT(differing(stronger, draw(shadowPass), true), 50)
            << (shadowPass ? "the shadow" : "the picture") << " ignores the type's frequency";

        // The current wind still scales it: none means no sway at all.
        m_renderer.windAmplitude = 0.0f;
        EXPECT_GT(differing(stronger, draw(shadowPass), true), 50);
        m_renderer.windAmplitude = 0.08f;
    }
}

TEST(FoliageTypeWind, AreSavedWithTheSceneAndClearedWithIt_1558)
{
    FoliageManager manager;
    EXPECT_FALSE(manager.serialize().contains("typeWinds")) << "an untouched scene gained a key";

    const FoliageWind gentle{0.02f, 1.5f};
    manager.setTypeWind(3, gentle);
    const nlohmann::json saved = manager.serialize();

    FoliageManager loaded;
    EXPECT_EQ(loaded.deserialize(saved), 0);
    EXPECT_TRUE(loaded.getTypeWind(3) == gentle);
    EXPECT_TRUE(loaded.getTypeWind(0) == FoliageWind{});

    // A scene saved before types had wind settings.
    EXPECT_EQ(loaded.deserialize(nlohmann::json{{"chunks", nlohmann::json::array()}}), 0);
    EXPECT_TRUE(loaded.getTypeWind(3) == FoliageWind{});

    nlohmann::json damaged = saved;
    damaged["typeWinds"].push_back({{"type", 1}, {"amplitude", "strong"}, {"frequency", 2.0}});
    EXPECT_EQ(loaded.deserialize(damaged), 1);
    EXPECT_TRUE(loaded.getTypeWind(3) == gentle);
}
