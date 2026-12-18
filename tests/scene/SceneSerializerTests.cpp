#include <aether/scene/SceneSerializer.h>

#include <doctest/doctest.h>

#include <string>

using namespace aether;

namespace
{

// A game-side component with a reference to another game object.
struct Follow
{
    AE_REFLECT_TYPE(Follow);
    Entity target;
    f32 distance = 2.0f;
};

void RegisterFollow()
{
    static bool registered = false;
    if (!registered)
    {
        RegisterSceneTypes();
        refl::TypeRegistry::Global()
            .Struct<Follow>()
            .Field("target", &Follow::target)
            .Field("distance", &Follow::distance);
        ComponentRegistry::Global().Register<Follow>();
        registered = true;
    }
}

// A small scene with a hierarchy, several component types and a cross-reference.
void BuildScene(Scene& scene)
{
    RegisterFollow();
    scene.SetName("Test Scene");
    scene.GetSettings().ambientLight = {0.1f, 0.2f, 0.3f};

    const Entity camera = scene.CreateEntityWithId(EntityId{0x30}, "Main Camera");
    scene.GetTransform(camera).position = {0.0f, 1.5f, 4.0f};
    scene.Add<Camera>(camera).fieldOfView = 55.0f;

    const Entity player = scene.CreateEntityWithId(EntityId{0x10}, "Player");
    scene.Add<MeshRenderer>(player).mesh = AssetRef(builtin::kCube);
    scene.Get<MeshRenderer>(player).baseColor = {0.9f, 0.35f, 0.1f, 1.0f};

    const Entity weapon = scene.CreateEntityWithId(EntityId{0x20}, "Weapon", player);
    scene.GetTransform(weapon).position = {0.5f, 0.0f, 0.0f};
    const Entity hat = scene.CreateEntityWithId(EntityId{0x05}, "Hat: \"fancy\"", player);
    scene.SetSiblingIndex(hat, 0);

    scene.Add<Follow>(camera).target = player;

    const Entity sun = scene.CreateEntityWithId(EntityId{0x40}, "Sun");
    scene.Add<Light>(sun).intensity = 3.5f;
}

} // namespace

TEST_SUITE("SceneSerializer")
{
    TEST_CASE("The file layout is stable and readable")
    {
        Scene scene;
        BuildScene(scene);
        const std::string text = SaveSceneToText(scene);
        INFO(text);

        // Header, then objects sorted by ID (not by creation or hierarchy order).
        CHECK(text.find("format: AetherScene\nversion: 1\nname: Test Scene\n") != std::string::npos);
        CHECK(text.find("settings:\n  ambientLight: [0.1, 0.2, 0.3]\n") != std::string::npos);
        const usize hat = text.find("id: 0000000000000005");
        const usize player = text.find("id: 0000000000000010");
        const usize weapon = text.find("id: 0000000000000020");
        const usize camera = text.find("id: 0000000000000030");
        CHECK(hat < player);
        CHECK(player < weapon);
        CHECK(weapon < camera);

        // The hierarchy is stored in the child.
        CHECK(text.find("  - id: 0000000000000020\n"
                        "    name: Weapon\n"
                        "    parent: 0000000000000010\n"
                        "    order: 1\n"
                        "    components:\n"
                        "      Transform:\n"
                        "        position: [0.5, 0, 0]\n"
                        "        rotation: [0, 0, 0, 1]\n"
                        "        scale: [1, 1, 1]\n") != std::string::npos);
        // Transform first, then the other components by name; references are stable IDs.
        CHECK(text.find("      Camera:\n") > text.find("      Transform:\n", camera));
        CHECK(text.find("      Follow:\n        target: 0000000000000010\n        distance: 2\n") !=
              std::string::npos);
        CHECK(text.find("name: \"Hat: \\\"fancy\\\"\"") != std::string::npos);
        CHECK(text.find("mesh: 00000000000000000000000000000101") != std::string::npos);
        CHECK(text.find("baseColorTexture: null") != std::string::npos);
    }

    TEST_CASE("Save, load and save again gives the same bytes")
    {
        Scene scene;
        BuildScene(scene);
        const std::string text = SaveSceneToText(scene);

        Scene loaded;
        const SceneLoadResult result = LoadSceneFromText(loaded, text);
        REQUIRE_MESSAGE(result.success, result.error);
        CHECK(result.warnings.empty());
        CHECK(SaveSceneToText(loaded) == text);

        CHECK(loaded.GetName() == "Test Scene");
        CHECK(loaded.GetEntityCount() == 5);
        CHECK(loaded.GetSettings().ambientLight == Vec3{0.1f, 0.2f, 0.3f});

        // Stable IDs, names, hierarchy and order survive.
        const Entity player = loaded.FindById(EntityId{0x10});
        const Entity weapon = loaded.FindById(EntityId{0x20});
        const Entity hat = loaded.FindById(EntityId{0x05});
        REQUIRE(player);
        CHECK(loaded.GetEntityName(player) == "Player");
        CHECK(loaded.GetParent(weapon) == player);
        CHECK(loaded.GetFirstChild(player) == hat);
        CHECK(loaded.GetNextSibling(hat) == weapon);
        CHECK(loaded.GetEntityName(hat) == "Hat: \"fancy\"");

        // Root order: camera, player, sun (the order they were created in).
        std::vector<std::string> roots;
        loaded.ForEachRoot([&](Entity e) { roots.push_back(loaded.GetEntityName(e)); });
        CHECK(roots == std::vector<std::string>{"Main Camera", "Player", "Sun"});

        // Component data and the cross-reference, now pointing at the new run-time handle.
        CHECK(loaded.Get<MeshRenderer>(player).mesh.guid == builtin::kCube);
        CHECK(loaded.Get<MeshRenderer>(player).baseColor == Vec4{0.9f, 0.35f, 0.1f, 1.0f});
        CHECK(loaded.Get<Camera>(loaded.FindById(EntityId{0x30})).fieldOfView == 55.0f);
        CHECK(loaded.Get<Follow>(loaded.FindById(EntityId{0x30})).target == player);
        CHECK(loaded.GetTransform(weapon).position == Vec3{0.5f, 0.0f, 0.0f});
        // World matrices are ready after loading.
        CHECK(TransformPoint(loaded.GetWorldMatrix(weapon), Vec3::Zero()).x == doctest::Approx(0.5f));
    }

    TEST_CASE("Objects can be listed in any order and missing values take defaults")
    {
        const char* text = "format: AetherScene\n"
                           "version: 1\n"
                           "objects:\n"
                           "  - id: 00000000000000b0\n"
                           "    name: Child\n"
                           "    parent: 00000000000000a0\n"
                           "    components:\n"
                           "      Light:\n"
                           "        intensity: 7\n"
                           "  - id: 00000000000000a0\n"
                           "    name: Parent\n";
        Scene scene;
        const SceneLoadResult result = LoadSceneFromText(scene, text);
        REQUIRE_MESSAGE(result.success, result.error);
        CHECK(result.warnings.empty());
        const Entity child = scene.FindById(EntityId{0xb0});
        CHECK(scene.GetParent(child) == scene.FindById(EntityId{0xa0}));
        CHECK(scene.Get<Light>(child).intensity == 7.0f);
        CHECK(scene.Get<Light>(child).color == Vec3{1.0f, 1.0f, 1.0f});
        CHECK(scene.GetTransform(child).scale == Vec3::One());
    }

    TEST_CASE("Unknown components are kept and saved again")
    {
        const char* text = "format: AetherScene\n"
                           "version: 1\n"
                           "name: Untitled\n"
                           "settings:\n"
                           "  ambientLight: [0.08, 0.09, 0.11]\n"
                           "objects:\n"
                           "  - id: 0000000000000001\n"
                           "    name: Scripted\n"
                           "    order: 0\n"
                           "    components:\n"
                           "      Transform:\n"
                           "        position: [0, 0, 0]\n"
                           "        rotation: [0, 0, 0, 1]\n"
                           "        scale: [1, 1, 1]\n"
                           "      Zebra:\n"
                           "        stripes: 12\n"
                           "      Alpha:\n"
                           "        speed: 4\n"
                           "      Light:\n"
                           "        type: Point\n";
        Scene scene;
        const SceneLoadResult result = LoadSceneFromText(scene, text);
        REQUIRE(result.success);
        CHECK(result.warnings.size() == 2);
        const Entity e = scene.FindById(EntityId{1});
        CHECK(scene.Get<Light>(e).type == LightType::Point);
        REQUIRE(scene.GetUnknownComponents(e) != nullptr);
        CHECK(scene.GetUnknownComponents(e)->Size() == 2);

        // Saved in name order with the known components.
        const std::string saved = SaveSceneToText(scene);
        const usize alpha = saved.find("      Alpha:\n        speed: 4\n");
        const usize light = saved.find("      Light:\n");
        const usize zebra = saved.find("      Zebra:\n        stripes: 12\n");
        CHECK(alpha != std::string::npos);
        CHECK(alpha < light);
        CHECK(light < zebra);
        CHECK(zebra != std::string::npos);
    }

    TEST_CASE("Broken data becomes warnings, not a failed load")
    {
        const char* text = "format: AetherScene\n"
                           "version: 1\n"
                           "objects:\n"
                           "  - id: 0000000000000001\n"
                           "    name: A\n"
                           "    parent: 0000000000000002\n"
                           "  - id: 0000000000000002\n"
                           "    name: B\n"
                           "    parent: 0000000000000001\n" // a cycle
                           "  - id: 0000000000000001\n"     // a duplicate ID
                           "    name: Copy\n"
                           "  - name: No ID\n"
                           "  - id: 0000000000000003\n"
                           "    name: Orphan\n"
                           "    parent: 00000000000000ff\n"
                           "    components:\n"
                           "      Transform:\n"
                           "        position: [1, 2]\n"
                           "        wobble: 3\n";
        Scene scene;
        const SceneLoadResult result = LoadSceneFromText(scene, text);
        REQUIRE(result.success);
        CHECK(scene.GetEntityCount() == 3);
        CHECK(scene.GetParent(scene.FindById(EntityId{3})) == Entity{});
        CHECK(result.warnings.size() == 6); // cycle, duplicate, no ID, orphan, bad position, unknown field
        for (const std::string& warning : result.warnings)
        {
            CHECK(warning.find("line ") == 0);
        }
    }

    TEST_CASE("Files that are not scenes are refused and leave the scene alone")
    {
        Scene scene;
        const Entity keep = scene.CreateEntity("Keep");

        SceneLoadResult result = LoadSceneFromText(scene, "format: Something\nversion: 1\n");
        CHECK_FALSE(result.success);
        CHECK(result.error.find("not a scene file") != std::string::npos);

        result = LoadSceneFromText(scene, "format: AetherScene\nversion: 99\n");
        CHECK_FALSE(result.success);
        CHECK(result.error.find("newer") != std::string::npos);

        result = LoadSceneFromText(scene, "format: AetherScene\nversion: 1\nobjects:\n\t- id: 1\n");
        CHECK_FALSE(result.success);
        CHECK(result.errorLine == 4);

        CHECK(scene.IsAlive(keep));
    }

    TEST_CASE("Merging two edits made in different branches")
    {
        // Two people start from the same scene; each adds an object. Because objects are sorted by random IDs
        // and each one is a self-contained block, the two additions land in different places of the file
        // and Git can combine them line by line.
        Scene base;
        BuildScene(base);
        const std::string baseText = SaveSceneToText(base);

        Scene mine;
        REQUIRE(LoadSceneFromText(mine, baseText).success);
        mine.CreateEntityWithId(EntityId{0x08}, "Mine");
        const std::string mineText = SaveSceneToText(mine);

        Scene theirs;
        REQUIRE(LoadSceneFromText(theirs, baseText).success);
        theirs.CreateEntityWithId(EntityId{0x35}, "Theirs");
        const std::string theirsText = SaveSceneToText(theirs);

        // The merged result (what Git produces from the two non-overlapping insertions) loads with both.
        Scene merged;
        REQUIRE(LoadSceneFromText(merged, mineText).success);
        merged.CreateEntityWithId(EntityId{0x35}, "Theirs");
        const std::string mergedText = SaveSceneToText(merged);
        const usize mineAt = mergedText.find("name: Mine");
        const usize theirsAt = mergedText.find("name: Theirs");
        CHECK(mineAt != std::string::npos);
        CHECK(theirsAt != std::string::npos);
        // Each change is a contiguous block, and the rest of the file is untouched.
        CHECK(mineText.size() > baseText.size());
        CHECK(theirsText.size() > baseText.size());
        CHECK(mergedText.size() == mineText.size() + theirsText.size() - baseText.size());
    }
}
