#include <aether/reflection/TypeInfo.h>

#include <cstring>

namespace aether::refl
{

std::string_view ToString(FieldKind kind)
{
    switch (kind)
    {
    case FieldKind::Bool:
        return "Bool";
    case FieldKind::I32:
        return "I32";
    case FieldKind::U32:
        return "U32";
    case FieldKind::F32:
        return "F32";
    case FieldKind::String:
        return "String";
    case FieldKind::Vec2:
        return "Vec2";
    case FieldKind::Vec3:
        return "Vec3";
    case FieldKind::Vec4:
        return "Vec4";
    case FieldKind::Quat:
        return "Quat";
    case FieldKind::Enum:
        return "Enum";
    case FieldKind::Asset:
        return "Asset";
    case FieldKind::Entity:
        return "Entity";
    case FieldKind::Struct:
        return "Struct";
    case FieldKind::List:
        return "List";
    }
    return "Unknown";
}

const EnumValue* EnumInfo::FindByName(std::string_view valueName) const
{
    for (const EnumValue& value : values)
    {
        if (value.name == valueName)
        {
            return &value;
        }
    }
    return nullptr;
}

const EnumValue* EnumInfo::FindByValue(i64 value) const
{
    for (const EnumValue& entry : values)
    {
        if (entry.value == value)
        {
            return &entry;
        }
    }
    return nullptr;
}

i64 EnumInfo::Read(const void* data) const
{
    switch (size)
    {
    case 1:
    {
        u8 v;
        std::memcpy(&v, data, 1);
        return isSigned ? static_cast<i64>(static_cast<i8>(v)) : static_cast<i64>(v);
    }
    case 2:
    {
        u16 v;
        std::memcpy(&v, data, 2);
        return isSigned ? static_cast<i64>(static_cast<i16>(v)) : static_cast<i64>(v);
    }
    case 4:
    {
        u32 v;
        std::memcpy(&v, data, 4);
        return isSigned ? static_cast<i64>(static_cast<i32>(v)) : static_cast<i64>(v);
    }
    default:
    {
        i64 v;
        std::memcpy(&v, data, 8);
        return v;
    }
    }
}

void EnumInfo::Write(void* data, i64 value) const
{
    switch (size)
    {
    case 1:
    {
        const u8 v = static_cast<u8>(value);
        std::memcpy(data, &v, 1);
        break;
    }
    case 2:
    {
        const u16 v = static_cast<u16>(value);
        std::memcpy(data, &v, 2);
        break;
    }
    case 4:
    {
        const u32 v = static_cast<u32>(value);
        std::memcpy(data, &v, 4);
        break;
    }
    default:
        std::memcpy(data, &value, 8);
        break;
    }
}

const FieldInfo* TypeInfo::FindField(std::string_view fieldName) const
{
    for (const FieldInfo& field : fields)
    {
        if (field.name == fieldName)
        {
            return &field;
        }
    }
    return nullptr;
}

TypeRegistry& TypeRegistry::Global()
{
    static TypeRegistry registry;
    return registry;
}

TypeInfo& TypeRegistry::Register(TypeInfo info)
{
    AE_ASSERT_MSG(!info.name.empty(), "A registered type needs a name");
    info.id = TypeId::FromName(info.name);
    TypeInfo& slot = GetOrAdd(info.id);
    slot = std::move(info);
    return slot;
}

bool TypeRegistry::Unregister(TypeId id)
{
    return m_types.erase(id) > 0;
}

EnumInfo& TypeRegistry::RegisterEnum(EnumInfo info)
{
    AE_ASSERT_MSG(!info.name.empty(), "A registered enum needs a name");
    info.id = TypeId::FromName(info.name);
    std::unique_ptr<EnumInfo>& slot = m_enums[info.id];
    if (!slot)
    {
        slot = std::make_unique<EnumInfo>();
    }
    *slot = std::move(info);
    return *slot;
}

const TypeInfo* TypeRegistry::Find(TypeId id) const
{
    const auto it = m_types.find(id);
    return it != m_types.end() ? it->second.get() : nullptr;
}

const EnumInfo* TypeRegistry::FindEnum(TypeId id) const
{
    const auto it = m_enums.find(id);
    return it != m_enums.end() ? it->second.get() : nullptr;
}

TypeInfo& TypeRegistry::GetOrAdd(TypeId id)
{
    std::unique_ptr<TypeInfo>& slot = m_types[id];
    if (!slot)
    {
        slot = std::make_unique<TypeInfo>();
    }
    slot->id = id;
    return *slot;
}

EnumInfo& TypeRegistry::GetOrAddEnum(const void* key, std::string_view name)
{
    const TypeId id = TypeId::FromName(name);
    std::unique_ptr<EnumInfo>& slot = m_enums[id];
    if (!slot)
    {
        slot = std::make_unique<EnumInfo>();
    }
    slot->name = std::string(name);
    slot->id = id;
    m_enumsByKey[key] = slot.get();
    return *slot;
}

} // namespace aether::refl
