#pragma once

#include <aether/reflection/TypeInfo.h>

#include <span>
#include <string>
#include <string_view>

// Types whose layout is only known at run time: C# script components (milestone 5).
//
// The scripting layer describes a script's public fields; MakeDynamicType lays them out in a native buffer
// (in order, each at its natural alignment) and fills in the TypeInfo, including the lifetime functions. The
// result is an ordinary TypeInfo: the serializer, the Inspector, undo and the scene's component pools treat
// it like any C++ type.
//
// Values are stored as their C++ counterparts: bool, i32, u32, f32, Vec2, Vec3, Vec4, Quat, std::string,
// AssetRef, an Entity handle (u32) and enums as integers of their size. Lists are std::vector of the element
// type (enums of 1, 2, 4 or 8 bytes become vectors of that unsigned integer). Nested structs are not
// supported yet.
//
// When TypeInfo::userData is set it must point to an instance of the type holding its default values:
// constructing an object then copies them (that is how a C# field initializer such as `speed = 90` becomes
// the default of a new component).

namespace aether::refl
{

struct DynamicFieldDesc
{
    std::string name;
    FieldKind kind = FieldKind::F32;
    FieldKind elementKind = FieldKind::F32; // kind == List
    const EnumInfo* enumInfo = nullptr;     // kind == Enum, or a list of enums
    FieldFlags flags = FieldFlags::None;
    f32 rangeMin = 0.0f;
    f32 rangeMax = 0.0f;
    std::string tooltip;
};

// True when values of this kind can be stored in a dynamic type (as a field, or as a list element when
// `asListElement`).
bool IsDynamicKindSupported(FieldKind kind, bool asListElement);

// Lays out the fields and fills in name, size, alignment, fields and the lifetime functions. Unsupported
// fields are left out (and listed in `skipped` when given). The ID is set when the type is registered.
TypeInfo MakeDynamicType(std::string_view name, std::span<const DynamicFieldDesc> fields,
                         std::string* skipped = nullptr);

// Size in bytes of one value of `kind` in a dynamic type (enums need their EnumInfo).
u32 DynamicValueSize(FieldKind kind, const EnumInfo* enumInfo);

// Access to the std::vector a dynamic type stores for a list of `elementKind` (elements of `elementSize`
// bytes; it matters for enums). Null when such lists are not supported.
const ListOps* FindDynamicListOps(FieldKind elementKind, u32 elementSize);

// Owns one constructed instance of a type, at the type's alignment (script defaults, scratch copies).
class TypeInstance
{
public:
    TypeInstance() = default;
    explicit TypeInstance(const TypeInfo& type);
    ~TypeInstance();
    TypeInstance(TypeInstance&& other) noexcept;
    TypeInstance& operator=(TypeInstance&& other) noexcept;
    TypeInstance(const TypeInstance&) = delete;
    TypeInstance& operator=(const TypeInstance&) = delete;

    void* Get() { return m_data; }
    const void* Get() const { return m_data; }
    explicit operator bool() const { return m_data != nullptr; }
    void Reset();

private:
    const TypeInfo* m_type = nullptr; // the caller keeps the TypeInfo alive while the instance exists
    void* m_data = nullptr;
};

} // namespace aether::refl
