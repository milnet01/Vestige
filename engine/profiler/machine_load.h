// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/// @file machine_load.h
/// @brief How busy the machine was around a run, for the frame log's header
///        (3D_E-0968).
///
/// A timing taken while another program used the CPU or the GPU is not a fair
/// reading. frameledger's run-file format (FLED-0001 § 4.2) has header fields
/// for that: `load`, `gpu_busy_pct` and `gpu_clock_mhz`. On Linux this reads
/// them from the kernel's text files. On Windows it reads the CPU's times and
/// the "GPU Engine" performance counter (3D_E-0971); the clock has no general
/// source there. Elsewhere, and for whatever cannot be read, the value stays
/// unknown and the header leaves the field out.
///
/// CPU / GPU placement: CPU file reads on a sampler thread; nothing on the GPU.
#pragma once

#include "profiler/drm_fdinfo.h"

#include <condition_variable>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace Vestige
{

/// @brief The header's load figures. A negative value means unknown.
struct MachineLoad
{
    /// CPU load as a share of the machine: 0 idle, 1 every logical CPU busy.
    /// On Linux start and end are the one-minute load average, so they may
    /// exceed 1. On Windows they are the busy share over half a second.
    double loadStart = -1.0;
    double loadEnd = -1.0;
    /// Highest CPU share OTHER programs used in any one-second sample, 0 to 1.
    double loadPeak = -1.0;

    double gpuBusyStart = -1.0;  ///< Percent, whole GPU, before the engine starts.
    double gpuBusyEnd = -1.0;    ///< Percent, whole GPU, after the last frame.
    /// Highest GPU-busy percent OTHER programs used in any one-second sample.
    double gpuBusyPeak = -1.0;

    double gpuClockStartMhz = -1.0;
    double gpuClockEndMhz = -1.0;
};

/// @brief Machine-wide CPU time. On Linux, `/proc/stat`'s first line in clock
///        ticks; on Windows, GetSystemTimes in 100 ns ticks. Only the ratio of
///        two differences means anything, never a raw figure.
struct CpuTicks
{
    unsigned long long total = 0;
    unsigned long long busy = 0;  ///< Total less idle, and less iowait on Linux (Windows has none).
};

// --- Parsers of the kernel's text files. Pure, so tests need no machine. ---

/// @brief `/proc/loadavg`'s one-minute average over @p logicalCpus.
///        Negative when the text or the CPU count is unusable.
double parseLoadAverageShare(const std::string& loadavg, unsigned logicalCpus);

/// @brief The `cpu ` line of `/proc/stat`. False when it is missing or short.
bool parseProcStatCpu(const std::string& stat, CpuTicks& out);

/// @brief utime + stime of `/proc/self/stat`: this process's CPU time in ticks.
///        Reads from the last `)`, since the program name may hold spaces.
bool parseSelfStatTicks(const std::string& selfStat, unsigned long long& ticks);

/// @brief The starred line of amdgpu's `pp_dpm_sclk`, in MHz. Negative if none.
double parseGpuClockMhz(const std::string& ppDpmSclk);

/// @brief amdgpu's `gpu_busy_percent`. Negative unless it is 0 to 100.
double parseGpuBusyPercent(const std::string& text);

/// @brief The graphics-engine time @p clients spent on the card @p pdev, in
///        nanoseconds. Graphics alone, because that is the engine amdgpu's
///        `gpu_busy_percent` measures: adding copy or video time would hide
///        other programs' work. Empty when no client there reports engine
///        time: then our own work cannot be left out, and the format says to
///        give no peak.
std::optional<unsigned long long> ownGfxNs(const std::vector<DrmClient>& clients,
                                           const std::string& pdev);

/// @brief One graphics card that reports a busy percent (amdgpu's sysfs files).
struct DrmCard
{
    std::string devicePath;  ///< e.g. `/sys/class/drm/card1/device`.
    std::string pdev;        ///< Its PCI address, e.g. `0000:30:00.0`.
};

/// @brief Every card under @p drmRoot (normally `/sys/class/drm`) whose
///        `device` folder holds `gpu_busy_percent`, once per card, by path.
std::vector<DrmCard> listGpuBusyCards(const std::string& drmRoot);

/// @brief The `devicePath` of the card in @p cards that this process renders
///        on (renderingCard()). Empty when that is unknown or not in @p cards.
std::string renderingCardPath(const std::vector<DrmCard>& cards,
                              const std::vector<DrmClient>& ownClients,
                              const std::string& glDriver);

/// @brief The share of the machine's CPU time that programs other than this
///        one used between two readings, clamped to 0..1. Negative when no
///        time passed.
double otherCpuShare(const CpuTicks& before, const CpuTicks& after,
                     unsigned long long ownTicksBefore, unsigned long long ownTicksAfter);

/// @brief Whole-GPU busy percent less this process's own share of the window,
///        clamped to 0..100. Negative when the window is empty or the
///        whole-GPU figure is unknown.
double otherGpuBusyPercent(double wholeBusyPercent, unsigned long long ownEngineNs,
                           unsigned long long windowNs);

/// @brief One sample window of the GPU peak: averages the whole-GPU readings and
///        leaves out this process's own graphics time over the same span.
class OtherGpuWindow
{
public:
    /// @brief Opens a window at @p nowNs, when own graphics time read @p ownNs.
    void start(unsigned long long ownNs, unsigned long long nowNs);

    /// @brief Adds a whole-GPU busy percent; a negative (failed) one is left out.
    void addBusyReading(double percent);

    /// @brief What OTHER programs used since the window opened, in percent, and
    ///        opens the next window. Negative when own time could not be read or
    ///        there is no busy reading: the window then stays open, so the next
    ///        close still compares one span of time with itself.
    double close(std::optional<unsigned long long> ownNs, unsigned long long nowNs);

private:
    unsigned long long m_ownNs = 0;
    unsigned long long m_startNs = 0;
    double m_busySum = 0.0;
    int m_busyReadings = 0;
};

/// @brief One row of Windows' "GPU Engine" performance counter: how busy one
///        process kept one engine of one graphics card.
struct GpuEngineUse
{
    unsigned long pid = 0;
    std::string engine;    ///< The card and engine, e.g. `luid_0x0_0x8CEE_phys_0_eng_0_engtype_3D`.
    double percent = 0.0;  ///< Utilization Percentage.
};

/// @brief Splits a "GPU Engine" instance name,
///        `pid_<n>_luid_..._phys_<n>_eng_<n>_engtype_<name>`, into its process
///        id and the rest. False for a name of any other shape.
bool parseGpuEngineInstance(const std::string& instance, unsigned long& pid,
                            std::string& engine);

/// @brief The busiest engine's percent, summing each engine over processes:
///        the figure Task Manager shows for a card. Rows of @p skipPid are
///        left out (0 skips none), which gives what OTHER programs used.
///        Clamped to 0..100; negative when there is no row at all.
double busiestGpuEnginePercent(const std::vector<GpuEngineUse>& rows, unsigned long skipPid);

/// @brief Takes the readings around one run.
///
/// `start()` before the engine loads anything, `beginRun()` when frames start,
/// `finish()` after the last frame and before the GPU is released. The peaks
/// come from a thread of its own, so the frame loop reads no files.
class MachineLoadSampler
{
public:
    MachineLoadSampler() = default;
    ~MachineLoadSampler();

    MachineLoadSampler(const MachineLoadSampler&) = delete;
    MachineLoadSampler& operator=(const MachineLoadSampler&) = delete;

    /// @brief Reads the start values, for every card on Linux, since the
    ///        window does not exist yet. Blocks for about half a second: on
    ///        Linux one GPU busy reading jumps, so this keeps the highest of a
    ///        few; on Windows the figures are rates over that window.
    void start();

    /// @brief Picks the card the engine renders on, which needs the GL context,
    ///        and starts the thread that samples the peaks. With no card
    ///        matched, the GPU figures stay unknown.
    /// @param glDriver OpenGL's vendor and renderer (used on Linux).
    void beginRun(const std::string& glDriver);

    /// @brief Stops the thread, reads the end values and returns everything.
    ///        Safe to call twice; the second call returns the same figures.
    ///        On Windows the end values take half a second to measure.
    MachineLoad finish();

    bool isSampling() const { return m_thread.joinable(); }

private:
    void samplePeaks();

    /// A card's start readings, taken before the engine knows which card it uses.
    struct CardStart
    {
        DrmCard card;
        double busy = -1.0;
        double clockMhz = -1.0;
    };

    MachineLoad m_load;  ///< The thread writes the peaks; read after the join.
    std::vector<CardStart> m_cardStarts;  ///< Every card, from `start()`.
    std::string m_gpuDevicePath;  ///< The rendering card's, from `beginRun()`; or empty.
    std::string m_gpuPdev;        ///< That card's PCI address.
    std::thread m_thread;
    std::mutex m_mutex;
    std::condition_variable m_wake;
    bool m_stop = false;
    bool m_finished = false;
};

} // namespace Vestige
