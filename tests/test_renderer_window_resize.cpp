// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_renderer_window_resize.cpp
/// @brief 3D_E-1289 (C-660): a window resize does not rebuild the render
///        targets at the window's size.
///
/// The engine sizes the render targets every frame: to the viewport panel in
/// edit mode, to the scaled play resolution in play mode. The renderer also
/// resized them to the window's size on WindowResizeEvent, so a window resize
/// rebuilt every target twice in one frame, the first time at a size that was
/// thrown away.
#include "core/event.h"
#include "core/event_bus.h"
#include "gl_test_fixture.h"
#include "renderer/renderer.h"

#include <gtest/gtest.h>

using namespace Vestige;
using Vestige::Test::GLTestFixture;

class RendererWindowResizeTest : public GLTestFixture {};

TEST_F(RendererWindowResizeTest, WindowResizeEventLeavesTheRenderTargetSize)
{
    EventBus bus;
    Renderer renderer(bus);  // not initialised: its targets are not needed
    renderer.resizeRenderTarget(320, 240);
    ASSERT_EQ(renderer.getRenderWidth(), 320);

    bus.publish(WindowResizeEvent(640, 480));

    EXPECT_EQ(renderer.getRenderWidth(), 320) << "the window resize rebuilt the targets";
    EXPECT_EQ(renderer.getRenderHeight(), 240) << "the window resize rebuilt the targets";
}
