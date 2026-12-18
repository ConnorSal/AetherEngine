#include <aether/core/Base.h>
#include <aether/core/LogSinks.h>

#include <ctime>

#if defined(AE_PLATFORM_WINDOWS)
#    include <io.h>
#    include <Windows.h>
#    define AE_ISATTY(fd) _isatty(fd)
#    define AE_FILENO(f) _fileno(f)
#else
#    include <unistd.h>
#    define AE_ISATTY(fd) isatty(fd)
#    define AE_FILENO(f) fileno(f)
#endif

namespace aether
{
namespace
{

std::string_view LevelColor(LogLevel level)
{
    switch (level)
    {
    case LogLevel::Trace:
        return "\x1b[90m"; // grey
    case LogLevel::Debug:
        return "\x1b[36m"; // cyan
    case LogLevel::Info:
        return "\x1b[32m"; // green
    case LogLevel::Warn:
        return "\x1b[33m"; // yellow
    case LogLevel::Error:
        return "\x1b[31m"; // red
    case LogLevel::Fatal:
        return "\x1b[1;41m"; // bold, red background
    case LogLevel::Off:
        break;
    }
    return "";
}

constexpr std::string_view kColorReset = "\x1b[0m";

bool EnableVirtualTerminal(std::FILE* stream)
{
    if (!AE_ISATTY(AE_FILENO(stream)))
    {
        return false;
    }
#if defined(AE_PLATFORM_WINDOWS)
    HANDLE handle = GetStdHandle(stream == stderr ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);
    DWORD mode = 0;
    if (handle == INVALID_HANDLE_VALUE || !GetConsoleMode(handle, &mode))
    {
        return false;
    }
    return SetConsoleMode(handle, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING) != 0;
#else
    return true;
#endif
}

} // namespace

usize FormatLogLine(const LogMessage& message, char* buffer, usize bufferSize)
{
    if (bufferSize == 0)
    {
        return 0;
    }
    using namespace std::chrono;
    const auto sinceEpoch = message.time.time_since_epoch();
    const auto millis = duration_cast<milliseconds>(sinceEpoch).count() % 1000;
    const std::time_t seconds = system_clock::to_time_t(message.time);
    std::tm local{};
#if defined(AE_PLATFORM_WINDOWS)
    localtime_s(&local, &seconds);
#else
    localtime_r(&seconds, &local);
#endif
    const auto result = std::format_to_n(buffer, bufferSize - 1, "[{:02}:{:02}:{:02}.{:03}] [{:<5}] [{}] {}",
                                         local.tm_hour, local.tm_min, local.tm_sec, millis,
                                         ToString(message.level), message.category, message.text);
    const usize length = static_cast<usize>(result.out - buffer);
    buffer[length] = '\0';
    return length;
}

// ConsoleLogSink ----------------------------------------------------------------------------------------

ConsoleLogSink::ConsoleLogSink(bool useColor)
    : m_useColor(useColor && EnableVirtualTerminal(stdout) && EnableVirtualTerminal(stderr))
{
}

void ConsoleLogSink::Write(const LogMessage& message)
{
    char line[kMaxLogMessageLength + 128];
    const usize length = FormatLogLine(message, line, sizeof(line));
    std::FILE* stream = message.level >= LogLevel::Warn ? stderr : stdout;

    if (m_useColor)
    {
        const std::string_view color = LevelColor(message.level);
        std::fwrite(color.data(), 1, color.size(), stream);
        std::fwrite(line, 1, length, stream);
        std::fwrite(kColorReset.data(), 1, kColorReset.size(), stream);
    }
    else
    {
        std::fwrite(line, 1, length, stream);
    }
    std::fputc('\n', stream);

#if defined(AE_PLATFORM_WINDOWS)
    if (IsDebuggerPresent())
    {
        line[length] = '\n';
        line[length + 1] = '\0';
        OutputDebugStringA(line);
    }
#endif
}

void ConsoleLogSink::Flush()
{
    std::fflush(stdout);
    std::fflush(stderr);
}

// FileLogSink -------------------------------------------------------------------------------------------

FileLogSink::FileLogSink(const std::filesystem::path& path)
{
    std::error_code ec;
    if (path.has_parent_path())
    {
        std::filesystem::create_directories(path.parent_path(), ec);
    }
#if defined(AE_PLATFORM_WINDOWS)
    m_file = _wfopen(path.c_str(), L"wb");
#else
    m_file = std::fopen(path.c_str(), "wb");
#endif
}

FileLogSink::~FileLogSink()
{
    if (m_file)
    {
        std::fclose(m_file);
    }
}

void FileLogSink::Write(const LogMessage& message)
{
    if (!m_file)
    {
        return;
    }
    char line[kMaxLogMessageLength + 128];
    const usize length = FormatLogLine(message, line, sizeof(line));
    std::fwrite(line, 1, length, m_file);
    std::fputc('\n', m_file);
}

void FileLogSink::Flush()
{
    if (m_file)
    {
        std::fflush(m_file);
    }
}

// RingBufferLogSink -------------------------------------------------------------------------------------

RingBufferLogSink::RingBufferLogSink(usize capacity)
    : m_entries(capacity == 0 ? 1 : capacity)
{
}

void RingBufferLogSink::Write(const LogMessage& message)
{
    std::scoped_lock lock(m_mutex);
    Entry& entry = m_entries[m_next];
    entry.level = message.level;
    entry.category.assign(message.category);
    entry.text.assign(message.text);
    m_next = (m_next + 1) % m_entries.size();
    m_count = std::min(m_count + 1, m_entries.size());
    ++m_changes;
}

std::vector<RingBufferLogSink::Entry> RingBufferLogSink::Snapshot() const
{
    std::scoped_lock lock(m_mutex);
    std::vector<Entry> result;
    result.reserve(m_count);
    const usize start = (m_next + m_entries.size() - m_count) % m_entries.size();
    for (usize i = 0; i < m_count; ++i)
    {
        result.push_back(m_entries[(start + i) % m_entries.size()]);
    }
    return result;
}

void RingBufferLogSink::Clear()
{
    std::scoped_lock lock(m_mutex);
    m_next = 0;
    m_count = 0;
    ++m_changes;
}

u64 RingBufferLogSink::GetChangeCount() const
{
    std::scoped_lock lock(m_mutex);
    return m_changes;
}

} // namespace aether
