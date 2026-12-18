using System;
using System.Collections;
using System.Collections.Generic;
using System.Numerics;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Text;

namespace AetherEngine.Interop
{
    /// <summary>
    /// A script component type: a class derived from <see cref="Script"/> and the native layout of its public
    /// fields. Reflection is used here to describe data (which fields exist and their values), never to call
    /// methods by name; the lifecycle goes through the Script base class's virtual methods.
    /// </summary>
    internal sealed unsafe class ScriptType
    {
        internal sealed class Field
        {
            public FieldInfo Info = null!;
            public FieldKind Kind;
            public FieldKind ElementKind;
            public int ElementSize;
            public Type ElementType = typeof(void);
            public uint Offset = uint.MaxValue; // uint.MaxValue: the engine does not store it
        }

        public readonly Type Type;
        public readonly string Name;
        public readonly ulong Id;
        public readonly Field[] Fields;

        private ScriptType(Type type, string name, Field[] fields)
        {
            Type = type;
            Name = name;
            Id = TypeIds.FromName(name);
            Fields = fields;
        }

        /// <summary>The name scene files store: the full C# name, with '.' for nested classes.</summary>
        internal static string NameOf(Type type)
        {
            return (type.FullName ?? type.Name).Replace('+', '.');
        }

        /// <summary>
        /// Describes the type's public fields to the engine and fills in the defaults buffer the engine
        /// returns from a new instance. Returns null (after logging why) when the type cannot be registered.
        /// </summary>
        internal static ScriptType? Register(Type type, int assemblyIndex, HashSet<Type> registeredEnums)
        {
            string name = NameOf(type);
            List<Field> fields = new List<Field>();
            List<(string tooltip, float min, float max, FieldFlags flags)> extras = new();
            foreach (FieldInfo info in GetSerializableFields(type))
            {
                if (!TryDescribe(info.FieldType, out FieldKind kind, out FieldKind elementKind, out Type elementType,
                                 out FieldFlags flags))
                {
                    Log.Warning($"{name}.{info.Name}: fields of type {info.FieldType.Name} cannot be shown or saved " +
                                "yet (use bool, int, uint, float, string, Vector2/3/4, Quaternion, Color, an enum, " +
                                "AssetRef, GameObject or a List of those); it is left out.");
                    continue;
                }
                if (info.GetCustomAttribute<HideInInspectorAttribute>() != null)
                {
                    flags |= FieldFlags.HideInInspector;
                }
                float min = 0, max = 0;
                if (info.GetCustomAttribute<RangeAttribute>() is RangeAttribute range)
                {
                    flags |= FieldFlags.HasRange;
                    min = range.Min;
                    max = range.Max;
                }
                string tooltip = info.GetCustomAttribute<TooltipAttribute>()?.Text ?? string.Empty;
                if (kind == FieldKind.Enum)
                {
                    RegisterEnum(info.FieldType, registeredEnums);
                }
                if (kind == FieldKind.List && elementKind == FieldKind.Enum)
                {
                    RegisterEnum(elementType, registeredEnums);
                }
                Field field = new Field
                {
                    Info = info,
                    Kind = kind,
                    ElementKind = elementKind,
                    ElementType = elementType,
                    ElementSize = kind == FieldKind.List ? ValueSize(elementKind, elementType) : 0,
                };
                fields.Add(field);
                extras.Add((tooltip, min, max, flags));
            }

            ScriptType result = new ScriptType(type, name, fields.ToArray());

            // Hand the descriptions to the engine. Everything is pinned for the duration of the call.
            byte[] nameBytes = Encoding.UTF8.GetBytes(name);
            byte[][] fieldNames = new byte[fields.Count][];
            byte[][] tooltips = new byte[fields.Count][];
            for (int i = 0; i < fields.Count; ++i)
            {
                fieldNames[i] = Encoding.UTF8.GetBytes(fields[i].Info.Name);
                tooltips[i] = Encoding.UTF8.GetBytes(extras[i].tooltip);
            }
            ManagedFieldDesc[] descs = new ManagedFieldDesc[fields.Count];
            uint[] offsets = new uint[Math.Max(fields.Count, 1)];
            List<System.Runtime.InteropServices.GCHandle> pins = new();
            try
            {
                for (int i = 0; i < fields.Count; ++i)
                {
                    System.Runtime.InteropServices.GCHandle namePin =
                        System.Runtime.InteropServices.GCHandle.Alloc(fieldNames[i], System.Runtime.InteropServices.GCHandleType.Pinned);
                    System.Runtime.InteropServices.GCHandle tooltipPin =
                        System.Runtime.InteropServices.GCHandle.Alloc(tooltips[i], System.Runtime.InteropServices.GCHandleType.Pinned);
                    pins.Add(namePin);
                    pins.Add(tooltipPin);
                    Field field = fields[i];
                    descs[i] = new ManagedFieldDesc
                    {
                        Name = (byte*)namePin.AddrOfPinnedObject(),
                        NameLength = fieldNames[i].Length,
                        Kind = (int)field.Kind,
                        ElementKind = (int)field.ElementKind,
                        Flags = (uint)extras[i].flags,
                        EnumId = field.Kind == FieldKind.Enum ? TypeIds.FromName(NameOf(field.Info.FieldType))
                               : field.Kind == FieldKind.List && field.ElementKind == FieldKind.Enum
                                   ? TypeIds.FromName(NameOf(field.ElementType))
                                   : 0,
                        RangeMin = extras[i].min,
                        RangeMax = extras[i].max,
                        Tooltip = (byte*)tooltipPin.AddrOfPinnedObject(),
                        TooltipLength = tooltips[i].Length,
                    };
                }
                void* defaults = null;
                int status;
                fixed (byte* namePointer = nameBytes)
                fixed (ManagedFieldDesc* descPointer = descs)
                fixed (uint* offsetPointer = offsets)
                {
                    ManagedTypeDesc desc = new ManagedTypeDesc
                    {
                        Name = namePointer,
                        NameLength = nameBytes.Length,
                        FieldCount = fields.Count,
                        Fields = descPointer,
                        AssemblyIndex = assemblyIndex,
                    };
                    status = Native.Api.RegisterScriptType(&desc, offsetPointer, &defaults);
                }
                switch ((RegisterStatus)status)
                {
                case RegisterStatus.Ok:
                    break;
                case RegisterStatus.NameTaken:
                    Log.Error($"The script {name} has the name of a built-in component; rename it or put it in a namespace.");
                    return null;
                case RegisterStatus.Duplicate:
                    Log.Error($"The script {name} is defined by two assemblies; only the first one is used.");
                    return null;
                default:
                    Log.Error($"The script {name} could not be registered (error {status}).");
                    return null;
                }
                for (int i = 0; i < fields.Count; ++i)
                {
                    fields[i].Offset = offsets[i];
                }

                // Default values: whatever a new instance holds after its field initializers and constructor ran.
                if (defaults != null)
                {
                    object? prototype = null;
                    try
                    {
                        prototype = Activator.CreateInstance(type);
                    }
                    catch (Exception e)
                    {
                        Log.Warning($"{name}: the constructor threw, so new components start with zero values: {e.InnerException?.Message ?? e.Message}");
                    }
                    if (prototype != null)
                    {
                        result.WriteFields(prototype, (byte*)defaults);
                    }
                }
            }
            finally
            {
                foreach (System.Runtime.InteropServices.GCHandle pin in pins)
                {
                    pin.Free();
                }
            }
            return result;
        }

        /// <summary>Public instance fields, base classes first, each class in declaration order.</summary>
        private static List<FieldInfo> GetSerializableFields(Type type)
        {
            List<Type> chain = new List<Type>();
            for (Type? t = type; t != null && t != typeof(Script) && t != typeof(object); t = t.BaseType)
            {
                chain.Add(t);
            }
            chain.Reverse();
            List<FieldInfo> result = new List<FieldInfo>();
            foreach (Type t in chain)
            {
                FieldInfo[] declared = t.GetFields(BindingFlags.Public | BindingFlags.Instance | BindingFlags.DeclaredOnly);
                Array.Sort(declared, (a, b) => a.MetadataToken.CompareTo(b.MetadataToken));
                foreach (FieldInfo field in declared)
                {
                    if (field.IsInitOnly || field.IsLiteral ||
                        field.GetCustomAttribute<NonSerializedAttribute>() != null)
                    {
                        continue;
                    }
                    result.Add(field);
                }
            }
            return result;
        }

        private static bool TryDescribeScalar(Type type, out FieldKind kind, out FieldFlags flags)
        {
            flags = FieldFlags.None;
            if (type == typeof(bool)) kind = FieldKind.Bool;
            else if (type == typeof(int)) kind = FieldKind.I32;
            else if (type == typeof(uint)) kind = FieldKind.U32;
            else if (type == typeof(float)) kind = FieldKind.F32;
            else if (type == typeof(string)) kind = FieldKind.String;
            else if (type == typeof(Vector2)) kind = FieldKind.Vec2;
            else if (type == typeof(Vector3)) kind = FieldKind.Vec3;
            else if (type == typeof(Vector4)) kind = FieldKind.Vec4;
            else if (type == typeof(Quaternion)) kind = FieldKind.Quat;
            else if (type == typeof(Color))
            {
                kind = FieldKind.Vec4;
                flags = FieldFlags.Color;
            }
            else if (type == typeof(AssetRef)) kind = FieldKind.Asset;
            else if (type == typeof(GameObject)) kind = FieldKind.Entity;
            else if (type.IsEnum) kind = FieldKind.Enum;
            else
            {
                kind = FieldKind.Struct;
                return false;
            }
            return true;
        }

        private static bool TryDescribe(Type type, out FieldKind kind, out FieldKind elementKind, out Type elementType,
                                        out FieldFlags flags)
        {
            elementKind = FieldKind.Bool;
            elementType = typeof(void);
            if (TryDescribeScalar(type, out kind, out flags))
            {
                return true;
            }
            if (type.IsGenericType && type.GetGenericTypeDefinition() == typeof(List<>))
            {
                elementType = type.GetGenericArguments()[0];
                if (TryDescribeScalar(elementType, out elementKind, out FieldFlags elementFlags) &&
                    elementKind != FieldKind.Bool)
                {
                    kind = FieldKind.List;
                    flags = elementFlags; // a list of colours shows colour pickers
                    return true;
                }
            }
            return false;
        }

        private static int ValueSize(FieldKind kind, Type type)
        {
            switch (kind)
            {
            case FieldKind.Bool: return 1;
            case FieldKind.Vec2: return 8;
            case FieldKind.Vec3: return 12;
            case FieldKind.Vec4:
            case FieldKind.Quat: return 16;
            case FieldKind.String: return (int)Native.Api.StringSize;
            case FieldKind.Asset: return (int)Native.Api.AssetRefSize;
            case FieldKind.Enum: return Marshal_SizeOfEnum(type);
            default: return 4;
            }
        }

        private static int Marshal_SizeOfEnum(Type enumType)
        {
            Type underlying = Enum.GetUnderlyingType(enumType);
            if (underlying == typeof(byte) || underlying == typeof(sbyte)) return 1;
            if (underlying == typeof(short) || underlying == typeof(ushort)) return 2;
            if (underlying == typeof(long) || underlying == typeof(ulong)) return 8;
            return 4;
        }

        private static bool IsSignedEnum(Type enumType)
        {
            Type underlying = Enum.GetUnderlyingType(enumType);
            return underlying == typeof(sbyte) || underlying == typeof(short) || underlying == typeof(int) ||
                   underlying == typeof(long);
        }

        private static long EnumToLong(object value)
        {
            Type underlying = Enum.GetUnderlyingType(value.GetType());
            return underlying == typeof(ulong) ? unchecked((long)Convert.ToUInt64(value)) : Convert.ToInt64(value);
        }

        private static void RegisterEnum(Type enumType, HashSet<Type> registered)
        {
            if (!registered.Add(enumType))
            {
                return;
            }
            string[] names = Enum.GetNames(enumType);
            Array values = Enum.GetValues(enumType);
            byte[] nameBytes = Encoding.UTF8.GetBytes(NameOf(enumType));
            byte[][] valueNames = new byte[names.Length][];
            List<System.Runtime.InteropServices.GCHandle> pins = new();
            try
            {
                nint[] namePointers = new nint[Math.Max(names.Length, 1)];
                int[] nameLengths = new int[Math.Max(names.Length, 1)];
                long[] longValues = new long[Math.Max(names.Length, 1)];
                for (int i = 0; i < names.Length; ++i)
                {
                    valueNames[i] = Encoding.UTF8.GetBytes(names[i]);
                    System.Runtime.InteropServices.GCHandle pin =
                        System.Runtime.InteropServices.GCHandle.Alloc(valueNames[i], System.Runtime.InteropServices.GCHandleType.Pinned);
                    pins.Add(pin);
                    namePointers[i] = pin.AddrOfPinnedObject();
                    nameLengths[i] = valueNames[i].Length;
                    longValues[i] = EnumToLong(values.GetValue(i)!);
                }
                fixed (byte* namePointer = nameBytes)
                fixed (nint* pointers = namePointers)
                fixed (int* lengths = nameLengths)
                fixed (long* valuePointer = longValues)
                {
                    ManagedEnumDesc desc = new ManagedEnumDesc
                    {
                        Name = namePointer,
                        NameLength = nameBytes.Length,
                        Size = Marshal_SizeOfEnum(enumType),
                        IsSigned = IsSignedEnum(enumType) ? 1 : 0,
                        Count = names.Length,
                        ValueNames = (byte**)pointers,
                        ValueNameLengths = lengths,
                        Values = valuePointer,
                    };
                    Native.Api.RegisterEnum(&desc);
                }
            }
            finally
            {
                foreach (System.Runtime.InteropServices.GCHandle pin in pins)
                {
                    pin.Free();
                }
            }
        }

        // Field values <-> component data ------------------------------------------------------------------

        /// <summary>Copies the object's field values into the component data laid out by the engine.</summary>
        internal void WriteFields(object script, byte* data)
        {
            foreach (Field field in Fields)
            {
                if (field.Offset == uint.MaxValue)
                {
                    continue;
                }
                try
                {
                    byte* target = data + field.Offset;
                    object? value = field.Info.GetValue(script);
                    if (field.Kind == FieldKind.List)
                    {
                        WriteList(field, value as IList, target);
                    }
                    else
                    {
                        WriteValue(field.Kind, value, target);
                    }
                }
                catch (Exception e)
                {
                    Log.Warning($"{Name}.{field.Info.Name} could not be saved: {e.Message}");
                }
            }
        }

        /// <summary>Sets the object's fields from component data.</summary>
        internal void ReadFields(object script, byte* data)
        {
            foreach (Field field in Fields)
            {
                if (field.Offset == uint.MaxValue)
                {
                    continue;
                }
                try
                {
                    byte* source = data + field.Offset;
                    object? value = field.Kind == FieldKind.List
                                        ? ReadList(field, source)
                                        : ReadValue(field.Kind, field.Info.FieldType, source);
                    field.Info.SetValue(script, value);
                }
                catch (Exception e)
                {
                    Log.Warning($"{Name}.{field.Info.Name} could not be set: {e.Message}");
                }
            }
        }

        private static void WriteList(Field field, IList? list, byte* target)
        {
            int count = list?.Count ?? 0;
            Native.Api.ListResize(target, (int)field.ElementKind, field.ElementSize, count);
            for (int i = 0; i < count; ++i)
            {
                byte* element = (byte*)Native.Api.ListAt(target, (int)field.ElementKind, field.ElementSize, i);
                if (element != null)
                {
                    WriteValue(field.ElementKind, list![i], element);
                }
            }
        }

        private static object ReadList(Field field, byte* source)
        {
            IList list = (IList)Activator.CreateInstance(field.Info.FieldType)!;
            int count = Native.Api.ListSize(source, (int)field.ElementKind, field.ElementSize);
            for (int i = 0; i < count; ++i)
            {
                byte* element = (byte*)Native.Api.ListAt(source, (int)field.ElementKind, field.ElementSize, i);
                list.Add(element != null ? ReadValue(field.ElementKind, field.ElementType, element) : null);
            }
            return list;
        }

        private static void WriteValue(FieldKind kind, object? value, byte* target)
        {
            switch (kind)
            {
            case FieldKind.Bool:
                *target = value is true ? (byte)1 : (byte)0;
                break;
            case FieldKind.I32:
                *(int*)target = value is int i ? i : 0;
                break;
            case FieldKind.U32:
                *(uint*)target = value is uint u ? u : 0;
                break;
            case FieldKind.F32:
                *(float*)target = value is float f ? f : 0;
                break;
            case FieldKind.String:
                Native.SetString(target, FieldKind.String, value as string);
                break;
            case FieldKind.Vec2:
                Unsafe.WriteUnaligned(target, value is Vector2 v2 ? v2 : default);
                break;
            case FieldKind.Vec3:
                Unsafe.WriteUnaligned(target, value is Vector3 v3 ? v3 : default);
                break;
            case FieldKind.Vec4:
                if (value is Color color)
                {
                    Unsafe.WriteUnaligned(target, color);
                }
                else
                {
                    Unsafe.WriteUnaligned(target, value is Vector4 v4 ? v4 : default);
                }
                break;
            case FieldKind.Quat:
                Unsafe.WriteUnaligned(target, value is Quaternion q ? q : Quaternion.Identity);
                break;
            case FieldKind.Enum:
                WriteEnum(value, target);
                break;
            case FieldKind.Asset:
                Native.SetString(target, FieldKind.Asset, value is AssetRef asset ? asset.Id : string.Empty);
                break;
            case FieldKind.Entity:
                *(uint*)target = value is GameObject gameObject ? gameObject.Handle : 0;
                break;
            }
        }

        private static void WriteEnum(object? value, byte* target)
        {
            if (value == null)
            {
                return;
            }
            long number = EnumToLong(value);
            switch (Marshal_SizeOfEnum(value.GetType()))
            {
            case 1: *target = unchecked((byte)number); break;
            case 2: *(ushort*)target = unchecked((ushort)number); break;
            case 8: *(long*)target = number; break;
            default: *(uint*)target = unchecked((uint)number); break;
            }
        }

        private static object? ReadValue(FieldKind kind, Type type, byte* source)
        {
            switch (kind)
            {
            case FieldKind.Bool: return *source != 0;
            case FieldKind.I32: return *(int*)source;
            case FieldKind.U32: return *(uint*)source;
            case FieldKind.F32: return *(float*)source;
            case FieldKind.String: return Native.GetString(source, FieldKind.String);
            case FieldKind.Vec2: return Unsafe.ReadUnaligned<Vector2>(source);
            case FieldKind.Vec3: return Unsafe.ReadUnaligned<Vector3>(source);
            case FieldKind.Vec4:
                return type == typeof(Color) ? Unsafe.ReadUnaligned<Color>(source) : Unsafe.ReadUnaligned<Vector4>(source);
            case FieldKind.Quat: return Unsafe.ReadUnaligned<Quaternion>(source);
            case FieldKind.Enum:
            {
                bool signed = IsSignedEnum(type);
                long number = Marshal_SizeOfEnum(type) switch
                {
                    1 => signed ? *(sbyte*)source : *source,
                    2 => signed ? *(short*)source : *(ushort*)source,
                    8 => *(long*)source,
                    _ => signed ? *(int*)source : *(uint*)source,
                };
                return Enum.ToObject(type, number);
            }
            case FieldKind.Asset: return new AssetRef(Native.GetString(source, FieldKind.Asset));
            case FieldKind.Entity: return new GameObject(*(uint*)source);
            default: return null;
            }
        }
    }
}
