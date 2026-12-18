#include <aether/platform/Clock.h>

#include <doctest/doctest.h>

using namespace aether;

TEST_SUITE("Clock")
{
    TEST_CASE("Clock measures elapsed time and restarts")
    {
        Clock clock;
        SleepForMilliseconds(20);
        const f64 elapsed = clock.Restart();
        CHECK(elapsed >= 0.015);
        CHECK(elapsed < 2.0);
        CHECK(clock.ElapsedSeconds() < elapsed);
    }
}
