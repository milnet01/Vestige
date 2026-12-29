// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file logger.cpp
/// @brief Logger implementation with ring-buffer capture for editor console panel.
#include "core/logger.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

#ifndef _WIN32
  #include <fcntl.h>
  #include <sys/stat.h>
  #include <unistd.h>
#else
  #include <process.h>
#endif

namespace Vestige
{

#ifdef VESTIGE_DEBUG
LogLevel Logger::s_level = LogLevel::Trace;
#else
LogLevel Logger::s_level = LogLevel::Info;
#endif

std::deque<LogEntry> Logger::s_entries;

static std::ofstream s_logFile;

// F9: serialises s_entries (deque), s_logFile (ofstream), and console stream
// writes across all log() callers. AsyncTextureLoader logs from a worker
// thread, so log() races with itself today without this mutex.
static std::mutex s_logMutex;

void Logger::setLevel(LogLevel level)
{
    s_level = level;
}

LogLevel Logger::getLevel()
{
    return s_level;
}

void Logger::trace(const std::string& message)
{
    log(LogLevel::Trace, message);
}

void Logger::debug(const std::string& message)
{
    log(LogLevel::Debug, message);
}

void Logger::info(const std::string& message)
{
    log(LogLevel::Info, message);
}

void Logger::warning(const std::string& message)
{
    log(LogLevel::Warning, message);
}

void Logger::error(const std::string& message)
{
    log(LogLevel::Error, message);
}

void Logger::fatal(const std::string& message)
{
    log(LogLevel::Fatal, message);
}

std::deque<LogEntry> Logger::getEntries()
{
    std::lock_guard<std::mutex> lock(s_logMutex);
    return s_entries;
}

void Logger::clearEntries()
{
    std::lock_guard<std::mutex> lock(s_logMutex);
    s_entries.clear();
}

// Keeps the newest Logger::kMaxLogFiles "vestige_*.log" files in @a directory
// (the timestamped names sort oldest first) and removes the rest.
static void pruneOldLogFiles(const std::string& directory)
{
    namespace fs = std::filesystem;
    std::vector<std::string> names;
    std::error_code ec;
    for (const auto& entry : fs::directory_iterator(directory, ec))
    {
        const std::string name = entry.path().filename().string();
        if (name.rfind("vestige_", 0) == 0 && name.size() > 12
            && name.compare(name.size() - 4, 4, ".log") == 0)
        {
            names.push_back(name);
        }
    }
    if (names.size() <= Logger::kMaxLogFiles)
    {
        return;
    }
    std::sort(names.begin(), names.end());
    const std::size_t excess = names.size() - Logger::kMaxLogFiles;
    for (std::size_t i = 0; i < excess; ++i)
    {
        fs::remove(fs::path(directory) / names[i], ec);
    }
}

void Logger::openLogFile(const std::string& directory)
{
    namespace fs = std::filesystem;

    try
    {
        fs::create_directories(directory);
    }
    catch (const fs::filesystem_error& e)
    {
        // Can't log to file, but still output to console
        std::cerr << "[Vestige][ERROR] Failed to create log directory '" << directory
                  << "': " << e.what() << '\n';
        closeLogFile();
        return;
    }

    // Generate timestamped filename: vestige_YYYYMMDD_HHMMSS.log
    auto now = std::chrono::system_clock::now();
    auto time = std::chrono::system_clock::to_time_t(now);
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &time);
#else
    localtime_r(&time, &tm);
#endif

    // vestige_YYYYMMDD_HHMMSS_<pid>.log: two runs started in the same second
    // in the same folder must not share (and truncate) one file (C-414). A
    // name still taken, by a second log opened in this run within the same
    // second, gets a number.
    std::ostringstream stem;
    stem << directory << "/vestige_" << std::put_time(&tm, "%Y%m%d_%H%M%S") << "_"
#ifdef _WIN32
         << ::_getpid();
#else
         << ::getpid();
#endif
    std::ostringstream filename;
    filename << stem.str() << ".log";
    {
        std::error_code existsEc;
        for (int n = 2; n < 100 && fs::exists(filename.str(), existsEc); ++n)
        {
            filename.str("");
            filename << stem.str() << "_" << n << ".log";
        }
    }

#ifndef _WIN32
    // Create the file private to the user (0600) before the stream opens it;
    // the stream then only truncates and writes.
    {
        const int fd = ::open(filename.str().c_str(),
                              O_WRONLY | O_CREAT | O_TRUNC | O_NOFOLLOW, S_IRUSR | S_IWUSR);
        if (fd >= 0)
        {
            ::close(fd);
        }
    }
#endif

    bool isOpen = false;
    {
        // A worker may be writing a line to the old file right now. info()
        // below takes the lock itself, so it is released first.
        std::lock_guard<std::mutex> lock(s_logMutex);
        if (s_logFile.is_open())
        {
            s_logFile.close();
        }
        s_logFile.open(filename.str(), std::ios::out | std::ios::trunc);
        isOpen = s_logFile.is_open();
    }
    if (isOpen)
    {
        pruneOldLogFiles(directory);
        info("Log file opened: " + fileNameForLog(filename.str()));
    }
    else
    {
        std::cerr << "[Vestige][ERROR] Failed to open log file: " << filename.str() << '\n';
    }
}

void Logger::closeLogFile()
{
    // A worker may be writing a line to the stream right now.
    std::lock_guard<std::mutex> lock(s_logMutex);
    if (s_logFile.is_open())
    {
        s_logFile.flush();
        s_logFile.close();
    }
}

std::string Logger::fileNameForLog(const std::string& path)
{
    const std::string name = std::filesystem::path(path).filename().string();
    return name.empty() ? path : name;
}

// Text that came from a file must not be able to start a new log line or
// send escape codes to the terminal, so control characters are shown as
// escapes. The engine's own log calls are single-line.
static std::string escapeControlCharacters(const std::string& text)
{
    std::string out;
    out.reserve(text.size());
    for (const char ch : text)
    {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (c >= 0x20 && c != 0x7f)
        {
            out.push_back(ch);
            continue;
        }
        switch (c)
        {
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
            {
                static const char* kHex = "0123456789abcdef";
                out += "\\x";
                out.push_back(kHex[c >> 4]);
                out.push_back(kHex[c & 0x0f]);
                break;
            }
        }
    }
    return out;
}

void Logger::log(LogLevel level, const std::string& rawMessage)
{
    if (level < s_level)
    {
        return;
    }

    const std::string message = escapeControlCharacters(rawMessage);

    // Format the line
    std::string line = std::string("[Vestige][") + levelToString(level) + "] " + message;

    // F9: one lock covers the three pieces of shared state touched below —
    // the chosen console stream, s_logFile, and s_entries. AsyncTextureLoader
    // logs from a worker, so log() can race with itself; without this lock
    // concurrent deque::push_back is UB and stream writes can tear mid-line.
    std::lock_guard<std::mutex> lock(s_logMutex);

    // Console output
    std::ostream& stream = (level >= LogLevel::Error) ? std::cerr : std::cout;
    stream << line << '\n';

    // File output
    if (s_logFile.is_open())
    {
        s_logFile << line << '\n';
        // Flush on warnings/errors so they survive crashes
        if (level >= LogLevel::Warning)
        {
            s_logFile.flush();
        }
    }

    // Ring buffer for editor console panel (deque for O(1) front removal)
    if (s_entries.size() >= MAX_ENTRIES)
    {
        s_entries.pop_front();
    }
    s_entries.push_back({level, message});
}

const char* Logger::levelToString(LogLevel level)
{
    switch (level)
    {
        case LogLevel::Trace:   return "TRACE";
        case LogLevel::Debug:   return "DEBUG";
        case LogLevel::Info:    return "INFO ";
        case LogLevel::Warning: return "WARN ";
        case LogLevel::Error:   return "ERROR";
        case LogLevel::Fatal:   return "FATAL";
    }
    return "?????";
}

} // namespace Vestige
