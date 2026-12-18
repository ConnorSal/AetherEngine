using System;
using System.Collections.Generic;
using System.IO;
using System.Reflection;
using System.Reflection.Metadata;
using System.Reflection.PortableExecutable;
using System.Runtime.CompilerServices;
using System.Runtime.InteropServices;
using System.Runtime.Loader;

namespace AetherEngine.Interop
{
    /// <summary>
    /// Loads game script assemblies, one collectible <see cref="AssemblyLoadContext"/> each, and owns the C#
    /// objects of script components.
    /// </summary>
    internal static unsafe class ScriptRuntime
    {
        /// <summary>
        /// The load context of one script assembly. The engine API and the framework resolve to the default
        /// context (so every script sees the same <see cref="Script"/> type); references to other script
        /// assemblies resolve to their loaded versions.
        /// </summary>
        private sealed class ScriptLoadContext : AssemblyLoadContext
        {
            public ScriptLoadContext(string name)
                : base(name, isCollectible: true)
            {
            }

            protected override Assembly? Load(AssemblyName assemblyName)
            {
                if (assemblyName.Name != null && s_byName.TryGetValue(assemblyName.Name, out Assembly? script))
                {
                    return script;
                }
                return null; // the default context: the framework and AetherEngine.Scripting
            }
        }

        private sealed class LoadedAssembly
        {
            public ScriptLoadContext Context = null!;
            public Assembly Assembly = null!;
            public string FileName = string.Empty;
        }

        private static readonly List<LoadedAssembly> s_assemblies = new();
        private static readonly Dictionary<string, Assembly> s_byName = new();
        private static readonly Dictionary<ulong, ScriptType> s_typesById = new();
        private static readonly Dictionary<Type, ScriptType> s_typesByType = new();
        private static readonly List<WeakReference> s_unloading = new();

        // Instances, in creation order (the order OnUpdate runs in).
        private static readonly List<Script> s_instances = new();
        private static readonly Dictionary<(uint entity, ulong type), Script> s_lookup = new();

        internal static int InstanceCount => s_instances.Count;

        // Loading ----------------------------------------------------------------------------------------------

        private sealed class Image
        {
            public int Index;
            public string FileName = string.Empty;
            public string AssemblyName = string.Empty;
            public byte[] Bytes = Array.Empty<byte>();
            public byte[]? Symbols;
            public List<string> References = new();
        }

        internal static int LoadAssemblies(AssemblyImage* images, int count)
        {
            List<Image> list = new List<Image>();
            for (int i = 0; i < count; ++i)
            {
                Image image = new Image
                {
                    Index = i,
                    FileName = Native.ReadUtf8(images[i].Name, images[i].NameLength),
                    Bytes = new ReadOnlySpan<byte>(images[i].Image, checked((int)images[i].ImageLength)).ToArray(),
                    Symbols = images[i].Symbols != null && images[i].SymbolsLength > 0
                                  ? new ReadOnlySpan<byte>(images[i].Symbols, checked((int)images[i].SymbolsLength)).ToArray()
                                  : null,
                };
                try
                {
                    using PEReader pe = new PEReader(new MemoryStream(image.Bytes, writable: false));
                    MetadataReader metadata = pe.GetMetadataReader();
                    image.AssemblyName = metadata.GetString(metadata.GetAssemblyDefinition().Name);
                    foreach (AssemblyReferenceHandle handle in metadata.AssemblyReferences)
                    {
                        image.References.Add(metadata.GetString(metadata.GetAssemblyReference(handle).Name));
                    }
                }
                catch (Exception e)
                {
                    Log.Error($"{image.FileName} is not a .NET assembly ({e.Message}); skipped.");
                    continue;
                }
                list.Add(image);
            }

            int loaded = 0;
            HashSet<Type> enums = new HashSet<Type>();
            foreach (Image image in SortByDependencies(list))
            {
                if (LoadOne(image, enums))
                {
                    ++loaded;
                }
            }
            return loaded;
        }

        // Assemblies that others reference load first, so the references resolve to them.
        private static List<Image> SortByDependencies(List<Image> images)
        {
            Dictionary<string, Image> byName = new Dictionary<string, Image>();
            foreach (Image image in images)
            {
                byName.TryAdd(image.AssemblyName, image);
            }
            List<Image> order = new List<Image>();
            HashSet<Image> done = new HashSet<Image>();
            HashSet<Image> visiting = new HashSet<Image>();
            void Visit(Image image)
            {
                if (done.Contains(image) || !visiting.Add(image))
                {
                    return; // done, or a reference cycle (which .NET cannot load anyway)
                }
                foreach (string reference in image.References)
                {
                    if (byName.TryGetValue(reference, out Image? dependency))
                    {
                        Visit(dependency);
                    }
                }
                visiting.Remove(image);
                done.Add(image);
                order.Add(image);
            }
            foreach (Image image in images)
            {
                Visit(image);
            }
            return order;
        }

        private static bool LoadOne(Image image, HashSet<Type> enums)
        {
            if (image.AssemblyName == typeof(Script).Assembly.GetName().Name)
            {
                return false;
            }
            if (s_byName.ContainsKey(image.AssemblyName))
            {
                Log.Error($"{image.FileName}: an assembly named {image.AssemblyName} is already loaded; skipped.");
                return false;
            }
            ScriptLoadContext context = new ScriptLoadContext(image.AssemblyName);
            Assembly assembly;
            try
            {
                using MemoryStream stream = new MemoryStream(image.Bytes, writable: false);
                using MemoryStream? symbols = image.Symbols != null ? new MemoryStream(image.Symbols, writable: false) : null;
                assembly = context.LoadFromStream(stream, symbols);
            }
            catch (Exception e)
            {
                Log.Error($"Could not load {image.FileName}: {e.Message}");
                context.Unload();
                return false;
            }
            s_byName[image.AssemblyName] = assembly;
            s_assemblies.Add(new LoadedAssembly { Context = context, Assembly = assembly, FileName = image.FileName });

            Type[] types;
            try
            {
                types = assembly.GetTypes();
            }
            catch (ReflectionTypeLoadException e)
            {
                foreach (Exception? loaderError in e.LoaderExceptions)
                {
                    Log.Error($"{image.FileName}: {loaderError?.Message}");
                }
                List<Type> available = new List<Type>();
                foreach (Type? type in e.Types)
                {
                    if (type != null)
                    {
                        available.Add(type);
                    }
                }
                types = available.ToArray();
            }
            Array.Sort(types, (a, b) => string.CompareOrdinal(a.FullName, b.FullName));
            foreach (Type type in types)
            {
                if (!type.IsClass || type.IsAbstract || type.ContainsGenericParameters ||
                    !typeof(Script).IsAssignableFrom(type))
                {
                    continue;
                }
                if (type.GetConstructor(Type.EmptyTypes) == null)
                {
                    Log.Error($"The script {ScriptType.NameOf(type)} needs a public constructor without parameters.");
                    continue;
                }
                ScriptType? scriptType = ScriptType.Register(type, image.Index, enums);
                if (scriptType != null)
                {
                    s_typesById[scriptType.Id] = scriptType;
                    s_typesByType[type] = scriptType;
                }
            }
            return true;
        }

        // Unloading --------------------------------------------------------------------------------------------

        internal static int UnloadAssemblies()
        {
            // The engine destroys every instance first; drop anything left over.
            foreach (Script script in s_instances)
            {
                script.Detach();
            }
            s_instances.Clear();
            s_lookup.Clear();
            BeginUnload();
            // Collect until the contexts are gone (each pass can free objects that kept the next ones alive).
            for (int i = 0; i < 10 && AnyAlive(); ++i)
            {
                GC.Collect();
                GC.WaitForPendingFinalizers();
            }
            int alive = 0;
            for (int i = s_unloading.Count - 1; i >= 0; --i)
            {
                if (s_unloading[i].IsAlive)
                {
                    ++alive;
                }
                else
                {
                    s_unloading.RemoveAt(i);
                }
            }
            return alive;
        }

        // Kept apart so that no local of this frame keeps a context alive while the collector runs.
        [MethodImpl(MethodImplOptions.NoInlining)]
        private static void BeginUnload()
        {
            s_typesById.Clear();
            s_typesByType.Clear();
            s_byName.Clear();
            foreach (LoadedAssembly loaded in s_assemblies)
            {
                s_unloading.Add(new WeakReference(loaded.Context, trackResurrection: false));
                loaded.Context.Unload();
            }
            s_assemblies.Clear();
        }

        private static bool AnyAlive()
        {
            foreach (WeakReference reference in s_unloading)
            {
                if (reference.IsAlive)
                {
                    return true;
                }
            }
            return false;
        }

        // Instances --------------------------------------------------------------------------------------------

        internal static ScriptType? FindType(Type type)
        {
            return s_typesByType.TryGetValue(type, out ScriptType? scriptType) ? scriptType : null;
        }

        internal static Script? FindInstance(uint entity, ulong typeId)
        {
            return s_lookup.TryGetValue((entity, typeId), out Script? script) ? script : null;
        }

        internal static nint CreateInstance(ulong typeId, uint entity, byte* data)
        {
            if (!s_typesById.TryGetValue(typeId, out ScriptType? type))
            {
                return 0;
            }
            Script script;
            try
            {
                script = (Script)Activator.CreateInstance(type.Type)!;
            }
            catch (Exception e)
            {
                Exception inner = e is TargetInvocationException { InnerException: not null } ? e.InnerException! : e;
                Log.Error($"{type.Name} on '{new GameObject(entity).Name}': the constructor threw {inner.GetType().Name}: {inner.Message}");
                return 0;
            }
            type.ReadFields(script, data);
            script.Attach(new GameObject(entity), type, s_instances.Count);
            s_instances.Add(script);
            s_lookup[(entity, typeId)] = script;
            GCHandle handle = GCHandle.Alloc(script);
            try
            {
                script.OnCreate();
            }
            catch (Exception e)
            {
                ReportException(script, "OnCreate", e);
            }
            return GCHandle.ToIntPtr(handle);
        }

        internal static void DestroyInstance(nint handlePointer)
        {
            GCHandle handle = GCHandle.FromIntPtr(handlePointer);
            Script? script = handle.Target as Script;
            handle.Free();
            if (script == null)
            {
                return;
            }
            try
            {
                script.OnDestroy();
            }
            catch (Exception e)
            {
                ReportException(script, "OnDestroy", e);
            }
            int index = script.InstanceIndex;
            if (index >= 0 && index < s_instances.Count && ReferenceEquals(s_instances[index], script))
            {
                s_instances.RemoveAt(index);
                for (int i = index; i < s_instances.Count; ++i)
                {
                    s_instances[i].InstanceIndex = i;
                }
            }
            if (script.ScriptType != null)
            {
                (uint, ulong) key = (script.GameObject.Handle, script.ScriptType.Id);
                if (s_lookup.TryGetValue(key, out Script? current) && ReferenceEquals(current, script))
                {
                    s_lookup.Remove(key);
                }
            }
            script.Detach();
        }

        internal static void SyncInstance(nint handlePointer, byte* data)
        {
            if (GCHandle.FromIntPtr(handlePointer).Target is Script { ScriptType: not null } script)
            {
                script.ScriptType.WriteFields(script, data);
            }
        }

        /// <summary>One frame: OnUpdate on every instance. Allocates nothing.</summary>
        internal static void Update(float dt)
        {
            Time.Advance(dt);
            // By index: OnUpdate may add scripts (they update this frame too).
            for (int i = 0; i < s_instances.Count; ++i)
            {
                Script script = s_instances[i];
                if (script.Faulted)
                {
                    continue;
                }
                try
                {
                    script.OnUpdate(dt);
                }
                catch (Exception e)
                {
                    script.Faulted = true;
                    ReportException(script, "OnUpdate", e);
                }
            }
        }

        private static void ReportException(Script script, string method, Exception e)
        {
            string name = script.ScriptType?.Name ?? script.GetType().Name;
            string target = script.GameObject.IsValid ? script.GameObject.Name : "a destroyed game object";
            string paused = method == "OnUpdate" ? " Its updates are paused until the scripts reload." : string.Empty;
            Log.Error($"{name} on '{target}' threw in {method}: {e.GetType().Name}: {e.Message}.{paused}\n{e.StackTrace}");
        }
    }
}
