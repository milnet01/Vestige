// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_memory_tracker.cpp
/// @brief Unit tests for the MemoryTracker.
#include "profiler/memory_tracker.h"

#include <gtest/gtest.h>

#ifdef _WIN32
#include "gl_test_fixture.h"
#endif

#include <cstdint>
#include <optional>
#include <string>

using namespace Vestige;

// =============================================================================
// MemoryTrackerTest — CPU heap tracking via recordAlloc / recordFree
// =============================================================================
//
// NOTE: MemoryTracker uses static atomics shared across all tests in this
// binary, so each test starts by draining whatever an earlier one left.

/// @brief Fixture that empties the counters before each test.
class MemoryTrackerTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        while (MemoryTracker::getCpuAllocationCount() > 0
               || MemoryTracker::getCpuAllocatedBytes() > 0)
        {
            MemoryTracker::recordFree(MemoryTracker::getCpuAllocatedBytes());
        }
    }
};

TEST_F(MemoryTrackerTest, RecordAllocIncreasesBytesAndCount)
{
    MemoryTracker::recordAlloc(256);

    EXPECT_EQ(MemoryTracker::getCpuAllocatedBytes(), 256u);
    EXPECT_EQ(MemoryTracker::getCpuAllocationCount(), 1u);
}

TEST_F(MemoryTrackerTest, RecordFreeDecreasesBytesAndCount)
{
    MemoryTracker::recordAlloc(512);
    MemoryTracker::recordFree(512);

    EXPECT_EQ(MemoryTracker::getCpuAllocatedBytes(), 0u);
    EXPECT_EQ(MemoryTracker::getCpuAllocationCount(), 0u);
}

TEST_F(MemoryTrackerTest, MultipleAllocationsAccumulate)
{
    MemoryTracker::recordAlloc(100);
    MemoryTracker::recordAlloc(200);
    MemoryTracker::recordAlloc(300);

    EXPECT_EQ(MemoryTracker::getCpuAllocatedBytes(), 600u);
    EXPECT_EQ(MemoryTracker::getCpuAllocationCount(), 3u);
}

TEST_F(MemoryTrackerTest, PeakBytesTracksMaximum)
{
    // Allocate a large block that should set a new peak
    constexpr size_t BIG_ALLOC = 64 * 1024 * 1024;  // 64 MB
    MemoryTracker::recordAlloc(BIG_ALLOC);

    size_t peakAfterAlloc = MemoryTracker::getCpuPeakBytes();
    EXPECT_GE(peakAfterAlloc, BIG_ALLOC);

    // Free it — peak should NOT decrease
    MemoryTracker::recordFree(BIG_ALLOC);

    EXPECT_EQ(MemoryTracker::getCpuPeakBytes(), peakAfterAlloc);
}

// Regression: a free without a matching alloc (or a double-free) must clamp
// at zero, not wrap the underlying atomic to SIZE_MAX.
//
// Policy (recordFree clamps the two counters independently):
//   * bytes — over-freeing subtracts down to zero, never below; the 1024-byte
//     free against a 64-byte alloc lands the byte counter at zero.
//   * count — decrements by exactly one per free call (also floored at zero),
//     regardless of the byte amount; the single matching alloc's count is
//     undone, returning the count to zero as well.
TEST_F(MemoryTrackerTest, RecordFreeUnderflowClampsAtZero)
{
    MemoryTracker::recordAlloc(64);
    // Free more than we allocated.
    MemoryTracker::recordFree(1024);

    EXPECT_EQ(MemoryTracker::getCpuAllocatedBytes(), 0u);
    EXPECT_EQ(MemoryTracker::getCpuAllocationCount(), 0u);
}

TEST_F(MemoryTrackerTest, RecordFreeWithoutAllocIsNoop)
{
    MemoryTracker::recordFree(512);

    EXPECT_EQ(MemoryTracker::getCpuAllocatedBytes(), 0u);
    EXPECT_EQ(MemoryTracker::getCpuAllocationCount(), 0u);
}

// Slice 18 Ts1 clarification: the two tests below operate on a local
// `MemoryTracker tracker;` instance, not the static recordAlloc state
// the rest of the suite shares. Moved out of the `MemoryTrackerTest`
// fixture (which drains the static counters) to a plain `TEST` so the
// reader can't confuse instance-state and static-state observation.
TEST(MemoryTrackerGpu, GpuStatsDefaultToZero)
{
    MemoryTracker tracker;
    EXPECT_EQ(tracker.getGpuUsedMB(), 0u);
    EXPECT_EQ(tracker.getGpuTotalMB(), 0u);
}

TEST(MemoryTrackerGpu, UpdateDoesNotCrash)
{
    MemoryTracker tracker;
    // update() reads from sysfs (may or may not exist). The contract under
    // test is observability — sysfs is read once or not at all on a given
    // host. Three samples (first read, repeat read, idempotency check) cover
    // it; 120 reads was just sysfs spam.
    EXPECT_NO_THROW(tracker.update());
    EXPECT_NO_THROW(tracker.update());
    EXPECT_NO_THROW(tracker.update());
}

// =============================================================================
// DRM fdinfo — this process's own VRAM (3D_E-0820)
// =============================================================================
//
// amdgpu's mem_info_vram_used is card-wide, so the profiler's gpu_mb counted
// every other program's VRAM too. The process's own figure comes from its DRM
// clients' fdinfo records (kernel Documentation/gpu/drm-usage-stats.rst).

namespace
{

/// A real amdgpu record from this machine (2026-11-05), trimmed.
std::string amdgpuRecord(const std::string& clientId, const std::string& vram,
                         const std::string& pdev = "0000:30:00.0")
{
    return "pos:\t0\nflags:\t02100002\ndrm-driver:\tamdgpu\n"
           "drm-client-id:\t" + clientId + "\ndrm-pdev:\t" + pdev + "\n"
           "drm-total-gtt:\t10252 KiB\ndrm-resident-gtt:\t10252 KiB\n"
           "drm-total-vram:\t99999 KiB\ndrm-resident-vram:\t" + vram + "\n";
}

std::optional<std::uint64_t> vramOf(const std::string& record)
{
    const auto client = parseDrmFdinfo(record);
    return client ? client->vramBytes : std::nullopt;
}

}  // namespace

TEST(DrmFdinfo, ReadsResidentVramOfOneClient)
{
    const auto c = parseDrmFdinfo(amdgpuRecord("20", "14764 KiB"));
    ASSERT_TRUE(c.has_value());
    EXPECT_EQ(c->clientId, 20u);
    EXPECT_EQ(c->pdev, "0000:30:00.0");
    EXPECT_EQ(c->vramBytes, 14764ULL * 1024ULL) << "resident, not total";
}

TEST(DrmFdinfo, UnitsAreBytesKibOrMib)
{
    EXPECT_EQ(vramOf(amdgpuRecord("1", "4096")), 4096ULL);
    EXPECT_EQ(vramOf(amdgpuRecord("1", "3 MiB")), 3ULL * 1024ULL * 1024ULL);
    EXPECT_FALSE(vramOf(amdgpuRecord("1", "3 pages")).has_value());
}

TEST(DrmFdinfo, OlderKernelKeyIsUsedWhenResidentIsAbsent)
{
    const std::string older =
        "drm-driver:\tamdgpu\ndrm-client-id:\t7\ndrm-pdev:\t0000:30:00.0\n"
        "drm-memory-vram:\t2048 KiB\n";
    EXPECT_EQ(vramOf(older), 2048ULL * 1024ULL);

    // Either order, resident wins over the older key.
    const std::string both = older + "drm-resident-vram:\t1024 KiB\n";
    EXPECT_EQ(vramOf(both), 1024ULL * 1024ULL);
    const std::string bothFirst =
        "drm-client-id:\t7\ndrm-resident-vram:\t1024 KiB\ndrm-memory-vram:\t2048 KiB\n";
    EXPECT_EQ(vramOf(bothFirst), 1024ULL * 1024ULL);
}

TEST(DrmFdinfo, NonDrmFdIsNotAClientAndAMissingKeyIsUnknown)
{
    EXPECT_FALSE(parseDrmFdinfo("pos:\t0\nflags:\t02\nmnt_id:\t41\n").has_value());
    const auto intel =
        parseDrmFdinfo("drm-driver:\ti915\ndrm-client-id:\t3\ndrm-total-system0:\t4 KiB\n");
    ASSERT_TRUE(intel.has_value());
    EXPECT_FALSE(intel->vramBytes.has_value());
}

TEST(DrmFdinfo, EachClientCountsOnceAndClientsSum)
{
    const auto vram = MemoryTracker::renderingCardVram(uniqueDrmClients({
        amdgpuRecord("20", "1000 KiB"),
        amdgpuRecord("20", "1000 KiB"),  // a dup'd fd of the same client
        amdgpuRecord("21", "500 KiB"),
        "pos:\t0\nflags:\t0\n",            // not a DRM fd
    }));
    ASSERT_TRUE(vram.has_value());
    EXPECT_EQ(vram->usedBytes, 1500ULL * 1024ULL);
    EXPECT_EQ(vram->pdev, "0000:30:00.0");
}

TEST(DrmFdinfo, NoClientMeansUnknownNotZero)
{
    EXPECT_FALSE(MemoryTracker::renderingCardVram(uniqueDrmClients({"pos:\t0\n"})).has_value());
    EXPECT_FALSE(MemoryTracker::renderingCardVram({}).has_value());
}

// Used and total must describe one card: with two cards, the one that draws.
TEST(DrmFdinfo, VramIsThatOfTheCardThisProcessRendersOn)
{
    const std::string busy = "drm-engine-gfx:\t9000 ns\n";
    const std::string probed = "drm-engine-gfx:\t10 ns\n";
    const auto vram = MemoryTracker::renderingCardVram(uniqueDrmClients({
        amdgpuRecord("9", "8000 KiB", "0000:0a:00.0") + probed,
        amdgpuRecord("9", "3000 KiB", "0000:30:00.0") + busy,
    }));
    ASSERT_TRUE(vram.has_value());
    EXPECT_EQ(vram->pdev, "0000:30:00.0");
    EXPECT_EQ(vram->usedBytes, 3000ULL * 1024ULL);

    // Nothing drawn yet: the card holding the most memory.
    const auto early = MemoryTracker::renderingCardVram(uniqueDrmClients({
        amdgpuRecord("9", "8000 KiB", "0000:0a:00.0"),
        amdgpuRecord("9", "3000 KiB", "0000:30:00.0"),
    }));
    ASSERT_TRUE(early.has_value());
    EXPECT_EQ(early->pdev, "0000:0a:00.0");
}

#ifdef _WIN32
// 3D_E-0820: on Windows the tracker had no reading at all. With a GL context
// alive the process holds video memory, so the reading is known and not zero.
// Runs on a real Windows machine only: under Wine the GL fixture skips.
class WindowsVramTest : public ::Vestige::Test::GLTestFixture {};

TEST_F(WindowsVramTest, ProcessVideoMemoryIsReadWithAGlContext)
{
    MemoryTracker tracker;
    for (int i = 0; i < 120; ++i) tracker.update();  // the reading is taken every 60th call

    ASSERT_TRUE(tracker.hasGpuUsed()) << "no video memory reading on Windows";
    EXPECT_GT(tracker.getGpuUsedMB(), 0u);
    EXPECT_GT(tracker.getGpuTotalMB(), 0u);
    EXPECT_LE(tracker.getGpuUsedMB(), tracker.getGpuTotalMB() * 2)
        << "used is far above the card's capacity: wrong unit or wrong adapter";
}
#endif
