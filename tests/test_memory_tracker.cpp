// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_memory_tracker.cpp
/// @brief Unit tests for the MemoryTracker.
#include "profiler/memory_tracker.h"

#include <gtest/gtest.h>

#include "test_helpers.h"
#ifdef _WIN32
#include "gl_test_fixture.h"
#endif

#include <cstdint>
#include <filesystem>
#include <fstream>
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

// The region names and shapes i915 and xe write (i915_drm_client.c,
// xe_drm_client.c): numbered, and system memory beside the card's own.
TEST(DrmFdinfo, ReadsTheCardMemoryOfEveryDriverThatRecordsIt)
{
    EXPECT_EQ(vramOf("drm-driver:\ti915\ndrm-client-id:\t3\ndrm-total-system0:\t9 KiB\n"
                     "drm-resident-system0:\t9 KiB\ndrm-total-local0:\t8 KiB\n"
                     "drm-resident-local0:\t7 KiB\ndrm-resident-stolen-local0:\t5 KiB\n"),
              7ULL * 1024ULL);
    const std::string xe =
        "drm-driver:\txe\ndrm-client-id:\t3\ndrm-pdev:\t0000:03:00.0\n"
        "drm-resident-gtt:\t192 KiB\ndrm-total-vram0:\t99 KiB\n"
        "drm-resident-vram0:\t20 KiB\ndrm-resident-vram1:\t3 KiB\n"
        "drm-cycles-rcs:\t28257900\ndrm-total-cycles-rcs:\t7655183225\n"
        "drm-cycles-bcs:\t100\n";
    EXPECT_EQ(vramOf(xe), 23ULL * 1024ULL);
    EXPECT_EQ(parseDrmFdinfo(xe)->engineCycles, 28258000u) << "busy cycles, not the clock";
}

// readCard is fed on Linux only, and Windows allows no ':' in a file name, so
// a folder cannot be named after a card there (Wine allows it).
#ifndef _WIN32
namespace
{

const std::string MESA_AMD = "AMD AMD Radeon RX 6600 (radeonsi, navi23)";

std::string gfxTime(unsigned long long ns)
{
    return "drm-engine-gfx:\t" + std::to_string(ns) + " ns\n";
}

/// Two cards' `mem_info_vram_total`, as /sys/bus/pci/devices has them.
class TwoCards
{
public:
    TwoCards()
    {
        write("0000:0a:00.0", 4096);
        write("0000:30:00.0", 8192);
    }
    std::string path() const { return m_dir.path().string(); }

private:
    void write(const std::string& pdev, unsigned long long megabytes)
    {
        std::filesystem::create_directories(m_dir.path() / pdev);
        std::ofstream(m_dir.path() / pdev / "mem_info_vram_total")
            << megabytes * 1024ULL * 1024ULL << "\n";
    }
    ::Vestige::Testing::ScopedTempDir m_dir{"two_cards"};
};

}  // namespace

TEST(MemoryTrackerCard, EachClientCountsOnceAndClientsSum)
{
    const TwoCards cards;
    MemoryTracker tracker;
    tracker.setGlDriver(MESA_AMD);
    tracker.readCard(uniqueDrmClients({
        amdgpuRecord("20", "10 MiB") + gfxTime(5000),
        amdgpuRecord("20", "10 MiB") + gfxTime(5000),  // a dup'd fd of the same client
        amdgpuRecord("21", "5 MiB"),
        "pos:\t0\nflags:\t0\n",                       // not a DRM fd
    }), cards.path());
    ASSERT_TRUE(tracker.hasGpuUsed());
    EXPECT_EQ(tracker.getGpuUsedMB(), 15u);
}

// Used and total must describe one card: with two, the one that draws.
TEST(MemoryTrackerCard, UsedAndTotalAreOfTheCardThisProcessDrawsOn)
{
    const TwoCards cards;
    MemoryTracker tracker;
    tracker.setGlDriver(MESA_AMD);
    const auto read = [&](unsigned long long nsOn0a, unsigned long long nsOn30)
    {
        tracker.readCard(uniqueDrmClients({
            amdgpuRecord("9", "80 MiB", "0000:0a:00.0") + gfxTime(nsOn0a),
            amdgpuRecord("9", "30 MiB", "0000:30:00.0") + gfxTime(nsOn30),
        }), cards.path());
    };
    read(10, 9000);
    ASSERT_TRUE(tracker.hasGpuUsed());
    EXPECT_EQ(tracker.getGpuUsedMB(), 30u);
    EXPECT_EQ(tracker.getGpuTotalMB(), 8192u);

    read(90000, 9000);
    EXPECT_EQ(tracker.getGpuUsedMB(), 80u);
    EXPECT_EQ(tracker.getGpuTotalMB(), 4096u);

    read(0, 0);
    EXPECT_FALSE(tracker.hasGpuUsed()) << "no card did any work yet: unknown";
    tracker.readCard({}, cards.path());
    EXPECT_FALSE(tracker.hasGpuUsed()) << "no record means unknown, not zero";
}

// A laptop drawing on Intel, with its AMD card only probed.
TEST(MemoryTrackerCard, AProbedCardNeverStandsInForTheOneThatDraws)
{
    const TwoCards cards;
    MemoryTracker tracker;
    const std::string probedAmd = amdgpuRecord("9", "80 MiB", "0000:0a:00.0") + gfxTime(50000);
    tracker.setGlDriver("Intel Mesa Intel(R) UHD Graphics 620");
    tracker.readCard(uniqueDrmClients({probedAmd,
        "drm-driver:\ti915\ndrm-client-id:\t3\ndrm-pdev:\t0000:00:02.0\n"
        "drm-resident-system0:\t900 MiB\ndrm-engine-render:\t90000000 ns\n"}), cards.path());
    EXPECT_FALSE(tracker.hasGpuUsed()) << "a card without memory of its own";

    // The newer Intel driver counts cycles instead of time.
    tracker.readCard(uniqueDrmClients({probedAmd,
        "drm-driver:\txe\ndrm-client-id:\t3\ndrm-pdev:\t0000:03:00.0\n"
        "drm-resident-vram0:\t700 MiB\ndrm-cycles-rcs:\t28257900\n"}), cards.path());
    ASSERT_TRUE(tracker.hasGpuUsed());
    EXPECT_EQ(tracker.getGpuUsedMB(), 700u);
    EXPECT_EQ(tracker.getGpuTotalMB(), 0u) << "xe publishes no total; AMD's is not it";

    // These leave no record at all, so only the probed card shows.
    for (const char* silent : {"NVIDIA Corporation NVIDIA GeForce GTX 1050/PCIe/SSE2",
                               "Mesa NV137", "Mesa NVE4",
                               "Mesa zink Vulkan 1.4(NVIDIA GeForce RTX 3060 (NVK GA106))",
                               "Mesa llvmpipe (LLVM 21.1.0, 256 bits)"})
    {
        MemoryTracker other;
        other.setGlDriver(silent);
        other.readCard(uniqueDrmClients({probedAmd}), cards.path());
        EXPECT_FALSE(other.hasGpuUsed()) << silent;
    }
}
#endif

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
