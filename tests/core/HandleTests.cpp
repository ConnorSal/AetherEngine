#include <aether/core/Handle.h>
#include <aether/core/LinearAllocator.h>

#include <doctest/doctest.h>

#include <string>

using namespace aether;

namespace
{
using TestHandle = Handle<struct TestTag>;
}

TEST_SUITE("Handle")
{
    TEST_CASE("Default handles are null")
    {
        constexpr TestHandle handle;
        CHECK_FALSE(handle.IsValid());
        CHECK_FALSE(static_cast<bool>(handle));
    }

    TEST_CASE("Index and generation round-trip")
    {
        constexpr TestHandle handle = TestHandle::Make(1234, 7);
        CHECK(handle.IsValid());
        CHECK(handle.GetIndex() == 1234);
        CHECK(handle.GetGeneration() == 7);
        CHECK(TestHandle::Make(0, 0).IsValid()); // slot 0, generation 0 is still a valid handle
    }

    TEST_CASE("Pool hands out, looks up and frees values")
    {
        HandlePool<std::string, TestTag> pool;
        const TestHandle a = pool.Allocate("first");
        const TestHandle b = pool.Allocate("second");
        CHECK(pool.Count() == 2);
        REQUIRE(pool.Get(a) != nullptr);
        CHECK(*pool.Get(a) == "first");
        CHECK(*pool.Get(b) == "second");

        CHECK(pool.Free(a));
        CHECK_FALSE(pool.Free(a));
        CHECK(pool.Get(a) == nullptr);
        CHECK(pool.Count() == 1);
    }

    TEST_CASE("A recycled slot does not answer to a stale handle")
    {
        HandlePool<int, TestTag> pool;
        const TestHandle old = pool.Allocate(1);
        pool.Free(old);
        const TestHandle fresh = pool.Allocate(2);
        CHECK(fresh.GetIndex() == old.GetIndex());
        CHECK(fresh != old);
        CHECK(pool.Get(old) == nullptr);
        REQUIRE(pool.Get(fresh) != nullptr);
        CHECK(*pool.Get(fresh) == 2);
    }

    TEST_CASE("ForEach visits live entries only")
    {
        HandlePool<int, TestTag> pool;
        pool.Allocate(1);
        const TestHandle dead = pool.Allocate(2);
        pool.Allocate(3);
        pool.Free(dead);
        int sum = 0;
        pool.ForEach([&](TestHandle, int& value) { sum += value; });
        CHECK(sum == 4);
    }
}

TEST_SUITE("LinearAllocator")
{
    TEST_CASE("Allocations are aligned and do not overlap")
    {
        LinearAllocator arena(256);
        auto* a = static_cast<u8*>(arena.Allocate(10, 1));
        auto* b = static_cast<u8*>(arena.Allocate(16, 16));
        CHECK(reinterpret_cast<usize>(b) % 16 == 0);
        CHECK((b >= a + 10 || b + 16 <= a));
        CHECK(arena.GetBytesUsed() == 26);
    }

    TEST_CASE("Reset reuses blocks instead of allocating new ones")
    {
        LinearAllocator arena(128);
        for (int i = 0; i < 10; ++i)
        {
            arena.Allocate(100);
        }
        const usize blocks = arena.GetBlockCount();
        CHECK(blocks >= 5);
        arena.Reset();
        for (int i = 0; i < 10; ++i)
        {
            arena.Allocate(100);
        }
        CHECK(arena.GetBlockCount() == blocks);
    }

    TEST_CASE("Oversized requests get their own block")
    {
        LinearAllocator arena(64);
        void* big = arena.Allocate(1000);
        CHECK(big != nullptr);
        auto* value = arena.New<int>(42);
        CHECK(*value == 42);
    }
}
