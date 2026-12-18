using System;
using AetherEngine.Interop;

namespace AetherEngine
{
    /// <summary>
    /// A game object in the running scene: a small handle that is cheap to copy and compare. A handle to a
    /// destroyed object stays safe to use: <see cref="IsValid"/> turns false and other members throw.
    /// Public fields of this type in scripts are object references, saved by the object's stable ID.
    /// </summary>
    public readonly unsafe struct GameObject : IEquatable<GameObject>
    {
        internal readonly uint Handle;

        internal GameObject(uint handle)
        {
            Handle = handle;
        }

        /// <summary>No game object.</summary>
        public static GameObject Null => default;

        /// <summary>True when this refers to a game object that exists.</summary>
        public bool IsValid
        {
            get
            {
                if (Handle == 0)
                {
                    return false;
                }
                Native.CheckMainThread();
                return Native.Api.EntityIsAlive(Handle) != 0;
            }
        }

        /// <summary>The name shown in the Hierarchy.</summary>
        public string Name
        {
            get
            {
                Native.CheckMainThread();
                byte* text;
                int length = Native.Api.EntityGetName(Handle, &text);
                return Native.ReadUtf8(text, length);
            }
            set
            {
                Native.CheckMainThread();
                Span<byte> scratch = stackalloc byte[256];
                using Utf8Text utf8 = new Utf8Text(value, scratch);
                fixed (byte* bytes = utf8.Bytes)
                {
                    Native.Api.EntitySetName(Handle, bytes, utf8.Bytes.Length);
                }
            }
        }

        /// <summary>The stable ID saved in scene files (0 for no object).</summary>
        public ulong Id
        {
            get
            {
                Native.CheckMainThread();
                return Native.Api.EntityGetStableId(Handle);
            }
        }

        /// <summary>Position, rotation, scale and parent.</summary>
        public Transform Transform => new Transform(Handle);

        /// <summary>Creates a game object with only a Transform, as a child of <paramref name="parent"/> when given.</summary>
        public static GameObject Create(string name = "GameObject", GameObject parent = default)
        {
            Native.CheckMainThread();
            Span<byte> scratch = stackalloc byte[256];
            using Utf8Text utf8 = new Utf8Text(name, scratch);
            fixed (byte* bytes = utf8.Bytes)
            {
                return new GameObject(Native.Api.EntityCreate(bytes, utf8.Bytes.Length, parent.Handle));
            }
        }

        /// <summary>The first game object with this name, in Hierarchy order, or <see cref="Null"/>.</summary>
        public static GameObject Find(string name)
        {
            Native.CheckMainThread();
            Span<byte> scratch = stackalloc byte[256];
            using Utf8Text utf8 = new Utf8Text(name, scratch);
            fixed (byte* bytes = utf8.Bytes)
            {
                return new GameObject(Native.Api.EntityFind(bytes, utf8.Bytes.Length));
            }
        }

        /// <summary>The game object with this stable ID, or <see cref="Null"/>.</summary>
        public static GameObject FindById(ulong id)
        {
            Native.CheckMainThread();
            return new GameObject(Native.Api.EntityFindByStableId(id));
        }

        /// <summary>Destroys the game object, its components and its children.</summary>
        public void Destroy()
        {
            Native.CheckMainThread();
            Native.Api.EntityDestroy(Handle);
        }

        /// <summary>The script of type T on this game object, or null.</summary>
        public T? GetScript<T>() where T : Script
        {
            ScriptType? type = ScriptRuntime.FindType(typeof(T));
            return type != null ? ScriptRuntime.FindInstance(Handle, type.Id) as T : null;
        }

        /// <summary>
        /// Adds a script component of type T (or returns the one already there). While the scene runs the
        /// script is created, and its OnCreate called, before this returns.
        /// </summary>
        public T AddScript<T>() where T : Script
        {
            Native.CheckMainThread();
            ScriptType type = ScriptRuntime.FindType(typeof(T)) ??
                              throw new InvalidOperationException($"{typeof(T).Name} is not a loaded script type.");
            if (Native.Api.ComponentAdd(Handle, type.Id) == null)
            {
                throw new InvalidOperationException($"Could not add {typeof(T).Name} to {this}.");
            }
            return ScriptRuntime.FindInstance(Handle, type.Id) as T ??
                   throw new InvalidOperationException($"{typeof(T).Name} was added to {this} but the scene is not running scripts.");
        }

        /// <summary>Removes the script component of type T. Its OnDestroy runs at the start of the next frame.</summary>
        public bool RemoveScript<T>() where T : Script
        {
            Native.CheckMainThread();
            ScriptType? type = ScriptRuntime.FindType(typeof(T));
            return type != null && Native.Api.ComponentRemove(Handle, type.Id) != 0;
        }

        /// <summary>The Mesh Renderer, if the game object has one.</summary>
        public bool TryGetMeshRenderer(out MeshRenderer renderer)
        {
            Native.CheckMainThread();
            renderer = new MeshRenderer(Handle);
            return Native.Api.ComponentGet(Handle, Native.Api.MeshRendererTypeId) != null;
        }

        /// <summary>Adds a Mesh Renderer (or returns the existing one).</summary>
        public MeshRenderer AddMeshRenderer()
        {
            Native.CheckMainThread();
            if (Native.Api.ComponentAdd(Handle, Native.Api.MeshRendererTypeId) == null)
            {
                throw new InvalidOperationException($"Could not add a Mesh Renderer to {this}.");
            }
            return new MeshRenderer(Handle);
        }

        /// <inheritdoc/>
        public bool Equals(GameObject other) => Handle == other.Handle;

        /// <inheritdoc/>
        public override bool Equals(object? obj) => obj is GameObject other && Equals(other);

        /// <inheritdoc/>
        public override int GetHashCode() => (int)Handle;

        /// <summary>The object's name in quotes, or "(none)".</summary>
        public override string ToString() => IsValid ? $"'{Name}'" : "(none)";

        /// <summary>True when both refer to the same game object.</summary>
        public static bool operator ==(GameObject a, GameObject b) => a.Handle == b.Handle;

        /// <summary>True when they refer to different game objects.</summary>
        public static bool operator !=(GameObject a, GameObject b) => a.Handle != b.Handle;
    }
}
