// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_machine_load.cpp
/// @brief The frame log's machine-load readings (3D_E-0968): the parsers of
///        the kernel's text files, and the two "other programs" sums.
#include "profiler/machine_load.h"

#include "test_helpers.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace Vestige;

TEST(MachineLoadParse, LoadAverageIsDividedByTheCpuCount)
{
    EXPECT_DOUBLE_EQ(parseLoadAverageShare("6.00 9.21 8.96 2/2422 1210587\n", 12), 0.5);
    EXPECT_DOUBLE_EQ(parseLoadAverageShare("18.00 1.0 1.0 1/1 1\n", 12), 1.5);  // above 1 is legal
    EXPECT_LT(parseLoadAverageShare("", 12), 0.0);
    EXPECT_LT(parseLoadAverageShare("abc", 12), 0.0);
    EXPECT_LT(parseLoadAverageShare("1.00 1.0 1.0 1/1 1\n", 0), 0.0);
}

TEST(MachineLoadParse, ProcStatCountsIdleAndIowaitAsNotBusy)
{
    CpuTicks ticks;
    ASSERT_TRUE(parseProcStatCpu(
        "cpu  100 20 30 400 50 6 7 8 9 10\ncpu0 1 2 3 4 5 6 7 8 9 10\n", ticks));
    EXPECT_EQ(ticks.total, 621u);  // the first eight; guest time is inside user
    EXPECT_EQ(ticks.busy, 171u);   // less idle 400 and iowait 50

    EXPECT_FALSE(parseProcStatCpu("", ticks));
    EXPECT_FALSE(parseProcStatCpu("cpu0 1 2 3 4 5 6 7 8\n", ticks));
    EXPECT_FALSE(parseProcStatCpu("cpu  1 2 3\n", ticks));
}

TEST(MachineLoadParse, SelfStatReadsPastAProgramNameWithSpacesAndBrackets)
{
    unsigned long long ticks = 0;
    ASSERT_TRUE(parseSelfStatTicks(
        "4242 (my game) 2) R 1 4242 4242 0 -1 4194304 500 0 0 0 1234 766 0 0 20 0 9 0 100 1 1\n",
        ticks));
    EXPECT_EQ(ticks, 2000u);  // utime 1234 + stime 766

    EXPECT_FALSE(parseSelfStatTicks("", ticks));
    EXPECT_FALSE(parseSelfStatTicks("4242 (short) R 1 2 3\n", ticks));
}

TEST(MachineLoadParse, GpuClockIsTheStarredLevel)
{
    EXPECT_DOUBLE_EQ(parseGpuClockMhz("0: 500Mhz \n1: 2665Mhz *\n2: 2750Mhz \n"), 2665.0);
    EXPECT_DOUBLE_EQ(parseGpuClockMhz("0: 500Mhz *\n1: 2665Mhz \n"), 500.0);
    EXPECT_LT(parseGpuClockMhz("0: 500Mhz \n1: 2665Mhz \n"), 0.0);
    EXPECT_LT(parseGpuClockMhz(""), 0.0);
}

TEST(MachineLoadParse, GpuBusyPercentIsZeroToAHundred)
{
    EXPECT_DOUBLE_EQ(parseGpuBusyPercent("0\n"), 0.0);
    EXPECT_DOUBLE_EQ(parseGpuBusyPercent("97\n"), 97.0);
    EXPECT_LT(parseGpuBusyPercent("101\n"), 0.0);
    EXPECT_LT(parseGpuBusyPercent(""), 0.0);
    EXPECT_LT(parseGpuBusyPercent("n/a\n"), 0.0);
}

TEST(MachineLoadParse, DrmFdinfoSumsEngineTimesAndSkipsCapacity)
{
    const std::string fdinfo =
        "pos:\t0\nflags:\t02100002\nmnt_id:\t27\nino:\t654\n"
        "drm-driver:\tamdgpu\ndrm-client-id:\t91\ndrm-pdev:\t0000:0a:00.0\n"
        "drm-engine-gfx:\t5000000 ns\ndrm-engine-compute:\t250 ns\n"
        "drm-engine-capacity-gfx:\t1\ndrm-memory-vram:\t1024 KiB\n";
    const auto client = parseDrmFdinfo(fdinfo);
    ASSERT_TRUE(client.has_value());
    EXPECT_EQ(client->clientId, 91u);
    EXPECT_EQ(client->pdev, "0000:0a:00.0");
    EXPECT_EQ(client->engineNs, 5000250u);
    EXPECT_EQ(client->gfxNs, 5000000u);

    // A DRM client that reports no engine time.
    const auto idle = parseDrmFdinfo("drm-driver:\tamdgpu\ndrm-client-id:\t91\n");
    ASSERT_TRUE(idle.has_value());
    EXPECT_FALSE(idle->engineNs.has_value());
}

// gpu_busy_percent measures the graphics engine only, so counting our copy or
// video time against it would hide other programs' work.
TEST(MachineLoadShare, OwnTimeIsTheGraphicsEngineOfOneCard)
{
    const std::vector<DrmClient> clients = uniqueDrmClients({
        "drm-client-id:\t1\ndrm-pdev:\t0000:30:00.0\n"
        "drm-engine-gfx:\t500 ns\ndrm-engine-dma:\t300 ns\n",
        "drm-client-id:\t2\ndrm-pdev:\t0000:30:00.0\ndrm-engine-dma:\t40 ns\n",
        "drm-client-id:\t1\ndrm-pdev:\t0000:0a:00.0\ndrm-engine-gfx:\t7 ns\n",
        "drm-client-id:\t5\ndrm-pdev:\t0000:40:00.0\n",
    });
    EXPECT_EQ(ownGfxNs(clients, "0000:30:00.0"), 500u);
    EXPECT_EQ(ownGfxNs(clients, "0000:0a:00.0"), 7u);
    EXPECT_FALSE(ownGfxNs(clients, "0000:40:00.0").has_value()) << "no engine time: unknown";
    EXPECT_FALSE(ownGfxNs(clients, "0000:50:00.0").has_value());
}

// A failed reading must not make the next window compare two windows of our
// time with one window of the clock.
TEST(MachineLoadShare, AFailedReadingLeavesTheGpuWindowOpen)
{
    constexpr unsigned long long SECOND = 1000000000ull;
    OtherGpuWindow window;
    window.start(0, 0);
    window.addBusyReading(80.0);
    window.addBusyReading(-1.0);  // a failed busy reading does not count
    EXPECT_DOUBLE_EQ(window.close(SECOND / 2, SECOND), 30.0);  // 80 less our 50

    window.addBusyReading(80.0);
    EXPECT_LT(window.close(std::nullopt, 2 * SECOND), 0.0);
    window.addBusyReading(80.0);
    EXPECT_DOUBLE_EQ(window.close(SECOND / 2 + SECOND, 3 * SECOND), 30.0);

    EXPECT_LT(window.close(2 * SECOND, 4 * SECOND), 0.0) << "no busy reading";
}

// The peak is what OTHER programs used: the run's own time is left out.
TEST(MachineLoadShare, OtherCpuShareLeavesOutOurOwnTicks)
{
    const CpuTicks before{1000, 400};
    const CpuTicks after{2200, 1000};  // 1200 ticks passed, 600 busy
    EXPECT_DOUBLE_EQ(otherCpuShare(before, after, 50, 350), 0.25);  // 300 of the 600 are ours
    EXPECT_DOUBLE_EQ(otherCpuShare(before, after, 50, 50), 0.5);

    // Readings a moment apart can stray outside the range: clamped.
    EXPECT_DOUBLE_EQ(otherCpuShare(before, after, 0, 700), 0.0);
    // No time passed: unknown.
    EXPECT_LT(otherCpuShare(before, before, 0, 0), 0.0);
}

TEST(MachineLoadShare, OtherGpuBusyLeavesOutOurOwnEngineTime)
{
    // GPU 90% busy over one second; we held it for 0.6 s of that.
    EXPECT_DOUBLE_EQ(otherGpuBusyPercent(90.0, 600000000ull, 1000000000ull), 30.0);
    EXPECT_DOUBLE_EQ(otherGpuBusyPercent(90.0, 0, 1000000000ull), 90.0);
    EXPECT_DOUBLE_EQ(otherGpuBusyPercent(50.0, 900000000ull, 1000000000ull), 0.0);  // clamped
    EXPECT_LT(otherGpuBusyPercent(90.0, 1, 0), 0.0);
    EXPECT_LT(otherGpuBusyPercent(-1.0, 1, 1000000000ull), 0.0);
}

// 3D_E-0971: Windows reports GPU use per process and per engine.
TEST(MachineLoadWindows, GpuEngineInstanceNameGivesThePidAndTheEngine)
{
    unsigned long pid = 0;
    std::string engine;
    ASSERT_TRUE(parseGpuEngineInstance(
        "pid_9948_luid_0x00000000_0x00008CEE_phys_0_eng_0_engtype_3D", pid, engine));
    EXPECT_EQ(pid, 9948ul);
    EXPECT_EQ(engine, "luid_0x00000000_0x00008CEE_phys_0_eng_0_engtype_3D");

    EXPECT_FALSE(parseGpuEngineInstance("_Total", pid, engine));
    EXPECT_FALSE(parseGpuEngineInstance("pid_", pid, engine));
    EXPECT_FALSE(parseGpuEngineInstance("pid_12", pid, engine));
    EXPECT_FALSE(parseGpuEngineInstance("pid_x_luid_0", pid, engine));
}

TEST(MachineLoadWindows, BusiestEngineSumsOverProcessesAndCanLeaveOneOut)
{
    const std::vector<GpuEngineUse> rows = {
        {100, "luid_a_eng_0_engtype_3D", 40.0},           // us
        {200, "luid_a_eng_0_engtype_3D", 25.0},           // a browser, same engine
        {200, "luid_a_eng_3_engtype_VideoDecode", 30.0},  // its video, another engine
        {300, "luid_b_eng_0_engtype_3D", 10.0},           // another card
    };
    EXPECT_DOUBLE_EQ(busiestGpuEnginePercent(rows, 0), 65.0);    // 40 + 25 on one engine
    EXPECT_DOUBLE_EQ(busiestGpuEnginePercent(rows, 100), 30.0);  // without us: the decoder
    EXPECT_DOUBLE_EQ(busiestGpuEnginePercent({{100, "e", 70.0}, {200, "e", 60.0}}, 0), 100.0);
    EXPECT_DOUBLE_EQ(busiestGpuEnginePercent({{100, "e", 70.0}}, 100), 0.0)
        << "rows exist but all are ours: others used nothing";
    EXPECT_LT(busiestGpuEnginePercent({}, 0), 0.0) << "no row means unknown, not idle";
}

#ifndef _WIN32
namespace
{
/// A fake `/sys` with three cards: 0a and 30 report a busy percent (30 under
/// both card1 and renderD128), 40 does not. Removed when it goes out of scope.
class FakeSysfs
{
public:
    FakeSysfs()
    {
        namespace fs = std::filesystem;
        for (const char* pdev : {"0000:0a:00.0", "0000:30:00.0", "0000:40:00.0"})
        {
            fs::create_directories(m_root / "devices" / pdev);
        }
        std::ofstream(m_root / "devices" / "0000:0a:00.0" / "gpu_busy_percent") << "0\n";
        std::ofstream(m_root / "devices" / "0000:30:00.0" / "gpu_busy_percent") << "0\n";
        const std::pair<const char*, const char*> links[] = {
            {"card0", "0000:0a:00.0"},
            {"card1", "0000:30:00.0"},
            {"renderD128", "0000:30:00.0"},
            {"card2", "0000:40:00.0"},
        };
        for (const auto& [card, pdev] : links)
        {
            fs::create_directories(m_root / "drm" / card);
            fs::create_directory_symlink(fs::path("../../devices") / pdev,
                                         m_root / "drm" / card / "device");
        }
    }

    std::string drm() const { return (m_root / "drm").string(); }

private:
    ::Vestige::Testing::ScopedTempDir m_dir{"drm"};
    std::filesystem::path m_root = m_dir.path();
};

std::string fdinfo(unsigned clientId, const char* pdev, unsigned long long gfxNs)
{
    return "drm-driver:\tamdgpu\ndrm-client-id:\t" + std::to_string(clientId)
           + "\ndrm-pdev:\t" + pdev + "\ndrm-engine-gfx:\t" + std::to_string(gfxNs) + " ns\n";
}
} // namespace

TEST(MachineLoadCard, ListsEachCardWithABusyPercentOnce)
{
    const FakeSysfs sysfs;
    const std::vector<DrmCard> cards = listGpuBusyCards(sysfs.drm());
    ASSERT_EQ(cards.size(), 2u);
    EXPECT_EQ(cards[0].devicePath, sysfs.drm() + "/card0/device");
    EXPECT_EQ(cards[0].pdev, "0000:0a:00.0");
    EXPECT_EQ(cards[1].devicePath, sysfs.drm() + "/card1/device");
    EXPECT_EQ(cards[1].pdev, "0000:30:00.0");
}

// 3D_E-1019: the engine renders on the second card, so its reading is that
// card's, not the first card's.
TEST(MachineLoadCard, PicksTheCardThisProcessRendersOn)
{
    const FakeSysfs sysfs;
    const std::vector<DrmCard> cards = listGpuBusyCards(sysfs.drm());
    // A small client on card0 (a probe), the real one on card1 open twice.
    // Client ids are only unique per card, so the two share one.
    const std::vector<DrmClient> own = uniqueDrmClients({
        "pos:\t0\nflags:\t02\n",
        fdinfo(9, "0000:0a:00.0", 1000),
        fdinfo(9, "0000:30:00.0", 5000000),
        fdinfo(9, "0000:30:00.0", 5000000),
    });
    EXPECT_EQ(renderingCardPath(cards, own, "AMD"), sysfs.drm() + "/card1/device");
}

TEST(MachineLoadCard, NoMatchOrATieGivesNoCard)
{
    const FakeSysfs sysfs;
    const std::vector<DrmCard> cards = listGpuBusyCards(sysfs.drm());
    EXPECT_EQ(renderingCardPath(cards, {}, "AMD"), "");
    // Rendering on the card with no busy percent (another vendor's).
    EXPECT_EQ(renderingCardPath(cards, uniqueDrmClients({fdinfo(3, "0000:40:00.0", 9000),
                                                         fdinfo(3, "0000:0a:00.0", 500)}),
                                "Intel"),
              "") << "a probed card does not stand in";
    EXPECT_EQ(renderingCardPath(cards, uniqueDrmClients({fdinfo(3, "0000:0a:00.0", 500)}),
                                "NVIDIA Corporation"),
              "");
    EXPECT_EQ(renderingCardPath(cards, uniqueDrmClients({fdinfo(3, "0000:0a:00.0", 500),
                                                         fdinfo(4, "0000:30:00.0", 500)}),
                                "AMD"),
              "");
}
#endif

// The sampler against the real machine. What it reads depends on the machine,
// so this checks only that the figures it gives are in range and that the
// thread stops.
TEST(MachineLoadSampler, GivesInRangeFiguresAndStops)
{
    MachineLoadSampler sampler;
    sampler.start();
    sampler.beginRun("AMD");
    const MachineLoad load = sampler.finish();
    EXPECT_FALSE(sampler.isSampling());

    for (double share : {load.loadPeak})
    {
        EXPECT_TRUE(share < 0.0 || share <= 1.0);
    }
    for (double percent : {load.gpuBusyStart, load.gpuBusyEnd, load.gpuBusyPeak})
    {
        EXPECT_TRUE(percent < 0.0 || percent <= 100.0);
    }
#if defined(__linux__) || defined(_WIN32)
    EXPECT_GE(load.loadStart, 0.0);
    EXPECT_GE(load.loadEnd, 0.0);
#endif

    const MachineLoad again = sampler.finish();
    EXPECT_DOUBLE_EQ(again.loadEnd, load.loadEnd);
}
