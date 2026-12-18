#pragma once

#include <aether/core/Log.h>

#include <cstdio>
#include <filesystem>
#include <mutex>
#include <string>
#include <vector>

namespace aether
{

// Writes "[12:34:56.789] [Info ] [Category] text" lines to stdout (stderr for Warn and above),
// coloured when the console supports it. On Windows it also sends each line to the debugger output.
class ConsoleLogSink final : public ILogSink
{
public:
    explicit ConsoleLogSink(bool useColor = true);
    void Write(const LogMessage& message) override;
    void Flush() override;

private:
    bool m_useColor;
};

// Appends lines to a file, truncating it when the sink is created.
class FileLogSink final : public ILogSink
{
public:
    explicit FileLogSink(const std::filesystem::path& path);
    ~FileLogSink() override;
    FileLogSink(const FileLogSink&) = delete;
    FileLogSink& operator=(const FileLogSink&) = delete;

    bool IsOpen() const { return m_file != nullptr; }
    void Write(const LogMessage& message) override;
    void Flush() override;

private:
    std::FILE* m_file = nullptr;
};

// Keeps the most recent messages in memory. The editor console and the tests read from it.
class RingBufferLogSink final : public ILogSink
{
public:
    struct Entry
    {
        LogLevel level;
        std::string category;
        std::string text;
    };

    explicit RingBufferLogSink(usize capacity = 1024);
    void Write(const LogMessage& message) override;

    // Copies the entries, oldest first. Safe to call from any thread.
    std::vector<Entry> Snapshot() const;
    void Clear();
    // Goes up by one for every message written and on Clear(), so readers can tell when to take a new
    // snapshot.
    u64 GetChangeCount() const;

private:
    mutable std::mutex m_mutex;
    std::vector<Entry> m_entries;
    usize m_next = 0;
    usize m_count = 0;
    u64 m_changes = 0;
};

// Formats a message the way the console and file sinks do, without colour. Returns the length written.
usize FormatLogLine(const LogMessage& message, char* buffer, usize bufferSize);

} // namespace aether
