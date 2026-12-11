// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_water_fbo.cpp
/// @brief WaterFbo keeps no incomplete render target (3D_E-0874 lane-05,
///        water_fbo.cpp resize). A failed init or resize must free both
///        targets, so the engine skips the planar passes and the water shader
///        falls back to the cubemap, instead of drawing into a broken target.

#include "renderer/water_fbo.h"

#include "gl_test_fixture.h"

#include <gtest/gtest.h>

#include <utility>

using namespace Vestige;

class WaterFboGLTest : public ::Vestige::Test::GLTestFixture
{
};

// A zero-sized texture has no storage, so its framebuffer is incomplete.
TEST_F(WaterFboGLTest, FailedResizeFreesBothTargets)
{
    WaterFbo fbo;
    ASSERT_TRUE(fbo.init(64, 64, 64, 64));
    ASSERT_NE(fbo.getReflectionTexture(), 0u);

    EXPECT_FALSE(fbo.resize(0, 0, 0, 0));
    while (glGetError() != GL_NO_ERROR) {}  // the zero-size storage call's error

    EXPECT_FALSE(fbo.isComplete());
    EXPECT_EQ(fbo.getReflectionTexture(), 0u);
    EXPECT_EQ(fbo.getRefractionTexture(), 0u);
    EXPECT_EQ(fbo.getRefractionDepthTexture(), 0u);

    // Asking again for the size that failed does not rebuild it every frame.
    EXPECT_FALSE(fbo.resize(0, 0, 0, 0));
    EXPECT_EQ(glGetError(), static_cast<GLenum>(GL_NO_ERROR));

    // A good size afterwards builds both targets again.
    EXPECT_TRUE(fbo.resize(32, 32, 32, 32));
    EXPECT_TRUE(fbo.isComplete());
    EXPECT_NE(fbo.getReflectionTexture(), 0u);
}

// The move constructor and move assignment hand every handle over and leave
// the source empty, so only one owner ever deletes them.
TEST_F(WaterFboGLTest, MoveHandsOverTheTargets)
{
    WaterFbo source;
    ASSERT_TRUE(source.init(64, 32, 48, 24));
    const GLuint reflection = source.getReflectionTexture();
    const GLuint refraction = source.getRefractionTexture();
    const GLuint refractionDepth = source.getRefractionDepthTexture();

    WaterFbo moved(std::move(source));
    EXPECT_TRUE(moved.isComplete());
    EXPECT_EQ(moved.getReflectionTexture(), reflection);
    EXPECT_EQ(moved.getRefractionTexture(), refraction);
    EXPECT_EQ(moved.getRefractionDepthTexture(), refractionDepth);
    EXPECT_EQ(moved.getReflectionWidth(), 64);
    EXPECT_EQ(moved.getReflectionHeight(), 32);
    EXPECT_FALSE(source.isComplete());
    EXPECT_EQ(source.getReflectionTexture(), 0u);
    EXPECT_EQ(source.getRefractionTexture(), 0u);
    EXPECT_EQ(source.getRefractionDepthTexture(), 0u);
    EXPECT_EQ(source.getReflectionWidth(), 0);
    EXPECT_EQ(source.getReflectionHeight(), 0);

    // Assigning over a live target frees the target's own textures first.
    WaterFbo target;
    ASSERT_TRUE(target.init(16, 16, 16, 16));
    const GLuint oldReflection = target.getReflectionTexture();
    target = std::move(moved);
    EXPECT_FALSE(glIsTexture(oldReflection));
    EXPECT_EQ(target.getReflectionTexture(), reflection);
    EXPECT_EQ(target.getRefractionTexture(), refraction);
    EXPECT_EQ(target.getRefractionDepthTexture(), refractionDepth);
    EXPECT_EQ(target.getReflectionWidth(), 64);
    EXPECT_EQ(target.getReflectionHeight(), 32);
    EXPECT_FALSE(moved.isComplete());
    EXPECT_EQ(moved.getReflectionTexture(), 0u);
    EXPECT_EQ(moved.getReflectionWidth(), 0);
    EXPECT_TRUE(glIsTexture(reflection));
}
