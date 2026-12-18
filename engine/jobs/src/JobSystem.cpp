#include <aether/jobs/JobSystem.h>

#include <algorithm>
#include <atomic>

namespace aether::jobs
{

namespace detail
{
struct JobState
{
    std::function<void()> job;
    u32 unfinishedDependencies = 0;                    // guarded by JobSystem::m_mutex
    std::vector<std::shared_ptr<JobState>> dependents; // guarded by JobSystem::m_mutex
    std::atomic<bool> done{false};
};
} // namespace detail

bool JobHandle::IsDone() const
{
    return !m_state || m_state->done.load(std::memory_order_acquire);
}

JobSystem::JobSystem(u32 workerCount, std::string_view /*name*/)
{
    if (workerCount == 0)
    {
        const u32 hardware = std::thread::hardware_concurrency();
        workerCount = hardware > 1 ? hardware - 1 : 1;
    }
    m_workers.reserve(workerCount);
    for (u32 i = 0; i < workerCount; ++i)
    {
        m_workers.emplace_back([this] { WorkerLoop(); });
    }
}

JobSystem::~JobSystem()
{
    WaitAll();
    {
        std::lock_guard lock(m_mutex);
        m_stopping = true;
    }
    m_wake.notify_all();
    for (std::thread& worker : m_workers)
    {
        worker.join();
    }
}

JobSystem& JobSystem::Default()
{
    static JobSystem system(0, "DefaultJobs");
    return system;
}

JobHandle JobSystem::Schedule(std::function<void()> job, std::span<const JobHandle> dependencies)
{
    auto state = std::make_shared<detail::JobState>();
    state->job = std::move(job);
    {
        std::lock_guard lock(m_mutex);
        ++m_pending;
        for (const JobHandle& dependency : dependencies)
        {
            // A dependency that finished already (or a null handle) does not hold the job back.
            if (dependency.m_state && !dependency.m_state->done.load(std::memory_order_acquire))
            {
                dependency.m_state->dependents.push_back(state);
                ++state->unfinishedDependencies;
            }
        }
        if (state->unfinishedDependencies == 0)
        {
            m_ready.push_back(state);
        }
    }
    m_wake.notify_one();
    return JobHandle(std::move(state));
}

bool JobSystem::RunOne(std::unique_lock<std::mutex>& lock)
{
    if (m_ready.empty())
    {
        return false;
    }
    std::shared_ptr<detail::JobState> state = std::move(m_ready.front());
    m_ready.pop_front();
    lock.unlock();
    if (state->job)
    {
        state->job();
        state->job = nullptr; // release captures now, not when the last handle goes
    }
    Finish(state);
    lock.lock();
    return true;
}

void JobSystem::Finish(const std::shared_ptr<detail::JobState>& state)
{
    {
        std::lock_guard lock(m_mutex);
        state->done.store(true, std::memory_order_release);
        for (std::shared_ptr<detail::JobState>& dependent : state->dependents)
        {
            if (--dependent->unfinishedDependencies == 0)
            {
                m_ready.push_back(std::move(dependent));
            }
        }
        state->dependents.clear();
        --m_pending;
    }
    // Wakes workers for the jobs that became ready and every thread waiting in Wait().
    m_wake.notify_all();
}

void JobSystem::WorkerLoop()
{
    std::unique_lock lock(m_mutex);
    while (true)
    {
        if (RunOne(lock))
        {
            continue;
        }
        if (m_stopping)
        {
            return;
        }
        m_wake.wait(lock);
    }
}

void JobSystem::Wait(const JobHandle& job)
{
    if (job.IsDone())
    {
        return;
    }
    std::unique_lock lock(m_mutex);
    while (!job.IsDone())
    {
        if (!RunOne(lock))
        {
            m_wake.wait(lock, [&] { return job.IsDone() || !m_ready.empty(); });
        }
    }
}

void JobSystem::WaitAll()
{
    std::unique_lock lock(m_mutex);
    while (m_pending != 0)
    {
        if (!RunOne(lock))
        {
            m_wake.wait(lock, [&] { return m_pending == 0 || !m_ready.empty(); });
        }
    }
}

void JobSystem::ParallelFor(u32 count, u32 batchSize, const std::function<void(u32 begin, u32 end)>& fn)
{
    if (count == 0)
    {
        return;
    }
    batchSize = std::max(batchSize, 1u);
    const u32 batches = (count + batchSize - 1) / batchSize;
    if (batches == 1)
    {
        fn(0, count);
        return;
    }

    // Helpers and the caller take batches from one counter until none are left, so a slow batch never holds
    // up the others and nothing is allocated per batch.
    std::atomic<u32> next{0};
    const auto work = [&]
    {
        while (true)
        {
            const u32 batch = next.fetch_add(1, std::memory_order_relaxed);
            if (batch >= batches)
            {
                return;
            }
            const u32 begin = batch * batchSize;
            fn(begin, std::min(begin + batchSize, count));
        }
    };
    const u32 helperCount = std::min(batches - 1, GetWorkerCount());
    std::vector<JobHandle> helpers;
    helpers.reserve(helperCount);
    for (u32 i = 0; i < helperCount; ++i)
    {
        helpers.push_back(Schedule(work));
    }
    work();
    for (const JobHandle& helper : helpers)
    {
        Wait(helper);
    }
}

} // namespace aether::jobs
