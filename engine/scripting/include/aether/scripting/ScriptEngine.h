#pragma once

#include <aether/platform/FileSystem.h>
#include <aether/reflection/TypeId.h>
#include <aether/scene/Scene.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

// C# scripting: .NET 10 CoreCLR hosted through nethost and hostfxr (spec).
//
// The ScriptEngine starts the runtime, loads the engine API (AetherEngine.Scripting.dll) and then every game
// script assembly in the scripts folder, each in its own collectible AssemblyLoadContext. Every C# class that
// derives from AetherEngine.Script becomes a component type: its public fields are registered with the type
// registry, so they are saved in scene files and shown in the Inspector like the fields of C++ components.
//
// While the engine runs scripts (SetRunning(true)), every script component in the scene gets a C# instance:
// OnCreate runs once its fields are set, OnUpdate(dt) every Update, OnDestroy when the component or its game
// object goes away (at the next Update). The lifecycle is called through the Script base class's virtual
// methods; nothing is looked up by name.
//
// Hot reload: Update() watches the scripts folder. When an assembly changes (after `dotnet build`), its
// components are saved, its load context is unloaded, the new version is loaded and the components are
// restored, so field values survive. Fields that were removed are dropped with a warning; new fields get
// their default values. Running instances get OnDestroy before the reload and OnCreate after it.
//
// The runtime can only be started once per process: a ScriptEngine can be created again after Shutdown, but
// it keeps the runtime (and engine API) that the first one started.
//
// Everything here runs on the main thread, like the scene.

namespace aether
{

struct ScriptEngineDesc
{
    // Folder with AetherEngine.Scripting.dll and AetherEngine.Scripting.runtimeconfig.json.
    // Default: <exe>/managed.
    fs::Path managedDirectory;
    // Folder with the game's script assemblies (*.dll, built with `dotnet build`). Default: <exe>/Scripts.
    fs::Path scriptsDirectory;
    // Watch the scripts folder and reload changed assemblies in Update().
    bool hotReload = true;
    // Seconds between checks of the scripts folder.
    f64 pollInterval = 0.5;
};

// A script component type, as loaded from an assembly.
struct ScriptTypeInfo
{
    std::string name; // the C# full name, such as "HelloScripts.Rotator"; scene files store it
    refl::TypeId id;
    std::string assembly; // file name of the assembly
};

class ScriptEngine
{
public:
    ScriptEngine();
    ~ScriptEngine();
    ScriptEngine(const ScriptEngine&) = delete;
    ScriptEngine& operator=(const ScriptEngine&) = delete;

    // Starts the runtime (on first use) and loads the scripts. False when .NET could not be started; the
    // log says why. Only one ScriptEngine may be initialized at a time.
    bool Initialize(const ScriptEngineDesc& desc = {});
    // Destroys every script instance and unloads every script assembly.
    void Shutdown();
    bool IsInitialized() const;

    // The scene that scripts run in and whose components hot reload keeps. Changing it destroys the script
    // instances of the old scene. The scene must outlive the engine or be replaced first.
    void SetScene(Scene* scene);
    Scene* GetScene() const;

    // Whether script components get C# instances and updates. Off in the editor while editing.
    void SetRunning(bool running);
    bool IsRunning() const;

    // Once a frame: reloads changed assemblies (when hot reload is on); while running, creates instances for
    // new script components, destroys those whose component is gone, then calls OnUpdate(dt) on every
    // instance.
    void Update(f32 dt);

    // Checks the scripts folder now and reloads what changed. True when something was reloaded.
    bool CheckForChanges();
    // Reloads every script assembly now (Scripts > Reload in the editor).
    bool ReloadAll();

    // Writes the field values of running instances back into their components, so that saving the scene
    // stores what the scripts changed.
    void SyncInstancesToComponents();

    // Called around every reload (load or unload of an assembly). The editor drops pointers into component
    // data before and refreshes after.
    void SetReloadCallbacks(std::function<void()> before, std::function<void()> after);

    // The script component types that are loaded now.
    std::vector<ScriptTypeInfo> GetScriptTypes() const;
    u32 GetAssemblyCount() const;
    u32 GetInstanceCount() const;
    u32 GetReloadCount() const;
    // Script load contexts that were unloaded but are still in memory (something kept their types alive).
    u32 GetLeakedLoadContexts() const;
    const fs::Path& GetScriptsDirectory() const;

    struct Impl; // implementation detail (src/ScriptEngine.cpp)

private:
    std::unique_ptr<Impl> m_impl;
};

} // namespace aether
