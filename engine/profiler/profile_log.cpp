// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file profile_log.cpp
/// @brief Throttled profiler → CSV logger (meadow design §8.1).

#include "profiler/profile_log.h"

#include "core/logger.h"
#include "profiler/performance_profiler.h"

#include <cstdio>

#ifdef _WIN32
#include <io.h>
#else
#include <unistd.h>
#endif

namespace Vestige
{

namespace
{

const std::string HEADER = "time_s,category,name,depth,ms,fps\n";

const char* categoryStr(ProfileCategory c)
{
    switch (c)
    {
        case ProfileCategory::Frame: return "frame";
        case ProfileCategory::Gpu:   return "gpu";
        case ProfileCategory::Cpu:   return "cpu";
        case ProfileCategory::Mem:   return "mem";
    }
    return "?";
}

/// @brief Cuts the open @p file to @p bytes and goes on writing there. By
///        handle, not by name: another file may have taken the name.
void cutOpenFile(std::FILE* file, long bytes)
{
    std::fseek(file, bytes, SEEK_SET);
#ifdef _WIN32
    const bool cut = _chsize_s(_fileno(file), bytes) == 0;
#else
    const bool cut = ::ftruncate(fileno(file), bytes) == 0;
#endif
    // Not every file can be cut (a device); nothing more can be done then.
    (void)cut;
}

/// @brief snprintf a double into a std::string at fixed precision (no locale
///        surprises, no stream setup).
std::string fixed(double v, int precision)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.*f", precision, v);
    return buf;
}

} // namespace

std::vector<std::string> formatSampleRows(const ProfileSample& sample)
{
    std::vector<std::string> rows;
    rows.reserve(sample.entries.size());

    const std::string timeCol = fixed(sample.timeSec, 2);

    for (const auto& e : sample.entries)
    {
        const bool isFrameTotal =
            e.category == ProfileCategory::Frame && e.name == "total";

        // The `ms` column holds MB (integer) for mem rows, milliseconds (3 dp)
        // otherwise — disambiguated by `category`, kept in one column so the
        // long format stays simple (§8.1).
        const std::string valCol =
            (e.category == ProfileCategory::Mem) ? fixed(e.value, 0)
                                                 : fixed(e.value, 3);

        // fps only on the frame,total row; blank elsewhere.
        const std::string fpsCol = isFrameTotal ? fixed(sample.fps, 1) : "";

        std::string row = timeCol;
        row += ',';
        row += categoryStr(e.category);
        row += ',';
        row += e.name;
        row += ',';
        row += std::to_string(e.depth);
        row += ',';
        row += valCol;
        row += ',';
        row += fpsCol;
        rows.push_back(std::move(row));
    }
    return rows;
}

ProfileLog::~ProfileLog()
{
    close();
}

bool ProfileLog::open(const std::string& path)
{
    if (m_file)
    {
        close();
    }
    m_file = std::fopen(path.c_str(), "wb");  // binary: m_goodBytes counts what is on the disk
    if (!m_file)
    {
        return false;
    }
    std::setvbuf(m_file, nullptr, _IONBF, 0);
    m_path = path;
    m_goodBytes = 0;
    m_lostRows = 0;
    m_warnedOfFailure = false;
    append({}, 0);  // the header

    m_accum.clear();
    m_frameCount = 0;
    m_intervalFrames = 0;
    m_lastWriteSec = 0.0;
    m_lastSampleSec = 0.0;
    m_originSec = 0.0;
    m_started = false;
    return true;
}

void ProfileLog::close()
{
    if (!m_file)
    {
        return;
    }
    // Don't lose the final partial (<1 s) interval on a short run. A run whose
    // only frame anchored the interval has no frame time to report.
    if (m_frameCount > 0 && m_intervalFrames > 0)
    {
        flush(m_lastSampleSec);
    }
    if (std::fclose(m_file) != 0)
    {
        Logger::warning("Profile log: closing the file failed; its last rows may be missing");
    }
    m_file = nullptr;
    if (m_lostRows > 0)
    {
        Logger::warning("Profile log: " + std::to_string(m_lostRows)
                        + " rows could not be written and are missing from " + m_path);
    }
}

void ProfileLog::append(const std::string& rows, std::size_t rowCount)
{
    // The header goes in front of whatever first reaches an empty file.
    const std::string text = m_goodBytes == 0 ? HEADER + rows : rows;
    if (std::fwrite(text.data(), 1, text.size(), m_file) == text.size())
    {
        m_goodBytes += static_cast<long>(text.size());
        return;
    }
    // A write can stop inside a row; a reader would trip over the piece.
    std::clearerr(m_file);
    cutOpenFile(m_file, m_goodBytes);
    m_lostRows += rowCount;
    if (!m_warnedOfFailure)
    {
        m_warnedOfFailure = true;
        Logger::warning("Profile log: writing failed; trying again at each interval");
    }
}

void ProfileLog::addSample(ProfileCategory category, const std::string& name,
                           int depth, double value)
{
    // Averages a name over its occurrences, where FrameLedgerLog::addToRows sums
    // them per frame: this log shows a typical timing, that one where each
    // frame's time went.
    //
    // Pass sets are tiny (GpuTimer's few passes + a handful of CPU scopes), so a linear
    // scan is cheaper than a map and preserves first-seen order → deterministic,
    // readable CSV rows.
    for (auto& a : m_accum)
    {
        if (a.category == category && a.depth == depth && a.name == name)
        {
            a.sum += value;
            ++a.count;
            return;
        }
    }
    m_accum.push_back({category, name, depth, value, 1});
}

void ProfileLog::sample(PerformanceProfiler& profiler, double elapsedSec)
{
    if (!m_file)
    {
        return;
    }
    if (!m_started)
    {
        m_lastWriteSec = elapsedSec;  // anchor the first interval to first sample
        // time_s counts from here: the first frame's elapsed time holds all
        // of start-up, which defeated fps_floor.py's warm-up (3D_E-0822).
        m_originSec = elapsedSec;
        m_started = true;
    }
    m_lastSampleSec = elapsedSec;

    // Frame total and fps count the frames that END inside the interval; the
    // first sample only anchors its start (3D_E-0800). The ms is this frame's
    // own time, not getAvgFrameTimeMs(), a rolling HISTORY_SIZE average that
    // smoothed a hitch away (3D_E-0786). (Profiler getters are float; widen
    // explicitly for the double accumulators.)
    if (elapsedSec > m_lastWriteSec)
    {
        addSample(ProfileCategory::Frame, "total", 0,
                  static_cast<double>(profiler.getFrameTimeMs()));
        ++m_intervalFrames;
    }

    // GPU — only once the triple-buffered timestamp queries are warm, and not
    // when the GPU was late and the sample was skipped (3D_E-0788).
    GpuTimer& gpu = profiler.getGpuTimer();
    if (gpu.hasResults() && gpu.hasFreshResults())
    {
        // total is the whole frame, as the performance panel shows it; the GPU
        // work outside every pass gets its own row (3D_E-0789). Without a frame
        // span (no timestamp queries) the passes' sum is all there is.
        if (gpu.hasFrameSpan())
        {
            addSample(ProfileCategory::Gpu, "total", 0, gpu.getFrameSpanMs());
            addSample(ProfileCategory::Gpu, "unattributed", 0, gpu.getUnattributedMs());
        }
        else
        {
            addSample(ProfileCategory::Gpu, "total", 0,
                      static_cast<double>(gpu.getTotalGpuTimeMs()));
        }
        for (const auto& p : gpu.getResults())
        {
            addSample(ProfileCategory::Gpu, p.name, 0,
                      static_cast<double>(p.timeMs));
        }
    }

    // CPU — hierarchical; scope duration is endMs − startMs (there is no single
    // ms field; §3.6), depth carried through so nesting stays visible.
    CpuProfiler& cpu = profiler.getCpuProfiler();
    addSample(ProfileCategory::Cpu, "total", 0,
              static_cast<double>(cpu.getTotalCpuTimeMs()));
    for (const auto& e : cpu.getLastFrame())
    {
        // FrameLedgerLog writes "unnamed" here: its format allows no '?' in a name.
        addSample(ProfileCategory::Cpu, e.name ? e.name : "?", e.depth,
                  static_cast<double>(e.endMs - e.startMs));
    }

    // Memory (MB): this process's VRAM, and no row when it can't be read
    // (3D_E-0820), since a zero would read as a real figure.
    const MemoryTracker& mem = profiler.getMemoryTracker();
    if (mem.hasGpuUsed())
    {
        addSample(ProfileCategory::Mem, "gpu_mb", 0, static_cast<double>(mem.getGpuUsedMB()));
    }

    ++m_frameCount;

    if (elapsedSec - m_lastWriteSec >= WRITE_INTERVAL_SEC)
    {
        flush(elapsedSec);
    }
}

void ProfileLog::flush(double elapsedSec)
{
    if (!m_file || m_frameCount == 0)
    {
        return;
    }

    ProfileSample s;
    s.timeSec = elapsedSec - m_originSec;
    // Frames over wall time, not a mean of per-frame FPS: a mean of rates lets
    // one long frame among fast ones read far above the real rate (3D_E-0800).
    const double spanSec = elapsedSec - m_lastWriteSec;
    s.fps = spanSec > 0.0 ? static_cast<double>(m_intervalFrames) / spanSec : 0.0;
    s.entries.reserve(m_accum.size());
    for (const auto& a : m_accum)
    {
        s.entries.push_back(
            {a.category, a.name, a.depth, a.sum / static_cast<double>(a.count)});
    }

    const std::vector<std::string> rows = formatSampleRows(s);
    std::string text;
    for (const std::string& row : rows)
    {
        text += row;
        text += '\n';
    }
    append(text, rows.size());

    m_accum.clear();
    m_frameCount = 0;
    m_intervalFrames = 0;
    m_lastWriteSec = elapsedSec;
}

} // namespace Vestige
