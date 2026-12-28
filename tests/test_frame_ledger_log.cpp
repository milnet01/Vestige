// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_frame_ledger_log.cpp
/// @brief The per-frame run file: which rows land on which frame (3D_E-0786).

#include <gtest/gtest.h>

#include "core/engine.h"
#include "core/settings.h"
#include "profiler/cpu_profiler.h"
#include "profiler/frame_ledger_log.h"
#include "profiler/gpu_timer.h"
#include "test_helpers.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <csignal>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#if defined(__unix__) || defined(__APPLE__)
#include <sys/resource.h>
#endif

using namespace Vestige;

namespace
{

class FrameLedgerLogTest : public ::testing::Test
{
protected:
    void SetUp() override
    {
        m_path = (std::filesystem::temp_directory_path()
                  / ("vestige_frame_ledger_" + Testing::vestigeTestStamp() + ".csv"))
                     .string();
        ASSERT_TRUE(m_log.open(m_path, "run", "{\"schema\":1}"));
    }

    void TearDown() override
    {
        m_log.close();
        std::filesystem::remove(m_path);
    }

    /// Closes the log and returns the file's text.
    std::string finish()
    {
        m_log.close();
        std::ifstream in(m_path, std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        return text.str();
    }

    static FrameLedgerFrame frameAt(double startSec)
    {
        FrameLedgerFrame frame;
        frame.times.frameStartSec = startSec;
        frame.times.cpuSpanMs = 4.0;
        frame.times.presentWaitMs = 1.0;
        return frame;
    }

    std::string m_path;
    FrameLedgerLog m_log;
};

bool contains(const std::string& text, const std::string& line)
{
    return text.find("\n" + line + "\n") != std::string::npos;
}

/// A frame aimed at `width` x `height` and drawn at `scale` times that.
FrameLedgerSize frameOf(int width, int height, double scale, int windowWidth, int windowHeight)
{
    FrameLedgerSize size;
    size.width = width;
    size.height = height;
    size.renderScale = scale;
    size.drawnWidth = static_cast<int>(width * scale);
    size.drawnHeight = static_cast<int>(height * scale);
    size.windowWidth = windowWidth;
    size.windowHeight = windowHeight;
    return size;
}

nlohmann::json headerOf(const FrameLedgerRunInfo& info)
{
    return nlohmann::json::parse(frameLedgerHeaderJson(info));
}

} // namespace

TEST_F(FrameLedgerLogTest, FileHasTheFormatsHeaderColumnsAndCloseLine)
{
    m_log.writeFrame(frameAt(0.0));
    const std::string text = finish();
    EXPECT_EQ(text.rfind("# frameledger {\"schema\":1}\n"
                         "run_id,segment,frame,category,name,depth,value\n", 0), 0u);
    EXPECT_TRUE(contains(text, "# frameledger-close {\"rows_dropped\":0,\"frames\":1}"));
}

// The wall time is start to next start, so it lands on the earlier frame and
// the last frame has none. An unclamped clock lets a 400 ms hitch read as 400.
TEST_F(FrameLedgerLogTest, WallTimeLandsOnTheEarlierFrameAndLastFrameHasNone)
{
    m_log.writeFrame(frameAt(1.0));
    m_log.writeFrame(frameAt(1.4));
    m_log.writeFrame(frameAt(1.41));
    const std::string text = finish();
    EXPECT_TRUE(contains(text, "run,,0,frame,wall,0,400.000"));
    EXPECT_TRUE(contains(text, "run,,1,frame,wall,0,10.000"));
    EXPECT_EQ(text.find(",2,frame,wall,"), std::string::npos);
}

TEST_F(FrameLedgerLogTest, CpuTimesAndMemoryLandOnTheirOwnFrame)
{
    const ProfileEntry scopes[] = {{"SceneUpdate", 1.0f, 3.5f, -1, 0},
                                  {"Culling", 1.0f, 2.0f, 0, 1}};
    FrameLedgerFrame frame = frameAt(0.0);
    frame.cpuEntries = scopes;
    frame.cpuEntryCount = 2;
    frame.memMb = 512.0;
    m_log.writeFrame(frame);
    const std::string text = finish();
    EXPECT_TRUE(contains(text, "run,,0,frame,cpu_span,0,4.000"));
    EXPECT_TRUE(contains(text, "run,,0,frame,present_wait,0,1.000"));
    EXPECT_TRUE(contains(text, "run,,0,cpu,SceneUpdate,0,2.500"));
    EXPECT_TRUE(contains(text, "run,,0,cpu,Culling,1,1.000"));
    EXPECT_TRUE(contains(text, "run,,0,mem,gpu_mb,0,512.000"));
}

// GPU results come back after the frame that submitted them; the format counts
// them against the submitting frame.
TEST_F(FrameLedgerLogTest, GpuRowsLandOnTheFrameThatSubmittedThem)
{
    m_log.writeFrame(frameAt(0.0));
    m_log.writeFrame(frameAt(0.01));
    const std::vector<GpuPassTiming> passes = {{"Scene", 6.0f}};
    FrameLedgerFrame frame = frameAt(0.02);
    frame.gpuFrame = 0;
    frame.gpuPasses = passes.data();
    frame.gpuPassCount = passes.size();
    frame.gpuSpanMs = 7.5;
    m_log.writeFrame(frame);
    const std::string text = finish();
    EXPECT_TRUE(contains(text, "run,,0,gpu,Scene,0,6.000"));
    EXPECT_TRUE(contains(text, "run,,0,frame,gpu_span,0,7.500"));
    EXPECT_EQ(text.find(",2,gpu,"), std::string::npos);
}

TEST_F(FrameLedgerLogTest, NoGpuResultWritesNoGpuRows)
{
    m_log.writeFrame(frameAt(0.0));
    const std::string text = finish();
    EXPECT_EQ(text.find(",gpu,"), std::string::npos);
    EXPECT_EQ(text.find("gpu_span"), std::string::npos);
}

// A pass or scope that runs twice in a frame costs the sum, on one row.
TEST_F(FrameLedgerLogTest, ANameUsedTwiceInAFrameSumsToOneRow)
{
    const ProfileEntry scopes[] = {{"Water", 0.0f, 1.0f, -1, 0},
                                  {"Water", 2.0f, 4.0f, -1, 0}};
    FrameLedgerFrame frame = frameAt(0.0);
    frame.cpuEntries = scopes;
    frame.cpuEntryCount = 2;
    m_log.writeFrame(frame);
    const std::string text = finish();
    EXPECT_TRUE(contains(text, "run,,0,cpu,Water,0,3.000"));
}

// More rows than the buffer holds must reach the file, none dropped.
TEST_F(FrameLedgerLogTest, ALongRunDropsNoRows)
{
    const int frames = 40000;
    for (int i = 0; i < frames; ++i)
    {
        m_log.writeFrame(frameAt(i * 0.01));
    }
    const std::string text = finish();
    EXPECT_GT(text.size(), 1024u * 1024u);
    EXPECT_TRUE(contains(text, "# frameledger-close {\"rows_dropped\":0,\"frames\":40000}"));
    EXPECT_TRUE(contains(text, "run,,39998,frame,wall,0,10.000"));
}

TEST(FrameLedgerLogOpen, AnUnwritablePathLeavesLoggingOff)
{
    FrameLedgerLog log;
    EXPECT_FALSE(log.open("/nonexistent_dir_vestige/run.csv", "run", "{\"schema\":1}"));
    EXPECT_FALSE(log.isOpen());
}

TEST(FrameLedgerLogOpen, AnEmptyRunIdIsRefused)
{
    FrameLedgerLog log;
    EXPECT_FALSE(log.open("unused.csv", "", "{\"schema\":1}"));
    EXPECT_FALSE(log.isOpen());
    EXPECT_FALSE(std::filesystem::exists("unused.csv"));
}

TEST(FrameLedgerHeader, ListsTheRunInputsInTheFormatsShape)
{
    FrameLedgerRunInfo info;
    info.runId = "r";
    EXPECT_EQ(nlohmann::json::parse(frameLedgerHeaderJson(info))["inputs"],
              nlohmann::json::array());

    info.inputs = {{"models", std::string(64, 'a'), 11}, {"textures", std::string(64, 'b'), 7}};
    const nlohmann::json inputs = nlohmann::json::parse(frameLedgerHeaderJson(info))["inputs"];
    ASSERT_EQ(inputs.size(), 2u);
    EXPECT_EQ(inputs[0], (nlohmann::json{{"name", "models"},
                                         {"hash", "sha256:" + std::string(64, 'a')},
                                         {"bytes", 11}}));
    EXPECT_EQ(inputs[1]["name"], "textures");
}

TEST(FrameLedgerHeader, IsOneLineOfJsonWithEveryRequiredField)
{
    FrameLedgerRunInfo info;
    info.runId = "r";
    info.renderer = "GPU \"X\"\nnext line";
    info.size.width = 1280;
    info.size.height = 720;
    const std::string text = frameLedgerHeaderJson(info);
    EXPECT_EQ(text.find('\n'), std::string::npos);

    const nlohmann::json header = nlohmann::json::parse(text);
    for (const char* field :
         {"schema", "run_id", "engine", "tool", "build_type", "commit", "dirty", "device",
          "renderer", "driver", "api", "resolution", "render_scale", "vsync", "pipelined",
          "display", "scene", "inputs", "started_utc"})
    {
        EXPECT_TRUE(header.contains(field)) << field;
    }
    EXPECT_EQ(header["renderer"], "GPU \"X\"\nnext line");
    EXPECT_EQ(header["resolution"][1], 720);
}

// 3D_E-0978: the engine never waits for the GPU's frame to finish, so its CPU
// work overlaps the GPU's; frameledger's report uses this to judge CPU/GPU-bound.
TEST(FrameLedgerHeader, SaysTheFramesArePipelined)
{
    FrameLedgerRunInfo info;
    info.runId = "r";
    info.vsync = false;
    EXPECT_EQ(nlohmann::json::parse(frameLedgerHeaderJson(info))["pipelined"], true);
    info.vsync = true;
    EXPECT_EQ(nlohmann::json::parse(frameLedgerHeaderJson(info))["pipelined"], true);
}

// 3D_E-0821: frameledger compare refuses to match runs whose tier differs, so
// a Low run is never read against an Ultra one. No tier, no field.
TEST(FrameLedgerHeader, WritesTheTierOnlyWhenKnown)
{
    FrameLedgerRunInfo info;
    info.runId = "r";
    EXPECT_FALSE(nlohmann::json::parse(frameLedgerHeaderJson(info)).contains("tier"));
    info.tier = "high";
    EXPECT_EQ(nlohmann::json::parse(frameLedgerHeaderJson(info))["tier"], "high");
}

TEST(FrameLedgerTier, IsTheNamedPresetsName)
{
    DisplaySettings display;
    selectQualityPreset(display, QualityPreset::Low);
    EXPECT_EQ(frameLedgerTier(display), "low");
    selectQualityPreset(display, QualityPreset::Ultra);
    EXPECT_EQ(frameLedgerTier(display), "ultra");
}

// Two Custom setups are different work, so they must not share a tier.
TEST(FrameLedgerTier, CustomNamesItsOptions)
{
    DisplaySettings display;
    selectQualityPreset(display, QualityPreset::Custom);
    const std::string before = frameLedgerTier(display);
    EXPECT_EQ(before.rfind("custom ", 0), 0u) << before;
    display.graphics.bloom = !display.graphics.bloom;
    EXPECT_NE(frameLedgerTier(display), before);
}

// 3D_E-0968: the load fields need both ends of the run. Until then the header
// leaves them out, which the format reads as unknown.
TEST(FrameLedgerHeader, LoadFieldsAppearOnlyOnceStartAndEndAreKnown)
{
    FrameLedgerRunInfo info;
    info.runId = "r";
    info.load.loadStart = 0.25;
    info.load.gpuBusyStart = 3.0;
    info.load.gpuClockStartMhz = 500.0;
    nlohmann::json header = nlohmann::json::parse(frameLedgerHeaderJson(info));
    EXPECT_FALSE(header.contains("load"));
    EXPECT_FALSE(header.contains("gpu_busy_pct"));
    EXPECT_FALSE(header.contains("gpu_clock_mhz"));

    info.load.loadEnd = 0.31234;
    info.load.gpuBusyEnd = 97.0;
    info.load.gpuClockEndMhz = 2665.0;
    header = nlohmann::json::parse(frameLedgerHeaderJson(info));
    EXPECT_EQ(header["load"], (nlohmann::json{{"start", 0.25}, {"end", 0.312}}));
    EXPECT_EQ(header["gpu_busy_pct"], (nlohmann::json{{"start", 3.0}, {"end", 97.0}}));
    EXPECT_EQ(header["gpu_clock_mhz"], (nlohmann::json{{"start", 500.0}, {"end", 2665.0}}));

    info.load.loadPeak = 0.0;
    info.load.gpuBusyPeak = 21.5;
    header = nlohmann::json::parse(frameLedgerHeaderJson(info));
    EXPECT_EQ(header["load"]["peak"], 0.0);
    EXPECT_EQ(header["gpu_busy_pct"]["peak"], 21.5);
    EXPECT_FALSE(header["gpu_clock_mhz"].contains("peak"));
}

// The fullest header the engine can write must fit the room open() keeps.
TEST(FrameLedgerHeader, LoadFieldsFitTheReservedRoom)
{
    FrameLedgerRunInfo info;
    info.runId = "r";
    const std::size_t without = frameLedgerHeaderJson(info).size();
    info.load.loadStart = 123.456;
    info.load.loadEnd = 123.456;
    info.load.loadPeak = 0.123;
    info.load.gpuBusyStart = 100.0;
    info.load.gpuBusyEnd = 100.0;
    info.load.gpuBusyPeak = 99.999;
    info.load.gpuClockStartMhz = 12345.0;
    info.load.gpuClockEndMhz = 12345.0;
    recordFrameSize(info, frameOf(1920, 1080, 0.77, 1920, 1080), true);
    recordFrameSize(info, frameOf(1280, 720, 1.0, 1280, 720), false);
    // And the inputs: more groups than the asset tree has top-level folders.
    for (int i = 0; i < 12; ++i)
    {
        info.inputs.push_back({"asset_folder_" + std::to_string(i), std::string(64, 'f'),
                               123456789012ULL});
    }
    EXPECT_LE(frameLedgerHeaderJson(info).size() - without, FRAME_LEDGER_HEADER_RESERVE);
}

// 3D_E-1802: the header gave the window's size as the resolution. The window only
// stretches the finished picture, so the size drawn is the one that costs time.
TEST(FrameLedgerSizes, TheHeaderGivesTheDrawnSizeAndTheWindowsApart)
{
    FrameLedgerRunInfo info;
    info.size.width = 1280;  // the stand-in from before the first frame
    info.size.height = 720;
    EXPECT_TRUE(recordFrameSize(info, frameOf(1920, 1080, 0.5, 1280, 720), /*opening=*/true));
    EXPECT_FALSE(recordFrameSize(info, frameOf(1920, 1080, 0.5, 1280, 720), true)) << "no change";
    const nlohmann::json header = headerOf(info);
    // The format's rule: resolution times render_scale is the size drawn.
    EXPECT_EQ(header["resolution"], (nlohmann::json{1920, 1080}));
    EXPECT_EQ(header["render_scale"], 0.5);
    EXPECT_EQ(header["extra"]["drawn_size"], (nlohmann::json{960, 540}));
    EXPECT_EQ(header["extra"]["window_size"], (nlohmann::json{1280, 720}));
    EXPECT_FALSE(header.contains("unknown"));
}

TEST(FrameLedgerSizes, ANewWindowSizeAloneKeepsTheResolution)
{
    FrameLedgerRunInfo info;
    recordFrameSize(info, frameOf(1920, 1080, 1.0, 1920, 1080), true);
    EXPECT_TRUE(recordFrameSize(info, frameOf(1920, 1080, 1.0, 1280, 720), /*opening=*/false));
    const nlohmann::json header = headerOf(info);
    EXPECT_EQ(header["resolution"], (nlohmann::json{1920, 1080}));
    EXPECT_EQ(header["extra"]["window_size"], (nlohmann::json{1280, 720}));
    EXPECT_FALSE(header.contains("unknown"));
}

TEST(FrameLedgerSizes, ADrawnSizeThatChangesLeavesTheRunWithoutOneSize)
{
    FrameLedgerRunInfo info;
    recordFrameSize(info, frameOf(1280, 720, 1.0, 1920, 1080), true);
    // While the window opens, a change restates the size.
    EXPECT_TRUE(recordFrameSize(info, frameOf(1920, 1080, 1.0, 1920, 1080), true));
    EXPECT_EQ(headerOf(info)["resolution"], (nlohmann::json{1920, 1080}));
    EXPECT_FALSE(headerOf(info).contains("unknown"));

    EXPECT_TRUE(recordFrameSize(info, frameOf(1920, 1080, 0.5, 1920, 1080), /*opening=*/false));
    EXPECT_EQ(headerOf(info)["unknown"], nlohmann::json::array({"render_scale"}));
    EXPECT_FALSE(headerOf(info)["extra"].contains("drawn_size"));
    EXPECT_TRUE(recordFrameSize(info, frameOf(1280, 720, 0.5, 1920, 1080), false));
    // Going back does not make the run one size again.
    recordFrameSize(info, frameOf(1920, 1080, 1.0, 1920, 1080), false);
    EXPECT_EQ(headerOf(info)["unknown"], nlohmann::json::array({"resolution", "render_scale"}));
}

// A run that is killed never reaches close(), so a change goes into the file at once.
TEST_F(FrameLedgerLogTest, TheHeaderCanBeRewrittenWhileFramesAreWritten)
{
    m_log.close();
    ASSERT_TRUE(m_log.open(m_path, "run", "{\"schema\":1}", 40));
    m_log.writeFrame(frameAt(1.0));
    m_log.rewriteHeader("{\"schema\":1,\"a\":2}");
    std::string first;
    std::getline(std::ifstream(m_path, std::ios::binary), first);
    EXPECT_EQ(first.rfind("# frameledger {\"schema\":1,\"a\":2} ", 0), 0u) << first;

    m_log.writeFrame(frameAt(1.01));
    const std::string text = finish();
    EXPECT_TRUE(contains(text, "run,,0,frame,cpu_span,0,4.000")) << text;
    EXPECT_TRUE(contains(text, "run,,1,frame,cpu_span,0,4.000")) << text;
}

// 3D_E-0968: close() writes the finished header over the padded one, and
// every byte after line 1 stays where it was.
TEST(FrameLedgerLogOpen, CloseReplacesThePaddedHeaderInPlace)
{
    const std::string path = (std::filesystem::temp_directory_path()
                              / ("vestige_frame_ledger_pad_" + Testing::vestigeTestStamp()
                                 + ".csv"))
                                 .string();
    auto readAll = [&path]() {
        std::ifstream in(path, std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        return text.str();
    };

    FrameLedgerFrame frame;
    frame.times.cpuSpanMs = 4.0;

    FrameLedgerLog plain;
    ASSERT_TRUE(plain.open(path, "run", "{\"schema\":1}", 40));
    plain.writeFrame(frame);
    plain.close();
    const std::string before = readAll();
    const std::size_t lineEnd = before.find('\n');
    ASSERT_NE(lineEnd, std::string::npos);
    EXPECT_EQ(before.substr(0, lineEnd), "# frameledger {\"schema\":1}" + std::string(40, ' '));

    FrameLedgerLog finished;
    ASSERT_TRUE(finished.open(path, "run", "{\"schema\":1}", 40));
    finished.writeFrame(frame);
    finished.close("{\"schema\":1,\"load\":{\"start\":0.1,\"end\":0.2}}");
    const std::string after = readAll();

    const std::string json = "{\"schema\":1,\"load\":{\"start\":0.1,\"end\":0.2}}";
    ASSERT_EQ(after.size(), before.size());
    EXPECT_EQ(after.substr(0, lineEnd),
              "# frameledger " + json + std::string(before.substr(0, lineEnd).size() - 14 - json.size(), ' '));
    EXPECT_EQ(after.substr(lineEnd), before.substr(lineEnd));

    // A header too long for the room is dropped; the file stays as open() left it.
    FrameLedgerLog tooLong;
    ASSERT_TRUE(tooLong.open(path, "run", "{\"schema\":1}", 4));
    tooLong.writeFrame(frame);
    tooLong.close("{\"schema\":1,\"load\":{\"start\":0.1,\"end\":0.2}}");
    const std::string kept = readAll();
    EXPECT_EQ(kept.substr(0, kept.find('\n')), "# frameledger {\"schema\":1}    ");
    EXPECT_NE(kept.find("# frameledger-close"), std::string::npos);

    std::filesystem::remove(path);
}

// 3D_E-0992: a write the disk cuts short must not leave half a row, which
// frameledger refuses as a broken file instead of reading an unfinished run.
TEST(FrameLedgerLogOpen, AShortWriteEndsTheFileOnAWholeRow)
{
#if defined(__unix__) || defined(__APPLE__)
    const std::string path = (std::filesystem::temp_directory_path()
                              / ("vestige_frame_ledger_short_" + Testing::vestigeTestStamp()
                                 + ".csv"))
                                 .string();
    // The file-size limit makes the system cut a write short at a byte that
    // falls mid-row; the first half-buffer flush fits, the second does not.
    const rlim_t limit = 800003;
    rlimit saved{};
    ASSERT_EQ(getrlimit(RLIMIT_FSIZE, &saved), 0);
    void (*savedSignal)(int) = std::signal(SIGXFSZ, SIG_IGN);
    rlimit capped = saved;
    capped.rlim_cur = limit;
    ASSERT_EQ(setrlimit(RLIMIT_FSIZE, &capped), 0);

    FrameLedgerLog log;
    const bool opened = log.open(path, "run", "{\"schema\":1}");
    FrameLedgerFrame frame;
    frame.times.cpuSpanMs = 4.0;
    for (int i = 0; i < 40000 && log.isOpen(); ++i)
    {
        frame.times.frameStartSec = i * 0.01;
        log.writeFrame(frame);
    }
    const bool stoppedLogging = !log.isOpen();
    log.close();

    setrlimit(RLIMIT_FSIZE, &saved);
    std::signal(SIGXFSZ, savedSignal);

    std::ifstream in(path, std::ios::binary);
    std::stringstream buffer;
    buffer << in.rdbuf();
    const std::string text = buffer.str();
    in.close();
    std::filesystem::remove(path);

    ASSERT_TRUE(opened);
    EXPECT_TRUE(stoppedLogging);
    ASSERT_FALSE(text.empty());
    EXPECT_LT(text.size(), static_cast<std::size_t>(limit));
    EXPECT_EQ(text.back(), '\n');
    const std::size_t lastStart = text.rfind('\n', text.size() - 2) + 1;
    const std::string lastLine = text.substr(lastStart, text.size() - 1 - lastStart);
    EXPECT_EQ(std::count(lastLine.begin(), lastLine.end(), ','), 6) << lastLine;
    EXPECT_EQ(text.find("# frameledger-close"), std::string::npos);
#else
    GTEST_SKIP() << "needs a POSIX file-size limit to cut a write short";
#endif
}

// 3D_E-1802: a first frame slower than the opening second ended it before the window
// manager had answered, and the run's size was marked unknown.
TEST(FrameLedgerSizes, ASlowFirstFrameDoesNotEndTheWindowsOpening)
{
    EXPECT_TRUE(Engine::isWindowOpening(0.0, 0));
    EXPECT_TRUE(Engine::isWindowOpening(3.0, 1));
    EXPECT_TRUE(Engine::isWindowOpening(0.5, 200));
    EXPECT_FALSE(Engine::isWindowOpening(3.0, 60));
}

// 3D_E-1802: a header rewrite that failed left the file standing inside its
// header, so the rows written next went over the first ones.
TEST_F(FrameLedgerLogTest, AFailedHeaderRewriteLeavesTheRowsAlone)
{
#if defined(__unix__) || defined(__APPLE__)
    const auto writeFramesUntilTheFileGrows = [this](double startSec)
    {
        const auto size = std::filesystem::file_size(m_path);
        for (int i = 0; i < 40000 && m_log.isOpen() && std::filesystem::file_size(m_path) == size; ++i)
        {
            m_log.writeFrame(frameAt(startSec + i * 0.01));
        }
    };
    writeFramesUntilTheFileGrows(1.0);
    const auto read = [this]()
    {
        std::ifstream in(m_path, std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        return text.str();
    };
    const std::string before = read();
    ASSERT_NE(before.find("run,,0,frame,cpu_span"), std::string::npos) << "no rows to lose";

    // No byte of the header may be written while the limit holds.
    rlimit saved{};
    ASSERT_EQ(getrlimit(RLIMIT_FSIZE, &saved), 0);
    void (*savedSignal)(int) = std::signal(SIGXFSZ, SIG_IGN);
    rlimit capped = saved;
    capped.rlim_cur = 1;
    ASSERT_EQ(setrlimit(RLIMIT_FSIZE, &capped), 0);
    m_log.rewriteHeader("{\"schema\":2}");
    setrlimit(RLIMIT_FSIZE, &saved);
    std::signal(SIGXFSZ, savedSignal);

    writeFramesUntilTheFileGrows(1000.0);
    const std::string after = finish();
    // The header itself may be the old one or the new one.
    const std::size_t rows = before.find('\n');
    ASSERT_NE(rows, std::string::npos);
    ASSERT_GE(after.size(), before.size());
    EXPECT_TRUE(after.compare(rows, before.size() - rows, before, rows) == 0)
        << "the rows now begin: " << after.substr(rows, 200);
#else
    GTEST_SKIP() << "needs a POSIX file-size limit to make a write fail";
#endif
}

TEST(FrameLedgerHeader, DeviceNameDropsTheDriverDetails)
{
    EXPECT_EQ(frameLedgerDeviceName("AMD Radeon RX 6600 (radeonsi, navi23, LLVM 21)"),
              "AMD Radeon RX 6600");
    EXPECT_EQ(frameLedgerDeviceName("NVIDIA GeForce GTX 1050/PCIe/SSE2"),
              "NVIDIA GeForce GTX 1050/PCIe/SSE2");
}
