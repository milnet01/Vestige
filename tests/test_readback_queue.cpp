// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_readback_queue.cpp
/// @brief 3D_E-1218 — the auto-exposure readback ring never offers a slot
///        whose GPU copy is still in flight, for reading or for writing.
///
/// The old two-buffer readback mapped the other buffer every frame with no
/// fence, so the map could wait on the GPU. ReadbackQueue holds the order;
/// the renderer answers "finished?" from each slot's fence.

#include "core/event_bus.h"
#include "gl_test_fixture.h"
#include "lsan_guard.h"
#include "renderer/readback_queue.h"
#include "renderer/renderer.h"

#include <gtest/gtest.h>

#include <cmath>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace Vestige::Test
{

TEST(ReadbackQueueTest, NothingToReadBeforeAnyWrite)
{
    ReadbackQueue queue(3);
    int asked = 0;
    EXPECT_EQ(queue.takeFinished([&](int) { ++asked; return true; }), -1);
    EXPECT_EQ(asked, 0);
}

TEST(ReadbackQueueTest, SlotInFlightIsNotRead)
{
    ReadbackQueue queue(3);
    queue.markWritten();
    EXPECT_EQ(queue.takeFinished([](int) { return false; }), -1);
    EXPECT_EQ(queue.pendingCount(), 1);
}

TEST(ReadbackQueueTest, FinishedSlotIsReadOnce)
{
    ReadbackQueue queue(3);
    const int written = queue.writeSlot();
    queue.markWritten();
    EXPECT_EQ(queue.takeFinished([](int) { return true; }), written);
    EXPECT_EQ(queue.takeFinished([](int) { return true; }), -1);
}

TEST(ReadbackQueueTest, StopsAtOldestUnfinishedSlot)
{
    ReadbackQueue queue(3);
    queue.markWritten();  // slot 0
    queue.markWritten();  // slot 1
    // Slot 0 still in flight: slot 1 must not be read past it, or the
    // ring would reuse slot 0 while the GPU still writes it.
    EXPECT_EQ(queue.takeFinished([](int slot) { return slot == 1; }), -1);
    EXPECT_EQ(queue.pendingCount(), 2);
}

TEST(ReadbackQueueTest, ReturnsNewestOfSeveralFinished)
{
    ReadbackQueue queue(3);
    queue.markWritten();
    queue.markWritten();
    queue.markWritten();
    EXPECT_EQ(queue.takeFinished([](int slot) { return slot < 2; }), 1);
    EXPECT_EQ(queue.pendingCount(), 1);
}

TEST(ReadbackQueueTest, FullRingOffersNoWriteSlot)
{
    ReadbackQueue queue(3);
    std::set<int> used;
    for (int i = 0; i < 3; ++i)
    {
        used.insert(queue.writeSlot());
        queue.markWritten();
    }
    EXPECT_EQ(used, (std::set<int>{0, 1, 2}));
    EXPECT_EQ(queue.writeSlot(), -1);
    queue.markWritten();  // ignored while full
    EXPECT_EQ(queue.pendingCount(), 3);
}

TEST(ReadbackQueueTest, WriteSlotIsNeverOneInFlight)
{
    // Over many frames with copies finishing late, the slot handed out for
    // writing is never one still pending.
    ReadbackQueue queue(3);
    std::vector<bool> inFlight(3, false);
    std::vector<int> finishFrame(3, 0);
    for (int frame = 0; frame < 200; ++frame)
    {
        queue.takeFinished([&](int slot)
        {
            if (frame < finishFrame[slot])
            {
                return false;
            }
            inFlight[slot] = false;
            return true;
        });
        const int slot = queue.writeSlot();
        if (slot >= 0)
        {
            ASSERT_FALSE(inFlight[slot]) << "frame " << frame;
            inFlight[slot] = true;
            finishFrame[slot] = frame + 1 + (frame % 4);
            queue.markWritten();
        }
    }
}

TEST(ReadbackQueueTest, SlotCountBelowOneBecomesOne)
{
    ReadbackQueue queue(0);
    EXPECT_EQ(queue.slotCount(), 1);
    EXPECT_EQ(queue.writeSlot(), 0);
}

namespace
{

/// The assets directory: VESTIGE_SHADER_DIR is <source>/assets/shaders.
std::string assetDir()
{
    std::string shaders = VESTIGE_SHADER_DIR;
    return shaders.substr(0, shaders.rfind('/'));
}

class AutoExposureReadbackTest : public GLTestFixture {};

} // namespace

TEST_F(AutoExposureReadbackTest, FencedReadbackAdaptsExposure)
{
    EventBus bus;
    auto renderer = std::make_unique<Renderer>(bus);
    ASSERT_TRUE(renderer->loadShaders(assetDir()));
    renderer->initFramebuffers(64, 64, 1);
    renderer->setAutoExposure(true);
    const float before = renderer->getExposure();

    // An empty frame is far darker than the target luminance, so the target
    // exposure is the maximum, above the starting 1.0: exposure must move
    // once a fenced copy has been read.
    {
        ScopedLeakCheckDisable noLeakTracking;  // llvmpipe JIT
        for (int frame = 0; frame < 8; ++frame)
        {
            renderer->beginFrame();
            renderer->endFrame(1.0f);
        }
    }

    const float after = renderer->getExposure();
    EXPECT_TRUE(std::isfinite(after));
    EXPECT_NE(after, before) << "no luminance readback reached the exposure";
    renderer.reset();
}

TEST_F(AutoExposureReadbackTest, TurningItBackOnDropsStaleCopies)
{
    EventBus bus;
    auto renderer = std::make_unique<Renderer>(bus);
    ASSERT_TRUE(renderer->loadShaders(assetDir()));
    renderer->initFramebuffers(64, 64, 1);
    ScopedLeakCheckDisable noLeakTracking;  // llvmpipe JIT

    // A small step keeps exposure below its maximum, so a read shows.
    const float step = 1.0f / 60.0f;
    renderer->setAutoExposure(true);
    for (int frame = 0; frame < 3; ++frame)
    {
        renderer->beginFrame();
        renderer->endFrame(step);
    }
    renderer->setAutoExposure(false);
    const float off = renderer->getExposure();

    // The copies queued before it was turned off are from another scene;
    // the first frame after turning it on has no fresh copy to read.
    renderer->setAutoExposure(true);
    renderer->beginFrame();
    renderer->endFrame(step);
    EXPECT_EQ(renderer->getExposure(), off);
    renderer.reset();
}

} // namespace Vestige::Test
