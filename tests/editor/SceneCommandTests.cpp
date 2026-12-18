#include <aether/editor/SceneCommands.h>
#include <aether/editor/SceneDocument.h>
#include <aether/editor/SceneSnapshot.h>
#include <aether/math/Math.h>
#include <aether/scene/SceneSerializer.h>

#include <doctest/doctest.h>

#include <ostream> // doctest prints std::string_view operands through operator<<
#include <string>
#include <vector>

using namespace aether;
using namespace aether::editor;

namespace
{

// A component that points at another game object.
struct EditorTestAim
{
    AE_REFLECT_TYPE(EditorTestAim);
    Entity target;
    std::vector<Entity> extras;
    f32 strength = 1.0f;
};

void RegisterAim()
{
    static bool registered = false;
    if (!registered)
    {
        RegisterSceneTypes();
        refl::TypeRegistry::Global()
            .Struct<EditorTestAim>()
            .Field("target", &EditorTestAim::target)
            .Field("extras", &EditorTestAim::extras)
            .Field("strength", &EditorTestAim::strength);
        ComponentRegistry::Global().Register<EditorTestAim>();
        registered = true;
    }
}

std::vector<std::string> ChildNames(const Scene& scene, Entity parent)
{
    std::vector<std::string> names;
    scene.ForEachChild(parent, [&](Entity child) { names.push_back(scene.GetEntityName(child)); });
    return names;
}

// Root: A, B (children B1, B2), C. B1 aims at C, C aims at B1.
struct TestScene
{
    Scene scene{"Commands"};
    Entity a, b, b1, b2, c;

    TestScene()
    {
        RegisterAim();
        a = scene.CreateEntity("A");
        b = scene.CreateEntity("B");
        b1 = scene.CreateEntity("B1", b);
        b2 = scene.CreateEntity("B2", b);
        c = scene.CreateEntity("C");
        scene.GetTransform(b).position = {1.0f, 2.0f, 3.0f};
        scene.GetTransform(b1).position = {0.0f, 1.0f, 0.0f};
        scene.Add<MeshRenderer>(b1).mesh = AssetRef(builtin::kCube);
        scene.Add<EditorTestAim>(b1).target = c;
        scene.Add<EditorTestAim>(c).target = b1;
        scene.Get<EditorTestAim>(c).extras = {b2, a};
    }

    std::string Text() const { return SaveSceneToText(scene); }
};

} // namespace

TEST_SUITE("Editor")
{
    TEST_CASE("Deleting objects and undoing gives back exactly the same scene")
    {
        TestScene t;
        const std::string before = t.Text();
        UndoStack undo;

        const Entity toDelete[] = {t.b, t.b1}; // B1 is inside B: deleted once
        auto command = std::make_unique<DestroyEntitiesCommand>(t.scene, toDelete);
        CHECK(command->GetName() == "Delete B");
        undo.Execute(t.scene, std::move(command));
        CHECK(t.scene.GetEntityCount() == 2);
        CHECK(ChildNames(t.scene, {}) == std::vector<std::string>{"A", "C"});
        CHECK_FALSE(t.scene.IsAlive(t.scene.Get<EditorTestAim>(t.c).target)); // dangles while B1 is gone

        undo.Undo(t.scene);
        CHECK(t.Text() == before);
        CHECK(ChildNames(t.scene, {}) == std::vector<std::string>{"A", "B", "C"});
        // References into the restored objects work again, both ways.
        const Entity c = t.scene.FindByName("C");
        const Entity b1 = t.scene.FindByName("B1");
        CHECK(t.scene.Get<EditorTestAim>(c).target == b1);
        CHECK(t.scene.Get<EditorTestAim>(b1).target == c);

        undo.Redo(t.scene);
        CHECK(t.scene.GetEntityCount() == 2);
        undo.Undo(t.scene);
        CHECK(t.Text() == before);
    }

    TEST_CASE("Deleting several siblings restores each in its place")
    {
        TestScene t;
        const std::string before = t.Text();
        const Entity toDelete[] = {t.c, t.a};
        UndoStack undo;
        undo.Execute(t.scene, std::make_unique<DestroyEntitiesCommand>(t.scene, toDelete));
        CHECK(ChildNames(t.scene, {}) == std::vector<std::string>{"B"});
        undo.Undo(t.scene);
        CHECK(t.Text() == before);
    }

    TEST_CASE("Created objects can be undone and redone with the same IDs")
    {
        TestScene t;
        const std::string before = t.Text();
        UndoStack undo;

        const Entity created = t.scene.CreateEntity("New", t.b);
        t.scene.Add<Light>(created).intensity = 7.0f;
        const EntityId id = t.scene.GetId(created);
        const Entity roots[] = {created};
        undo.Push(std::make_unique<CreateEntitiesCommand>("Create New", CaptureSubtrees(t.scene, roots)));
        const std::string after = t.Text();

        undo.Undo(t.scene);
        CHECK(t.Text() == before);
        undo.Redo(t.scene);
        CHECK(t.Text() == after);
        const Entity again = t.scene.FindById(id);
        REQUIRE(again);
        CHECK(t.scene.Get<Light>(again).intensity == 7.0f);
        CHECK(t.scene.GetParent(again) == t.scene.FindByName("B"));
    }

    TEST_CASE("Component edits undo and redo for several objects at once")
    {
        TestScene t;
        UndoStack undo;
        const refl::TypeId transform = refl::TypeIdOf<Transform>();

        std::vector<ComponentChange> changes;
        for (const Entity entity : {t.a, t.c})
        {
            ComponentChange change;
            change.entity = t.scene.GetId(entity);
            change.type = transform;
            change.before = CaptureComponent(t.scene, entity, transform);
            t.scene.GetTransform(entity).scale = {2.0f, 2.0f, 2.0f};
            change.after = CaptureComponent(t.scene, entity, transform);
            changes.push_back(std::move(change));
        }
        undo.Push(std::make_unique<EditComponentsCommand>("Edit Transform", std::move(changes)));

        undo.Undo(t.scene);
        CHECK(t.scene.GetTransform(t.a).scale == Vec3::One());
        CHECK(t.scene.GetTransform(t.c).scale == Vec3::One());
        undo.Redo(t.scene);
        CHECK(t.scene.GetTransform(t.a).scale == Vec3{2.0f, 2.0f, 2.0f});
        CHECK(t.scene.GetTransform(t.c).scale == Vec3{2.0f, 2.0f, 2.0f});
    }

    TEST_CASE("Edits with the same merge key become one step")
    {
        TestScene t;
        UndoStack undo;
        const refl::TypeId transform = refl::TypeIdOf<Transform>();
        const auto nudge = [&](f32 x)
        {
            ComponentChange change;
            change.entity = t.scene.GetId(t.a);
            change.type = transform;
            change.before = CaptureComponent(t.scene, t.a, transform);
            t.scene.GetTransform(t.a).position.x = x;
            change.after = CaptureComponent(t.scene, t.a, transform);
            std::vector<ComponentChange> changes;
            changes.push_back(std::move(change));
            undo.Push(std::make_unique<EditComponentsCommand>("Nudge", std::move(changes), "nudge"));
        };
        nudge(1.0f);
        nudge(2.0f);
        nudge(3.0f);
        CHECK(undo.GetUndoCount() == 1);
        undo.Undo(t.scene);
        CHECK(t.scene.GetTransform(t.a).position.x == 0.0f);
        undo.Redo(t.scene);
        CHECK(t.scene.GetTransform(t.a).position.x == 3.0f);
    }

    TEST_CASE("Adding and removing components can be undone")
    {
        TestScene t;
        const std::string before = t.Text();
        UndoStack undo;
        const refl::TypeId light = refl::TypeIdOf<Light>();
        const refl::TypeId mesh = refl::TypeIdOf<MeshRenderer>();

        const Entity both[] = {t.a, t.b1};
        auto add = std::make_unique<AddComponentCommand>(t.scene, both, light);
        CHECK(add->GetName() == "Add Light");
        undo.Execute(t.scene, std::move(add));
        CHECK(t.scene.Has<Light>(t.a));
        CHECK(t.scene.Has<Light>(t.b1));

        t.scene.Get<MeshRenderer>(t.b1).roughness = 0.9f;
        undo.Execute(t.scene, std::make_unique<RemoveComponentCommand>(t.scene, both, mesh));
        CHECK_FALSE(t.scene.Has<MeshRenderer>(t.b1));

        undo.Undo(t.scene);
        CHECK(t.scene.Get<MeshRenderer>(t.b1).roughness == 0.9f);
        t.scene.Get<MeshRenderer>(t.b1).roughness = 0.5f;
        undo.Undo(t.scene);
        CHECK(t.Text() == before);

        // The Transform can't be removed.
        const Entity one[] = {t.a};
        CHECK(RemoveComponentCommand(t.scene, one, refl::TypeIdOf<Transform>()).IsEmpty());
    }

    TEST_CASE("Moving objects in the hierarchy keeps them in place in the world, and undo puts them back")
    {
        TestScene t;
        const std::string before = t.Text();
        UndoStack undo;
        const Mat4 worldBefore = t.scene.ComputeWorldMatrix(t.b1);

        const Entity moved[] = {t.b1};
        undo.Execute(t.scene, std::make_unique<ReparentCommand>(t.scene, moved, t.a));
        CHECK(t.scene.GetParent(t.b1) == t.a);
        CHECK(ApproxEqual(t.scene.ComputeWorldMatrix(t.b1), worldBefore, 1e-4f));
        CHECK(ChildNames(t.scene, t.b) == std::vector<std::string>{"B2"});
        const std::string after = t.Text();

        undo.Undo(t.scene);
        CHECK(t.Text() == before);
        undo.Redo(t.scene);
        CHECK(t.Text() == after);
        undo.Undo(t.scene);

        // In front of a sibling, several at once.
        const Entity two[] = {t.c, t.b2};
        undo.Execute(t.scene, std::make_unique<ReparentCommand>(t.scene, two, Entity{}, t.a));
        CHECK(ChildNames(t.scene, {}) == std::vector<std::string>{"C", "B2", "A", "B"});
        undo.Undo(t.scene);
        CHECK(t.Text() == before);

        // An object can't move into its own child.
        const Entity parent[] = {t.b};
        CHECK(ReparentCommand(t.scene, parent, t.b1).IsEmpty());
    }

    TEST_CASE("Renames and scene settings undo")
    {
        TestScene t;
        UndoStack undo;
        undo.Execute(t.scene, std::make_unique<RenameCommand>(t.scene.GetId(t.a), "A", "Alpha"));
        CHECK(t.scene.GetEntityName(t.a) == "Alpha");
        undo.Undo(t.scene);
        CHECK(t.scene.GetEntityName(t.a) == "A");

        const refl::DataNode settingsBefore = refl::Serialize(t.scene.GetSettings());
        t.scene.GetSettings().ambientLight = {1.0f, 0.0f, 0.0f};
        undo.Push(std::make_unique<EditSceneSettingsCommand>(settingsBefore,
                                                             refl::Serialize(t.scene.GetSettings())));
        undo.Undo(t.scene);
        CHECK(t.scene.GetSettings().ambientLight == SceneSettings{}.ambientLight);
        undo.Redo(t.scene);
        CHECK(t.scene.GetSettings().ambientLight == Vec3{1.0f, 0.0f, 0.0f});
    }

    TEST_CASE("Duplicates get new IDs, sit after the original and point at each other")
    {
        TestScene t;
        // Make B2 aim inside its own subtree's sibling to check internal references are remapped.
        t.scene.Add<EditorTestAim>(t.b2).target = t.b1;
        t.scene.Get<EditorTestAim>(t.b2).extras = {t.c};

        const Entity source[] = {t.b};
        const std::vector<Entity> copies = DuplicateEntities(t.scene, source);
        REQUIRE(copies.size() == 1);
        const Entity copy = copies[0];
        CHECK(t.scene.GetEntityName(copy) == "B (1)");
        CHECK(ChildNames(t.scene, {}) == std::vector<std::string>{"A", "B", "B (1)", "C"});
        CHECK(ChildNames(t.scene, copy) == std::vector<std::string>{"B1", "B2"});
        CHECK(t.scene.GetId(copy) != t.scene.GetId(t.b));
        CHECK(t.scene.GetTransform(copy).position == t.scene.GetTransform(t.b).position);

        const Entity copyB1 = t.scene.GetFirstChild(copy);
        const Entity copyB2 = t.scene.GetNextSibling(copyB1);
        CHECK(copyB1 != t.b1);
        // Inside the copy, references go to the copies; outside ones stay.
        CHECK(t.scene.Get<EditorTestAim>(copyB2).target == copyB1);
        CHECK(t.scene.Get<EditorTestAim>(copyB2).extras == std::vector<Entity>{t.c});
        CHECK(t.scene.Get<EditorTestAim>(copyB1).target == t.c);
        // The original is untouched.
        CHECK(t.scene.Get<EditorTestAim>(t.b2).target == t.b1);

        // Undo via a create command removes the copy.
        const Entity roots[] = {copy};
        UndoStack undo;
        undo.Push(std::make_unique<CreateEntitiesCommand>("Duplicate", CaptureSubtrees(t.scene, roots)));
        undo.Undo(t.scene);
        CHECK(ChildNames(t.scene, {}) == std::vector<std::string>{"A", "B", "C"});
        CHECK(t.scene.GetEntityCount() == 5);
    }

    TEST_CASE("Unique names count up")
    {
        Scene scene;
        scene.CreateEntity("Cube");
        CHECK(MakeUniqueName(scene, {}, "Cube") == "Cube (1)");
        scene.CreateEntity("Cube (1)");
        CHECK(MakeUniqueName(scene, {}, "Cube") == "Cube (2)");
        CHECK(MakeUniqueName(scene, {}, "Cube (1)") == "Cube (2)");
        CHECK(MakeUniqueName(scene, {}, "Box (x)") == "Box (x) (1)");
    }

    TEST_CASE("The selection keeps its order and forgets deleted objects")
    {
        TestScene t;
        Selection selection;
        const u64 v0 = selection.GetVersion();
        selection.Set(t.scene.GetId(t.a));
        selection.Add(t.scene.GetId(t.c));
        CHECK(selection.GetPrimary() == t.scene.GetId(t.c));
        selection.Add(t.scene.GetId(t.a));
        CHECK(selection.GetPrimary() == t.scene.GetId(t.a));
        CHECK(selection.Size() == 2);
        selection.Toggle(t.scene.GetId(t.a));
        CHECK(selection.GetPrimary() == t.scene.GetId(t.c));
        CHECK(selection.GetVersion() > v0);

        t.scene.DestroyEntity(t.c);
        selection.Prune(t.scene);
        CHECK(selection.Empty());
    }

    TEST_CASE("Topmost keeps only objects not inside another selected object")
    {
        TestScene t;
        const Entity selection[] = {t.b1, t.c, t.b, t.b2};
        CHECK(GetTopmost(t.scene, selection) == std::vector<Entity>{t.c, t.b});
    }

    TEST_CASE("A document opens, saves and tracks unsaved changes")
    {
        RegisterAim();
        const fs::Path path =
            fs::Path(std::filesystem::temp_directory_path()) / "AetherEditorDocumentTest.scene";
        fs::Remove(path);

        SceneDocument document;
        document.NewDefault();
        CHECK(document.GetScene().GetEntityCount() == 3);
        CHECK(document.GetDisplayName() == "Untitled");
        CHECK_FALSE(document.IsDirty());

        const Entity cube = document.GetScene().FindByName("Cube");
        document.Execute(std::make_unique<RenameCommand>(document.GetScene().GetId(cube), "Cube", "Box"));
        CHECK(document.IsDirty());
        CHECK_FALSE(document.Save()); // no path yet
        CHECK(document.SaveAs(path));
        CHECK_FALSE(document.IsDirty());
        CHECK(document.GetDisplayName() == "AetherEditorDocumentTest.scene");

        document.Undo();
        CHECK(document.IsDirty());
        document.Redo();
        CHECK_FALSE(document.IsDirty());

        SceneDocument other;
        const SceneLoadResult loaded = other.Open(path);
        CHECK(loaded.success);
        CHECK(other.GetScene().FindByName("Box"));
        CHECK_FALSE(other.GetUndo().CanUndo());

        // A failed open keeps the scene that was open.
        CHECK_FALSE(other.Open(path.parent_path() / "DoesNotExist.scene").success);
        CHECK(other.GetScene().FindByName("Box"));
        CHECK(other.GetPath() == path);
        fs::Remove(path);
    }
}
