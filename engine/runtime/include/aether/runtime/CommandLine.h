#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace aether
{

// Minimal parser for "--name value", "--name=value" and "--flag" style arguments.
class CommandLine
{
public:
    CommandLine() = default;
    CommandLine(int argc, const char* const* argv);

    bool HasFlag(std::string_view name) const;
    std::optional<std::string_view> GetValue(std::string_view name) const;
    std::optional<long long> GetInt(std::string_view name) const;

    const std::vector<std::string>& Arguments() const { return m_args; }

private:
    std::vector<std::string> m_args; // without argv[0]
};

} // namespace aether
