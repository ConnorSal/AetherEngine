#pragma once

#include <aether/core/Types.h>

#include <chrono>

namespace aether
{

// Monotonic high-resolution clock (QueryPerformanceCounter on Windows).
class Clock
{
public:
    using TimePoint = std::chrono::steady_clock::time_point;

    Clock() { Reset(); }

    void Reset() { m_start = Now(); }

    // Seconds since construction or the last Reset().
    f64 ElapsedSeconds() const { return SecondsBetween(m_start, Now()); }

    // Returns the seconds since the last Reset() and resets the clock.
    f64 Restart();

    static TimePoint Now() { return std::chrono::steady_clock::now(); }
    static f64 SecondsBetween(TimePoint a, TimePoint b) { return std::chrono::duration<f64>(b - a).count(); }

private:
    TimePoint m_start;
};

// Sleeps the current thread. Short sleeps are approximate.
void SleepForMilliseconds(u32 milliseconds);

} // namespace aether
