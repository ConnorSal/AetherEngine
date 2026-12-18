// Milestone 5 sample: C# script components, hot reloaded while the sample runs.
//
// The sample starts .NET, loads the C# scripts in bin/Scripts (samples/hello_scripts/Scripts, built with
// 'dotnet build') and runs a scene whose objects are driven by them: a cube that turns (Rotator), a sphere
// that bobs up and down and has orbs circling it (Bobber, Spawner, Orbiter) and a cube that changes colour
// (ColorCycler). The first run builds the scene in code and saves it to bin/Scenes/HelloScripts.scene; later
// runs load that file, so a scene edited and saved in the editor runs here.
//
// Edit a script, run 'dotnet build' in samples/hello_scripts/Scripts, and the running sample picks up the new
// code within a second, keeping the field values. Saving the scene file reloads it too.
//
//   HelloScripts.exe [--scene <file>] [--reset] [--warp] [--d3d-debug] [--no-vsync] [--max-frames N]
//
//   --scene <file>  load (and on first run, create) this file instead of bin/Scenes/HelloScripts.scene
//   --reset         rebuild the scene in code and overwrite the file
#include <aether/math/Math.h>
#include <aether/platform/FileSystem.h>
#include <aether/render/Renderer.h>
#include <aether/runtime/Application.h>
#include <aether/runtime/RendererCommandLine.h>
#include <aether/scene/Scene.h>
#include <aether/scene/SceneSerializer.h>
#include <aether/scenerender/SceneRenderer.h>
#include <aether/scripting/ScriptEngine.h>

#include <filesystem>
#include <format>
#include <string>
#include <string_view>

namespace
{

using namespace aether;

constexpr std::string_view kLog = "HelloScripts";

// The rotation that points an object's -Z axis (its forward direction) along `forward`.
Quat LookRotation(Vec3 forward)
{
    Vec3 position;
    Quat rotation;
    Vec3 scale;
    Decompose(Inverse(Mat4::LookAt(Vec3::Zero(), forward, Vec3::Up())), position, rotation, scale);
    return rotation;
}

// Adds a script component by its C# name and returns its data, or null when the script is not loaded.
void* AddScript(Scene& scene, Entity entity, std::string_view name)
{
    void* data = scene.AddComponent(entity, refl::TypeId::FromName(name));
    if (!data)
    {
        AE_LOG_ERROR(kLog, "The script {} is not loaded", name);
    }
    return data;
}

// Sets a script field in component data, by name, through the reflection metadata.
template<typename T>
void SetField(void* data, std::string_view type, std::string_view field, const T& value)
{
    const refl::TypeInfo* info = refl::TypeRegistry::Global().FindByName(type);
    const refl::FieldInfo* fieldInfo = info ? info->FindField(field) : nullptr;
    if (data && fieldInfo)
    {
        *static_cast<T*>(fieldInfo->Get(data)) = value;
    }
}

Entity AddMesh(Scene& scene, std::string_view name, std::string_view mesh, Vec3 position, Vec4 color)
{
    const Entity entity = scene.CreateEntity(name);
    scene.GetTransform(entity).position = position;
    MeshRenderer& renderer = scene.Add<MeshRenderer>(entity);
    renderer.mesh = AssetRef(mesh);
    renderer.baseColor = color;
    return entity;
}

void BuildDefaultScene(Scene& scene)
{
    scene.Clear();
    scene.SetName("Hello Scripts");
    scene.GetSettings().ambientLight = {0.10f, 0.12f, 0.16f};

    const Entity camera = scene.CreateEntity("Main Camera");
    const Vec3 eye = {0.0f, 2.2f, 5.0f};
    scene.GetTransform(camera).position = eye;
    scene.GetTransform(camera).rotation = LookRotation(Vec3{0.0f, 0.6f, 0.0f} - eye);
    scene.Add<Camera>(camera).fieldOfView = 55.0f;

    const Entity sun = scene.CreateEntity("Sun");
    scene.GetTransform(sun).rotation = LookRotation({-0.5f, -1.0f, -0.4f});
    Light& light = scene.Add<Light>(sun);
    light.color = {1.0f, 0.96f, 0.9f};
    light.intensity = 3.5f;

    const Entity ground =
        AddMesh(scene, "Ground", "builtin/Plane", {0.0f, -0.1f, 0.0f}, {0.5f, 0.5f, 0.52f, 1.0f});
    scene.GetTransform(ground).scale = Vec3(8.0f);
    scene.Get<MeshRenderer>(ground).roughness = 0.85f;

    // Turns about Y at 90 degrees per second (the C# default), tipped over so the turning shows.
    const Entity spinner =
        AddMesh(scene, "Spinner", "builtin/Cube", {-1.8f, 0.7f, 0.0f}, {0.9f, 0.35f, 0.1f, 1.0f});
    scene.GetTransform(spinner).rotation = Quat::FromAxisAngle({1.0f, 0.0f, 0.0f}, math::ToRadians(25.0f));
    AddScript(scene, spinner, "HelloScripts.Rotator");

    // Bobs up and down with orbs circling it.
    const Entity planet =
        AddMesh(scene, "Planet", "builtin/Sphere", {0.0f, 0.9f, 0.0f}, {1.0f, 0.78f, 0.34f, 1.0f});
    scene.GetTransform(planet).scale = Vec3(0.9f);
    scene.Get<MeshRenderer>(planet).metallic = 1.0f;
    scene.Get<MeshRenderer>(planet).roughness = 0.3f;
    AddScript(scene, planet, "HelloScripts.Bobber");
    void* spawner = AddScript(scene, planet, "HelloScripts.Spawner");
    SetField(spawner, "HelloScripts.Spawner", "count", i32{8});

    // Changes colour, and turns slowly about Z.
    const Entity rainbow =
        AddMesh(scene, "Rainbow", "builtin/Cube", {1.8f, 0.7f, 0.0f}, {1.0f, 1.0f, 1.0f, 1.0f});
    AddScript(scene, rainbow, "HelloScripts.ColorCycler");
    void* rotator = AddScript(scene, rainbow, "HelloScripts.Rotator");
    SetField(rotator, "HelloScripts.Rotator", "degreesPerSecond", 30.0f);
    SetField(rotator, "HelloScripts.Rotator", "axis", i32{2}); // Axis.Z
}

void LogLoadResult(const SceneLoadResult& result, const fs::Path& path)
{
    for (const std::string& warning : result.warnings)
    {
        AE_LOG_WARN(kLog, "{}: {}", path.filename().string(), warning);
    }
    if (!result.success)
    {
        AE_LOG_ERROR(kLog, "Could not load {} (line {}): {}", path.string(), result.errorLine, result.error);
    }
}

class HelloScriptsApp final : public Application
{
public:
    HelloScriptsApp(ApplicationDesc desc, render::RendererDesc rendererDesc, fs::Path scenePath, bool reset)
        : Application(std::move(desc))
        , m_rendererDesc(std::move(rendererDesc))
        , m_scenePath(std::move(scenePath))
        , m_reset(reset)
    {
    }

protected:
    bool OnInit() override
    {
        RegisterSceneTypes();
        if (!m_renderer.Initialize(&GetWindow(), m_rendererDesc))
        {
            AE_LOG_ERROR(kLog, "Could not start the renderer (see the messages above)");
            return false;
        }
        m_sceneRenderer.RegisterBuiltinMeshes();

        // 1. Start .NET and load the scripts in bin/Scripts.
        if (!m_scripts.Initialize())
        {
            AE_LOG_ERROR(kLog, "C# scripting did not start (see the messages above)");
            return false;
        }
        if (m_scripts.GetScriptTypes().empty())
        {
            AE_LOG_ERROR(kLog,
                         "No scripts in {}. Build them with: dotnet build samples/hello_scripts/Scripts",
                         m_scripts.GetScriptsDirectory().string());
            return false;
        }
        for (const ScriptTypeInfo& type : m_scripts.GetScriptTypes())
        {
            AE_LOG_INFO(kLog, "Script component {} (from {})", type.name, type.assembly);
        }

        // 2. Build the scene in code the first time (or with --reset), then load it from the file.
        if (m_reset || !fs::Exists(m_scenePath))
        {
            Scene built;
            BuildDefaultScene(built);
            if (!SaveSceneToFile(built, m_scenePath))
            {
                return false;
            }
            AE_LOG_INFO(kLog, "Built the scene in code and saved it to {}", m_scenePath.string());
        }
        if (!LoadScene())
        {
            AE_LOG_ERROR(kLog, "Fix the file, or start with --reset to write a fresh one");
            return false;
        }

        // 3. Run the scripts.
        m_scripts.SetScene(&m_scene);
        m_scripts.SetRunning(true);
        m_lastWriteTime = WriteTime();
        AE_LOG_INFO(kLog, "Edit a script in samples/hello_scripts/Scripts and run 'dotnet build' there: the "
                          "running sample reloads it. Close the window to exit");
        return true;
    }

    void OnShutdown() override
    {
        m_scripts.Shutdown();
        m_renderer.Shutdown();
    }

    void OnUpdate(f64 dt) override
    {
        m_scripts.Update(static_cast<f32>(dt));

        m_titleTimer += dt;
        m_watchTimer += dt;
        ++m_framesSinceTitle;
        if (m_titleTimer >= 0.5)
        {
            const f64 fps = static_cast<f64>(m_framesSinceTitle) / m_titleTimer;
            GetWindow().SetTitle(
                std::format("AetherEngine - Hello Scripts - {} scripts running - {} reloads - "
                            "{:.0f} FPS",
                            m_scripts.GetInstanceCount(), m_scripts.GetReloadCount(), fps));
            m_titleTimer = 0.0;
            m_framesSinceTitle = 0;
        }
        if (m_watchTimer >= 0.5)
        {
            m_watchTimer = 0.0;
            const auto time = WriteTime();
            if (time != m_lastWriteTime)
            {
                m_lastWriteTime = time;
                LoadScene(); // on failure the current scene stays
            }
        }
    }

    void OnRender() override
    {
        m_scene.UpdateWorldTransforms();
        m_sceneRenderer.Submit(m_scene);
        m_renderer.RenderFrame();
    }

    void OnEvent(const Event& event) override
    {
        if (event.type == EventType::WindowPixelSizeChanged)
        {
            m_renderer.Resize(event.width, event.height);
        }
    }

private:
    bool LoadScene()
    {
        const SceneLoadResult result = LoadSceneFromFile(m_scene, m_scenePath);
        LogLoadResult(result, m_scenePath);
        if (result.success)
        {
            AE_LOG_INFO(kLog, "Loaded '{}' from {}: {} game objects", m_scene.GetName(), m_scenePath.string(),
                        m_scene.GetEntityCount());
        }
        return result.success;
    }

    std::filesystem::file_time_type WriteTime() const
    {
        std::error_code error;
        const auto time = std::filesystem::last_write_time(m_scenePath, error);
        return error ? std::filesystem::file_time_type{} : time;
    }

    render::RendererDesc m_rendererDesc;
    render::Renderer m_renderer;
    SceneRenderer m_sceneRenderer{m_renderer};
    ScriptEngine m_scripts;
    Scene m_scene{"Hello Scripts"};
    fs::Path m_scenePath;
    bool m_reset = false;
    std::filesystem::file_time_type m_lastWriteTime{};
    f64 m_titleTimer = 0.0;
    f64 m_watchTimer = 0.0;
    u32 m_framesSinceTitle = 0;
};

} // namespace

int main(int argc, char** argv)
{
    const CommandLine commandLine(argc, argv);

    ApplicationDesc desc;
    desc.name = "HelloScripts";
    desc.window.title = "AetherEngine - Hello Scripts";
    desc.maxFps = 0; // presentation with vsync paces the loop
    ApplyCommandLine(desc, commandLine);

    render::RendererDesc rendererDesc;
    ApplyCommandLine(rendererDesc, commandLine);

    fs::Path scenePath = fs::GetExecutableDirectory() / "Scenes" / "HelloScripts.scene";
    if (const auto value = commandLine.GetValue("scene"))
    {
        scenePath = fs::Path(std::string(*value));
    }

    HelloScriptsApp app(std::move(desc), std::move(rendererDesc), std::move(scenePath),
                        commandLine.HasFlag("reset"));
    return app.Run();
}
