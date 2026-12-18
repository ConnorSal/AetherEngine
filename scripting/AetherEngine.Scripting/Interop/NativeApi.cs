using System.Runtime.InteropServices;

// The binding layer's tables. These mirror engine/scripting/src/Interop.h field for field; both sides check
// the sizes at startup. Strings cross as UTF-8 pointer plus length; booleans as int.

namespace AetherEngine.Interop
{
    /// <summary>Field kinds, the same numbers as aether::refl::FieldKind.</summary>
    internal enum FieldKind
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
        Asset,
        Entity,
        Struct,
        List,
    }

    /// <summary>Field flags, the same bits as aether::refl::FieldFlags.</summary>
    [System.Flags]
    internal enum FieldFlags : uint
    {
        None = 0,
        NoSerialize = 1u << 0,
        HideInInspector = 1u << 1,
        ReadOnly = 1u << 2,
        Color = 1u << 3,
        HasRange = 1u << 4,
    }

    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct ManagedFieldDesc
    {
        public byte* Name;
        public int NameLength;
        public int Kind;
        public int ElementKind;
        public uint Flags;
        public ulong EnumId;
        public float RangeMin;
        public float RangeMax;
        public byte* Tooltip;
        public int TooltipLength;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct ManagedTypeDesc
    {
        public byte* Name;
        public int NameLength;
        public int FieldCount;
        public ManagedFieldDesc* Fields;
        public int AssemblyIndex;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct ManagedEnumDesc
    {
        public byte* Name;
        public int NameLength;
        public int Size;
        public int IsSigned;
        public int Count;
        public byte** ValueNames;
        public int* ValueNameLengths;
        public long* Values;
    }

    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct AssemblyImage
    {
        public byte* Name;
        public int NameLength;
        public byte* Image;
        public long ImageLength;
        public byte* Symbols;
        public long SymbolsLength;
    }

    internal enum RegisterStatus
    {
        Ok = 0,
        NameTaken = 1,
        Duplicate = 2,
        InvalidName = 3,
    }

    /// <summary>Engine functions that C# calls.</summary>
    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct NativeApi
    {
        public uint Size;
        public uint Version;

        public uint TransformPositionOffset;
        public uint TransformRotationOffset;
        public uint TransformScaleOffset;
        public uint MeshRendererMeshOffset;
        public uint MeshRendererBaseColorOffset;
        public uint MeshRendererMetallicOffset;
        public uint MeshRendererRoughnessOffset;
        public uint StringSize;
        public uint AssetRefSize;
        public uint MeshRendererMaterialOffset;
        public ulong MeshRendererTypeId;

        public delegate* unmanaged<int, byte*, int, void> Log;
        public delegate* unmanaged<int> IsMainThread;

        public delegate* unmanaged<void*, int, byte*, int, void> StringSet;
        public delegate* unmanaged<void*, int, byte**, int> StringGet;
        public delegate* unmanaged<void*, int, int, int> ListSize;
        public delegate* unmanaged<void*, int, int, int, void> ListResize;
        public delegate* unmanaged<void*, int, int, int, void*> ListAt;

        public delegate* unmanaged<ManagedEnumDesc*, int> RegisterEnum;
        public delegate* unmanaged<ManagedTypeDesc*, uint*, void**, int> RegisterScriptType;

        public delegate* unmanaged<byte*, int, uint, uint> EntityCreate;
        public delegate* unmanaged<uint, void> EntityDestroy;
        public delegate* unmanaged<uint, int> EntityIsAlive;
        public delegate* unmanaged<uint, byte**, int> EntityGetName;
        public delegate* unmanaged<uint, byte*, int, void> EntitySetName;
        public delegate* unmanaged<byte*, int, uint> EntityFind;
        public delegate* unmanaged<uint, uint> EntityGetParent;
        public delegate* unmanaged<uint, uint, int, int> EntitySetParent;
        public delegate* unmanaged<uint, ulong> EntityGetStableId;
        public delegate* unmanaged<ulong, uint> EntityFindByStableId;

        public delegate* unmanaged<uint, void*> TransformGet;
        public delegate* unmanaged<uint, float*, void> TransformGetWorldMatrix;
        public delegate* unmanaged<uint, ulong, void*> ComponentGet;
        public delegate* unmanaged<uint, ulong, void*> ComponentAdd;
        public delegate* unmanaged<uint, ulong, int> ComponentRemove;
    }

    /// <summary>C# functions that the engine calls.</summary>
    [StructLayout(LayoutKind.Sequential)]
    internal unsafe struct ManagedApi
    {
        public uint Size;
        public uint Version;
        public delegate* unmanaged<AssemblyImage*, int, int> LoadAssemblies;
        public delegate* unmanaged<int> UnloadAssemblies;
        public delegate* unmanaged<ulong, uint, void*, nint> CreateInstance;
        public delegate* unmanaged<nint, void> DestroyInstance;
        public delegate* unmanaged<nint, void*, void> SyncInstance;
        public delegate* unmanaged<float, void> Update;
    }
}
