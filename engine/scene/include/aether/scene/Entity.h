#pragma once

#include <aether/core/Handle.h>
#include <aether/reflection/TypeInfo.h>

#include <string>

namespace aether
{

// A game object while the program runs: a generation-checked handle into its Scene. Handles are not saved;
// files store the object's stable EntityId instead.
using Entity = Handle<struct EntityTag>;

// The stable ID of a game object: random, 64 bits, assigned when the object is created and kept in the scene
// file forever. References between objects are saved as these IDs, so they survive saving, loading, copying
// scenes between machines and merging in Git. 0 is never a valid ID.
struct EntityId
{
    u64 value = 0;

    static EntityId Generate();

    constexpr bool IsValid() const { return value != 0; }
    constexpr explicit operator bool() const { return IsValid(); }
    friend constexpr bool operator==(EntityId, EntityId) = default;
    friend constexpr auto operator<=>(EntityId, EntityId) = default;

    std::string ToString() const; // 16 hex digits
};

} // namespace aether

// Entity fields in components are saved as the referenced object's stable ID.
template<>
struct aether::refl::FieldTraits<aether::Entity>
{
    static constexpr FieldKind kKind = FieldKind::Entity;
};

static_assert(sizeof(aether::Entity) == sizeof(aether::u32), "Entity fields are serialized as a u32 handle");
