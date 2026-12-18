#include <aether/core/Assert.h>

#include <doctest/doctest.h>

#include <string>

using namespace aether;

namespace
{

int g_failures = 0;
std::string g_lastExpression;
std::string g_lastMessage;

bool RecordingHandler(std::string_view expression, std::string_view message, const std::source_location&)
{
    ++g_failures;
    g_lastExpression = expression;
    g_lastMessage = message;
    return false; // don't break into the debugger
}

struct ScopedHandler
{
    ScopedHandler()
        : previous(SetAssertHandler(&RecordingHandler))
    {
        g_failures = 0;
    }
    ~ScopedHandler() { SetAssertHandler(previous); }
    AssertHandler previous;
};

} // namespace

TEST_SUITE("Assert")
{
    TEST_CASE("Failing asserts reach the handler when asserts are enabled")
    {
        ScopedHandler handler;
        int value = 3; // not const: MSVC warns (C4127) on constant assert conditions
        AE_ASSERT(value == 3);
        AE_ASSERT(value == 4);
        AE_ASSERT_MSG(value > 10, "value was {}", value);

#if AE_ENABLE_ASSERTS
        CHECK(g_failures == 2);
        CHECK(g_lastExpression == "value > 10");
        CHECK(g_lastMessage == "value was 3");
#else
        CHECK(g_failures == 0);
#endif
    }

    TEST_CASE("AE_VERIFY always evaluates its expression")
    {
        ScopedHandler handler;
        int calls = 0;
        AE_VERIFY(++calls == 1);
        CHECK(calls == 1);
        CHECK(g_failures == 0);
    }
}
