#include <aether/reflection/Serialize.h>
#include <aether/reflection/TypeInfo.h>
#include <aether/reflection/Yaml.h>

#include <doctest/doctest.h>

#include <string>
#include <vector>

using namespace aether;
using namespace aether::refl;

namespace
{

enum class Shape : u8
{
    Circle,
    Square,
    Star = 7,
};

struct Inner
{
    AE_REFLECT_TYPE(Inner);
    i32 count = 2;
    std::string label = "inner";
};

struct Everything
{
    AE_REFLECT_TYPE(Everything);
    bool flag = true;
    i32 signedValue = -5;
    u32 unsignedValue = 7;
    f32 number = 0.25f;
    std::string text = "hello";
    Vec2 v2 = {1.0f, 2.0f};
    Vec3 v3 = {1.0f, 2.0f, 3.0f};
    Vec4 color = {0.5f, 0.25f, 1.0f, 1.0f};
    Quat rotation;
    Shape shape = Shape::Square;
    AssetRef asset{builtin::kCube};
    Inner inner;
    std::vector<f32> numbers = {1.0f, 2.0f};
    std::vector<Inner> inners;
    std::vector<std::string> names;
    i32 runtimeOnly = 99;
};

void RegisterTestTypes(TypeRegistry& types)
{
    types.Enum<Shape>("Shape")
        .Value("Circle", Shape::Circle)
        .Value("Square", Shape::Square)
        .Value("Star", Shape::Star);
    types.Struct<Inner>().Field("count", &Inner::count).Field("label", &Inner::label);
    types.Struct<Everything>()
        .Field("flag", &Everything::flag)
        .Field("signedValue", &Everything::signedValue)
        .Field("unsignedValue", &Everything::unsignedValue)
        .Field("number", &Everything::number)
        .Range(0.0f, 1.0f)
        .Tooltip("A number")
        .Field("text", &Everything::text)
        .Field("v2", &Everything::v2)
        .Field("v3", &Everything::v3)
        .Field("color", &Everything::color)
        .Color()
        .Field("rotation", &Everything::rotation)
        .Field("shape", &Everything::shape)
        .Field("asset", &Everything::asset)
        .Field("inner", &Everything::inner)
        .Field("numbers", &Everything::numbers)
        .Field("inners", &Everything::inners)
        .Field("names", &Everything::names)
        .Field("runtimeOnly", &Everything::runtimeOnly)
        .NoSerialize();
}

struct Renamed
{
    AE_REFLECT_TYPE(Renamed);
    f32 speed = 1.0f;
};

} // namespace

TEST_SUITE("Reflection")
{
    TEST_CASE("Type IDs are FNV-1a of the name, the same in every run")
    {
        CHECK(Fnv1a64("") == 0xcbf29ce484222325ull);
        CHECK(Fnv1a64("a") == 0xaf63dc4c8601ec8cull);
        CHECK(TypeIdOf<Inner>() == TypeId::FromName("Inner"));
        static_assert(TypeIdOf<Inner>().IsValid());
    }

    TEST_CASE("Fields are described with their kind, offset and options")
    {
        TypeRegistry types;
        RegisterTestTypes(types);
        const TypeInfo* info = types.Get<Everything>();
        REQUIRE(info != nullptr);
        CHECK(info->name == "Everything");
        CHECK(info->size == sizeof(Everything));
        CHECK(info->fields.size() == 16);

        const FieldInfo* number = info->FindField("number");
        REQUIRE(number != nullptr);
        CHECK(number->type.kind == FieldKind::F32);
        const Everything probe;
        CHECK(number->offset == static_cast<u32>(reinterpret_cast<const u8*>(&probe.number) -
                                                 reinterpret_cast<const u8*>(&probe)));
        CHECK(number->Has(FieldFlags::HasRange));
        CHECK(number->rangeMax == 1.0f);
        CHECK(number->tooltip == "A number");
        CHECK(info->FindField("color")->Has(FieldFlags::Color));
        CHECK(info->FindField("shape")->type.kind == FieldKind::Enum);
        CHECK(info->FindField("shape")->type.enumInfo->FindByName("Star")->value == 7);
        CHECK(info->FindField("inner")->type.structType == TypeIdOf<Inner>());
        CHECK(info->FindField("inners")->type.kind == FieldKind::List);
        CHECK(info->FindField("inners")->element.kind == FieldKind::Struct);
        CHECK(info->FindField("runtimeOnly")->Has(FieldFlags::NoSerialize));

        // Field access through the metadata alone, as the Inspector and serializer do it.
        Everything object;
        *static_cast<f32*>(number->Get(&object)) = 0.75f;
        CHECK(object.number == 0.75f);
        const FieldInfo* numbers = info->FindField("numbers");
        CHECK(numbers->list.size(numbers->Get(&object)) == 2);
        numbers->list.resize(numbers->Get(&object), 3);
        CHECK(object.numbers.size() == 3);
    }

    TEST_CASE("Construct, copy and destroy through the metadata")
    {
        TypeRegistry types;
        RegisterTestTypes(types);
        const TypeInfo* info = types.Get<Inner>();
        alignas(Inner) unsigned char storage[sizeof(Inner)];
        info->Construct(storage);
        Inner* inner = reinterpret_cast<Inner*>(storage);
        CHECK(inner->label == "inner");
        Inner other;
        other.label = "copied";
        info->Copy(storage, &other);
        CHECK(inner->label == "copied");
        info->Destruct(storage);
    }

    TEST_CASE("Run-time registration, as the C# layer will do it")
    {
        TypeRegistry types;
        TypeInfo info;
        info.name = "PlayerController";
        info.origin = TypeOrigin::Managed;
        info.size = 8;
        FieldInfo speed;
        speed.name = "speed";
        speed.offset = 0;
        speed.type = {FieldKind::F32, {}, nullptr, 4};
        info.fields.push_back(speed);
        const TypeInfo& registered = types.Register(info);
        CHECK(registered.id == TypeId::FromName("PlayerController"));
        CHECK(types.FindByName("PlayerController") == &registered);

        // The serializer works on it from metadata alone.
        f32 buffer[2] = {4.5f, 0.0f};
        const DataNode data = SerializeObject(registered, buffer, {&types});
        CHECK(data.Find("speed")->Text() == "4.5");

        CHECK(types.Unregister(registered.id));
        CHECK(types.FindByName("PlayerController") == nullptr);
    }

    TEST_CASE("Serialize and deserialize every field kind")
    {
        TypeRegistry types;
        RegisterTestTypes(types);
        const SerializeContext context{&types};

        Everything source;
        source.flag = false;
        source.text = "multi word: text";
        source.shape = Shape::Star;
        source.rotation = Quat::FromAxisAngle({0.0f, 1.0f, 0.0f}, 0.5f);
        source.inners = {Inner{5, "a"}, Inner{6, "b"}};
        source.names = {"x", "y z"};
        source.runtimeOnly = 1;

        const DataNode data = Serialize(source, context);
        CHECK(data.Find("runtimeOnly") == nullptr);
        CHECK(data.Find("shape")->Text() == "Star");
        CHECK(data.Find("asset")->Text() == "00000000000000000000000000000101");

        // Through text and back.
        const std::string text = WriteYaml(data);
        const std::optional<DataNode> parsed = ParseYaml(text);
        REQUIRE(parsed.has_value());

        Everything loaded;
        std::vector<std::string> warnings;
        SerializeContext readContext{&types, nullptr, &warnings};
        CHECK(Deserialize(loaded, *parsed, readContext));
        CHECK(warnings.empty());
        CHECK(loaded.flag == false);
        CHECK(loaded.signedValue == -5);
        CHECK(loaded.text == "multi word: text");
        CHECK(loaded.v3 == source.v3);
        CHECK(loaded.color == source.color);
        CHECK(loaded.rotation == source.rotation); // exact: floats round-trip bit for bit
        CHECK(loaded.shape == Shape::Star);
        CHECK(loaded.asset.guid == builtin::kCube);
        REQUIRE(loaded.inners.size() == 2);
        CHECK(loaded.inners[1].label == "b");
        CHECK(loaded.names == source.names);
        CHECK(loaded.runtimeOnly == 99); // not saved, so the default stays
        CHECK(WriteYaml(Serialize(loaded, context)) == text);
    }

    TEST_CASE("Reading is forgiving: missing, unknown and bad fields become warnings")
    {
        TypeRegistry types;
        RegisterTestTypes(types);
        const std::optional<DataNode> data = ParseYaml("signedValue: 12\n"
                                                       "unknownField: 3\n"
                                                       "number: lots\n"
                                                       "v3: [1, 2]\n"
                                                       "shape: Hexagon\n"
                                                       "unsignedValue: -1\n");
        REQUIRE(data.has_value());
        Everything loaded;
        std::vector<std::string> warnings;
        CHECK(Deserialize(loaded, *data, {&types, nullptr, &warnings}));
        CHECK(loaded.signedValue == 12);
        CHECK(loaded.number == 0.25f);        // bad value: default kept
        CHECK(loaded.v3 == Vec3{1, 2, 3});    // wrong length: default kept
        CHECK(loaded.shape == Shape::Square); // unknown name: default kept
        CHECK(loaded.unsignedValue == 7);
        CHECK(loaded.text == "hello"); // missing: default kept
        REQUIRE(warnings.size() == 5);
        CHECK(warnings[0].find("unknownField") != std::string::npos);
        CHECK(warnings[0].find("line 2") != std::string::npos);
        CHECK(warnings[3].find("Circle, Square, Star") != std::string::npos);
    }

    TEST_CASE("Versioned types upgrade old data before reading it")
    {
        TypeRegistry types;
        types.Struct<Renamed>()
            .Field("speed", &Renamed::speed)
            .Version(2,
                     [](DataNode& data, u32 fromVersion)
                     {
                         // Version 1 called the field "velocity".
                         if (fromVersion < 2)
                         {
                             if (const DataNode* old = data.Find("velocity"))
                             {
                                 DataNode value = *old;
                                 data.Remove("velocity");
                                 data.Set("speed", value);
                             }
                         }
                     });

        const std::optional<DataNode> oldData = ParseYaml("velocity: 4\n");
        Renamed loaded;
        std::vector<std::string> warnings;
        CHECK(Deserialize(loaded, *oldData, {&types, nullptr, &warnings}));
        CHECK(loaded.speed == 4.0f);
        CHECK(warnings.empty());

        // New data carries its version.
        const DataNode saved = Serialize(loaded, {&types});
        CHECK(saved.KeyAt(0) == "_version");
        CHECK(saved.Find("_version")->Text() == "2");

        // Data from a newer version loads what it can, with a warning.
        const std::optional<DataNode> newer = ParseYaml("_version: 3\nspeed: 2\nboost: 1\n");
        Renamed fromNewer;
        warnings.clear();
        Deserialize(fromNewer, *newer, {&types, nullptr, &warnings});
        CHECK(fromNewer.speed == 2.0f);
        CHECK(warnings.size() == 2);
    }

    TEST_CASE("Stable IDs are 16 hex digits")
    {
        CHECK(FormatStableId(0x1234abcdull) == "000000001234abcd");
        CHECK(ParseStableId("000000001234abcd") == 0x1234abcdull);
        CHECK(ParseStableId("FFFFFFFFFFFFFFFF") == ~0ull);
        CHECK_FALSE(ParseStableId("xyz").has_value());
        CHECK_FALSE(ParseStableId("12345678901234567").has_value());
    }
}
