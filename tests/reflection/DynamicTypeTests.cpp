#include <aether/reflection/DynamicType.h>
#include <aether/reflection/Serialize.h>
#include <aether/scene/Scene.h>
#include <aether/scene/SceneSerializer.h>

#include <doctest/doctest.h>

#include <ostream>
#include <string>
#include <vector>

using namespace aether;
using namespace aether::refl;

namespace
{

DynamicFieldDesc Field(std::string name, FieldKind kind, FieldKind element = FieldKind::F32)
{
    DynamicFieldDesc field;
    field.name = std::move(name);
    field.kind = kind;
    field.elementKind = element;
    return field;
}

template<typename T>
T& At(void* object, const TypeInfo& type, std::string_view field)
{
    const FieldInfo* info = type.FindField(field);
    REQUIRE(info != nullptr);
    return *static_cast<T*>(info->Get(object));
}

} // namespace

TEST_SUITE("Reflection")
{
    TEST_CASE("Dynamic types lay out fields at their natural alignment")
    {
        const std::vector<DynamicFieldDesc> fields = {
            Field("flag", FieldKind::Bool),     Field("speed", FieldKind::F32),
            Field("name", FieldKind::String),   Field("direction", FieldKind::Vec3),
            Field("rotation", FieldKind::Quat), Field("weights", FieldKind::List, FieldKind::F32),
            Field("mesh", FieldKind::Asset),    Field("target", FieldKind::Entity),
            Field("nested", FieldKind::Struct), Field("flags", FieldKind::List, FieldKind::Bool),
        };
        std::string skipped;
        const TypeInfo type = MakeDynamicType("Test.Layout", fields, &skipped);
        CHECK(skipped == "nested, flags");
        REQUIRE(type.fields.size() == 8);
        CHECK(type.origin == TypeOrigin::Managed);
        CHECK(type.FindField("flag")->offset == 0);
        CHECK(type.FindField("speed")->offset == 4);
        CHECK(type.FindField("name")->offset % alignof(std::string) == 0);
        CHECK(type.alignment == alignof(std::string));
        CHECK(type.size % type.alignment == 0);
        for (const FieldInfo& field : type.fields)
        {
            CHECK(field.offset + field.type.size <= type.size);
        }
    }

    TEST_CASE("Dynamic types construct, copy and destroy their values, with defaults from userData")
    {
        const std::vector<DynamicFieldDesc> fields = {
            Field("speed", FieldKind::F32),
            Field("name", FieldKind::String),
            Field("rotation", FieldKind::Quat),
            Field("tags", FieldKind::List, FieldKind::String),
        };
        TypeInfo type = MakeDynamicType("Test.Values", fields);
        {
            TypeInstance plain(type);
            CHECK(At<f32>(plain.Get(), type, "speed") == 0.0f);
            CHECK(At<std::string>(plain.Get(), type, "name").empty());
            CHECK(At<Quat>(plain.Get(), type, "rotation").w == 1.0f);
        }

        TypeInstance defaults(type);
        At<f32>(defaults.Get(), type, "speed") = 90.0f;
        At<std::string>(defaults.Get(), type, "name") = "a name long enough to live on the heap, not in SSO";
        At<std::vector<std::string>>(defaults.Get(), type, "tags") = {"x", "y"};

        TypeInfo withDefaults = type;
        withDefaults.userData = defaults.Get();
        TypeInstance object(withDefaults);
        CHECK(At<f32>(object.Get(), type, "speed") == 90.0f);
        CHECK(At<std::string>(object.Get(), type, "name") ==
              "a name long enough to live on the heap, not in SSO");
        CHECK(At<std::vector<std::string>>(object.Get(), type, "tags").size() == 2);

        // The serializer works from the metadata alone.
        const DataNode data = SerializeObject(type, object.Get());
        CHECK(data.Find("speed")->Text() == "90");
        CHECK(data.Find("tags")->Size() == 2);
        TypeInstance copy(type);
        CHECK(DeserializeObject(type, copy.Get(), data));
        CHECK(At<std::vector<std::string>>(copy.Get(), type, "tags")[1] == "y");
    }

    TEST_CASE("Dynamic list access works through the list ops")
    {
        const ListOps* ops = FindDynamicListOps(FieldKind::Vec3, sizeof(Vec3));
        REQUIRE(ops != nullptr);
        std::vector<Vec3> list;
        ops->resize(&list, 3);
        static_cast<Vec3*>(ops->at(&list, 2))->y = 5.0f;
        CHECK(ops->size(&list) == 3);
        CHECK(list[2].y == 5.0f);
        CHECK(FindDynamicListOps(FieldKind::Enum, 1) != nullptr);
        CHECK(FindDynamicListOps(FieldKind::Bool, 1) == nullptr);
        CHECK(FindDynamicListOps(FieldKind::Enum, 3) == nullptr);
    }
}

TEST_SUITE("Scene")
{
    TEST_CASE("Dynamic component pools hold run-time types and survive growth and removal")
    {
        TypeInfo& type = TypeRegistry::Global().Register(MakeDynamicType(
            "Test.DynamicComponent", std::vector<DynamicFieldDesc>{Field("label", FieldKind::String),
                                                                   Field("value", FieldKind::I32)}));
        ComponentType component;
        component.info = &type;
        component.index = ComponentRegistry::AllocateIndex();
        component.createPool = &ComponentRegistry::CreateDynamicPool;
        ComponentRegistry::Global().Add(component);

        Scene scene;
        std::vector<Entity> entities;
        for (i32 i = 0; i < 20; ++i)
        {
            const Entity entity = scene.CreateEntity("E");
            void* data = scene.AddComponent(entity, type.id);
            REQUIRE(data != nullptr);
            At<std::string>(data, type, "label") = std::string(40, static_cast<char>('a' + i));
            At<i32>(data, type, "value") = i;
            entities.push_back(entity);
        }
        IComponentPool* pool = scene.FindPool(type.id);
        REQUIRE(pool != nullptr);
        CHECK(pool->Size() == 20);
        CHECK(scene.RemoveComponent(entities[3], type.id));
        scene.DestroyEntity(entities[7]);
        CHECK(pool->Size() == 18);
        for (i32 i = 0; i < 20; ++i)
        {
            void* data = pool->GetRaw(entities[static_cast<usize>(i)]);
            if (i == 3 || i == 7)
            {
                CHECK(data == nullptr);
                continue;
            }
            REQUIRE(data != nullptr);
            CHECK(At<i32>(data, type, "value") == i);
            CHECK(At<std::string>(data, type, "label") == std::string(40, static_cast<char>('a' + i)));
        }

        // Saved and loaded like any component.
        const std::string text = SaveSceneToText(scene);
        CHECK(text.find("Test.DynamicComponent:") != std::string::npos);
        Scene loaded;
        CHECK(LoadSceneFromText(loaded, text).success);
        CHECK(loaded.FindPool(type.id)->Size() == 18);

        // A layout change while the pools are empty is picked up by the next component.
        loaded.Clear();
        pool->Clear();
        type =
            MakeDynamicType("Test.DynamicComponent",
                            std::vector<DynamicFieldDesc>{Field("value", FieldKind::I32),
                                                          Field("names", FieldKind::List, FieldKind::String),
                                                          Field("label", FieldKind::String)});
        type.id = TypeId::FromName("Test.DynamicComponent");
        void* data = scene.AddComponent(entities[0], type.id);
        At<std::vector<std::string>>(data, type, "names").push_back("ok");
        CHECK(At<std::vector<std::string>>(scene.FindPool(type.id)->GetRaw(entities[0]), type, "names")
                  .size() == 1);
        ComponentRegistry::Global().Remove(type.id);
        CHECK(ComponentRegistry::Global().Find(type.id) == nullptr);
    }
}
