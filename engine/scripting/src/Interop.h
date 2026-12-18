#pragma once

#include <aether/core/Types.h>

// The binding layer between the engine and the C# runtime: two tables of plain C function pointers.
//
//   NativeApi   engine functions that C# calls (filled here, passed to C# once at startup)
//   ManagedApi  C# functions ([UnmanagedCallersOnly]) that the engine calls (filled by C# at startup)
//
// The only call made by name is the bootstrap, AetherEngine.Interop.Host.Initialize, which hostfxr resolves
// once. Everything after that goes through these tables. The layouts are mirrored field for field in
// scripting/AetherEngine.Scripting/Interop/NativeApi.cs; both sides check the struct sizes at startup.
// Strings cross as UTF-8 pointer plus length (not null-terminated). Booleans cross as i32.

namespace aether::scripting
{

inline constexpr u32 kInteropVersion = 2; // 2: AssetRef is a 128-bit GUID (milestone 6)

struct ManagedFieldDesc
{
    const char* name;
    i32 nameLength;
    i32 kind;        // refl::FieldKind
    i32 elementKind; // refl::FieldKind of the elements (List)
    u32 flags;       // refl::FieldFlags
    u64 enumId;      // Enum, or a list of enums: the TypeId of an enum registered before
    f32 rangeMin;
    f32 rangeMax;
    const char* tooltip;
    i32 tooltipLength;
};

struct ManagedTypeDesc
{
    const char* name; // the C# full name
    i32 nameLength;
    i32 fieldCount;
    const ManagedFieldDesc* fields;
    i32 assemblyIndex; // index into the AssemblyImage array of the loadAssemblies call
};

struct ManagedEnumDesc
{
    const char* name;
    i32 nameLength;
    i32 size; // bytes of the underlying type
    i32 isSigned;
    i32 count;
    const char* const* valueNames;
    const i32* valueNameLengths;
    const i64* values;
};

struct AssemblyImage
{
    const char* name; // file name, for messages
    i32 nameLength;
    const u8* image;
    i64 imageLength;
    const u8* symbols; // the .pdb, or null
    i64 symbolsLength;
};

enum class RegisterStatus : i32
{
    Ok = 0,
    NameTaken = 1, // a built-in component has this name
    Duplicate = 2, // another script assembly already defines this type
    InvalidName = 3,
};

struct NativeApi
{
    u32 size; // sizeof(NativeApi)
    u32 version;

    // Layout of engine structs that C# reads and writes in place.
    u32 transformPositionOffset;
    u32 transformRotationOffset;
    u32 transformScaleOffset;
    u32 meshRendererMeshOffset;
    u32 meshRendererBaseColorOffset;
    u32 meshRendererMetallicOffset;
    u32 meshRendererRoughnessOffset;
    u32 stringSize;   // sizeof(std::string), the stride of a list of strings
    u32 assetRefSize; // 16: AssetRef is a GUID, read and written in place
    u32 meshRendererMaterialOffset;
    u64 meshRendererTypeId;

    // Logging (any thread).
    void (*log)(i32 level, const char* text, i32 length);
    i32 (*isMainThread)();

    // Values inside component data. `kind` is FieldKind::String.
    void (*stringSet)(void* value, i32 kind, const char* text, i32 length);
    i32 (*stringGet)(const void* value, i32 kind, const char** text);
    i32 (*listSize)(const void* list, i32 elementKind, i32 elementSize);
    void (*listResize)(void* list, i32 elementKind, i32 elementSize, i32 count);
    void* (*listAt)(void* list, i32 elementKind, i32 elementSize, i32 index);

    // Script types (called while C# loads assemblies).
    i32 (*registerEnum)(const ManagedEnumDesc* desc);
    // Fills outOffsets (one per field; ~0u for a field the engine cannot store) and outDefaults (the buffer
    // that holds the type's default values, for C# to fill in). Returns a RegisterStatus.
    i32 (*registerScriptType)(const ManagedTypeDesc* desc, u32* outOffsets, void** outDefaults);

    // Game objects. Entities cross as their u32 handle; 0 is null.
    u32 (*entityCreate)(const char* name, i32 length, u32 parent);
    void (*entityDestroy)(u32 entity);
    i32 (*entityIsAlive)(u32 entity);
    i32 (*entityGetName)(u32 entity, const char** text);
    void (*entitySetName)(u32 entity, const char* name, i32 length);
    u32 (*entityFind)(const char* name, i32 length);
    u32 (*entityGetParent)(u32 entity);
    i32 (*entitySetParent)(u32 entity, u32 parent, i32 keepWorldTransform);
    u64 (*entityGetStableId)(u32 entity);
    u32 (*entityFindByStableId)(u64 id);

    // Components. Pointers are valid until components of the same type are added or removed.
    void* (*transformGet)(u32 entity);
    void (*transformGetWorldMatrix)(u32 entity, f32* columnMajor16);
    void* (*componentGet)(u32 entity, u64 typeId);
    // Adds a component (built-in or script) with default values. A script component gets its instance at
    // once while scripts run.
    void* (*componentAdd)(u32 entity, u64 typeId);
    i32 (*componentRemove)(u32 entity, u64 typeId);
};

struct ManagedApi
{
    u32 size; // sizeof(ManagedApi), filled by C#
    u32 version;

    // Loads each image into its own collectible AssemblyLoadContext (dependencies first) and registers its
    // script types. Returns how many loaded.
    i32 (*loadAssemblies)(const AssemblyImage* images, i32 count);
    // Unloads every script assembly. Returns how many load contexts are still alive afterwards (0 when all
    // were collected).
    i32 (*unloadAssemblies)();
    // Creates the C# object for a script component, fills its fields from `data` and runs OnCreate. Returns
    // a handle, or null when the object could not be created.
    void* (*createInstance)(u64 typeId, u32 entity, const void* data);
    // Runs OnDestroy and releases the object.
    void (*destroyInstance)(void* handle);
    // Writes the object's field values into `data`.
    void (*syncInstance)(void* handle, void* data);
    // Runs OnUpdate(dt) on every instance.
    void (*update)(f32 dt);
};

// The bootstrap method: AetherEngine.Interop.Host.Initialize. Returns 0 on success.
using InitializeFn = i32 (*)(const NativeApi* native, ManagedApi* managed);

} // namespace aether::scripting
