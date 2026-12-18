#include <aether/runtime/Application.h>
#include <aether/runtime/CommandLine.h>

#include <doctest/doctest.h>

using namespace aether;

TEST_SUITE("CommandLine")
{
    TEST_CASE("Flags and values in both spellings")
    {
        const char* argv[] = {"app.exe", "--verbose", "--max-frames", "120", "--log-level=warn", "--name="};
        const CommandLine cmd(6, argv);

        CHECK(cmd.HasFlag("verbose"));
        CHECK_FALSE(cmd.HasFlag("verb"));
        CHECK(cmd.GetInt("max-frames") == 120);
        CHECK(cmd.GetValue("log-level") == "warn");
        CHECK(cmd.GetValue("name") == "");
        CHECK_FALSE(cmd.GetValue("verbose").has_value()); // followed by another option
        CHECK_FALSE(cmd.GetValue("missing").has_value());
    }

    TEST_CASE("Non-numeric ints are rejected")
    {
        const char* argv[] = {"app.exe", "--max-frames", "12abc"};
        CHECK_FALSE(CommandLine(3, argv).GetInt("max-frames").has_value());
    }

    TEST_CASE("ApplyCommandLine sets the standard switches")
    {
        const char* argv[] = {"app.exe", "--max-frames", "5", "--log-level", "error"};
        ApplicationDesc desc;
        ApplyCommandLine(desc, CommandLine(5, argv));
        CHECK(desc.maxFrames == 5u);
        CHECK(desc.logLevel == LogLevel::Error);
    }
}
