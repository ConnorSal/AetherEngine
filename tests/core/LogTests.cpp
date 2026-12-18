#include <aether/core/Log.h>
#include <aether/core/LogSinks.h>

#include <doctest/doctest.h>

#include <string>
#include <thread>
#include <vector>

using namespace aether;

namespace
{

// Installs a ring buffer sink and a log level for the duration of a test.
struct ScopedCapture
{
    explicit ScopedCapture(LogLevel level, usize capacity = 64)
        : sink(std::make_shared<RingBufferLogSink>(capacity))
        , previousLevel(log::GetLevel())
    {
        log::SetLevel(level);
        log::AddSink(sink);
    }
    ~ScopedCapture()
    {
        log::RemoveSink(sink.get());
        log::SetLevel(previousLevel);
    }

    std::shared_ptr<RingBufferLogSink> sink;
    LogLevel previousLevel;
};

} // namespace

TEST_SUITE("Log")
{
    TEST_CASE("Messages are formatted and routed to sinks")
    {
        ScopedCapture capture(LogLevel::Trace);
        AE_LOG_INFO("Test", "value={} name={}", 42, "aether");

        const auto entries = capture.sink->Snapshot();
        REQUIRE(entries.size() == 1);
        CHECK(entries[0].level == LogLevel::Info);
        CHECK(entries[0].category == "Test");
        CHECK(entries[0].text == "value=42 name=aether");
    }

    TEST_CASE("Runtime level filters messages")
    {
        ScopedCapture capture(LogLevel::Warn);
        AE_LOG_INFO("Test", "dropped");
        AE_LOG_WARN("Test", "kept");
        AE_LOG_ERROR("Test", "kept too");

        const auto entries = capture.sink->Snapshot();
        REQUIRE(entries.size() == 2);
        CHECK(entries[0].text == "kept");
        CHECK(entries[1].level == LogLevel::Error);
        CHECK_FALSE(log::IsEnabled(LogLevel::Debug));
        CHECK(log::IsEnabled(LogLevel::Fatal));
    }

    TEST_CASE("Long messages are truncated instead of allocating")
    {
        ScopedCapture capture(LogLevel::Trace);
        const std::string huge(kMaxLogMessageLength * 2, 'x');
        AE_LOG_INFO("Test", "{}", huge);

        const auto entries = capture.sink->Snapshot();
        REQUIRE(entries.size() == 1);
        CHECK(entries[0].text.size() == kMaxLogMessageLength);
    }

    TEST_CASE("Ring buffer keeps the newest entries in order")
    {
        ScopedCapture capture(LogLevel::Trace, 3);
        for (int i = 0; i < 5; ++i)
        {
            AE_LOG_INFO("Test", "{}", i);
        }
        const auto entries = capture.sink->Snapshot();
        REQUIRE(entries.size() == 3);
        CHECK(entries[0].text == "2");
        CHECK(entries[1].text == "3");
        CHECK(entries[2].text == "4");

        capture.sink->Clear();
        CHECK(capture.sink->Snapshot().empty());
    }

    TEST_CASE("Logging from many threads is safe and loses nothing")
    {
        constexpr int kThreads = 8;
        constexpr int kPerThread = 200;
        ScopedCapture capture(LogLevel::Trace, kThreads * kPerThread);

        std::vector<std::thread> threads;
        for (int t = 0; t < kThreads; ++t)
        {
            threads.emplace_back(
                [t]
                {
                    for (int i = 0; i < kPerThread; ++i)
                    {
                        AE_LOG_INFO("Thread", "{}:{}", t, i);
                    }
                });
        }
        for (auto& thread : threads)
        {
            thread.join();
        }

        CHECK(capture.sink->Snapshot().size() == static_cast<usize>(kThreads * kPerThread));
    }

    TEST_CASE("FormatLogLine layout")
    {
        LogMessage message;
        message.level = LogLevel::Warn;
        message.category = "Cat";
        message.text = "hello";
        message.time = std::chrono::system_clock::now();

        char buffer[256];
        const usize length = FormatLogLine(message, buffer, sizeof(buffer));
        const std::string_view line(buffer, length);
        CHECK(line.starts_with("["));
        CHECK(line.ends_with("[Warn ] [Cat] hello"));
    }
}
