#pragma once

#include <aether/reflection/TypeInfo.h>
#include <aether/scene/ComponentPool.h>

#include <atomic>
#include <memory>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace aether
{

// The component types scenes can hold: their reflection metadata plus a factory for their pool, so scenes
// can create components from a type ID read from a file. C++ components register with Register<T>(); the C#
// layer (milestone 5) registers script component types with its own pool factory.
struct ComponentType
{
    const refl::TypeInfo* info = nullptr;
    u32 index = 0; // dense index, the same for the whole run; Scene keeps its pools in an array by it
    std::unique_ptr<IComponentPool> (*createPool)(const refl::TypeInfo& info) = nullptr;
};

namespace detail
{
u32 NextComponentIndex();
} // namespace detail

// Dense index of a component type, assigned on first use.
template<typename T>
u32 ComponentIndexOf()
{
    static const u32 index = detail::NextComponentIndex();
    return index;
}

class ComponentRegistry
{
public:
    static ComponentRegistry& Global();

    // T must already be registered with the type registry (TypeRegistry::Struct<T>()).
    template<refl::Reflected T>
    const ComponentType& Register(const refl::TypeRegistry& types = refl::TypeRegistry::Global())
    {
        const refl::TypeInfo* info = types.Get<T>();
        AE_ASSERT_MSG(info != nullptr, "Register the reflection metadata of '{}' before the component",
                      T::kTypeName);
        ComponentType type;
        type.info = info;
        type.index = ComponentIndexOf<T>();
        type.createPool = [](const refl::TypeInfo& typeInfo) -> std::unique_ptr<IComponentPool>
        { return std::make_unique<ComponentPool<T>>(typeInfo); };
        return Add(type);
    }

    // Run-time registration (script components). Give it an index from AllocateIndex(), and keep using the
    // same index when the type is registered again (after a script reload), so scenes find their pool.
    const ComponentType& Add(const ComponentType& type);
    static u32 AllocateIndex() { return detail::NextComponentIndex(); }
    // Takes a run-time type off the list (its script was removed). Scenes keep their (empty) pool of it.
    bool Remove(refl::TypeId id);
    // The pool factory for run-time types (DynamicComponentPool).
    static std::unique_ptr<IComponentPool> CreateDynamicPool(const refl::TypeInfo& info);

    const ComponentType* Find(refl::TypeId id) const;
    const ComponentType* FindByName(std::string_view name) const
    {
        return Find(refl::TypeId::FromName(name));
    }

    // Calls fn(const ComponentType&) for every registered type, in no particular order.
    template<typename Fn>
    void ForEach(Fn&& fn) const
    {
        for (const auto& [id, type] : m_types)
        {
            fn(type);
        }
    }

private:
    std::unordered_map<refl::TypeId, ComponentType> m_types;
};

} // namespace aether
