#include <aether/math/Math.h>
#include <aether/scene/Scene.h>

#include <doctest/doctest.h>

#include <set>
#include <string>
#include <vector>

using namespace aether;

namespace
{

std::vector<std::string> ChildNames(const Scene& scene, Entity parent)
{
    std::vector<std::string> names;
    scene.ForEachChild(parent, [&](Entity child) { names.push_back(scene.GetEntityName(child)); });
    return names;
}

} // namespace

TEST_SUITE("Scene")
{
    TEST_CASE("Game objects get a name, a unique stable ID and a Transform")
    {
        Scene scene;
        const Entity a = scene.CreateEntity("A");
        const Entity b = scene.CreateEntity("B");
        CHECK(scene.IsAlive(a));
        CHECK(scene.GetEntityCount() == 2);
        CHECK(scene.GetEntityName(a) == "A");
        CHECK(scene.GetId(a).IsValid());
        CHECK(scene.GetId(a) != scene.GetId(b));
        CHECK(scene.FindById(scene.GetId(b)) == b);
        CHECK(scene.FindByName("B") == b);
        CHECK(scene.Has<Transform>(a));
        CHECK(scene.GetTransform(a).scale == Vec3::One());
        CHECK(scene.GetId(a).ToString().size() == 16);

        std::set<u64> ids;
        for (int i = 0; i < 1000; ++i)
        {
            ids.insert(EntityId::Generate().value);
        }
        CHECK(ids.size() == 1000);
    }

    TEST_CASE("A given ID is used once")
    {
        Scene scene;
        const Entity a = scene.CreateEntityWithId(EntityId{42}, "A");
        CHECK(a);
        CHECK(scene.GetId(a) == EntityId{42});
        CHECK_FALSE(scene.CreateEntityWithId(EntityId{42}, "Again"));
        CHECK_FALSE(scene.CreateEntityWithId(EntityId{0}, "Zero"));
    }

    TEST_CASE("Destroyed handles are detected, and destroying removes the children too")
    {
        Scene scene;
        const Entity parent = scene.CreateEntity("Parent");
        const Entity child = scene.CreateEntity("Child", parent);
        const Entity grandchild = scene.CreateEntity("Grandchild", child);
        scene.Add<MeshRenderer>(grandchild);
        const Entity other = scene.CreateEntity("Other");
        const EntityId childId = scene.GetId(child);

        scene.DestroyEntity(parent);
        CHECK_FALSE(scene.IsAlive(parent));
        CHECK_FALSE(scene.IsAlive(child));
        CHECK_FALSE(scene.IsAlive(grandchild));
        CHECK(scene.IsAlive(other));
        CHECK(scene.GetEntityCount() == 1);
        CHECK_FALSE(scene.FindById(childId));
        CHECK(scene.GetPool<MeshRenderer>().Empty());
        CHECK(scene.GetPool<Transform>().Size() == 1);
        CHECK(scene.GetRootCount() == 1);

        // The slot is reused with a new generation: the old handle stays dead.
        const Entity reused = scene.CreateEntity("Reused");
        CHECK(scene.IsAlive(reused));
        CHECK_FALSE(scene.IsAlive(parent));
        CHECK(scene.TryGet<Transform>(parent) == nullptr);
    }

    TEST_CASE("Components live in packed arrays")
    {
        Scene scene;
        std::vector<Entity> entities;
        for (int i = 0; i < 5; ++i)
        {
            entities.push_back(scene.CreateEntity("E" + std::to_string(i)));
            scene.Add<Light>(entities.back()).intensity = static_cast<f32>(i);
        }
        ComponentPool<Light>& lights = scene.GetPool<Light>();
        CHECK(lights.Size() == 5);

        // Removing from the middle moves the last one into the hole; the arrays stay packed.
        CHECK(scene.Remove<Light>(entities[1]));
        CHECK_FALSE(scene.Remove<Light>(entities[1]));
        CHECK(lights.Size() == 4);
        CHECK(lights.Entities()[1] == entities[4]);
        CHECK(lights.Components()[1].intensity == 4.0f);
        CHECK(scene.Get<Light>(entities[4]).intensity == 4.0f);
        CHECK_FALSE(scene.Has<Light>(entities[1]));

        f32 sum = 0.0f;
        scene.Each<Light>([&](Entity, Light& light) { sum += light.intensity; });
        CHECK(sum == 0.0f + 2.0f + 3.0f + 4.0f);

        // Adding again replaces the existing component.
        scene.Add<Light>(entities[0], Light{LightType::Point, {1, 0, 0}, 9.0f});
        CHECK(lights.Size() == 4);
        CHECK(scene.Get<Light>(entities[0]).type == LightType::Point);
    }

    TEST_CASE("Type-erased component access by type ID")
    {
        Scene scene;
        const Entity e = scene.CreateEntity();
        void* camera = scene.AddComponent(e, refl::TypeIdOf<Camera>());
        REQUIRE(camera != nullptr);
        CHECK(static_cast<Camera*>(camera)->fieldOfView == 60.0f);
        CHECK(scene.Has<Camera>(e));
        CHECK(scene.FindPool(refl::TypeIdOf<Camera>()) != nullptr);
        CHECK(scene.AddComponent(e, refl::TypeId::FromName("NoSuchComponent")) == nullptr);
        CHECK_FALSE(scene.RemoveComponent(e, refl::TypeIdOf<Transform>()));
        CHECK(scene.RemoveComponent(e, refl::TypeIdOf<Camera>()));
        CHECK_FALSE(scene.Has<Camera>(e));
    }

    TEST_CASE("Children keep their order and can be moved")
    {
        Scene scene;
        const Entity root = scene.CreateEntity("Root");
        const Entity a = scene.CreateEntity("A", root);
        const Entity b = scene.CreateEntity("B", root);
        const Entity c = scene.CreateEntity("C", root);
        CHECK(ChildNames(scene, root) == std::vector<std::string>{"A", "B", "C"});
        CHECK(scene.GetChildCount(root) == 3);
        CHECK(scene.GetParent(b) == root);
        CHECK(scene.GetSiblingIndex(c) == 2);

        scene.SetSiblingIndex(c, 0);
        CHECK(ChildNames(scene, root) == std::vector<std::string>{"C", "A", "B"});
        scene.SetSiblingIndex(c, 99);
        CHECK(ChildNames(scene, root) == std::vector<std::string>{"A", "B", "C"});
        scene.SetSiblingIndex(a, 1);
        CHECK(ChildNames(scene, root) == std::vector<std::string>{"B", "A", "C"});

        CHECK(scene.SetParent(a, c));
        CHECK(ChildNames(scene, root) == std::vector<std::string>{"B", "C"});
        CHECK(ChildNames(scene, c) == std::vector<std::string>{"A"});
        CHECK(scene.IsDescendantOf(a, root));

        CHECK(scene.SetParent(b, {}));
        CHECK(ChildNames(scene, {}) == std::vector<std::string>{"Root", "B"});
        CHECK(scene.GetRootCount() == 2);

        // Cycles are refused.
        CHECK_FALSE(scene.SetParent(root, a));
        CHECK_FALSE(scene.SetParent(root, root));
        CHECK(scene.GetParent(root) == Entity{});

        std::vector<std::string> order;
        scene.ForEachEntity([&](Entity e) { order.push_back(scene.GetEntityName(e)); });
        CHECK(order == std::vector<std::string>{"Root", "C", "A", "B"});
    }

    TEST_CASE("World matrices follow the hierarchy")
    {
        Scene scene;
        const Entity parent = scene.CreateEntity("Parent");
        const Entity child = scene.CreateEntity("Child", parent);
        Transform& parentTransform = scene.GetTransform(parent);
        parentTransform.position = {10.0f, 0.0f, 0.0f};
        parentTransform.rotation = Quat::FromAxisAngle({0.0f, 1.0f, 0.0f}, math::kHalfPi);
        parentTransform.scale = Vec3(2.0f);
        scene.GetTransform(child).position = {1.0f, 0.0f, 0.0f};

        scene.UpdateWorldTransforms();
        // The child's local +X becomes world -Z after a 90 degree turn about Y, doubled by the scale.
        const Vec3 childWorld = TransformPoint(scene.GetWorldMatrix(child), Vec3::Zero());
        CHECK(childWorld.x == doctest::Approx(10.0f));
        CHECK(childWorld.z == doctest::Approx(-2.0f));
        CHECK(ApproxEqual(scene.ComputeWorldMatrix(child), scene.GetWorldMatrix(child)));
    }

    TEST_CASE("Reparenting keeps the world position by default")
    {
        Scene scene;
        const Entity a = scene.CreateEntity("A");
        const Entity b = scene.CreateEntity("B");
        scene.GetTransform(a).position = {5.0f, 0.0f, 0.0f};
        scene.GetTransform(b).position = {1.0f, 2.0f, 3.0f};

        CHECK(scene.SetParent(b, a));
        const Vec3 local = scene.GetTransform(b).position;
        CHECK(local.x == doctest::Approx(-4.0f));
        const Vec3 world = TransformPoint(scene.ComputeWorldMatrix(b), Vec3::Zero());
        CHECK(world.x == doctest::Approx(1.0f));
        CHECK(world.y == doctest::Approx(2.0f));
        CHECK(world.z == doctest::Approx(3.0f));

        CHECK(scene.SetParent(b, {}, false));
        CHECK(scene.GetTransform(b).position.x == doctest::Approx(-4.0f));
    }

    TEST_CASE("Clear removes everything")
    {
        Scene scene;
        const Entity a = scene.CreateEntity("A");
        scene.CreateEntity("B", a);
        scene.Add<Camera>(a);
        scene.Clear();
        CHECK(scene.GetEntityCount() == 0);
        CHECK(scene.GetRootCount() == 0);
        CHECK(scene.GetPool<Camera>().Empty());
        CHECK_FALSE(scene.GetFirstRoot());
    }
}
