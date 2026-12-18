#include <aether/assets/AssetData.h>
#include <aether/assets/Hash.h>
#include <aether/reflection/AssetRef.h>
#include <aether/reflection/Serialize.h>
#include <aether/reflection/TypeInfo.h>

#include <doctest/doctest.h>

#include <ostream>
#include <set>
#include <string>
#include <string_view>

using namespace aether;
using namespace aether::assets;

namespace
{

struct HoldsAsset
{
    AE_REFLECT_TYPE(HoldsAsset);
    AssetRef asset;
};

} // namespace

TEST_SUITE("Assets")
{
    TEST_CASE("GUIDs: text form, parsing, derivation and the built-in range")
    {
        const AssetGuid guid{0x0123456789abcdefull, 0xfedcba9876543210ull};
        CHECK(guid.ToString() == "0123456789abcdeffedcba9876543210");
        CHECK(AssetGuid::Parse("0123456789abcdeffedcba9876543210") == guid);
        CHECK(AssetGuid::Parse("01234567-89AB-CDEF-FEDC-BA9876543210") == guid);
        CHECK_FALSE(AssetGuid::Parse("0123").has_value());
        CHECK_FALSE(AssetGuid::Parse("0123456789abcdeffedcba987654321x").has_value());
        CHECK_FALSE(AssetGuid::Parse("0123456789abcdeffedcba98765432100").has_value());

        // Derived GUIDs: the same inputs always give the same GUID, different names different ones.
        const AssetGuid body = AssetGuid::Derive(guid, "mesh/Body");
        CHECK(body == AssetGuid::Derive(guid, "mesh/Body"));
        CHECK(body != AssetGuid::Derive(guid, "mesh/Wing"));
        CHECK(body != AssetGuid::Derive(AssetGuid{1, 2}, "mesh/Body"));
        CHECK_FALSE(builtin::IsBuiltin(body));

        std::set<std::string> seen;
        for (int i = 0; i < 100; ++i)
        {
            const AssetGuid generated = AssetGuid::Generate();
            CHECK(generated.IsValid());
            CHECK_FALSE(builtin::IsBuiltin(generated));
            seen.insert(generated.ToString());
        }
        CHECK(seen.size() == 100);

        CHECK(builtin::FromLegacyName("builtin/Cube") == builtin::kCube);
        CHECK(builtin::FromLegacyName("builtin/Sphere") == builtin::kSphere);
        CHECK_FALSE(builtin::FromLegacyName("builtin/Teapot").has_value());
        CHECK(builtin::GetName(builtin::kPlane) == "Plane");
        CHECK(builtin::IsBuiltin(builtin::kCube));
    }

    TEST_CASE("Asset references are saved as GUIDs; scene files from before milestone 6 still load")
    {
        refl::TypeRegistry types;
        types.Struct<HoldsAsset>().Field("asset", &HoldsAsset::asset);
        refl::SerializeContext context;
        context.registry = &types;
        std::vector<std::string> warnings;
        context.warnings = &warnings;

        HoldsAsset holder;
        holder.asset = AssetRef(AssetGuid{0xabc, 0xdef});
        const refl::DataNode data = refl::Serialize(holder, context);
        CHECK(data.Find("asset")->Text() == "0000000000000abc0000000000000def");

        HoldsAsset loaded;
        CHECK(refl::Deserialize(loaded, data, context));
        CHECK(loaded.asset == holder.asset);

        refl::DataNode legacy = refl::DataNode::MakeMap();
        legacy.Set("asset", refl::DataNode::MakeScalar("builtin/Sphere"));
        CHECK(refl::Deserialize(loaded, legacy, context));
        CHECK(loaded.asset.guid == builtin::kSphere);
        legacy.Set("asset", refl::DataNode::MakeScalar("sample/Checker"));
        CHECK(refl::Deserialize(loaded, legacy, context));
        CHECK(loaded.asset.guid == AssetGuid::FromLegacyId("sample/Checker"));
        CHECK(loaded.asset.guid != AssetGuid::FromLegacyId("sample/Ring"));
        CHECK_FALSE(builtin::IsBuiltin(loaded.asset.guid));
        CHECK(warnings.empty());

        legacy.Set("asset", refl::DataNode::MakeScalar("not a guid"));
        refl::Deserialize(loaded, legacy, context);
        CHECK(warnings.size() == 1);

        // An unset reference is written as nothing.
        CHECK(refl::Serialize(HoldsAsset{}, context).Find("asset")->IsNull());
    }

    TEST_CASE("Artifacts survive encoding and reject foreign or truncated data")
    {
        TextureData texture;
        texture.format = PixelFormat::BC7_SRGB;
        texture.width = 8;
        texture.height = 8;
        texture.AddMip(8, 8, std::vector<u8>(4 * 16, 7));
        texture.AddMip(4, 4, std::vector<u8>(16, 9));
        const std::vector<u8> encodedTexture = Encode(texture);
        CHECK(PeekArtifactType(encodedTexture) == AssetType::Texture);
        const std::optional<TextureData> decodedTexture = DecodeTexture(encodedTexture);
        REQUIRE(decodedTexture.has_value());
        CHECK(decodedTexture->mips.size() == 2);
        CHECK(decodedTexture->mips[1].rowPitch == 16);
        CHECK(decodedTexture->MipData(1)[0] == 9);
        CHECK_FALSE(DecodeTexture({encodedTexture.data(), encodedTexture.size() - 1}).has_value());
        CHECK_FALSE(DecodeMesh(encodedTexture).has_value());

        MeshData mesh;
        mesh.vertices = {
            {{0, 0, 0}, {0, 1, 0}, {0, 0}}, {{1, 0, 0}, {0, 1, 0}, {1, 0}}, {{0, 0, 1}, {0, 1, 0}, {0, 1}}};
        mesh.indices = {0, 2, 1};
        mesh.ComputeBounds();
        CHECK(mesh.boundsMax == Vec3{1, 0, 1});
        const std::optional<MeshData> decodedMesh = DecodeMesh(Encode(mesh));
        REQUIRE(decodedMesh.has_value());
        CHECK(decodedMesh->indices == mesh.indices);
        CHECK(decodedMesh->vertices[1].position == Vec3{1, 0, 0});
        MeshData broken = mesh;
        broken.indices = {0, 1, 5};
        CHECK_FALSE(DecodeMesh(Encode(broken)).has_value()); // index out of range

        MaterialData material;
        material.baseColor = {0.1f, 0.2f, 0.3f, 0.4f};
        material.roughness = 0.9f;
        material.alphaMode = AlphaMode::Mask;
        material.baseColorTexture = AssetGuid{5, 6};
        const std::optional<MaterialData> decodedMaterial = DecodeMaterial(Encode(material));
        REQUIRE(decodedMaterial.has_value());
        CHECK(decodedMaterial->baseColor == material.baseColor);
        CHECK(decodedMaterial->alphaMode == AlphaMode::Mask);
        CHECK(decodedMaterial->baseColorTexture == material.baseColorTexture);

        ModelData model;
        model.nodes.push_back({"Root", -1, {0, 1, 0}, Quat(), Vec3::One(), {}});
        model.nodes.push_back({"Child", 0, {}, Quat(), {2, 2, 2}, {{AssetGuid{1, 1}, AssetGuid{2, 2}}}});
        const std::optional<ModelData> decodedModel = DecodeModel(Encode(model));
        REQUIRE(decodedModel.has_value());
        CHECK(decodedModel->nodes[1].name == "Child");
        CHECK(decodedModel->nodes[1].parts[0].material == AssetGuid{2, 2});
        ModelData badOrder;
        badOrder.nodes.push_back({"Orphan", 3, {}, Quat(), Vec3::One(), {}});
        CHECK_FALSE(DecodeModel(Encode(badOrder)).has_value());

        FontData font;
        font.pixelSize = 32;
        font.glyphs = {{'A', 10, {}, {}}, {'B', 11, {}, {}}};
        font.kerning = {{'A', 'B', -1.5f}};
        const std::optional<FontData> decodedFont = DecodeFont(Encode(font));
        REQUIRE(decodedFont.has_value());
        REQUIRE(decodedFont->FindGlyph('B') != nullptr);
        CHECK(decodedFont->FindGlyph('B')->advance == 11);
        CHECK(decodedFont->FindGlyph('C') == nullptr);
        CHECK(decodedFont->kerning[0].amount == -1.5f);

        AudioData audio;
        audio.codec = AudioCodec::Ogg;
        audio.channels = 2;
        audio.sampleRate = 48000;
        audio.frameCount = 96000;
        audio.encoded = {1, 2, 3};
        const std::optional<AudioData> decodedAudio = DecodeAudio(Encode(audio));
        REQUIRE(decodedAudio.has_value());
        CHECK(decodedAudio->GetDurationSeconds() == doctest::Approx(2.0));
        CHECK(decodedAudio->encoded.size() == 3);

        CHECK(PeekArtifactType(std::vector<u8>{1, 2, 3}) == AssetType::Unknown);
    }

    TEST_CASE("Block-compressed formats count rows of 4x4 blocks")
    {
        CHECK(GetRowPitch(PixelFormat::BC7, 8) == 32);
        CHECK(GetRowPitch(PixelFormat::BC1, 2) == 8); // a partial block still takes a whole one
        CHECK(GetRowCount(PixelFormat::BC4, 6) == 2);
        CHECK(GetRowPitch(PixelFormat::RGBA16F, 3) == 24);
        CHECK(GetRowCount(PixelFormat::R8, 6) == 6);
        CHECK(AssetTypeFromString(ToString(AssetType::Material)) == AssetType::Material);
    }

    TEST_CASE("Content hashes are stable and length-prefixed")
    {
        const std::vector<u8> bytes = {1, 2, 3, 4};
        CHECK(HashBytes(bytes) == HashBytes(bytes));
        CHECK(HashBytes(bytes) != HashBytes(std::vector<u8>{1, 2, 3, 5}));
        Hasher ab;
        ab.Add("ab").Add("c");
        Hasher a;
        a.Add("a").Add("bc");
        CHECK(ab.Finish() != a.Finish());
        const Hash128 hash = HashBytes(bytes);
        CHECK(Hash128::Parse(hash.ToString()) == hash);
    }
}
