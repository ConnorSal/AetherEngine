#pragma once

#include <aether/core/Assert.h>
#include <aether/core/Types.h>
#include <aether/math/Quat.h>
#include <aether/math/Vec.h>
#include <aether/reflection/AssetRef.h>
#include <aether/reflection/TypeId.h>

#include <concepts>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <vector>

// Type metadata ("reflection") for the types the engine saves, loads and shows in the Inspector.
//
// Metadata is plain data: a TypeInfo is a name, a size and a list of fields at byte offsets, with function
// pointers to construct, destroy and copy an instance. Nothing here depends on C++ templates at run time, so
// the C# binding layer (milestone 5) registers script types the same way, at run time, through
// TypeRegistry::Register. Script components keep their public fields in a native buffer laid out by their
// TypeInfo, so the serializer and the Inspector work on C++ and C# types alike.
//
// Registering a C++ type:
//
//   registry.Struct<Light>()
//       .Field("type", &Light::type)
//       .Field("color", &Light::color).Color()
//       .Field("intensity", &Light::intensity).Range(0.0f, 100.0f);
//
// Registration is not thread-safe: register types at startup (or while scripts reload), before other
// threads read the registry.

namespace aether::refl
{

class DataNode;

enum class FieldKind : u8
{
    Bool,
    I32,
    U32,
    F32,
    String,
    Vec2,
    Vec3,
    Vec4,
    Quat,
    Enum,
    Asset,  // AssetRef
    Entity, // a reference to a game object, saved as its stable ID
    Struct, // a nested reflected struct
    List,   // std::vector of any kind above except List
};

std::string_view ToString(FieldKind kind);

enum class FieldFlags : u32
{
    None = 0,
    NoSerialize = 1u << 0,     // not saved or loaded (derived or runtime-only data)
    HideInInspector = 1u << 1, // saved, but not shown
    ReadOnly = 1u << 2,        // shown, but not editable
    Color = 1u << 3,           // a Vec3 or Vec4 holding a linear colour (the Inspector shows a colour picker)
    HasRange = 1u << 4,        // FieldInfo::rangeMin and rangeMax are set
};

constexpr FieldFlags operator|(FieldFlags a, FieldFlags b)
{
    return static_cast<FieldFlags>(static_cast<u32>(a) | static_cast<u32>(b));
}
constexpr bool HasFlag(FieldFlags flags, FieldFlags flag)
{
    return (static_cast<u32>(flags) & static_cast<u32>(flag)) != 0;
}

struct EnumValue
{
    std::string name;
    i64 value = 0;
};

struct EnumInfo
{
    std::string name;
    TypeId id;
    u32 size = 4; // bytes of the underlying type
    bool isSigned = true;
    std::vector<EnumValue> values;

    const EnumValue* FindByName(std::string_view valueName) const;
    const EnumValue* FindByValue(i64 value) const;
    i64 Read(const void* data) const;
    void Write(void* data, i64 value) const;
};

// What one value is: the kind plus, for nested structs and enums, which type.
struct ValueType
{
    FieldKind kind = FieldKind::I32;
    TypeId structType;                  // FieldKind::Struct
    const EnumInfo* enumInfo = nullptr; // FieldKind::Enum
    u32 size = 0;                       // bytes of one value
};

// Type-erased access to a std::vector<Element>.
struct ListOps
{
    usize (*size)(const void* list) = nullptr;
    void (*resize)(void* list, usize count) = nullptr;
    void* (*at)(void* list, usize index) = nullptr;
    const void* (*atConst)(const void* list, usize index) = nullptr;
};

struct FieldInfo
{
    std::string name;
    u32 offset = 0;
    ValueType type;
    ValueType element; // FieldKind::List: the element type
    ListOps list;      // FieldKind::List
    FieldFlags flags = FieldFlags::None;
    f32 rangeMin = 0.0f;
    f32 rangeMax = 0.0f;
    std::string tooltip;
    std::string assetType; // FieldKind::Asset: the kind of asset expected ("Mesh", "Texture"); empty: any

    void* Get(void* object) const { return static_cast<u8*>(object) + offset; }
    const void* Get(const void* object) const { return static_cast<const u8*>(object) + offset; }
    bool Has(FieldFlags flag) const { return HasFlag(flags, flag); }
};

enum class TypeOrigin : u8
{
    Native,  // a C++ type
    Managed, // a C# type registered by the scripting layer (milestone 5)
};

struct TypeInfo
{
    std::string name;
    TypeId id;
    u32 size = 0;
    u32 alignment = 0;
    TypeOrigin origin = TypeOrigin::Native;
    // Bumped when the saved layout of the type changes. Files store the version they were written with when
    // it is above 1, and `upgrade` converts older data before it is read.
    u32 version = 1;
    void (*upgrade)(DataNode& data, u32 fromVersion) = nullptr;
    std::vector<FieldInfo> fields;

    // Lifetime functions. They receive the TypeInfo itself, so one function serves every type whose layout
    // is only known at run time (script components, see DynamicType.h).
    void (*construct)(const TypeInfo& type, void* memory) = nullptr; // default-construct in place
    void (*destruct)(const TypeInfo& type, void* object) = nullptr;
    void (*copy)(const TypeInfo& type, void* destination, const void* source) = nullptr; // copy-assign
    // Owned by whoever registered the type. Run-time types keep their default field values here.
    const void* userData = nullptr;

    void Construct(void* memory) const { construct(*this, memory); }
    void Destruct(void* object) const { destruct(*this, object); }
    void Copy(void* destination, const void* source) const { copy(*this, destination, source); }

    const FieldInfo* FindField(std::string_view fieldName) const;
};

// Maps C++ types onto field kinds. Specialize it for engine types defined above this module, the way the
// scene module does for its Entity handle.
template<typename T>
struct FieldTraits
{
};

// clang-format off
template<> struct FieldTraits<bool> { static constexpr FieldKind kKind = FieldKind::Bool; };
template<> struct FieldTraits<i32> { static constexpr FieldKind kKind = FieldKind::I32; };
template<> struct FieldTraits<u32> { static constexpr FieldKind kKind = FieldKind::U32; };
template<> struct FieldTraits<f32> { static constexpr FieldKind kKind = FieldKind::F32; };
template<> struct FieldTraits<std::string> { static constexpr FieldKind kKind = FieldKind::String; };
template<> struct FieldTraits<Vec2> { static constexpr FieldKind kKind = FieldKind::Vec2; };
template<> struct FieldTraits<Vec3> { static constexpr FieldKind kKind = FieldKind::Vec3; };
template<> struct FieldTraits<Vec4> { static constexpr FieldKind kKind = FieldKind::Vec4; };
template<> struct FieldTraits<Quat> { static constexpr FieldKind kKind = FieldKind::Quat; };
template<> struct FieldTraits<AssetRef> { static constexpr FieldKind kKind = FieldKind::Asset; };
// clang-format on

template<typename T>
concept TraitsField = requires {
    { FieldTraits<T>::kKind } -> std::convertible_to<FieldKind>;
};

template<typename T>
struct IsStdVector : std::false_type
{
};
template<typename E, typename A>
struct IsStdVector<std::vector<E, A>> : std::true_type
{
};

// A type that can be the value of a field or a list element.
template<typename T>
concept ScalarField = TraitsField<T> || std::is_enum_v<T> || Reflected<T>;

template<typename T>
concept SupportedField = ScalarField<T> || (IsStdVector<T>::value && ScalarField<typename T::value_type> &&
                                            !std::same_as<typename T::value_type, bool>);

template<typename T>
class TypeBuilder;
template<typename E>
class EnumBuilder;

class TypeRegistry
{
public:
    TypeRegistry() = default;
    AE_NON_COPYABLE(TypeRegistry);

    // The registry the engine uses. Tests may make their own.
    static TypeRegistry& Global();

    // Registers T (or returns the builder for the existing registration, replacing its fields).
    template<Reflected T>
    TypeBuilder<T> Struct();

    // Registers an enum under `name`. Register enums before the structs that use them.
    template<typename E>
        requires std::is_enum_v<E>
    EnumBuilder<E> Enum(std::string_view name);

    // Run-time registration (C# types). Replaces an existing type with the same ID; the TypeInfo stays at the
    // same address, so pointers to it stay valid.
    TypeInfo& Register(TypeInfo info);
    bool Unregister(TypeId id);
    // Run-time enum registration (C# enums), keyed by name. Replaces an existing enum with the same name in
    // place.
    EnumInfo& RegisterEnum(EnumInfo info);

    const TypeInfo* Find(TypeId id) const;
    const TypeInfo* FindByName(std::string_view name) const { return Find(TypeId::FromName(name)); }
    const EnumInfo* FindEnum(TypeId id) const;

    template<Reflected T>
    const TypeInfo* Get() const
    {
        return Find(TypeIdOf<T>());
    }

    template<typename E>
    const EnumInfo* GetEnum() const
    {
        const auto it = m_enumsByKey.find(EnumKey<E>());
        return it != m_enumsByKey.end() ? it->second : nullptr;
    }

    usize TypeCount() const { return m_types.size(); }

private:
    template<typename T>
    friend class TypeBuilder;
    template<typename E>
    friend class EnumBuilder;

    template<typename E>
    static const void* EnumKey()
    {
        static const char key = 0;
        return &key;
    }

    TypeInfo& GetOrAdd(TypeId id);
    EnumInfo& GetOrAddEnum(const void* key, std::string_view name);

    std::unordered_map<TypeId, std::unique_ptr<TypeInfo>> m_types;
    std::unordered_map<TypeId, std::unique_ptr<EnumInfo>> m_enums;
    std::unordered_map<const void*, EnumInfo*> m_enumsByKey;
};

template<typename E>
class EnumBuilder
{
public:
    EnumBuilder(EnumInfo& info)
        : m_info(info)
    {
    }

    EnumBuilder& Value(std::string_view name, E value)
    {
        m_info.values.push_back({std::string(name), static_cast<i64>(value)});
        return *this;
    }

private:
    EnumInfo& m_info;
};

template<typename T>
class TypeBuilder
{
public:
    TypeBuilder(TypeRegistry& registry, TypeInfo& info)
        : m_registry(registry)
        , m_info(info)
    {
    }

    template<typename V>
        requires SupportedField<V>
    TypeBuilder& Field(std::string_view name, V T::*member)
    {
        // Offset of the member inside a real instance (well defined, unlike offsetof on non-standard-layout
        // types).
        static const T prototype{};
        FieldInfo field;
        field.name = std::string(name);
        field.offset = static_cast<u32>(reinterpret_cast<const u8*>(&(prototype.*member)) -
                                        reinterpret_cast<const u8*>(&prototype));
        if constexpr (IsStdVector<V>::value)
        {
            using Element = typename V::value_type;
            field.type = {FieldKind::List, {}, nullptr, static_cast<u32>(sizeof(V))};
            field.element = Describe<Element>();
            field.list.size = [](const void* list) { return static_cast<const V*>(list)->size(); };
            field.list.resize = [](void* list, usize count) { static_cast<V*>(list)->resize(count); };
            field.list.at = [](void* list, usize index) -> void* { return &(*static_cast<V*>(list))[index]; };
            field.list.atConst = [](const void* list, usize index) -> const void*
            { return &(*static_cast<const V*>(list))[index]; };
        }
        else
        {
            field.type = Describe<V>();
        }
        m_info.fields.push_back(std::move(field));
        return *this;
    }

    // Modifiers for the field added last.
    TypeBuilder& Flags(FieldFlags flags)
    {
        Last().flags = Last().flags | flags;
        return *this;
    }
    TypeBuilder& Color() { return Flags(FieldFlags::Color); }
    TypeBuilder& NoSerialize() { return Flags(FieldFlags::NoSerialize); }
    TypeBuilder& Hidden() { return Flags(FieldFlags::HideInInspector); }
    TypeBuilder& Range(f32 min, f32 max)
    {
        Last().rangeMin = min;
        Last().rangeMax = max;
        return Flags(FieldFlags::HasRange);
    }
    // For an AssetRef field: the asset type the Inspector offers ("Mesh", "Texture", "Material", ...).
    TypeBuilder& AssetType(std::string_view type)
    {
        Last().assetType = std::string(type);
        return *this;
    }
    TypeBuilder& Tooltip(std::string_view text)
    {
        Last().tooltip = std::string(text);
        return *this;
    }

    TypeBuilder& Version(u32 version, void (*upgrade)(DataNode&, u32) = nullptr)
    {
        m_info.version = version;
        m_info.upgrade = upgrade;
        return *this;
    }

    const TypeInfo& Info() const { return m_info; }

private:
    FieldInfo& Last()
    {
        AE_ASSERT_MSG(!m_info.fields.empty(), "Add a field before setting its options");
        return m_info.fields.back();
    }

    template<typename V>
    ValueType Describe()
    {
        ValueType type;
        type.size = static_cast<u32>(sizeof(V));
        if constexpr (TraitsField<V>)
        {
            type.kind = FieldTraits<V>::kKind;
        }
        else if constexpr (std::is_enum_v<V>)
        {
            type.kind = FieldKind::Enum;
            type.enumInfo = m_registry.template GetEnum<V>();
            AE_ASSERT_MSG(type.enumInfo != nullptr, "Register the enum before the struct field that uses it");
        }
        else
        {
            type.kind = FieldKind::Struct;
            type.structType = TypeIdOf<V>();
        }
        return type;
    }

    TypeRegistry& m_registry;
    TypeInfo& m_info;
};

template<Reflected T>
TypeBuilder<T> TypeRegistry::Struct()
{
    static_assert(std::is_default_constructible_v<T>, "Reflected types need a default constructor");
    TypeInfo& info = GetOrAdd(TypeIdOf<T>());
    info.name = std::string(T::kTypeName);
    info.size = static_cast<u32>(sizeof(T));
    info.alignment = static_cast<u32>(alignof(T));
    info.origin = TypeOrigin::Native;
    info.fields.clear();
    info.construct = [](const TypeInfo&, void* memory) { new (memory) T(); };
    info.destruct = [](const TypeInfo&, void* object) { static_cast<T*>(object)->~T(); };
    info.copy = [](const TypeInfo&, void* destination, const void* source)
    { *static_cast<T*>(destination) = *static_cast<const T*>(source); };
    info.userData = nullptr;
    return TypeBuilder<T>(*this, info);
}

template<typename E>
    requires std::is_enum_v<E>
EnumBuilder<E> TypeRegistry::Enum(std::string_view name)
{
    EnumInfo& info = GetOrAddEnum(EnumKey<E>(), name);
    info.size = static_cast<u32>(sizeof(E));
    info.isSigned = std::is_signed_v<std::underlying_type_t<E>>;
    info.values.clear();
    return EnumBuilder<E>(info);
}

} // namespace aether::refl
