#include <aether/jobs/JobSystem.h>

#include <doctest/doctest.h>

#include <atomic>
#include <mutex>
#include <vector>

using namespace aether;

TEST_SUITE("Jobs")
{
    TEST_CASE("Scheduled jobs run, and Wait returns once they are done")
    {
        jobs::JobSystem jobs(3);
        CHECK(jobs.GetWorkerCount() == 3);
        std::atomic<int> count{0};
        std::vector<jobs::JobHandle> handles;
        for (int i = 0; i < 100; ++i)
        {
            handles.push_back(jobs.Schedule([&] { ++count; }));
        }
        for (const jobs::JobHandle& handle : handles)
        {
            jobs.Wait(handle);
            CHECK(handle.IsDone());
        }
        CHECK(count == 100);
        CHECK(jobs::JobHandle().IsDone()); // a null handle counts as finished
    }

    TEST_CASE("A job starts only after its dependencies (a task graph)")
    {
        jobs::JobSystem jobs(4);
        std::mutex mutex;
        std::vector<char> order;
        const auto record = [&](char name)
        {
            std::lock_guard lock(mutex);
            order.push_back(name);
        };
        const jobs::JobHandle a = jobs.Schedule([&] { record('a'); });
        const jobs::JobHandle b = jobs.Schedule([&] { record('b'); }, {a});
        const jobs::JobHandle c = jobs.Schedule([&] { record('c'); }, {a});
        const jobs::JobHandle d = jobs.Schedule([&] { record('d'); }, {b, c});
        jobs.Wait(d);
        REQUIRE(order.size() == 4);
        CHECK(order.front() == 'a');
        CHECK(order.back() == 'd');
        // A dependency that already finished does not hold a new job back.
        const jobs::JobHandle e = jobs.Schedule([&] { record('e'); }, {a, d});
        jobs.Wait(e);
        CHECK(order.back() == 'e');
    }

    TEST_CASE("Jobs can wait on other jobs without deadlocking a single worker")
    {
        jobs::JobSystem jobs(1);
        std::atomic<int> inner{0};
        const jobs::JobHandle outer = jobs.Schedule(
            [&]
            {
                // The only worker waits here; Wait runs the queued jobs itself.
                std::vector<jobs::JobHandle> children;
                for (int i = 0; i < 10; ++i)
                {
                    children.push_back(jobs.Schedule([&] { ++inner; }));
                }
                for (const jobs::JobHandle& child : children)
                {
                    jobs.Wait(child);
                }
            });
        jobs.Wait(outer);
        CHECK(inner == 10);
    }

    TEST_CASE("ParallelFor covers every index exactly once, also from inside a job")
    {
        jobs::JobSystem jobs(3);
        std::vector<std::atomic<int>> hits(1000);
        jobs.ParallelFor(1000, 7,
                         [&](u32 begin, u32 end)
                         {
                             for (u32 i = begin; i < end; ++i)
                             {
                                 ++hits[i];
                             }
                         });
        bool allOnce = true;
        for (const auto& hit : hits)
        {
            allOnce = allOnce && hit == 1;
        }
        CHECK(allOnce);

        std::atomic<u32> sum{0};
        const jobs::JobHandle job = jobs.Schedule(
            [&]
            {
                jobs.ParallelFor(100, 10,
                                 [&](u32 begin, u32 end)
                                 {
                                     for (u32 i = begin; i < end; ++i)
                                     {
                                         sum += i;
                                     }
                                 });
            });
        jobs.Wait(job);
        CHECK(sum == 4950u);
        jobs.ParallelFor(0, 4, [](u32, u32) { FAIL("no items: never called"); });
    }

    TEST_CASE("WaitAll finishes the queue; the destructor finishes queued jobs")
    {
        std::atomic<int> count{0};
        {
            jobs::JobSystem jobs(2);
            for (int i = 0; i < 50; ++i)
            {
                jobs.Schedule([&] { ++count; });
            }
            jobs.WaitAll();
            CHECK(count == 50);
            for (int i = 0; i < 50; ++i)
            {
                jobs.Schedule([&] { ++count; });
            }
        }
        CHECK(count == 100);
    }
}
