#include <aether/reflection/DynamicType.h>

#include <algorithm>
#include <cstring>
#include <new>
#include <vector>

namespace aether::refl
{
namespace
{

// How a dynamic type stores one list: the std::vector type for the element kind, behind function pointers.
struct ListStorage
{
    ListOps ops;
    u32 size = 0;
    u32 alignment = 0;
    void (*construct)(void* list) = nullptr;
    void (*destruct)(void* list) = nullptr;
    void (*copy)(void* destination, const void* source) = nullptr;
};

template<typename E>
ListStorage MakeListStorage()
{
    using V = std::vector<E>;
    ListStorage storage;
    storage.size = static_cast<u32>(sizeof(V));
    storage.alignment = static_cast<u32>(alignof(V));
    storage.ops.size = [](const void* list) { return static_cast<const V*>(list)->size(); };
    storage.ops.resize = [](void* list, usize count) { static_cast<V*>(list)->resize(count); };
    storage.ops.at = [](void* list, usize index) -> void* { return &(*static_cast<V*>(list))[index]; };
    storage.ops.atConst = [](const void* list, usize index) -> const void*
    { return &(*static_cast<const V*>(list))[index]; };
    storage.construct = [](void* list) { new (list) V(); };
    storage.destruct = [](void* list) { static_cast<V*>(list)->~V(); };
    storage.copy = [](void* destination, const void* source)
    { *static_cast<V*>(destination) = *static_cast<const V*>(source); };
    return storage;
}

// The storage for a list of `kind`, or null when such lists are not supported.
const ListStorage* FindListStorage(FieldKind kind, u32 elementSize)
{
    static const ListStorage kI32 = MakeListStorage<i32>();
    static const ListStorage kU32 = MakeListStorage<u32>();
    static const ListStorage kF32 = MakeListStorage<f32>();
    static const ListStorage kString = MakeListStorage<std::string>();
    static const ListStorage kVec2 = MakeListStorage<Vec2>();
    static const ListStorage kVec3 = MakeListStorage<Vec3>();
    static const ListStorage kVec4 = MakeListStorage<Vec4>();
    static const ListStorage kQuat = MakeListStorage<Quat>();
    static const ListStorage kAsset = MakeListStorage<AssetRef>();
    static const ListStorage kU8 = MakeListStorage<u8>();
    static const ListStorage kU16 = MakeListStorage<u16>();
    static const ListStorage kU64 = MakeListStorage<u64>();
    switch (kind)
    {
    case FieldKind::I32:
        return &kI32;
    case FieldKind::U32:
    case FieldKind::Entity: // an Entity handle is a u32
        return &kU32;
    case FieldKind::F32:
        return &kF32;
    case FieldKind::String:
        return &kString;
    case FieldKind::Vec2:
        return &kVec2;
    case FieldKind::Vec3:
        return &kVec3;
    case FieldKind::Vec4:
        return &kVec4;
    case FieldKind::Quat:
        return &kQuat;
    case FieldKind::Asset:
        return &kAsset;
    case FieldKind::Enum:
        switch (elementSize)
        {
        case 1:
            return &kU8;
        case 2:
            return &kU16;
        case 4:
            return &kU32;
        case 8:
            return &kU64;
        default:
            return nullptr;
        }
    default:
        return nullptr;
    }
}

u32 ValueAlignment(FieldKind kind, u32 size)
{
    switch (kind)
    {
    case FieldKind::Bool:
        return 1;
    case FieldKind::String:
        return static_cast<u32>(alignof(std::string));
    case FieldKind::Asset:
        return static_cast<u32>(alignof(AssetRef));
    case FieldKind::Enum:
        return std::max<u32>(size, 1);
    default:
        return 4; // i32, u32, f32, vectors, Quat, Entity
    }
}

u32 AlignUp(u32 value, u32 alignment)
{
    return (value + alignment - 1) / alignment * alignment;
}

// The list storage of a List field: its element kind and size select the std::vector type.
const ListStorage& ListOf(const FieldInfo& field)
{
    const ListStorage* storage = FindListStorage(field.element.kind, field.element.size);
    AE_ASSERT(storage != nullptr);
    return *storage;
}

void ConstructDynamic(const TypeInfo& type, void* memory)
{
    std::memset(memory, 0, type.size);
    for (const FieldInfo& field : type.fields)
    {
        void* value = field.Get(memory);
        switch (field.type.kind)
        {
        case FieldKind::String:
            new (value) std::string();
            break;
        case FieldKind::Asset:
            new (value) AssetRef();
            break;
        case FieldKind::Quat:
            new (value) Quat();
            break;
        case FieldKind::List:
            ListOf(field).construct(value);
            break;
        default:
            break; // zero is the default of every other kind
        }
    }
    if (type.userData)
    {
        type.Copy(memory, type.userData);
    }
}

void DestructDynamic(const TypeInfo& type, void* object)
{
    for (const FieldInfo& field : type.fields)
    {
        void* value = field.Get(object);
        switch (field.type.kind)
        {
        case FieldKind::String:
            static_cast<std::string*>(value)->~basic_string();
            break;
        case FieldKind::Asset:
            static_cast<AssetRef*>(value)->~AssetRef();
            break;
        case FieldKind::List:
            ListOf(field).destruct(value);
            break;
        default:
            break;
        }
    }
}

void CopyDynamic(const TypeInfo& type, void* destination, const void* source)
{
    if (destination == source)
    {
        return;
    }
    for (const FieldInfo& field : type.fields)
    {
        void* to = field.Get(destination);
        const void* from = field.Get(source);
        switch (field.type.kind)
        {
        case FieldKind::String:
            *static_cast<std::string*>(to) = *static_cast<const std::string*>(from);
            break;
        case FieldKind::Asset:
            *static_cast<AssetRef*>(to) = *static_cast<const AssetRef*>(from);
            break;
        case FieldKind::List:
            ListOf(field).copy(to, from);
            break;
        default:
            std::memcpy(to, from, field.type.size);
            break;
        }
    }
}

} // namespace

u32 DynamicValueSize(FieldKind kind, const EnumInfo* enumInfo)
{
    switch (kind)
    {
    case FieldKind::Bool:
        return 1;
    case FieldKind::I32:
    case FieldKind::U32:
    case FieldKind::F32:
    case FieldKind::Entity:
        return 4;
    case FieldKind::Vec2:
        return static_cast<u32>(sizeof(Vec2));
    case FieldKind::Vec3:
        return static_cast<u32>(sizeof(Vec3));
    case FieldKind::Vec4:
        return static_cast<u32>(sizeof(Vec4));
    case FieldKind::Quat:
        return static_cast<u32>(sizeof(Quat));
    case FieldKind::String:
        return static_cast<u32>(sizeof(std::string));
    case FieldKind::Asset:
        return static_cast<u32>(sizeof(AssetRef));
    case FieldKind::Enum:
        return enumInfo ? enumInfo->size : 4;
    case FieldKind::List:
        return static_cast<u32>(sizeof(std::vector<u32>));
    case FieldKind::Struct:
        return 0;
    }
    return 0;
}

const ListOps* FindDynamicListOps(FieldKind elementKind, u32 elementSize)
{
    const ListStorage* storage = FindListStorage(elementKind, elementSize);
    return storage ? &storage->ops : nullptr;
}

bool IsDynamicKindSupported(FieldKind kind, bool asListElement)
{
    switch (kind)
    {
    case FieldKind::Struct:
        return false;
    case FieldKind::List:
        return !asListElement;
    case FieldKind::Bool:
        return !asListElement; // std::vector<bool> is not a plain array
    default:
        return true;
    }
}

TypeInfo MakeDynamicType(std::string_view name, std::span<const DynamicFieldDesc> fields,
                         std::string* skipped)
{
    TypeInfo info;
    info.name = std::string(name);
    info.origin = TypeOrigin::Managed;
    u32 offset = 0;
    u32 alignment = 1;
    for (const DynamicFieldDesc& desc : fields)
    {
        const bool isEnum = desc.kind == FieldKind::Enum;
        const bool isEnumList = desc.kind == FieldKind::List && desc.elementKind == FieldKind::Enum;
        bool supported = IsDynamicKindSupported(desc.kind, false) &&
                         (desc.kind != FieldKind::List || IsDynamicKindSupported(desc.elementKind, true)) &&
                         (!(isEnum || isEnumList) || desc.enumInfo != nullptr);
        FieldInfo field;
        field.name = desc.name;
        field.flags = desc.flags;
        field.rangeMin = desc.rangeMin;
        field.rangeMax = desc.rangeMax;
        field.tooltip = desc.tooltip;
        u32 fieldAlignment = 1;
        if (supported && desc.kind == FieldKind::List)
        {
            field.element.kind = desc.elementKind;
            field.element.enumInfo = isEnumList ? desc.enumInfo : nullptr;
            field.element.size = DynamicValueSize(desc.elementKind, field.element.enumInfo);
            const ListStorage* storage = FindListStorage(desc.elementKind, field.element.size);
            supported = storage != nullptr;
            if (storage)
            {
                field.type = {FieldKind::List, {}, nullptr, storage->size};
                field.list = storage->ops;
                fieldAlignment = storage->alignment;
            }
        }
        else if (supported)
        {
            field.type.kind = desc.kind;
            field.type.enumInfo = isEnum ? desc.enumInfo : nullptr;
            field.type.size = DynamicValueSize(desc.kind, field.type.enumInfo);
            fieldAlignment = ValueAlignment(desc.kind, field.type.size);
            supported = !isEnum || (field.type.size == 1 || field.type.size == 2 || field.type.size == 4 ||
                                    field.type.size == 8);
        }
        if (!supported)
        {
            if (skipped)
            {
                if (!skipped->empty())
                {
                    *skipped += ", ";
                }
                *skipped += desc.name;
            }
            continue;
        }
        offset = AlignUp(offset, fieldAlignment);
        field.offset = offset;
        offset += field.type.size;
        alignment = std::max(alignment, fieldAlignment);
        info.fields.push_back(std::move(field));
    }
    // An object with no fields still takes one byte, so every component has its own address.
    info.size = std::max<u32>(AlignUp(offset, alignment), 1);
    info.size = AlignUp(info.size, alignment);
    info.alignment = alignment;
    info.construct = &ConstructDynamic;
    info.destruct = &DestructDynamic;
    info.copy = &CopyDynamic;
    return info;
}

TypeInstance::TypeInstance(const TypeInfo& type)
    : m_type(&type)
{
    m_data = ::operator new(type.size, std::align_val_t(std::max<u32>(type.alignment, 1)));
    type.Construct(m_data);
}

TypeInstance::~TypeInstance()
{
    Reset();
}

TypeInstance::TypeInstance(TypeInstance&& other) noexcept
    : m_type(other.m_type)
    , m_data(other.m_data)
{
    other.m_type = nullptr;
    other.m_data = nullptr;
}

TypeInstance& TypeInstance::operator=(TypeInstance&& other) noexcept
{
    if (this != &other)
    {
        Reset();
        m_type = other.m_type;
        m_data = other.m_data;
        other.m_type = nullptr;
        other.m_data = nullptr;
    }
    return *this;
}

void TypeInstance::Reset()
{
    if (m_data)
    {
        m_type->Destruct(m_data);
        ::operator delete(m_data, std::align_val_t(std::max<u32>(m_type->alignment, 1)));
    }
    m_data = nullptr;
    m_type = nullptr;
}

} // namespace aether::refl
