#pragma once

#include <aether/reflection/DataNode.h>
#include <aether/reflection/TypeInfo.h>

#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Turns reflected objects into DataNodes and back, field by field, using only TypeInfo. This is the one
// serializer for every reflected type: C++ components today, C# script fields later.
//
// Reading is forgiving, so files survive code changes: a field missing from the data keeps its default value,
// an unknown field is skipped, and a value of the wrong type keeps the default. Each case adds a warning
// (with the line number) instead of failing the load.

namespace aether::refl
{

// Translates game object references between run-time handles (Entity, a u32) and the stable 64-bit IDs that
// files store. The scene implements it.
class IEntityResolver
{
public:
    virtual ~IEntityResolver() = default;
    virtual u64 ToStableId(u32 entity) const = 0;     // 0 for a null or dead entity
    virtual u32 FromStableId(u64 stableId) const = 0; // 0 (the null entity) when no object has the ID
};

// Stable IDs are written as 16 lowercase hex digits.
std::string FormatStableId(u64 id);
std::optional<u64> ParseStableId(std::string_view text);

struct SerializeContext
{
    const TypeRegistry* registry = nullptr;       // null: TypeRegistry::Global()
    const IEntityResolver* entities = nullptr;    // needed for Entity fields
    std::vector<std::string>* warnings = nullptr; // where reading problems go (optional)

    const TypeRegistry& Registry() const { return registry ? *registry : TypeRegistry::Global(); }
};

// Every field without NoSerialize, in declaration order. Types above version 1 also write "_version".
DataNode SerializeObject(const TypeInfo& type, const void* object, const SerializeContext& context = {});

// Fills `object` (already constructed) from `data`. Returns false only when `data` is not a map.
bool DeserializeObject(const TypeInfo& type, void* object, const DataNode& data,
                       const SerializeContext& context = {});

DataNode SerializeValue(const ValueType& type, const void* value, const SerializeContext& context);
// `path` names the value in warnings, such as "Light.color".
bool DeserializeValue(const ValueType& type, void* value, const DataNode& data,
                      const SerializeContext& context, std::string_view path);

// Typed helpers.
template<Reflected T>
DataNode Serialize(const T& object, const SerializeContext& context = {})
{
    const TypeInfo* type = context.Registry().template Get<T>();
    AE_ASSERT_MSG(type != nullptr, "Type '{}' is not registered", T::kTypeName);
    return SerializeObject(*type, &object, context);
}

template<Reflected T>
bool Deserialize(T& object, const DataNode& data, const SerializeContext& context = {})
{
    const TypeInfo* type = context.Registry().template Get<T>();
    AE_ASSERT_MSG(type != nullptr, "Type '{}' is not registered", T::kTypeName);
    return DeserializeObject(*type, &object, data, context);
}

} // namespace aether::refl
