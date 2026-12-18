#pragma once

#include <aether/core/Base.h>
#include <aether/core/Types.h>

#include <condition_variable>
#include <deque>
#include <functional>
#include <initializer_list>
#include <memory>
#include <mutex>
#include <span>
#include <string_view>
#include <thread>
#include <vector>

// The job system (spec: a worker pool plus a task graph).
//
// Jobs are functions that run on worker threads. A job can depend on other jobs; it starts once all of them
// have finished, so a set of jobs forms a task graph. Waiting on a job from any thread helps: the waiting
// thread runs queued jobs until the one it waits for is done, so jobs may wait on other jobs without
// deadlocking the pool.
//
//   jobs::JobSystem jobs;                              // one worker per core, minus the main thread
//   jobs::JobHandle load = jobs.Schedule([] { ... });
//   jobs::JobHandle use = jobs.Schedule([] { ... }, {load}); // runs after `load`
//   jobs.Wait(use);
//   jobs.ParallelFor(rows, 16, [&](u32 begin, u32 end) { ... }); // blocks; the caller helps
//
// Scheduling allocates (a small shared state per job); it is meant for coarse work such as asset imports and
// per-frame system updates, not for millions of tiny tasks.
namespace aether::jobs
{

namespace detail
{
struct JobState;
}

// Refers to a scheduled job. Copyable; a default-constructed handle counts as finished.
class JobHandle
{
public:
    JobHandle() = default;
    bool IsValid() const { return m_state != nullptr; }
    bool IsDone() const;

private:
    friend class JobSystem;
    explicit JobHandle(std::shared_ptr<detail::JobState> state)
        : m_state(std::move(state))
    {
    }
    std::shared_ptr<detail::JobState> m_state;
};

class JobSystem
{
public:
    // `workerCount` 0: one worker per hardware thread minus one (at least one).
    explicit JobSystem(u32 workerCount = 0, std::string_view name = "Jobs");
    // Finishes every queued job, then stops the workers.
    ~JobSystem();
    AE_NON_COPYABLE(JobSystem);

    // Queues `job`. It runs on a worker once every job in `dependencies` has finished.
    JobHandle Schedule(std::function<void()> job, std::span<const JobHandle> dependencies = {});
    JobHandle Schedule(std::function<void()> job, std::initializer_list<JobHandle> dependencies)
    {
        return Schedule(std::move(job),
                        std::span<const JobHandle>(dependencies.begin(), dependencies.size()));
    }

    // Blocks until `job` is done, running other queued jobs meanwhile.
    void Wait(const JobHandle& job);
    // Blocks until the queue is empty and no job is running.
    void WaitAll();

    // Calls fn(begin, end) for consecutive ranges of at most `batchSize` items covering [0, count), spread
    // over the workers and the calling thread. Returns when every range is done.
    void ParallelFor(u32 count, u32 batchSize, const std::function<void(u32 begin, u32 end)>& fn);

    u32 GetWorkerCount() const { return static_cast<u32>(m_workers.size()); }

    // A job system shared by code that has no other one handy (tools, tests). Created on first use.
    static JobSystem& Default();

private:
    void WorkerLoop();
    // Runs one queued job if there is one; `lock` holds m_mutex and is held again on return.
    bool RunOne(std::unique_lock<std::mutex>& lock);
    void Finish(const std::shared_ptr<detail::JobState>& state);

    std::mutex m_mutex;
    std::condition_variable m_wake; // new work, or a job finished
    std::deque<std::shared_ptr<detail::JobState>> m_ready;
    u32 m_pending = 0; // scheduled and not finished
    bool m_stopping = false;
    std::vector<std::thread> m_workers;
};

} // namespace aether::jobs
