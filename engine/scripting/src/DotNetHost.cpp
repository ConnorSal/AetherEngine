#include "DotNetHost.h"

#include <aether/core/Log.h>

#include <coreclr_delegates.h>
#include <hostfxr.h>
#include <nethost.h>

#include <string>

#if defined(_WIN32)
#    ifndef WIN32_LEAN_AND_MEAN
#        define WIN32_LEAN_AND_MEAN
#    endif
#    ifndef NOMINMAX
#        define NOMINMAX
#    endif
#    include <Windows.h>
#else
#    include <dlfcn.h>
#endif

namespace aether::scripting
{
namespace
{

constexpr std::string_view kLog = "Scripting";
constexpr std::string_view kApiAssembly = "AetherEngine.Scripting";

using CharString = std::basic_string<char_t>;

#if defined(_WIN32)
CharString ToCharString(std::string_view text)
{
    if (text.empty())
    {
        return {};
    }
    const int length =
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    CharString result(static_cast<usize>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), length);
    return result;
}

std::string FromCharString(const char_t* text)
{
    if (!text)
    {
        return {};
    }
    const int length = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (length <= 1)
    {
        return {};
    }
    std::string result(static_cast<usize>(length - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text, -1, result.data(), length, nullptr, nullptr);
    return result;
}

void* OpenLibrary(const char_t* path)
{
    return static_cast<void*>(LoadLibraryW(path));
}

void* FindSymbol(void* library, const char* name)
{
    return reinterpret_cast<void*>(GetProcAddress(static_cast<HMODULE>(library), name));
}
#else
CharString ToCharString(std::string_view text)
{
    return CharString(text);
}

std::string FromCharString(const char_t* text)
{
    return text ? std::string(text) : std::string();
}

void* OpenLibrary(const char_t* path)
{
    return dlopen(path, RTLD_NOW | RTLD_LOCAL);
}

void* FindSymbol(void* library, const char* name)
{
    return dlsym(library, name);
}
#endif

CharString PathString(const fs::Path& path)
{
    return CharString(path.c_str());
}

void HOSTFXR_CALLTYPE WriteHostError(const char_t* message)
{
    AE_LOG_ERROR(kLog, ".NET host: {}", FromCharString(message));
}

const char* DescribeHostError(i32 code)
{
    switch (static_cast<u32>(code))
    {
    case 0x80008083u:
        return "the .NET runtime this needs was not found (install the .NET 10 runtime or SDK)";
    case 0x80008096u:
        return "the framework named in the runtimeconfig.json is not installed (install the .NET 10 SDK)";
    case 0x8000809bu:
        return "the runtime is already running with different settings";
    default:
        return "see the .NET host messages above";
    }
}

} // namespace

DotNetHost& DotNetHost::Get()
{
    static DotNetHost host;
    return host;
}

bool DotNetHost::Start(const fs::Path& managedDirectory)
{
    if (m_started)
    {
        std::error_code error;
        if (std::filesystem::equivalent(managedDirectory, m_managedDirectory, error) || error)
        {
            return true;
        }
        AE_LOG_WARN(kLog,
                    "The .NET runtime is already running with the engine API from '{}'; '{}' is ignored",
                    m_managedDirectory.string(), managedDirectory.string());
        return true;
    }
    if (m_failed)
    {
        return false; // a failed start leaves hostfxr in a state that cannot be retried
    }

    const fs::Path assembly = managedDirectory / (std::string(kApiAssembly) + ".dll");
    const fs::Path runtimeConfig = managedDirectory / (std::string(kApiAssembly) + ".runtimeconfig.json");
    if (!fs::Exists(assembly) || !fs::Exists(runtimeConfig))
    {
        AE_LOG_ERROR(kLog,
                     "The C# engine API was not found in '{}' (expected {}.dll and its runtimeconfig.json). "
                     "Build the AetherScriptingApi target, which runs 'dotnet build'.",
                     managedDirectory.string(), kApiAssembly);
        return false;
    }

    // 1. Find hostfxr through nethost.
    char_t buffer[4096];
    size_t bufferSize = sizeof(buffer) / sizeof(char_t);
    const int pathResult = get_hostfxr_path(buffer, &bufferSize, nullptr);
    if (pathResult != 0)
    {
        AE_LOG_ERROR(kLog,
                     "Could not find the .NET runtime (get_hostfxr_path failed with 0x{:08x}). Install the "
                     ".NET 10 SDK, for example with: winget install Microsoft.DotNet.SDK.10",
                     static_cast<u32>(pathResult));
        m_failed = true;
        return false;
    }
    void* hostfxr = OpenLibrary(buffer);
    if (!hostfxr)
    {
        AE_LOG_ERROR(kLog, "Could not load hostfxr from '{}'", FromCharString(buffer));
        m_failed = true;
        return false;
    }
    const auto setErrorWriter =
        reinterpret_cast<hostfxr_set_error_writer_fn>(FindSymbol(hostfxr, "hostfxr_set_error_writer"));
    const auto initialize = reinterpret_cast<hostfxr_initialize_for_runtime_config_fn>(
        FindSymbol(hostfxr, "hostfxr_initialize_for_runtime_config"));
    const auto getDelegate = reinterpret_cast<hostfxr_get_runtime_delegate_fn>(
        FindSymbol(hostfxr, "hostfxr_get_runtime_delegate"));
    const auto close = reinterpret_cast<hostfxr_close_fn>(FindSymbol(hostfxr, "hostfxr_close"));
    if (!initialize || !getDelegate || !close)
    {
        AE_LOG_ERROR(kLog, "hostfxr at '{}' is missing the hosting functions (too old?)",
                     FromCharString(buffer));
        m_failed = true;
        return false;
    }
    if (setErrorWriter)
    {
        setErrorWriter(&WriteHostError);
    }
    AE_LOG_DEBUG(kLog, "Using hostfxr from '{}'", FromCharString(buffer));

    // 2. Start CoreCLR with the framework named by the engine API's runtimeconfig.json.
    hostfxr_handle context = nullptr;
    const CharString configPath = PathString(runtimeConfig);
    const i32 initResult = initialize(configPath.c_str(), nullptr, &context);
    if (initResult < 0 || !context)
    {
        AE_LOG_ERROR(kLog, "Could not start the .NET runtime (0x{:08x}): {}", static_cast<u32>(initResult),
                     DescribeHostError(initResult));
        if (context)
        {
            close(context);
        }
        m_failed = true;
        return false;
    }

    void* loadAssembly = nullptr;
    void* getFunctionPointer = nullptr;
    const i32 loadResult = getDelegate(context, hdt_load_assembly, &loadAssembly);
    const i32 functionResult = getDelegate(context, hdt_get_function_pointer, &getFunctionPointer);
    close(context); // the runtime keeps running
    if (loadResult < 0 || functionResult < 0 || !loadAssembly || !getFunctionPointer)
    {
        AE_LOG_ERROR(kLog, "The .NET runtime did not provide the hosting delegates (0x{:08x}, 0x{:08x})",
                     static_cast<u32>(loadResult), static_cast<u32>(functionResult));
        m_failed = true;
        return false;
    }

    // 3. The engine API goes into the default AssemblyLoadContext; game scripts get collectible ones.
    const CharString assemblyPath = PathString(assembly);
    const int assemblyResult =
        reinterpret_cast<load_assembly_fn>(loadAssembly)(assemblyPath.c_str(), nullptr, nullptr);
    if (assemblyResult != 0)
    {
        AE_LOG_ERROR(kLog, "Could not load '{}' (0x{:08x})", assembly.string(),
                     static_cast<u32>(assemblyResult));
        m_failed = true;
        return false;
    }

    m_getFunctionPointer = getFunctionPointer;
    m_managedDirectory = managedDirectory;
    m_started = true;
    AE_LOG_INFO(kLog, "Started the .NET runtime with the engine API from '{}'", managedDirectory.string());
    return true;
}

void* DotNetHost::GetFunction(std::string_view typeName, std::string_view method) const
{
    if (!m_started)
    {
        return nullptr;
    }
    const CharString type = ToCharString(typeName);
    const CharString name = ToCharString(method);
    void* function = nullptr;
    const int result = reinterpret_cast<get_function_pointer_fn>(m_getFunctionPointer)(
        type.c_str(), name.c_str(), UNMANAGEDCALLERSONLY_METHOD, nullptr, nullptr, &function);
    if (result != 0 || !function)
    {
        AE_LOG_ERROR(kLog, "Could not find the C# method {}.{} (0x{:08x})", typeName, method,
                     static_cast<u32>(result));
        return nullptr;
    }
    return function;
}

} // namespace aether::scripting
