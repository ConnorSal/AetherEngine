#include <aether/assets/Hash.h>
#include <aether/reflection/AssetRef.h>

#define XXH_INLINE_ALL
#include <xxhash.h>

namespace aether::assets
{

std::string Hash128::ToString() const
{
    return AssetGuid{hi, lo}.ToString();
}

std::optional<Hash128> Hash128::Parse(std::string_view text)
{
    const std::optional<AssetGuid> parsed = AssetGuid::Parse(text);
    if (!parsed)
    {
        return std::nullopt;
    }
    return Hash128{parsed->hi, parsed->lo};
}

Hash128 HashBytes(std::span<const u8> data)
{
    const XXH128_hash_t hash = XXH3_128bits(data.data(), data.size());
    return {hash.high64, hash.low64};
}

struct Hasher::State
{
    XXH3_state_t state;
};

Hasher::Hasher()
    : m_state(std::make_unique<State>())
{
    XXH3_128bits_reset(&m_state->state);
}

Hasher::~Hasher() = default;

Hasher& Hasher::Add(std::span<const u8> data)
{
    Add(static_cast<u64>(data.size()));
    XXH3_128bits_update(&m_state->state, data.data(), data.size());
    return *this;
}

Hasher& Hasher::Add(std::string_view text)
{
    return Add(std::span<const u8>(reinterpret_cast<const u8*>(text.data()), text.size()));
}

Hasher& Hasher::Add(u64 value)
{
    u8 bytes[8];
    for (int i = 0; i < 8; ++i)
    {
        bytes[i] = static_cast<u8>(value >> (8 * i));
    }
    XXH3_128bits_update(&m_state->state, bytes, sizeof(bytes));
    return *this;
}

Hash128 Hasher::Finish() const
{
    const XXH128_hash_t hash = XXH3_128bits_digest(&m_state->state);
    return {hash.high64, hash.low64};
}

} // namespace aether::assets
