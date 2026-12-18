using System;
using System.ComponentModel;
using System.Runtime.InteropServices;

namespace AetherEngine.Interop
{
    /// <summary>
    /// The entry points of the binding layer. The engine resolves <see cref="Initialize"/> once through
    /// hostfxr; it exchanges the two function tables, and every later call goes through them. Exceptions never
    /// cross into the engine: each entry point catches and logs them.
    /// </summary>
    [EditorBrowsable(EditorBrowsableState.Never)]
    public static unsafe class Host
    {
        /// <summary>Called by the engine once at startup. Returns 0 on success.</summary>
        [UnmanagedCallersOnly]
        public static int Initialize(void* nativeApi, void* managedApi)
        {
            try
            {
                NativeApi* native = (NativeApi*)nativeApi;
                ManagedApi* managed = (ManagedApi*)managedApi;
                if (native->Size != (uint)sizeof(NativeApi) || native->Version != Native.InteropVersion ||
                    native->AssetRefSize != (uint)sizeof(AssetRef))
                {
                    return 10; // the engine and AetherEngine.Scripting.dll come from different builds
                }
                Native.Api = *native;
                Native.MainThreadId = Environment.CurrentManagedThreadId;
                Native.IsReady = true;

                managed->Size = (uint)sizeof(ManagedApi);
                managed->Version = Native.InteropVersion;
                managed->LoadAssemblies = &LoadAssemblies;
                managed->UnloadAssemblies = &UnloadAssemblies;
                managed->CreateInstance = &CreateInstance;
                managed->DestroyInstance = &DestroyInstance;
                managed->SyncInstance = &SyncInstance;
                managed->Update = &Update;
                return 0;
            }
            catch
            {
                return 11;
            }
        }

        [UnmanagedCallersOnly]
        private static int LoadAssemblies(AssemblyImage* images, int count)
        {
            try
            {
                return ScriptRuntime.LoadAssemblies(images, count);
            }
            catch (Exception e)
            {
                Log.Error($"Loading the script assemblies failed: {e}");
                return 0;
            }
        }

        [UnmanagedCallersOnly]
        private static int UnloadAssemblies()
        {
            try
            {
                return ScriptRuntime.UnloadAssemblies();
            }
            catch (Exception e)
            {
                Log.Error($"Unloading the script assemblies failed: {e}");
                return 0;
            }
        }

        [UnmanagedCallersOnly]
        private static nint CreateInstance(ulong typeId, uint entity, void* data)
        {
            try
            {
                return ScriptRuntime.CreateInstance(typeId, entity, (byte*)data);
            }
            catch (Exception e)
            {
                Log.Error($"Creating a script instance failed: {e}");
                return 0;
            }
        }

        [UnmanagedCallersOnly]
        private static void DestroyInstance(nint handle)
        {
            try
            {
                ScriptRuntime.DestroyInstance(handle);
            }
            catch (Exception e)
            {
                Log.Error($"Destroying a script instance failed: {e}");
            }
        }

        [UnmanagedCallersOnly]
        private static void SyncInstance(nint handle, void* data)
        {
            try
            {
                ScriptRuntime.SyncInstance(handle, (byte*)data);
            }
            catch (Exception e)
            {
                Log.Error($"Saving script fields failed: {e}");
            }
        }

        [UnmanagedCallersOnly]
        private static void Update(float dt)
        {
            try
            {
                ScriptRuntime.Update(dt);
            }
            catch (Exception e)
            {
                Log.Error($"The script update failed: {e}");
            }
        }
    }
}
