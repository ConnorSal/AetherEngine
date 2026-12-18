#pragma once

#include <aether/core/Types.h>

#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>

namespace aether::assets
{

// A 128-bit content hash (XXH3-128). The import cache is addressed by it.
struct Hash128
{
    u64 hi = 0;
    u64 lo = 0;

    constexpr bool IsValid() const { return hi != 0 || lo != 0; }
    friend constexpr bool operator==(const Hash128&, const Hash128&) = default;

    std::string ToString() const; // 32 lowercase hex digits
    static std::optional<Hash128> Parse(std::string_view text);
};

Hash128 HashBytes(std::span<const u8> data);

// Hashes data fed in pieces. Each Add of a string or number is length-prefixed, so ("ab", "c") and
// ("a", "bc") hash differently.
class Hasher
{
public:
    Hasher();
    ~Hasher();
    Hasher(const Hasher&) = delete;
    Hasher& operator=(const Hasher&) = delete;

    Hasher& Add(std::span<const u8> data);
    Hasher& Add(std::string_view text);
    Hasher& Add(u64 value);
    Hash128 Finish() const;

private:
    struct State;
    std::unique_ptr<State> m_state;
};

} // namespace aether::assets
