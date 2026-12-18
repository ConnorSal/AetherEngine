#pragma once

#include <aether/core/Types.h>

#include <chrono>
#include <format>
#include <memory>
#include <source_location>
#include <string_view>

// Thread-safe logging.
//
//   AE_LOG_INFO("Renderer", "Created swap chain {}x{}", width, height);
//
// Messages are formatted with std::format into a fixed stack buffer, so a log call does not allocate.
// Messages longer than kMaxLogMessageLength are truncated. Sinks receive a LogMessage whose string views
// are only valid during the call. Trace and Debug calls compile away when AE_LOG_COMPILE_LEVEL is above them.

namespace aether
{

enum class LogLevel : u8
{
    Trace = 0,
    Debug = 1,
    Info = 2,
    Warn = 3,
    Error = 4,
    Fatal = 5,
    Off = 6,
};

std::string_view ToString(LogLevel level);

inline constexpr usize kMaxLogMessageLength = 2048;

struct LogMessage
{
    LogLevel level = LogLevel::Info;
    std::string_view category;
    std::string_view text;
    std::source_location location;
    std::chrono::system_clock::time_point time;
    u32 threadId = 0;
};

class ILogSink
{
public:
    virtual ~ILogSink() = default;
    // Called with the logger's lock held: sinks never run concurrently with each other.
    virtual void Write(const LogMessage& message) = 0;
    virtual void Flush() {}
};

namespace log
{

// Messages below this level are dropped at run time. Default: Trace in Debug, Info otherwise.
void SetLevel(LogLevel level);
LogLevel GetLevel();
bool IsEnabled(LogLevel level);

void AddSink(std::shared_ptr<ILogSink> sink);
void RemoveSink(const ILogSink* sink);
void RemoveAllSinks();
void Flush();

// Sends an already formatted message to every sink.
void WriteRaw(LogLevel level, std::string_view category, std::string_view text,
              const std::source_location& location);

template<typename... Args>
void Write(LogLevel level, std::string_view category, const std::source_location& location,
           std::format_string<Args...> fmt, Args&&... args)
{
    if (!IsEnabled(level))
    {
        return;
    }
    char buffer[kMaxLogMessageLength];
    const auto result = std::format_to_n(buffer, sizeof(buffer), fmt, std::forward<Args>(args)...);
    const usize length = static_cast<usize>(result.out - buffer);
    WriteRaw(level, category, std::string_view(buffer, length), location);
}

} // namespace log
} // namespace aether

#ifndef AE_LOG_COMPILE_LEVEL
#    define AE_LOG_COMPILE_LEVEL 0
#endif

#define AE_LOG(level, category, ...)                                                                         \
    ::aether::log::Write(level, category, std::source_location::current(), __VA_ARGS__)

// A compiled-out log call keeps its arguments in an unevaluated sizeof so they still count as used.
#define AE_LOG_DISABLED(category, ...) ((void)sizeof(category), (void)sizeof(::std::format(__VA_ARGS__)))

#if AE_LOG_COMPILE_LEVEL <= 0
#    define AE_LOG_TRACE(category, ...) AE_LOG(::aether::LogLevel::Trace, category, __VA_ARGS__)
#else
#    define AE_LOG_TRACE(category, ...) AE_LOG_DISABLED(category, __VA_ARGS__)
#endif

#if AE_LOG_COMPILE_LEVEL <= 1
#    define AE_LOG_DEBUG(category, ...) AE_LOG(::aether::LogLevel::Debug, category, __VA_ARGS__)
#else
#    define AE_LOG_DEBUG(category, ...) AE_LOG_DISABLED(category, __VA_ARGS__)
#endif

#define AE_LOG_INFO(category, ...) AE_LOG(::aether::LogLevel::Info, category, __VA_ARGS__)
#define AE_LOG_WARN(category, ...) AE_LOG(::aether::LogLevel::Warn, category, __VA_ARGS__)
#define AE_LOG_ERROR(category, ...) AE_LOG(::aether::LogLevel::Error, category, __VA_ARGS__)
#define AE_LOG_FATAL(category, ...) AE_LOG(::aether::LogLevel::Fatal, category, __VA_ARGS__)
