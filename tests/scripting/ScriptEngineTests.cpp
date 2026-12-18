// Hosts the real .NET runtime: loads tests/scripting/TestScripts (built by CMake into bin/TestScripts/v1 and
// v2), runs script components and hot-reloads them.
#include <aether/platform/FileSystem.h>
#include <aether/reflection/TypeInfo.h>
#include <aether/scene/Scene.h>
#include <aether/scene/SceneSerializer.h>
#include <aether/scripting/ScriptEngine.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <ostream>
#include <string>
#include <vector>

using namespace aether;

namespace
{

// A scripts folder of its own, with one version of the test scripts copied in.
struct ScriptsFolder
{
    fs::Path path;

    ScriptsFolder()
    {
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = std::filesystem::temp_directory_path() / ("aether_scripts_" + std::to_string(stamp));
        std::filesystem::create_directories(path);
    }
    ~ScriptsFolder()
    {
        std::error_code error;
        std::filesystem::remove_all(path, error);
    }

    void Install(std::string_view version) const
    {
        const fs::Path source = fs::GetExecutableDirectory() / "TestScripts" / std::string(version);
        for (const char* file : {"TestScripts.dll", "TestScripts.pdb"})
        {
            REQUIRE(fs::Exists(source / file));
            std::filesystem::copy_file(source / file, path / file,
                                       std::filesystem::copy_options::overwrite_existing);
            // A new time stamp, so the change is seen even within the file system's time resolution.
            std::filesystem::last_write_time(path / file, std::filesystem::file_time_type::clock::now());
        }
    }
};

const refl::TypeInfo& TypeOf(std::string_view name)
{
    const refl::TypeInfo* type = refl::TypeRegistry::Global().FindByName(name);
    REQUIRE(type != nullptr);
    return *type;
}

template<typename T>
T& FieldOf(Scene& scene, Entity entity, std::string_view typeName, std::string_view field)
{
    const refl::TypeInfo& type = TypeOf(typeName);
    IComponentPool* pool = scene.FindPool(type.id);
    REQUIRE(pool != nullptr);
    void* data = pool->GetRaw(entity);
    REQUIRE(data != nullptr);
    const refl::FieldInfo* info = type.FindField(field);
    REQUIRE(info != nullptr);
    return *static_cast<T*>(info->Get(data));
}

bool HasScriptType(const ScriptEngine& engine, std::string_view name)
{
    const std::vector<ScriptTypeInfo> types = engine.GetScriptTypes();
    return std::any_of(types.begin(), types.end(),
                       [&](const ScriptTypeInfo& type) { return type.name == name; });
}

} // namespace

TEST_SUITE("scripting")
{
    TEST_CASE("Script types register their public fields with defaults from C#")
    {
        ScriptsFolder folder;
        folder.Install("v1");
        ScriptEngine engine;
        ScriptEngineDesc desc;
        desc.scriptsDirectory = folder.path;
        desc.hotReload = false;
        REQUIRE(engine.Initialize(desc));
        CHECK(engine.GetAssemblyCount() == 1);
        CHECK(HasScriptType(engine, "TestScripts.Mover"));
        CHECK(HasScriptType(engine, "TestScripts.Spawner"));

        const refl::TypeInfo& mover = TypeOf("TestScripts.Mover");
        CHECK(mover.origin == refl::TypeOrigin::Managed);
        CHECK(ComponentRegistry::Global().Find(mover.id) != nullptr);
        CHECK(mover.FindField("skipped") == nullptr);  // [NonSerialized]
        CHECK(mover.FindField("constant") == nullptr); // readonly
        CHECK(mover.FindField("hidden")->Has(refl::FieldFlags::HideInInspector));
        CHECK(mover.FindField("ranged")->Has(refl::FieldFlags::HasRange));
        CHECK(mover.FindField("ranged")->rangeMax == 10.0f);
        CHECK(mover.FindField("ranged")->tooltip == "Between zero and ten");
        CHECK(mover.FindField("tint")->Has(refl::FieldFlags::Color));
        CHECK(mover.FindField("mode")->type.kind == refl::FieldKind::Enum);
        REQUIRE(mover.FindField("mode")->type.enumInfo != nullptr);
        CHECK(mover.FindField("mode")->type.enumInfo->name == "TestScripts.Mode");
        CHECK(mover.FindField("mode")->type.enumInfo->FindByName("Fly")->value == 6);

        Scene scene;
        const Entity entity = scene.CreateEntity("A");
        REQUIRE(scene.AddComponent(entity, mover.id) != nullptr);
        CHECK(FieldOf<f32>(scene, entity, "TestScripts.Mover", "speed") == 2.5f);
        CHECK(FieldOf<bool>(scene, entity, "TestScripts.Mover", "active"));
        CHECK(FieldOf<u32>(scene, entity, "TestScripts.Mover", "flags") == 9u);
        CHECK(FieldOf<std::string>(scene, entity, "TestScripts.Mover", "label") == "hello");
        CHECK(FieldOf<Vec2>(scene, entity, "TestScripts.Mover", "size") == Vec2{3.0f, 4.0f});
        CHECK(FieldOf<Vec4>(scene, entity, "TestScripts.Mover", "tint") == Vec4{1.0f, 0.5f, 0.25f, 1.0f});
        CHECK(FieldOf<Quat>(scene, entity, "TestScripts.Mover", "spin").w == 1.0f);
        CHECK(FieldOf<u8>(scene, entity, "TestScripts.Mover", "mode") == 5);
        CHECK(FieldOf<AssetRef>(scene, entity, "TestScripts.Mover", "mesh").guid == builtin::kCube);
        CHECK(FieldOf<std::vector<f32>>(scene, entity, "TestScripts.Mover", "weights") ==
              std::vector<f32>{1.0f, 2.0f, 3.0f});
        CHECK(FieldOf<std::vector<std::string>>(scene, entity, "TestScripts.Mover", "tags") ==
              std::vector<std::string>{"a", "b"});
        CHECK(FieldOf<std::vector<u8>>(scene, entity, "TestScripts.Mover", "modes") == std::vector<u8>{6});

        // Saved under the C# full name, like any component.
        const std::string text = SaveSceneToText(scene);
        CHECK(text.find("TestScripts.Mover:") != std::string::npos);
        CHECK(text.find("mode: Spin") != std::string::npos);
        engine.Shutdown();
    }

    TEST_CASE("Running scripts get OnCreate, OnUpdate and OnDestroy, and use the engine API")
    {
        ScriptsFolder folder;
        folder.Install("v1");
        ScriptEngine engine;
        ScriptEngineDesc desc;
        desc.scriptsDirectory = folder.path;
        desc.hotReload = false;
        REQUIRE(engine.Initialize(desc));
        const refl::TypeId mover = refl::TypeId::FromName("TestScripts.Mover");

        Scene scene;
        const Entity a = scene.CreateEntity("A");
        const Entity b = scene.CreateEntity("B");
        const Entity other = scene.CreateEntity("Other");
        scene.AddComponent(a, mover);
        FieldOf<f32>(scene, a, "TestScripts.Mover", "speed") = 4.0f;
        FieldOf<Entity>(scene, a, "TestScripts.Mover", "target") = other;
        scene.AddComponent(b, refl::TypeId::FromName("TestScripts.Spawner"));
        const Entity thrower = scene.CreateEntity("Thrower");
        scene.AddComponent(thrower, refl::TypeId::FromName("TestScripts.Thrower"));
        const Entity checker = scene.CreateEntity("Checker");
        scene.AddComponent(checker, refl::TypeId::FromName("TestScripts.ThreadChecker"));

        engine.SetScene(&scene);
        engine.Update(0.5f); // not running: nothing happens
        CHECK(engine.GetInstanceCount() == 0);
        CHECK(scene.GetTransform(a).position.x == 0.0f);

        engine.SetRunning(true);
        engine.Update(0.5f);
        // Mover on A, Spawner on B (which added a Mover to a new child), Thrower, ThreadChecker.
        CHECK(engine.GetInstanceCount() == 5);
        CHECK(scene.GetTransform(a).position.x == doctest::Approx(2.0f));
        const Entity spawned = scene.FindByName("Spawned");
        REQUIRE(spawned);
        CHECK(scene.GetParent(spawned) == b);
        CHECK(scene.Get<MeshRenderer>(spawned).mesh.guid == builtin::kSphere);
        // The spawned Mover was created, then updated in the same frame from y = 5 along +X at speed 1.
        CHECK(scene.GetTransform(spawned).position.y == 5.0f);
        CHECK(scene.GetTransform(spawned).position.x == doctest::Approx(0.5f));

        engine.Update(0.5f);
        CHECK(scene.GetTransform(a).position.x == doctest::Approx(4.0f));

        // Field values flow back into the components on request (before saving).
        engine.SyncInstancesToComponents();
        CHECK(FieldOf<i32>(scene, a, "TestScripts.Mover", "created") == 1);
        CHECK(FieldOf<i32>(scene, a, "TestScripts.Mover", "updated") == 2);
        CHECK(FieldOf<std::string>(scene, a, "TestScripts.Mover", "label") == "updated");
        CHECK(FieldOf<Entity>(scene, a, "TestScripts.Mover", "target") == other);
        // The script that threw was paused after the first exception.
        CHECK(FieldOf<i32>(scene, thrower, "TestScripts.Thrower", "calls") == 1);
        // The scene API refused a worker thread.
        CHECK(FieldOf<bool>(scene, checker, "TestScripts.ThreadChecker", "threw"));

        // Removing components or objects destroys their instances on the next update.
        scene.RemoveComponent(a, mover);
        scene.DestroyEntity(b); // and its child with the spawned Mover
        engine.Update(0.1f);
        CHECK(engine.GetInstanceCount() == 2);

        engine.SetRunning(false);
        CHECK(engine.GetInstanceCount() == 0);
        engine.Shutdown();
    }

    TEST_CASE("Hot reload keeps field values, drops removed fields and runs the new code")
    {
        ScriptsFolder folder;
        folder.Install("v1");
        ScriptEngine engine;
        ScriptEngineDesc desc;
        desc.scriptsDirectory = folder.path;
        desc.hotReload = false;
        REQUIRE(engine.Initialize(desc));
        u32 before = 0;
        u32 after = 0;
        engine.SetReloadCallbacks([&] { ++before; }, [&] { ++after; });
        const refl::TypeId mover = refl::TypeId::FromName("TestScripts.Mover");

        Scene scene;
        const Entity a = scene.CreateEntity("A");
        scene.AddComponent(a, mover);
        FieldOf<f32>(scene, a, "TestScripts.Mover", "speed") = 4.0f;
        const Entity thrower = scene.CreateEntity("Thrower");
        scene.AddComponent(thrower, refl::TypeId::FromName("TestScripts.Thrower"));
        engine.SetScene(&scene);
        engine.SetRunning(true);
        engine.Update(1.0f);
        CHECK(scene.GetTransform(a).position == Vec3{4.0f, 0.0f, 0.0f});
        CHECK(engine.CheckForChanges() == false);

        folder.Install("v2");
        CHECK(engine.CheckForChanges());
        CHECK(before == 1);
        CHECK(after == 1);
        CHECK(engine.GetReloadCount() == 1);
        CHECK(engine.GetLeakedLoadContexts() == 0); // the old load context was collected

        // The running instance's values were saved before the reload and are back in the new layout.
        const refl::TypeInfo& type = TypeOf("TestScripts.Mover");
        CHECK(type.FindField("label") == nullptr);
        CHECK(type.FindField("bonus") != nullptr);
        CHECK(FieldOf<f32>(scene, a, "TestScripts.Mover", "speed") == 4.0f);  // kept, not the new default
        CHECK(FieldOf<i32>(scene, a, "TestScripts.Mover", "counter") == 1);   // kept
        CHECK(FieldOf<f32>(scene, a, "TestScripts.Mover", "bonus") == 42.0f); // new, with its default
        CHECK(!HasScriptType(engine, "TestScripts.Thrower"));
        // The Thrower no longer exists: its data is kept and saved as it was.
        CHECK(scene.GetUnknownComponents(thrower) != nullptr);
        CHECK(SaveSceneToText(scene).find("TestScripts.Thrower:") != std::string::npos);

        // New code: v2 moves along +Y.
        engine.Update(0.5f);
        CHECK(scene.GetTransform(a).position.x == doctest::Approx(4.0f));
        CHECK(scene.GetTransform(a).position.y == doctest::Approx(2.0f));
        engine.SyncInstancesToComponents();
        CHECK(FieldOf<i32>(scene, a, "TestScripts.Mover", "created") == 2); // OnCreate ran again
        CHECK(FieldOf<i32>(scene, a, "TestScripts.Mover", "counter") == 2);

        // And back: the Thrower comes back from the kept data.
        folder.Install("v1");
        CHECK(engine.CheckForChanges());
        CHECK(scene.GetUnknownComponents(thrower) == nullptr);
        CHECK(FieldOf<i32>(scene, thrower, "TestScripts.Thrower", "calls") == 1);
        CHECK(FieldOf<std::string>(scene, a, "TestScripts.Mover", "label") == "hello");
        engine.Shutdown();

        // Without the engine, script components stay in the scene as data.
        CHECK(scene.GetUnknownComponents(a) != nullptr);
        CHECK(SaveSceneToText(scene).find("TestScripts.Mover:") != std::string::npos);
    }

    TEST_CASE("Scenes loaded before the scripts get their script components when attached")
    {
        ScriptsFolder folder;
        folder.Install("v1");
        Scene source;
        {
            ScriptEngine engine;
            ScriptEngineDesc desc;
            desc.scriptsDirectory = folder.path;
            desc.hotReload = false;
            REQUIRE(engine.Initialize(desc));
            const Entity a = source.CreateEntity("A");
            source.AddComponent(a, refl::TypeId::FromName("TestScripts.Mover"));
            FieldOf<f32>(source, a, "TestScripts.Mover", "speed") = 7.0f;
        }
        const std::string text = SaveSceneToText(source);

        Scene scene;
        REQUIRE(LoadSceneFromText(scene, text).success); // no scripts loaded: kept as data
        const Entity a = scene.FindByName("A");
        CHECK(scene.GetUnknownComponents(a) != nullptr);

        ScriptEngine engine;
        ScriptEngineDesc desc;
        desc.scriptsDirectory = folder.path;
        desc.hotReload = false;
        REQUIRE(engine.Initialize(desc));
        engine.SetScene(&scene);
        CHECK(scene.GetUnknownComponents(a) == nullptr);
        CHECK(FieldOf<f32>(scene, a, "TestScripts.Mover", "speed") == 7.0f);
        engine.Shutdown();
    }
}
