#include <aether/reflection/AssetRef.h>
#include <aether/reflection/TypeId.h>

#include <array>
#include <random>

namespace aether
{
namespace
{

struct BuiltinEntry
{
    AssetGuid guid;
    std::string_view name;
};

constexpr std::array kBuiltins = {
    BuiltinEntry{builtin::kCube, "Cube"},
    BuiltinEntry{builtin::kSphere, "Sphere"},
    BuiltinEntry{builtin::kPlane, "Plane"},
};

int HexValue(char c)
{
    if (c >= '0' && c <= '9')
    {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f')
    {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F')
    {
        return c - 'A' + 10;
    }
    return -1;
}

} // namespace

AssetGuid AssetGuid::Generate()
{
    thread_local std::mt19937_64 generator = []
    {
        std::random_device device;
        std::seed_seq seed{device(), device(), device(), device(), device(), device(), device(), device()};
        return std::mt19937_64(seed);
    }();
    AssetGuid guid;
    do
    {
        guid.hi = generator();
        guid.lo = generator();
    } while (guid.hi == 0); // hi == 0 is the built-in range
    return guid;
}

AssetGuid AssetGuid::Derive(const AssetGuid& file, std::string_view name)
{
    const std::string fileText = file.ToString();
    std::string forward = fileText;
    forward += ':';
    forward += name;
    std::string backward(name);
    backward += ':';
    backward += fileText;
    AssetGuid guid{refl::Fnv1a64(forward), refl::Fnv1a64(backward)};
    if (guid.hi == 0)
    {
        guid.hi = 1;
    }
    return guid;
}

std::optional<AssetGuid> AssetGuid::Parse(std::string_view text)
{
    AssetGuid guid;
    u32 digits = 0;
    for (const char c : text)
    {
        if (c == '-')
        {
            continue;
        }
        const int value = HexValue(c);
        if (value < 0 || digits >= 32)
        {
            return std::nullopt;
        }
        u64& half = digits < 16 ? guid.hi : guid.lo;
        half = (half << 4) | static_cast<u64>(value);
        ++digits;
    }
    if (digits != 32)
    {
        return std::nullopt;
    }
    return guid;
}

std::string AssetGuid::ToString() const
{
    static constexpr char kDigits[] = "0123456789abcdef";
    std::string text(32, '0');
    for (int i = 0; i < 16; ++i)
    {
        text[static_cast<usize>(i)] = kDigits[(hi >> (60 - 4 * i)) & 0xF];
        text[static_cast<usize>(16 + i)] = kDigits[(lo >> (60 - 4 * i)) & 0xF];
    }
    return text;
}

AssetGuid AssetGuid::FromLegacyId(std::string_view id)
{
    if (const std::optional<AssetGuid> guid = builtin::FromLegacyName(id))
    {
        return *guid;
    }
    return Derive(AssetGuid{}, id);
}

namespace builtin
{

std::optional<AssetGuid> FromLegacyName(std::string_view name)
{
    constexpr std::string_view kPrefix = "builtin/";
    if (!name.starts_with(kPrefix))
    {
        return std::nullopt;
    }
    name.remove_prefix(kPrefix.size());
    for (const BuiltinEntry& entry : kBuiltins)
    {
        if (entry.name == name)
        {
            return entry.guid;
        }
    }
    return std::nullopt;
}

std::string_view GetName(const AssetGuid& guid)
{
    for (const BuiltinEntry& entry : kBuiltins)
    {
        if (entry.guid == guid)
        {
            return entry.name;
        }
    }
    return {};
}

} // namespace builtin

} // namespace aether
