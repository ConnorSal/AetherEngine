// Milestone 3 sample: a scene of game objects and components, saved to a text file, loaded back and rendered.
//
// The first run builds the scene in code and saves it to bin/Scenes/HelloScene.scene. Every run then loads
// that file and draws it, so edits to the file show up. While the sample runs it watches the file and reloads
// it whenever it is saved: open it in a text editor, change a colour or a position, save, and watch the
// window.
//
//   HelloScene.exe [--scene <file>] [--reset] [--warp] [--d3d-debug] [--no-vsync] [--max-frames N]
//
//   --scene <file>  load (and on first run, create) this file instead of bin/Scenes/HelloScene.scene
//   --reset         rebuild the scene in code and overwrite the file
#include <aether/math/Math.h>
#include <aether/platform/FileSystem.h>
#include <aether/render/Renderer.h>
#include <aether/runtime/Application.h>
#include <aether/runtime/RendererCommandLine.h>
#include <aether/scene/Scene.h>
#include <aether/scene/SceneSerializer.h>
#include <aether/scenerender/SceneRenderer.h>

#include <cmath>
#include <filesystem>
#include <format>
#include <vector>

namespace
{

using namespace aether;

// The sample's own textures, registered with the SceneRenderer. Scene files written before milestone 6
// named them "sample/Ring" and "sample/Checker"; these are the GUIDs those IDs load as.
const AssetGuid kRingTexture = AssetGuid::FromLegacyId("sample/Ring");
const AssetGuid kCheckerTexture = AssetGuid::FromLegacyId("sample/Checker");

constexpr std::string_view kLog = "HelloScene";

// A component defined by the game rather than the engine: it turns its game object at a steady rate. It is
// reflected like the built-in components, so it is saved in the scene file and loaded back.
struct Spin
{
    AE_REFLECT_TYPE(Spin);
    Vec3 axis = {0.0f, 1.0f, 0.0f};
    f32 degreesPerSecond = 45.0f;
};

void RegisterSampleTypes()
{
    RegisterSceneTypes();
    refl::TypeRegistry::Global()
        .Struct<Spin>()
        .Field("axis", &Spin::axis)
        .Field("degreesPerSecond", &Spin::degreesPerSecond)
        .Range(-720.0f, 720.0f);
    ComponentRegistry::Global().Register<Spin>();
}

// The rotation that points an object's -Z axis (its forward direction) along `forward`.
Quat LookRotation(Vec3 forward)
{
    Vec3 position;
    Quat rotation;
    Vec3 scale;
    Decompose(Inverse(Mat4::LookAt(Vec3::Zero(), forward, Vec3::Up())), position, rotation, scale);
    return rotation;
}

std::vector<u8> MakeRingTexture(u32 size)
{
    std::vector<u8> pixels(static_cast<usize>(size) * size * 4u);
    const f32 center = 0.5f * static_cast<f32>(size - 1);
    for (u32 y = 0; y < size; ++y)
    {
        for (u32 x = 0; x < size; ++x)
        {
            const f32 dx = (static_cast<f32>(x) - center) / center;
            const f32 dy = (static_cast<f32>(y) - center) / center;
            const f32 distance = std::sqrt(dx * dx + dy * dy);
            const f32 ring = 1.0f - math::Clamp(std::fabs(distance - 0.7f) / 0.25f, 0.0f, 1.0f);
            const f32 core = 1.0f - math::Clamp(distance / 0.3f, 0.0f, 1.0f);
            u8* p = &pixels[(static_cast<usize>(y) * size + x) * 4u];
            p[0] = p[1] = p[2] = 255;
            p[3] = static_cast<u8>(math::Clamp(ring + core, 0.0f, 1.0f) * 255.0f);
        }
    }
    return pixels;
}

std::vector<u8> MakeCheckerTexture(u32 size, u32 cells)
{
    std::vector<u8> pixels(static_cast<usize>(size) * size * 4u);
    const u32 cell = size / cells;
    for (u32 y = 0; y < size; ++y)
    {
        for (u32 x = 0; x < size; ++x)
        {
            const bool light = ((x / cell) + (y / cell)) % 2 == 0;
            u8* p = &pixels[(static_cast<usize>(y) * size + x) * 4u];
            p[0] = light ? 240 : 40;
            p[1] = light ? 240 : 90;
            p[2] = light ? 240 : 200;
            p[3] = 255;
        }
    }
    return pixels;
}

// The scene the first run saves: the HelloRender picture, now made of game objects.
void BuildDefaultScene(Scene& scene)
{
    scene.Clear();
    scene.SetName("Hello Scene");
    scene.GetSettings().ambientLight = {0.10f, 0.12f, 0.16f};

    const Entity camera = scene.CreateEntity("Main Camera");
    const Vec3 eye = {0.0f, 1.6f, 3.6f};
    scene.GetTransform(camera).position = eye;
    scene.GetTransform(camera).rotation = LookRotation(Vec3{0.0f, 0.4f, 0.0f} - eye);
    scene.Add<Camera>(camera).fieldOfView = 55.0f;

    const Entity sun = scene.CreateEntity("Sun");
    scene.GetTransform(sun).rotation = LookRotation({-0.5f, -1.0f, -0.4f});
    Light& light = scene.Add<Light>(sun);
    light.color = {1.0f, 0.96f, 0.9f};
    light.intensity = 3.5f;

    const Entity ground = scene.CreateEntity("Ground");
    scene.GetTransform(ground).position = {0.0f, -0.1f, 0.0f};
    scene.GetTransform(ground).scale = Vec3(6.0f);
    MeshRenderer& groundMesh = scene.Add<MeshRenderer>(ground);
    groundMesh.mesh = AssetRef(builtin::kPlane);
    groundMesh.baseColor = {0.5f, 0.5f, 0.52f, 1.0f};
    groundMesh.roughness = 0.8f;
    groundMesh.baseColorTexture = AssetRef(kCheckerTexture);

    // A spinning parent with two children: the cube and a small moon that orbits with it.
    const Entity spinner = scene.CreateEntity("Spinner");
    scene.GetTransform(spinner).position = {-0.9f, 0.6f, 0.0f};
    Spin& spin = scene.Add<Spin>(spinner);
    spin.axis = Normalize(Vec3{0.3f, 1.0f, 0.2f});
    spin.degreesPerSecond = 45.0f;

    const Entity cube = scene.CreateEntity("Cube", spinner);
    MeshRenderer& cubeMesh = scene.Add<MeshRenderer>(cube);
    cubeMesh.mesh = AssetRef(builtin::kCube);
    cubeMesh.baseColor = {0.9f, 0.35f, 0.1f, 1.0f};
    cubeMesh.roughness = 0.45f;

    const Entity moon = scene.CreateEntity("Moon", spinner);
    scene.GetTransform(moon).position = {0.95f, 0.0f, 0.0f};
    scene.GetTransform(moon).scale = Vec3(0.3f);
    MeshRenderer& moonMesh = scene.Add<MeshRenderer>(moon);
    moonMesh.mesh = AssetRef(builtin::kSphere);
    moonMesh.baseColor = {0.75f, 0.8f, 0.95f, 1.0f};

    const Entity gold = scene.CreateEntity("Gold Sphere");
    scene.GetTransform(gold).position = {0.9f, 0.6f, 0.0f};
    scene.GetTransform(gold).scale = Vec3(1.2f);
    MeshRenderer& goldMesh = scene.Add<MeshRenderer>(gold);
    goldMesh.mesh = AssetRef(builtin::kSphere);
    goldMesh.baseColor = {1.0f, 0.78f, 0.34f, 1.0f};
    goldMesh.metallic = 1.0f;
    goldMesh.roughness = 0.3f;

    // 2D: sprites are placed in pixels from the bottom-left corner of the window.
    const Entity ring = scene.CreateEntity("Ring Sprite");
    scene.GetTransform(ring).position = {120.0f, 120.0f, 0.0f};
    SpriteRenderer& ringSprite = scene.Add<SpriteRenderer>(ring);
    ringSprite.texture = AssetRef(kRingTexture);
    ringSprite.size = {96.0f, 96.0f};
    ringSprite.color = {0.3f, 0.8f, 1.0f, 1.0f};
    ringSprite.layer = 1;

    const Entity card = scene.CreateEntity("Card Sprite");
    scene.GetTransform(card).position = {1170.0f, 610.0f, 0.0f};
    SpriteRenderer& cardSprite = scene.Add<SpriteRenderer>(card);
    cardSprite.texture = AssetRef(kCheckerTexture);
    cardSprite.size = {128.0f, 128.0f};
    Spin& cardSpin = scene.Add<Spin>(card);
    cardSpin.axis = {0.0f, 0.0f, 1.0f};
    cardSpin.degreesPerSecond = -45.0f;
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

class HelloSceneApp final : public Application
{
public:
    HelloSceneApp(ApplicationDesc desc, render::RendererDesc rendererDesc, fs::Path scenePath, bool reset)
        : Application(std::move(desc))
        , m_rendererDesc(std::move(rendererDesc))
        , m_scenePath(std::move(scenePath))
        , m_reset(reset)
    {
    }

protected:
    bool OnInit() override
    {
        RegisterSampleTypes();
        if (!m_renderer.Initialize(&GetWindow(), m_rendererDesc))
        {
            AE_LOG_ERROR(kLog, "Could not start the renderer (see the messages above)");
            return false;
        }
        m_sceneRenderer.RegisterBuiltinMeshes();
        const std::vector<u8> ring = MakeRingTexture(128);
        m_sceneRenderer.RegisterTexture(kRingTexture, m_renderer.CreateTexture(128, 128, ring, "Ring"));
        const std::vector<u8> checker = MakeCheckerTexture(64, 8);
        m_sceneRenderer.RegisterTexture(kCheckerTexture,
                                        m_renderer.CreateTexture(64, 64, checker, "Checker"));

        // 1. Build the scene in code and save it, the first time (or with --reset).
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

        // 2. Load it back from the file. This is what gets drawn.
        const SceneLoadResult result = LoadSceneFromFile(m_scene, m_scenePath);
        LogLoadResult(result, m_scenePath);
        if (!result.success)
        {
            AE_LOG_ERROR(kLog, "Fix the file, or start with --reset to write a fresh one");
            return false;
        }
        AE_LOG_INFO(kLog, "Loaded '{}' from {}: {} game objects", m_scene.GetName(), m_scenePath.string(),
                    m_scene.GetEntityCount());

        // 3. Prove the round trip: saving the loaded scene and loading that again gives the same text.
        const std::string first = SaveSceneToText(m_scene);
        Scene copy;
        const bool reloaded = LoadSceneFromText(copy, first).success;
        if (reloaded && SaveSceneToText(copy) == first)
        {
            AE_LOG_INFO(kLog, "Round trip check passed: save -> load -> save gives identical text");
        }
        else
        {
            AE_LOG_ERROR(kLog, "Round trip check FAILED: the scene changed between save and load");
        }

        m_lastWriteTime = WriteTime();
        AE_LOG_INFO(kLog,
                    "Edit {} in a text editor and save it: the window reloads it. Close the window to exit",
                    m_scenePath.string());
        return true;
    }

    void OnShutdown() override { m_renderer.Shutdown(); }

    void OnFixedUpdate(f64 fixedDt) override
    {
        const f32 dt = static_cast<f32>(fixedDt);
        m_scene.Each<Spin>(
            [&](Entity entity, Spin& spin)
            {
                if (LengthSquared(spin.axis) < 1e-8f)
                {
                    return;
                }
                Transform& transform = m_scene.GetTransform(entity);
                const Quat step = Quat::FromAxisAngle(spin.axis, math::ToRadians(spin.degreesPerSecond) * dt);
                transform.rotation = Normalize(step * transform.rotation);
            });
    }

    void OnUpdate(f64 dt) override
    {
        m_titleTimer += dt;
        m_watchTimer += dt;
        ++m_framesSinceTitle;
        if (m_titleTimer >= 0.5)
        {
            const f64 fps = static_cast<f64>(m_framesSinceTitle) / m_titleTimer;
            GetWindow().SetTitle(std::format("AetherEngine - Hello Scene - {} objects - {:.0f} FPS",
                                             m_scene.GetEntityCount(), fps));
            m_titleTimer = 0.0;
            m_framesSinceTitle = 0;
        }
        if (m_watchTimer >= 0.5)
        {
            m_watchTimer = 0.0;
            ReloadIfChanged();
        }
    }

    void OnRender() override
    {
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
    std::filesystem::file_time_type WriteTime() const
    {
        std::error_code error;
        const auto time = std::filesystem::last_write_time(m_scenePath, error);
        return error ? std::filesystem::file_time_type{} : time;
    }

    void ReloadIfChanged()
    {
        const auto time = WriteTime();
        if (time == m_lastWriteTime)
        {
            return;
        }
        m_lastWriteTime = time;
        // On failure the current scene stays as it is.
        const SceneLoadResult result = LoadSceneFromFile(m_scene, m_scenePath);
        LogLoadResult(result, m_scenePath);
        if (result.success)
        {
            AE_LOG_INFO(kLog, "Reloaded {} ({} game objects, {} warnings)", m_scenePath.filename().string(),
                        m_scene.GetEntityCount(), result.warnings.size());
        }
    }

    render::RendererDesc m_rendererDesc;
    render::Renderer m_renderer;
    SceneRenderer m_sceneRenderer{m_renderer};
    Scene m_scene{"Hello Scene"};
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
    desc.name = "HelloScene";
    desc.window.title = "AetherEngine - Hello Scene";
    desc.maxFps = 0; // presentation with vsync paces the loop
    ApplyCommandLine(desc, commandLine);

    render::RendererDesc rendererDesc;
    ApplyCommandLine(rendererDesc, commandLine);

    fs::Path scenePath = fs::GetExecutableDirectory() / "Scenes" / "HelloScene.scene";
    if (const auto value = commandLine.GetValue("scene"))
    {
        scenePath = fs::Path(std::string(*value));
    }

    HelloSceneApp app(std::move(desc), std::move(rendererDesc), std::move(scenePath),
                      commandLine.HasFlag("reset"));
    return app.Run();
}
