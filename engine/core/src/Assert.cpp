#include <aether/core/Assert.h>
#include <aether/core/Log.h>

#include <atomic>

namespace aether
{
namespace
{

bool DefaultAssertHandler(std::string_view expression, std::string_view message,
                          const std::source_location& location)
{
    if (message.empty())
    {
        AE_LOG_FATAL("Assert", "Assertion failed: {} ({}:{} in {})", expression, location.file_name(),
                     location.line(), location.function_name());
    }
    else
    {
        AE_LOG_FATAL("Assert", "Assertion failed: {}: {} ({}:{} in {})", expression, message,
                     location.file_name(), location.line(), location.function_name());
    }
    log::Flush();
    return true;
}

std::atomic<AssertHandler> g_assertHandler{&DefaultAssertHandler};

} // namespace

AssertHandler SetAssertHandler(AssertHandler handler)
{
    return g_assertHandler.exchange(handler ? handler : &DefaultAssertHandler);
}

namespace detail
{

bool ReportAssertFailure(std::string_view expression, std::string_view message,
                         const std::source_location& location)
{
    return g_assertHandler.load()(expression, message, location);
}

} // namespace detail
} // namespace aether
