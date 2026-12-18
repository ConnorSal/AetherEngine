#pragma once

#include <aether/platform/FileSystem.h>

#include <string_view>

namespace aether::scripting
{

// The .NET runtime of this process, started through nethost and hostfxr:
//
//   1. nethost's get_hostfxr_path finds hostfxr of the installed .NET (DOTNET_ROOT, then the default
//      install folder);
//   2. hostfxr_initialize_for_runtime_config starts CoreCLR with the framework that
//      AetherEngine.Scripting.runtimeconfig.json names (.NET 10);
//   3. the load_assembly delegate loads the engine API into the default AssemblyLoadContext, and
//      get_function_pointer returns its [UnmanagedCallersOnly] bootstrap method.
//
// CoreCLR cannot be stopped and started again in one process, so this is started once and lives until the
// process exits.
class DotNetHost
{
public:
    static DotNetHost& Get();

    // Starts the runtime with the engine API in `managedDirectory`. Calling it again with the same folder
    // does nothing and succeeds.
    bool Start(const fs::Path& managedDirectory);
    bool IsStarted() const { return m_started; }
    const fs::Path& GetManagedDirectory() const { return m_managedDirectory; }

    // The [UnmanagedCallersOnly] static method `method` of `typeName` ("Namespace.Type, Assembly") in an
    // assembly loaded by Start. Null (and a logged error) on failure.
    void* GetFunction(std::string_view typeName, std::string_view method) const;

private:
    DotNetHost() = default;

    bool m_started = false;
    bool m_failed = false;
    fs::Path m_managedDirectory;
    void* m_getFunctionPointer = nullptr; // get_function_pointer_fn
};

} // namespace aether::scripting
