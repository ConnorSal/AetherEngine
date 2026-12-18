#include <aether/core/Log.h>

#include <algorithm>
#include <atomic>
#include <mutex>
#include <vector>

namespace aether
{
namespace
{

struct LoggerState
{
    std::mutex mutex;
    std::vector<std::shared_ptr<ILogSink>> sinks;
#if defined(AE_BUILD_DEBUG)
    std::atomic<LogLevel> level{LogLevel::Trace};
#else
    std::atomic<LogLevel> level{LogLevel::Info};
#endif
};

LoggerState& State()
{
    // Leaked on purpose so logging keeps working while static objects are destroyed.
    static LoggerState* state = new LoggerState();
    return *state;
}

u32 CurrentThreadId()
{
    static std::atomic<u32> nextId{1};
    thread_local const u32 id = nextId.fetch_add(1, std::memory_order_relaxed);
    return id;
}

} // namespace

std::string_view ToString(LogLevel level)
{
    switch (level)
    {
    case LogLevel::Trace:
        return "Trace";
    case LogLevel::Debug:
        return "Debug";
    case LogLevel::Info:
        return "Info";
    case LogLevel::Warn:
        return "Warn";
    case LogLevel::Error:
        return "Error";
    case LogLevel::Fatal:
        return "Fatal";
    case LogLevel::Off:
        return "Off";
    }
    return "?";
}

namespace log
{

void SetLevel(LogLevel level)
{
    State().level.store(level, std::memory_order_relaxed);
}

LogLevel GetLevel()
{
    return State().level.load(std::memory_order_relaxed);
}

bool IsEnabled(LogLevel level)
{
    return level != LogLevel::Off && level >= GetLevel();
}

void AddSink(std::shared_ptr<ILogSink> sink)
{
    if (!sink)
    {
        return;
    }
    LoggerState& state = State();
    std::scoped_lock lock(state.mutex);
    state.sinks.push_back(std::move(sink));
}

void RemoveSink(const ILogSink* sink)
{
    LoggerState& state = State();
    std::scoped_lock lock(state.mutex);
    std::erase_if(state.sinks, [sink](const std::shared_ptr<ILogSink>& s) { return s.get() == sink; });
}

void RemoveAllSinks()
{
    LoggerState& state = State();
    std::scoped_lock lock(state.mutex);
    for (const auto& sink : state.sinks)
    {
        sink->Flush();
    }
    state.sinks.clear();
}

void Flush()
{
    LoggerState& state = State();
    std::scoped_lock lock(state.mutex);
    for (const auto& sink : state.sinks)
    {
        sink->Flush();
    }
}

void WriteRaw(LogLevel level, std::string_view category, std::string_view text,
              const std::source_location& location)
{
    if (!IsEnabled(level))
    {
        return;
    }

    LogMessage message;
    message.level = level;
    message.category = category;
    message.text = text;
    message.location = location;
    message.time = std::chrono::system_clock::now();
    message.threadId = CurrentThreadId();

    LoggerState& state = State();
    std::scoped_lock lock(state.mutex);
    for (const auto& sink : state.sinks)
    {
        sink->Write(message);
        if (level >= LogLevel::Error)
        {
            sink->Flush();
        }
    }
}

} // namespace log
} // namespace aether
