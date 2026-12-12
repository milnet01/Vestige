// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

#include "core/job_system.h"

#include "core/logger.h"

#include <algorithm>
#include <atomic>
#include <cassert>
#include <exception>
#include <string>

#include "TaskScheduler.h"   // enkiTS (SYSTEM include; marked in engine/CMakeLists.txt)

namespace Vestige
{

namespace detail
{

/// One submitted job. enkiTS partitions [0, m_SetSize) across worker threads and
/// calls ExecuteRange once per partition with a half-open [start, end) range. A
/// single submit() sets m_SetSize=1 (one call); parallelFor sets it to `count`.
/// The shared_ptr owning this outlives execution: held by the JobHandle and by
/// JobSystem::m_inFlight until it completes.
class JobTask final : public enki::ITaskSet
{
public:
    JobTask(uint32_t setSize, std::function<void(uint32_t, uint32_t)> fn)
        : m_fn(std::move(fn))
    {
        m_SetSize = setSize;
    }

    void ExecuteRange(enki::TaskSetPartition range, uint32_t /*threadnum*/) override
    {
        if (!m_fn)
        {
            return;
        }
        // An exception leaving a worker thread would call std::terminate with
        // nothing logged (C-413): log it and mark the job failed instead.
        try
        {
            m_fn(range.start, range.end);
        }
        catch (const std::exception& e)
        {
            m_failed.store(true, std::memory_order_release);
            Logger::error(std::string("JobSystem: a job threw: ") + e.what());
        }
        catch (...)
        {
            m_failed.store(true, std::memory_order_release);
            Logger::error("JobSystem: a job threw a non-standard exception");
        }
    }

    bool hasFailed() const { return m_failed.load(std::memory_order_acquire); }

private:
    std::function<void(uint32_t, uint32_t)> m_fn;
    std::atomic<bool> m_failed{false};
};

/// Every frame job (submit, parallelFor) runs at the top priority; background
/// jobs at the lowest, which JobSystem::wait does not run.
constexpr enki::TaskPriority kFramePriority = enki::TASK_PRIORITY_HIGH;
constexpr enki::TaskPriority kBackgroundPriority = enki::TASK_PRIORITY_LOW;
static_assert(kBackgroundPriority > kFramePriority,
              "background work needs a priority below frame work");

}   // namespace detail

using detail::kBackgroundPriority;
using detail::kFramePriority;

bool JobHandle::isComplete() const
{
    // An empty handle has nothing pending → complete. Otherwise defer to
    // enkiTS's own lock-free acquire-load on the task's running count.
    return m_task == nullptr || m_task->GetIsComplete();
}

bool JobHandle::hasFailed() const
{
    return m_task != nullptr && m_task->hasFailed();
}

JobSystem::JobSystem(const JobSystemConfig& config)
    : m_mainThreadId(std::this_thread::get_id())
{
    int resolved = config.numWorkers;
    if (resolved < 0)
    {
        // Auto: leave one core for the OS + OpenAL's mixer thread. Clamp to >=1
        // so enkiTS never receives 0 (it rejects a zero-thread init).
        const int hw = static_cast<int>(std::thread::hardware_concurrency());
        resolved = std::max(1, hw - 1);
    }

    m_workerCount = resolved;
    m_maxBackgroundInFlight = std::max(1, resolved / 2);

    if (resolved > 0)
    {
        enki::TaskSchedulerConfig cfg;
        cfg.numTaskThreadsToCreate = static_cast<uint32_t>(resolved);
        m_scheduler = std::make_unique<enki::TaskScheduler>();
        m_scheduler->Initialize(cfg);
    }
    // resolved == 0 → wrapper-owned synchronous mode: m_scheduler stays null.
}

JobSystem::~JobSystem()
{
    // Retire every in-flight task before members are destroyed, so no worker is
    // still touching a JobTask when m_inFlight frees it. In synchronous mode
    // there is no scheduler and nothing was ever in flight.
    m_backgroundQueue.clear();
    if (m_scheduler)
    {
        m_scheduler->WaitforAllAndShutdown();
    }
}

JobHandle JobSystem::submit(std::function<void()> work)
{
    assertMainThread();

    if (isSynchronous())
    {
        // Run inline at submit; return an empty (already-complete) handle.
        if (work)
        {
            work();
        }
        return JobHandle();
    }

    // A single job is a size-1 parallel range whose callback ignores the range.
    return enqueue(1u, [w = std::move(work)](uint32_t, uint32_t)
                   {
                       if (w)
                       {
                           w();
                       }
                   });
}

void JobSystem::submitBackground(std::function<void()> work)
{
    assertMainThread();
    if (!work)
    {
        return;
    }
    if (isSynchronous())
    {
        work();
        return;
    }
    m_backgroundQueue.push_back(std::move(work));
    startBackgroundJobs();
}

void JobSystem::startBackgroundJobs()
{
    m_backgroundRunning.erase(
        std::remove_if(m_backgroundRunning.begin(), m_backgroundRunning.end(),
                       [](const std::shared_ptr<detail::JobTask>& t)
                       {
                           return t->GetIsComplete();
                       }),
        m_backgroundRunning.end());
    while (!m_backgroundQueue.empty()
           && m_backgroundRunning.size() < static_cast<std::size_t>(m_maxBackgroundInFlight))
    {
        std::function<void()> work = std::move(m_backgroundQueue.front());
        m_backgroundQueue.pop_front();
        JobHandle handle = enqueue(1u, [w = std::move(work)](uint32_t, uint32_t) { w(); },
                                   /*background=*/true);
        m_backgroundRunning.push_back(handle.m_task);
    }
}

JobHandle JobSystem::parallelFor(uint32_t count,
                                 std::function<void(uint32_t, uint32_t)> work)
{
    assertMainThread();

    if (count == 0u)
    {
        return JobHandle();   // nothing to iterate → already complete.
    }

    if (isSynchronous())
    {
        if (work)
        {
            work(0u, count);   // one inline range covering everything.
        }
        return JobHandle();
    }

    return enqueue(count, std::move(work));
}

JobHandle JobSystem::enqueue(uint32_t setSize,
                             std::function<void(uint32_t, uint32_t)> work,
                             bool background)
{
    reapCompleted();   // bound m_inFlight until S3's frame-top drain exists.

    auto task = std::make_shared<detail::JobTask>(setSize, std::move(work));
    task->m_Priority = background ? kBackgroundPriority : kFramePriority;
    {
        std::lock_guard<std::mutex> lock(m_inFlightMutex);
        m_inFlight.push_back(task);
    }
    m_scheduler->AddTaskSetToPipe(task.get());
    return JobHandle(task);
}

void JobSystem::wait(const JobHandle& handle)
{
    assertMainThread();

    // Empty handle (or synchronous mode) → nothing to wait on. The handle keeps
    // its task alive for the duration of the wait, so WaitforTask is safe even
    // if m_inFlight already reaped it.
    if (!handle.m_task || !m_scheduler)
    {
        return;
    }
    // Run only frame-priority work while waiting: enkiTS raises the limit to
    // the waited task's own priority, so waiting on a frame job never picks
    // up a background one.
    m_scheduler->WaitforTask(handle.m_task.get(), kFramePriority);
}

void JobSystem::runOnMainThread(std::function<void()> work)
{
    // Deliberately NOT assertMainThread() — this is the one worker-callable verb.
    if (!work)
    {
        return;
    }
    std::lock_guard<std::mutex> lock(m_mainQueueMutex);
    m_mainQueue.push_back(std::move(work));
}

void JobSystem::drainMainThreadQueue()
{
    assertMainThread();

    // Swap the queue out under the lock, then run the callbacks WITHOUT holding
    // it — a callback may post more main-thread work (that lands in the next
    // drain) and must not deadlock on the queue mutex.
    std::vector<std::function<void()>> local;
    {
        std::lock_guard<std::mutex> lock(m_mainQueueMutex);
        local.swap(m_mainQueue);
    }
    for (std::function<void()>& fn : local)   // FIFO — insertion order preserved.
    {
        if (fn)
        {
            fn();
        }
    }

    reapCompleted();   // frame-top reclamation of completed fire-and-forget tasks.
    if (m_scheduler)
    {
        startBackgroundJobs();
    }
}

void JobSystem::reapCompleted()
{
    std::lock_guard<std::mutex> lock(m_inFlightMutex);
    m_inFlight.erase(
        std::remove_if(m_inFlight.begin(), m_inFlight.end(),
                       [](const std::shared_ptr<detail::JobTask>& t)
                       {
                           return t->GetIsComplete();
                       }),
        m_inFlight.end());
}

void JobSystem::assertMainThread() const
{
#ifndef NDEBUG
    assert(std::this_thread::get_id() == m_mainThreadId &&
           "JobSystem method called off the main thread (v1 is main-thread-only)");
#else
    (void)m_mainThreadId;
#endif
}

}   // namespace Vestige
