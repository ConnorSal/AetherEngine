#include <aether/runtime/CommandLine.h>

#include <charconv>

namespace aether
{
namespace
{

// Matches "--name" or "--name=value". On a match, `inlineValue` holds the part after '=' if any.
bool MatchOption(std::string_view arg, std::string_view name, std::optional<std::string_view>& inlineValue)
{
    if (!arg.starts_with("--"))
    {
        return false;
    }
    arg.remove_prefix(2);
    if (!arg.starts_with(name))
    {
        return false;
    }
    arg.remove_prefix(name.size());
    if (arg.empty())
    {
        inlineValue.reset();
        return true;
    }
    if (arg.front() == '=')
    {
        inlineValue = arg.substr(1);
        return true;
    }
    return false;
}

} // namespace

CommandLine::CommandLine(int argc, const char* const* argv)
{
    for (int i = 1; i < argc; ++i)
    {
        m_args.emplace_back(argv[i]);
    }
}

bool CommandLine::HasFlag(std::string_view name) const
{
    std::optional<std::string_view> value;
    for (const std::string& arg : m_args)
    {
        if (MatchOption(arg, name, value))
        {
            return true;
        }
    }
    return false;
}

std::optional<std::string_view> CommandLine::GetValue(std::string_view name) const
{
    for (size_t i = 0; i < m_args.size(); ++i)
    {
        std::optional<std::string_view> value;
        if (!MatchOption(m_args[i], name, value))
        {
            continue;
        }
        if (value)
        {
            return value;
        }
        if (i + 1 < m_args.size() && !std::string_view(m_args[i + 1]).starts_with("--"))
        {
            return std::string_view(m_args[i + 1]);
        }
        return std::nullopt;
    }
    return std::nullopt;
}

std::optional<long long> CommandLine::GetInt(std::string_view name) const
{
    const auto text = GetValue(name);
    if (!text)
    {
        return std::nullopt;
    }
    long long value = 0;
    const auto [ptr, ec] = std::from_chars(text->data(), text->data() + text->size(), value);
    if (ec != std::errc{} || ptr != text->data() + text->size())
    {
        return std::nullopt;
    }
    return value;
}

} // namespace aether
