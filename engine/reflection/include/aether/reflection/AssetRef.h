#pragma once

#include <aether/core/Types.h>

#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace aether
{

// The stable 128-bit ID of an asset (spec: every asset gets a stable GUID). A file's GUID is random and kept
// in the `.meta` file beside it; the assets inside a file (the meshes and materials of a model) get GUIDs
// derived from the file's GUID and their name, so they stay the same on every import and every machine.
// Written as 32 lowercase hex digits, `hi` first.
struct AssetGuid
{
    u64 hi = 0;
    u64 lo = 0;

    constexpr bool IsValid() const { return hi != 0 || lo != 0; }
    constexpr explicit operator bool() const { return IsValid(); }
    friend constexpr bool operator==(const AssetGuid&, const AssetGuid&) = default;
    friend constexpr auto operator<=>(const AssetGuid&, const AssetGuid&) = default;

    // A new random GUID (never zero, never in the built-in range).
    static AssetGuid Generate();
    // The GUID of the asset called `name` inside the file with GUID `file` (FNV-1a based, the same in C#).
    static AssetGuid Derive(const AssetGuid& file, std::string_view name);
    // 32 hex digits (dashes are allowed and ignored). std::nullopt for anything else.
    static std::optional<AssetGuid> Parse(std::string_view text);
    // The GUID that a string ID from before milestone 6 ("builtin/Cube", "sample/Checker") stands for:
    // the built-in asset's, or Derive(zero GUID, id). Applications that registered such IDs register
    // these GUIDs instead, and their old scene files keep working.
    static AssetGuid FromLegacyId(std::string_view id);

    std::string ToString() const;
};

// Assets the engine provides itself. Their GUIDs are small numbers, so they are easy to recognise in files.
namespace builtin
{
inline constexpr AssetGuid kCube{0, 0x101};
inline constexpr AssetGuid kSphere{0, 0x102};
inline constexpr AssetGuid kPlane{0, 0x103};

// True for the reserved range above (hi == 0 and lo < 2^16).
constexpr bool IsBuiltin(const AssetGuid& guid)
{
    return guid.hi == 0 && guid.lo != 0 && guid.lo < 0x10000;
}

// "builtin/Cube" -> kCube. Scene files from before milestone 6 named these assets this way.
std::optional<AssetGuid> FromLegacyName(std::string_view name);
// kCube -> "Cube". Empty for GUIDs that are not built in.
std::string_view GetName(const AssetGuid& guid);
} // namespace builtin

// A reference to an asset by its GUID, as components and scripts store it. An unset reference has the zero
// GUID. Scene files write it as the GUID's 32 hex digits.
struct AssetRef
{
    AssetGuid guid;

    AssetRef() = default;
    constexpr explicit AssetRef(const AssetGuid& assetGuid)
        : guid(assetGuid)
    {
    }

    constexpr bool IsSet() const { return guid.IsValid(); }
    friend constexpr bool operator==(const AssetRef&, const AssetRef&) = default;
};
static_assert(sizeof(AssetRef) == 16, "C# reads AssetRef as two 64-bit values");

} // namespace aether

template<>
struct std::hash<aether::AssetGuid>
{
    size_t operator()(const aether::AssetGuid& guid) const noexcept
    {
        return static_cast<size_t>(guid.hi * 0x9E3779B97F4A7C15ull ^ guid.lo);
    }
};
