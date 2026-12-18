#pragma once

#include <aether/core/Types.h>

#include <functional>
#include <string_view>

namespace aether::refl
{

// 64-bit FNV-1a. Type IDs are the hash of the type's registered name, so they are the same in every run, in
// every build and in every language: the C# side (milestone 5) computes the same ID from the same name.
constexpr u64 Fnv1a64(std::string_view text)
{
    u64 hash = 0xcbf29ce484222325ull;
    for (const char c : text)
    {
        hash ^= static_cast<u8>(c);
        hash *= 0x100000001b3ull;
    }
    return hash;
}

struct TypeId
{
    u64 value = 0;

    static constexpr TypeId FromName(std::string_view name) { return TypeId{Fnv1a64(name)}; }

    constexpr bool IsValid() const { return value != 0; }
    constexpr explicit operator bool() const { return IsValid(); }
    friend constexpr bool operator==(TypeId, TypeId) = default;
};

// A reflected C++ type names itself with AE_REFLECT_TYPE inside its body:
//
//   struct Transform
//   {
//       AE_REFLECT_TYPE(Transform);
//       Vec3 position;
//   };
//
// The name is what scene files store, so renaming a type needs an upgrade step (see TypeInfo::upgrade).
template<typename T>
concept Reflected = requires {
    { T::kTypeName } -> std::convertible_to<std::string_view>;
};

template<Reflected T>
constexpr TypeId TypeIdOf()
{
    return TypeId::FromName(T::kTypeName);
}

} // namespace aether::refl

#define AE_REFLECT_TYPE(Name) static constexpr std::string_view kTypeName = #Name

template<>
struct std::hash<aether::refl::TypeId>
{
    size_t operator()(aether::refl::TypeId id) const noexcept { return std::hash<aether::u64>{}(id.value); }
};
