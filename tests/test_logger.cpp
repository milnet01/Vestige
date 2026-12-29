// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file test_logger.cpp
/// @brief Unit tests for the Logger class.
#include "core/logger.h"

#include "test_helpers.h"

#include <gtest/gtest.h>

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <future>
#include <iostream>
#include <streambuf>
#include <string>
#include <thread>
#include <vector>

using namespace Vestige;

// /test-audit 2026-05-17: Logger level + ring buffer are process-global.
// Snapshot in SetUp and restore in TearDown so a mid-test failure can't
// leak the level into another test in the binary.
class LoggerTest : public ::testing::Test
{
protected:
    LogLevel m_savedLevel = LogLevel::Trace;

    void SetUp() override
    {
        m_savedLevel = Logger::getLevel();
        Logger::clearEntries();
    }

    void TearDown() override
    {
        Logger::setLevel(m_savedLevel);
        Logger::clearEntries();
    }
};

// Spawn `nThreads` threads that all wait on an atomic start barrier and then
// run `body(t)` in parallel. Joins before returning. Used by F9 concurrency
// tests to share the start-barrier scaffolding without duplicating it.
template <typename Body>
static void runConcurrent(int nThreads, Body body)
{
    std::vector<std::thread> threads;
    threads.reserve(static_cast<size_t>(nThreads));
    std::atomic<bool> start{false};
    for (int t = 0; t < nThreads; ++t)
    {
        threads.emplace_back([t, &start, &body]() {
            // yield (instead of bare spin) so a single-vCPU CI runner doesn't
            // starve the main thread between thread creation and start.store.
            while (!start.load(std::memory_order_acquire))
            {
                std::this_thread::yield();
            }
            body(t);
        });
    }
    start.store(true, std::memory_order_release);
    for (auto& th : threads)
    {
        th.join();
    }
}

TEST_F(LoggerTest, SetAndGetLevel)
{
    Logger::setLevel(LogLevel::Warning);
    EXPECT_EQ(Logger::getLevel(), LogLevel::Warning);

    Logger::setLevel(LogLevel::Trace);
    EXPECT_EQ(Logger::getLevel(), LogLevel::Trace);
}

TEST_F(LoggerTest, AllLevelsDoNotCrash)
{
    Logger::setLevel(LogLevel::Trace);

    EXPECT_NO_THROW(Logger::trace("test trace"));
    EXPECT_NO_THROW(Logger::debug("test debug"));
    EXPECT_NO_THROW(Logger::info("test info"));
    EXPECT_NO_THROW(Logger::warning("test warning"));
    EXPECT_NO_THROW(Logger::error("test error"));
    EXPECT_NO_THROW(Logger::fatal("test fatal"));
}

TEST_F(LoggerTest, LevelFilteringDropsMessagesBelowTheLevel)
{
    Logger::setLevel(LogLevel::Error);

    Logger::trace("should be filtered");
    Logger::debug("should be filtered");
    Logger::info("should be filtered");
    Logger::warning("should be filtered");
    Logger::error("should appear");
    Logger::fatal("should also appear");

    // Only the Error and Fatal lines reach the ring buffer.
    const auto entries = Logger::getEntries();
    ASSERT_EQ(entries.size(), 2u);
    EXPECT_EQ(entries[0].level, LogLevel::Error);
    EXPECT_EQ(entries[0].message, "should appear");
    EXPECT_EQ(entries[1].level, LogLevel::Fatal);
    EXPECT_EQ(entries[1].message, "should also appear");
}

// F9: Logger thread-safety (Phase 10.9 Slice 1)
//
// AsyncTextureLoader already logs from a worker thread, so Logger::log() runs
// concurrently with itself today. Without synchronisation around s_entries
// (a std::deque) and s_logFile (an ofstream), concurrent push_back/pop_front
// and interleaved stream writes are data races / UB: lost entries, torn log
// lines, or outright crashes.
//
// Contract pinned by these tests: N threads logging M messages each produce
// exactly N*M ring-buffer entries (when total < MAX_ENTRIES) and the ring
// buffer keeps exactly MAX_ENTRIES when the total overflows. Any lock-free
// deque would fail these counts; the fix is a std::mutex around the mutable
// state inside Logger::log().
TEST_F(LoggerTest, ConcurrentLoggingPreservesAllEntries_F9)
{
    Logger::setLevel(LogLevel::Trace);

    constexpr int NUM_THREADS = 8;
    constexpr int MSGS_PER_THREAD = 100; // total 800, well under Logger::MAX_ENTRIES
    static_assert(NUM_THREADS * MSGS_PER_THREAD < Logger::MAX_ENTRIES,
                  "below-cap test must stay below MAX_ENTRIES");

    runConcurrent(NUM_THREADS, [MSGS_PER_THREAD](int t) {
        for (int i = 0; i < MSGS_PER_THREAD; ++i)
        {
            Logger::info("t" + std::to_string(t) + "_m" + std::to_string(i));
        }
    });

    EXPECT_EQ(Logger::getEntries().size(),
              static_cast<size_t>(NUM_THREADS * MSGS_PER_THREAD));
}

TEST_F(LoggerTest, ConcurrentLoggingRespectsRingBufferCap_F9)
{
    Logger::setLevel(LogLevel::Trace);

    // Force overflow: 8 threads * 500 = 4000 messages, well over Logger::MAX_ENTRIES.
    // Ring-buffer trim (pop_front + push_back) is the hottest race path.
    constexpr int NUM_THREADS = 8;
    constexpr int MSGS_PER_THREAD = 500;
    static_assert(NUM_THREADS * MSGS_PER_THREAD > Logger::MAX_ENTRIES,
                  "overflow test must exceed MAX_ENTRIES");

    runConcurrent(NUM_THREADS, [MSGS_PER_THREAD](int t) {
        for (int i = 0; i < MSGS_PER_THREAD; ++i)
        {
            Logger::info("t" + std::to_string(t) + "_m" + std::to_string(i));
        }
    });

    EXPECT_EQ(Logger::getEntries().size(), Logger::MAX_ENTRIES);
}

namespace
{

/// Holds up whoever writes to it until release() is called.
class StuckOutput : public std::streambuf
{
public:
    void waitForAWriter() { m_reached.get_future().wait(); }
    void release() { m_released.set_value(); }

protected:
    std::streamsize xsputn(const char*, std::streamsize count) override
    {
        hold();
        return count;
    }
    int_type overflow(int_type c) override
    {
        hold();
        return traits_type::not_eof(c);
    }

private:
    void hold()
    {
        if (!m_isHeld)
        {
            m_isHeld = true;
            m_reached.set_value();
            m_released.get_future().wait();
        }
    }

    bool m_isHeld = false;
    std::promise<void> m_reached;
    std::promise<void> m_released;
};

} // namespace

// A job may still be writing a line when the engine closes the file at exit.
TEST_F(LoggerTest, ClosingTheFileWaitsForALineBeingWritten_1528)
{
    Logger::setLevel(LogLevel::Info);
    StuckOutput output;
    std::streambuf* const console = std::cout.rdbuf(&output);
    std::thread job([]() { Logger::info("a line from a job"); });
    output.waitForAWriter();

    std::atomic<bool> isClosed{false};
    std::thread closer([&isClosed]()
    {
        Logger::closeLogFile();
        isClosed = true;
    });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));
    const bool closedMidLine = isClosed;
    output.release();
    job.join();
    closer.join();
    std::cout.rdbuf(console);
    EXPECT_FALSE(closedMidLine) << "the file was closed under the line being written";
    EXPECT_TRUE(isClosed);
}

TEST_F(LoggerTest, OpeningAnotherFileWaitsForALineBeingWritten_1528)
{
    namespace fs = std::filesystem;
    const fs::path dir = fs::temp_directory_path() / ("vestige_log_" + Testing::vestigeTestStamp());
    fs::create_directories(dir);
    // Old logs are thinned out as soon as the new file is open.
    const fs::path oldest = dir / "vestige_20000101_000000_1.log";
    for (std::size_t i = 0; i < Logger::kMaxLogFiles; ++i)
    {
        std::ofstream(dir / ("vestige_20000101_00000" + std::to_string(i) + "_1.log")) << "old";
    }
    ASSERT_TRUE(fs::exists(oldest));

    Logger::setLevel(LogLevel::Info);
    StuckOutput output;
    std::streambuf* const console = std::cout.rdbuf(&output);
    std::thread job([]() { Logger::info("a line from a job"); });
    output.waitForAWriter();
    std::thread opener([&dir]() { Logger::openLogFile(dir.string()); });
    std::this_thread::sleep_for(std::chrono::milliseconds(200));
    const bool isOpenedMidLine = !fs::exists(oldest);
    output.release();
    job.join();
    opener.join();
    std::cout.rdbuf(console);
    Logger::closeLogFile();

    EXPECT_FALSE(isOpenedMidLine) << "a new file was opened under the line being written";
    EXPECT_FALSE(fs::exists(oldest)) << "the file never opened";
    fs::remove_all(dir);
}
