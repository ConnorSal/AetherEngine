#define DOCTEST_CONFIG_IMPLEMENT
#include <aether/core/Log.h>
#include <aether/core/LogSinks.h>

#include <doctest/doctest.h>

int main(int argc, char** argv)
{
    // Only warnings and errors from the code under test reach the console.
    auto console = std::make_shared<aether::ConsoleLogSink>(false);
    aether::log::AddSink(console);
    aether::log::SetLevel(aether::LogLevel::Warn);

    doctest::Context context(argc, argv);
    const int result = context.run();

    aether::log::RemoveAllSinks();
    return result;
}
