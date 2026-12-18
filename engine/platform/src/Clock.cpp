#include <aether/platform/Clock.h>

#include <thread>

namespace aether
{

f64 Clock::Restart()
{
    const TimePoint now = Now();
    const f64 elapsed = SecondsBetween(m_start, now);
    m_start = now;
    return elapsed;
}

void SleepForMilliseconds(u32 milliseconds)
{
    std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
}

} // namespace aether
