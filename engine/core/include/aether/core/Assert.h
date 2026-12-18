#pragma once

#include <aether/core/Base.h>

#include <format>
#include <source_location>
#include <string_view>

// AE_ASSERT(cond)                    checked in Debug and Development, compiled out in Release.
// AE_ASSERT_MSG(cond, fmt, args...)  same, with a std::format message.
// AE_VERIFY(cond)                    always evaluates cond; reports failure only when asserts are on.
// AE_UNREACHABLE()                   marks code that must never run.

namespace aether
{

// Called when an assertion fails. Return true to break into the debugger, false to continue.
using AssertHandler = bool (*)(std::string_view expression, std::string_view message,
                               const std::source_location& location);

// Replaces the handler (tests use this). Passing nullptr restores the default, which logs a Fatal
// message and breaks. Returns the previous handler.
AssertHandler SetAssertHandler(AssertHandler handler);

namespace detail
{

bool ReportAssertFailure(std::string_view expression, std::string_view message,
                         const std::source_location& location);

template<typename... Args>
bool ReportAssertFailureFmt(std::string_view expression, const std::source_location& location,
                            std::format_string<Args...> fmt, Args&&... args)
{
    char buffer[512];
    const auto result = std::format_to_n(buffer, sizeof(buffer) - 1, fmt, std::forward<Args>(args)...);
    return ReportAssertFailure(expression, std::string_view(buffer, result.out - buffer), location);
}

} // namespace detail
} // namespace aether

#if AE_ENABLE_ASSERTS
#    define AE_ASSERT(cond)                                                                                  \
        do                                                                                                   \
        {                                                                                                    \
            if (!(cond) &&                                                                                   \
                ::aether::detail::ReportAssertFailure(#cond, {}, std::source_location::current()))           \
            {                                                                                                \
                AE_DEBUG_BREAK();                                                                            \
            }                                                                                                \
        } while (false)
#    define AE_ASSERT_MSG(cond, ...)                                                                         \
        do                                                                                                   \
        {                                                                                                    \
            if (!(cond) && ::aether::detail::ReportAssertFailureFmt(#cond, std::source_location::current(),  \
                                                                    __VA_ARGS__))                            \
            {                                                                                                \
                AE_DEBUG_BREAK();                                                                            \
            }                                                                                                \
        } while (false)
#    define AE_VERIFY(cond) AE_ASSERT(cond)
#else
// Disabled asserts sit in an unevaluated sizeof: no code is generated, but the expression and the
// format arguments still count as used, so Release builds don't warn about unused variables.
#    define AE_ASSERT(cond) ((void)sizeof(!(cond)))
#    define AE_ASSERT_MSG(cond, ...) ((void)sizeof(!(cond)), (void)sizeof(::std::format(__VA_ARGS__)))
#    define AE_VERIFY(cond) ((void)(cond))
#endif

#define AE_UNREACHABLE()                                                                                     \
    do                                                                                                       \
    {                                                                                                        \
        AE_ASSERT_MSG(false, "unreachable code reached");                                                    \
        ::aether::detail::Unreachable();                                                                     \
    } while (false)

namespace aether::detail
{
[[noreturn]] inline void Unreachable()
{
#if defined(AE_COMPILER_MSVC)
    __assume(false);
#else
    __builtin_unreachable();
#endif
}
} // namespace aether::detail
