// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file profile_log.h
/// @brief Throttled CSV logger for profiler timings (meadow design §8.1).
///
/// So bottlenecks can be analysed off-panel and shared, a small `ProfileLog`
/// appends the profiler's per-pass GPU/CPU/memory timings to a CSV file at
/// ~1 Hz (interval averages, so the file stays small and single-frame noise is
/// smoothed). Off unless a path is opened — zero cost on a normal launch.
#pragma once

#include <cstddef>
#include <cstdio>
#include <string>
#include <vector>

namespace Vestige
{

class PerformanceProfiler;

/// @brief CSV row category — maps to the `category` column string.
enum class ProfileCategory
{
    Frame,  ///< "frame"
    Gpu,    ///< "gpu"
    Cpu,    ///< "cpu"
    Mem,    ///< "mem"
};

/// @brief One already-reduced sample entry (carries no timing math).
struct ProfileSampleEntry
{
    ProfileCategory category = ProfileCategory::Frame;
    std::string name;    ///< Pass / scope name, or "total" / "gpu_mb".
    int depth = 0;       ///< CPU-scope nesting; 0 for gpu / frame / mem / totals.
    double value = 0.0;  ///< ms (frame/gpu/cpu) or MB (mem — the `ms` column).
};

/// @brief A single throttled sample: top-level time + fps + reduced entries.
struct ProfileSample
{
    double timeSec = 0.0;  ///< Seconds since the first sampled frame (the time_s column).
    double fps = 0.0;      ///< Emitted onto the frame,total row only.
    std::vector<ProfileSampleEntry> entries;
};

/// @brief Pure formatter — one CSV line per entry (no getters, no timing math).
///
/// Column order `time_s,category,name,depth,ms,fps`. `fps` is filled only on
/// the `frame,total` row; `mem` rows carry MB in the `ms` column. Unit-tested
/// headlessly (design §11); `ProfileLog::sample()` does the aggregation.
std::vector<std::string> formatSampleRows(const ProfileSample& sample);

/// @brief Appends throttled (~1 Hz) per-pass CPU/GPU/mem timings to a CSV file.
///
/// The engine calls `sample()` every frame after `PerformanceProfiler::endFrame()`;
/// the class accumulates and writes one averaged row-group per second.
class ProfileLog
{
public:
    ProfileLog() = default;
    ~ProfileLog();

    ProfileLog(const ProfileLog&) = delete;
    ProfileLog& operator=(const ProfileLog&) = delete;

    /// @brief Opens @p path for writing and emits the CSV header. Returns false
    ///        if the file can't be opened (logging stays off).
    bool open(const std::string& path);

    /// @brief Flushes any pending interval and closes the file. Warns with the
    ///        count when rows were lost.
    void close();

    /// @brief Whether the log file is open. A failed write loses that
    ///        interval's rows but leaves the file open for the next.
    bool isOpen() const { return m_file != nullptr; }

    /// @brief Accumulate this frame; write an averaged row-group once ~1 s has
    ///        elapsed. @p elapsedSec is cumulative seconds on any clock; the
    ///        first call's value is the origin of time_s, so start-up never
    ///        shifts the rows (each row is stamped at its interval's end).
    void sample(PerformanceProfiler& profiler, double elapsedSec);

private:
    /// @brief One interval accumulator, keyed by (category, name, depth).
    struct Accum
    {
        ProfileCategory category;
        std::string name;
        int depth;
        double sum;
        long count;
    };

    void addSample(ProfileCategory category, const std::string& name, int depth,
                   double value);
    void flush(double elapsedSec);

    /// @brief Appends @p rowCount whole rows, or none: what a failed write left
    ///        of them is cut off again. Warns at the first failure.
    void append(const std::string& rows, std::size_t rowCount);

    std::FILE* m_file = nullptr;   ///< Unbuffered, so a failure belongs to the rows just written.
    std::string m_path;
    long m_goodBytes = 0;          ///< Size of the file up to its last whole row.
    std::size_t m_lostRows = 0;    ///< Rows no write could put in the file.
    bool m_warnedOfFailure = false;
    std::vector<Accum> m_accum;  ///< Interval accumulators, in first-seen order.
    long m_frameCount = 0;         ///< Frames sampled this interval (pass averages).
    long m_intervalFrames = 0;     ///< Frames ending after the interval start (fps).
    double m_lastWriteSec = 0.0;   ///< elapsedSec of the last flush (interval start).
    double m_lastSampleSec = 0.0;  ///< elapsedSec of the last sample (final flush).
    double m_originSec = 0.0;      ///< elapsedSec of the first sample: time_s 0.
    bool m_started = false;        ///< False until the first sample sets origin.

    static constexpr double WRITE_INTERVAL_SEC = 1.0;
};

} // namespace Vestige
