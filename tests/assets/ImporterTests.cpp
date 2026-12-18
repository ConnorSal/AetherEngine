#include "AssetTestUtils.h"

#include <aether/assets/Importer.h>
#include <aether/jobs/JobSystem.h>

#include <doctest/doctest.h>

#include <ostream>

using namespace aether;
using namespace aether::assets;

namespace
{

constexpr AssetGuid kFileGuid{0x1111222233334444ull, 0x5555666677778888ull};
constexpr AssetGuid kCheckerGuid{0xaaaa, 0xbbbb};

struct ImportRun
{
    bool ok = false;
    std::string error;
    std::vector<std::string> warnings;
    std::vector<ImportedAsset> assets;
    ImportDependencies dependencies;

    const ImportedAsset* Find(std::string_view name) const
    {
        for (const ImportedAsset& asset : assets)
        {
            if (asset.name == name)
            {
                return &asset;
            }
        }
        return nullptr;
    }
    const ImportedAsset* FindType(AssetType type) const
    {
        for (const ImportedAsset& asset : assets)
        {
            if (asset.type == type)
            {
                return &asset;
            }
        }
        return nullptr;
    }
};

const ImporterRegistry& Importers()
{
    static const std::unique_ptr<ImporterRegistry> registry = ImporterRegistry::CreateDefault();
    return *registry;
}

// Imports a file from tests/data/assets (or anywhere) the way the asset database does, with the default
// settings for its name unless `adjust` changes them.
template<typename Adjust = std::nullptr_t>
ImportRun Import(const fs::Path& path, Adjust adjust = nullptr)
{
    ImportRun run;
    const std::string name = path.filename().string();
    const IAssetImporter* importer = Importers().FindByExtension(path.extension().string());
    REQUIRE(importer != nullptr);
    const std::optional<std::vector<u8>> source = fs::ReadBinary(path);
    REQUIRE(source.has_value());
    ReflectedObject settings(importer->GetSettingsType());
    if (settings)
    {
        importer->InitSettings(settings.Get(), name);
    }
    if constexpr (!std::is_same_v<Adjust, std::nullptr_t>)
    {
        adjust(settings);
    }
    run.dependencies = importer->GetDependencies(*source, path);
    const auto resolve = [](std::string_view relative) -> AssetGuid
    { return relative == "checker.png" ? kCheckerGuid : AssetGuid{}; };
    ImportContext context(kFileGuid, name, path, *source, settings.Get(), resolve, &jobs::JobSystem::Default());
    run.ok = importer->Import(context) && context.GetError().empty();
    run.error = context.GetError();
    run.warnings = context.GetWarnings();
    run.assets = std::move(context.GetResults());
    return run;
}

TextureData MainTexture(const ImportRun& run)
{
    REQUIRE(run.ok);
    const ImportedAsset* main = run.Find("");
    REQUIRE(main != nullptr);
    CHECK(main->guid == kFileGuid);
    std::optional<TextureData> texture = DecodeTexture(main->data);
    REQUIRE(texture.has_value());
    return *texture;
}

} // namespace

TEST_SUITE("Assets")
{
    TEST_CASE("Every source format has an importer")
    {
        for (const std::string_view extension : {"png", "jpg", "tga", "hdr", "gltf", "glb", "fbx", "ttf", "otf",
                                                 "wav", "ogg", "mp3", "scene"})
        {
            CAPTURE(extension);
            CHECK(Importers().FindByExtension(extension) != nullptr);
        }
        CHECK(Importers().FindByExtension(".PNG") == Importers().FindByName("Texture"));
        CHECK(Importers().FindByExtension("txt") == nullptr);
    }

    TEST_CASE("Textures: mip chains and the format for each texture type")
    {
        const ImportRun uncompressed = Import(tests::TestAssetPath("checker.png"),
                                              [](ReflectedObject& settings)
                                              { settings.As<TextureImportSettings>()->compression = TextureCompression::Uncompressed; });
        TextureData texture = MainTexture(uncompressed);
        CHECK(texture.format == PixelFormat::RGBA8_SRGB);
        REQUIRE(texture.mips.size() == 4); // 8, 4, 2, 1
        CHECK(texture.mips[3].width == 1);
        // The top-left pixel is red, the one at (4, 0) blue.
        CHECK(texture.MipData(0)[0] == 255);
        CHECK(texture.MipData(0)[2] == 0);
        CHECK(texture.MipData(0)[4 * 4 + 2] == 255);

        const ImportRun compressed = Import(tests::TestAssetPath("checker.png"));
        texture = MainTexture(compressed);
#if defined(_WIN32)
        CHECK(texture.format == PixelFormat::BC7_SRGB);
        REQUIRE(texture.mips.size() == 4);
        CHECK(texture.mips[0].size == 4 * 16); // 2x2 blocks of 16 bytes
        CHECK(texture.mips[3].size == 16);     // a 1x1 level still takes a whole block
        CHECK(compressed.warnings.empty());
#else
        CHECK(texture.format == PixelFormat::RGBA8_SRGB); // no block compressor in this build
        CHECK(compressed.warnings.size() == 1);
#endif

        const ImportRun noMips = Import(tests::TestAssetPath("checker.png"),
                                        [](ReflectedObject& settings)
                                        { settings.As<TextureImportSettings>()->generateMips = false; });
        CHECK(MainTexture(noMips).mips.size() == 1);

        // Names pick the type: "wall_normal.png" is a normal map, ".hdr" files are HDR.
        TextureData normal = MainTexture(Import(tests::TestAssetPath("wall_normal.png")));
        TextureData sky = MainTexture(Import(tests::TestAssetPath("sky.hdr")));
#if defined(_WIN32)
        CHECK(normal.format == PixelFormat::BC5);
        CHECK(sky.format == PixelFormat::BC6H_UF16);
#else
        CHECK(normal.format == PixelFormat::RGBA8);
        CHECK(sky.format == PixelFormat::RGBA16F);
        CHECK(sky.width == 8);
        CHECK(sky.height == 4);
#endif

        const ImportRun single = Import(tests::TestAssetPath("checker.png"),
                                        [](ReflectedObject& settings)
                                        {
                                            auto* texture = settings.As<TextureImportSettings>();
                                            texture->type = TextureType::SingleChannel;
                                            texture->compression = TextureCompression::Uncompressed;
                                        });
        CHECK(MainTexture(single).format == PixelFormat::R8);
        CHECK(MainTexture(single).mips[0].size == 64);

        const ImportRun capped = Import(tests::TestAssetPath("checker.png"),
                                        [](ReflectedObject& settings)
                                        { settings.As<TextureImportSettings>()->maxSize = 4; });
        CHECK(MainTexture(capped).width == 4);
    }

    TEST_CASE("Textures whose size is not a multiple of 4 are scaled up for block compression")
    {
        const ImportRun run = Import(tests::TestAssetPath("odd_size.png"));
        const TextureData texture = MainTexture(run);
#if defined(_WIN32)
        CHECK(texture.width == 8);
        CHECK(texture.height == 4);
        CHECK(texture.format == PixelFormat::BC7_SRGB);
        CHECK(run.warnings.size() == 1);
#else
        CHECK(texture.width == 5);
        CHECK(texture.height == 3);
#endif
    }

    TEST_CASE("A broken image fails with a reason")
    {
        tests::TempProject project;
        const fs::Path path = project.Assets() / "broken.png";
        REQUIRE(fs::WriteText(path, "this is not a PNG"));
        const ImportRun run = Import(path);
        CHECK_FALSE(run.ok);
        CHECK(run.error.find("decode") != std::string::npos);
    }

    TEST_CASE("glTF: meshes, materials, external textures and the node hierarchy")
    {
        const ImportRun run = Import(tests::TestAssetPath("quad.gltf"));
        REQUIRE(run.ok);
        CHECK(run.dependencies.files == std::vector<std::string>{"quad.bin"});
        CHECK(run.dependencies.assets == std::vector<std::string>{"checker.png"});

        const ImportedAsset* meshAsset = run.Find("mesh/Quad");
        REQUIRE(meshAsset != nullptr);
        CHECK(meshAsset->guid == AssetGuid::Derive(kFileGuid, "mesh/Quad"));
        const std::optional<MeshData> mesh = DecodeMesh(meshAsset->data);
        REQUIRE(mesh.has_value());
        CHECK(mesh->vertices.size() == 4);
        CHECK(mesh->indices.size() == 6);
        CHECK(mesh->boundsMin == Vec3{-1, 0, -1});
        CHECK(mesh->boundsMax == Vec3{1, 0, 1});
        CHECK(mesh->vertices[2].uv == Vec2{1, 1});
        CHECK(mesh->vertices[0].normal == Vec3{0, 1, 0});

        const ImportedAsset* materialAsset = run.Find("material/Floor");
        REQUIRE(materialAsset != nullptr);
        const std::optional<MaterialData> material = DecodeMaterial(materialAsset->data);
        REQUIRE(material.has_value());
        CHECK(material->baseColor.y == doctest::Approx(0.6f));
        CHECK(material->metallic == doctest::Approx(0.25f));
        CHECK(material->roughness == doctest::Approx(0.75f));
        CHECK(material->baseColorTexture == kCheckerGuid); // the checker.png asset, resolved by path

        const std::optional<ModelData> model = DecodeModel(run.Find("")->data);
        REQUIRE(model.has_value());
        REQUIRE(model->nodes.size() == 2);
        CHECK(model->nodes[0].name == "Root");
        CHECK(model->nodes[0].position == Vec3{0, 1, 0});
        CHECK(model->nodes[1].parent == 0);
        CHECK(model->nodes[1].scale == Vec3{2, 2, 2});
        REQUIRE(model->nodes[1].parts.size() == 1);
        CHECK(model->nodes[1].parts[0].mesh == meshAsset->guid);
        CHECK(model->nodes[1].parts[0].material == materialAsset->guid);

        // The scale setting scales positions and translations.
        const ImportRun scaled = Import(tests::TestAssetPath("quad.gltf"), [](ReflectedObject& settings)
                                        { settings.As<ModelImportSettings>()->scale = 0.5f; });
        CHECK(DecodeMesh(scaled.Find("mesh/Quad")->data)->boundsMax == Vec3{0.5f, 0, 0.5f});
        CHECK(DecodeModel(scaled.Find("")->data)->nodes[0].position == Vec3{0, 0.5f, 0});
    }

    TEST_CASE("GLB: embedded textures become assets of the model; missing normals are generated")
    {
        const ImportRun run = Import(tests::TestAssetPath("triangle.glb"));
        REQUIRE(run.ok);
        CHECK(run.dependencies.files.empty());
        const ImportedAsset* texture = run.Find("texture/Yellow");
        REQUIRE(texture != nullptr);
        CHECK(texture->type == AssetType::Texture);
        const std::optional<TextureData> pixels = DecodeTexture(texture->data);
        REQUIRE(pixels.has_value());
        CHECK(pixels->width == 4);

        const std::optional<MaterialData> material = DecodeMaterial(run.Find("material/Painted")->data);
        REQUIRE(material.has_value());
        CHECK(material->baseColorTexture == texture->guid);

        const std::optional<MeshData> mesh = DecodeMesh(run.Find("mesh/Tri")->data);
        REQUIRE(mesh.has_value());
        CHECK(mesh->indices == std::vector<u32>{0, 1, 2});
        CHECK(mesh->vertices[0].normal.z == doctest::Approx(1.0f)); // counter-clockwise in XY faces +Z
    }

    TEST_CASE("FBX: converted to metres and +Y up, with materials and texture references")
    {
        const ImportRun run = Import(tests::TestAssetPath("box.fbx"));
        INFO(run.error);
        REQUIRE(run.ok);
        CHECK(run.dependencies.assets == std::vector<std::string>{"checker.png"});

        const ImportedAsset* meshAsset = run.FindType(AssetType::Mesh);
        REQUIRE(meshAsset != nullptr);
        CHECK(meshAsset->name == "mesh/Box");
        const std::optional<MeshData> mesh = DecodeMesh(meshAsset->data);
        REQUIRE(mesh.has_value());
        CHECK(mesh->indices.size() == 36);
        CHECK(mesh->vertices.size() == 24); // 4 corners per face: normals differ between faces
        CHECK(mesh->boundsMax.x == doctest::Approx(0.5f));
        CHECK(mesh->boundsMin.y == doctest::Approx(-0.5f));

        const ImportedAsset* materialAsset = run.Find("material/Stone");
        REQUIRE(materialAsset != nullptr);
        const std::optional<MaterialData> material = DecodeMaterial(materialAsset->data);
        REQUIRE(material.has_value());
        CHECK(material->baseColor.x == doctest::Approx(0.5f));
        CHECK(material->baseColor.z == doctest::Approx(0.3f));
        CHECK(material->baseColorTexture == kCheckerGuid);

        const std::optional<ModelData> model = DecodeModel(run.Find("")->data);
        REQUIRE(model.has_value());
        REQUIRE(model->nodes.size() == 1);
        CHECK(model->nodes[0].name == "Box");
        CHECK(model->nodes[0].position.y == doctest::Approx(1.0f)); // 100 cm
        REQUIRE(model->nodes[0].parts.size() == 1);
        CHECK(model->nodes[0].parts[0].material == materialAsset->guid);
    }

    TEST_CASE("Audio: WAV, OGG Vorbis and MP3 are checked and kept encoded")
    {
        const ImportRun wav = Import(tests::TestAssetPath("beep.wav"));
        REQUIRE(wav.ok);
        std::optional<AudioData> audio = DecodeAudio(wav.Find("")->data);
        REQUIRE(audio.has_value());
        CHECK(audio->codec == AudioCodec::Wav);
        CHECK(audio->channels == 1);
        CHECK(audio->sampleRate == 22050);
        CHECK(audio->GetDurationSeconds() == doctest::Approx(0.25).epsilon(0.02));
        CHECK(audio->encoded.size() == fs::FileSize(tests::TestAssetPath("beep.wav")));

        const ImportRun ogg = Import(tests::TestAssetPath("tone.ogg"), [](ReflectedObject& settings)
                                     { settings.As<AudioImportSettings>()->streaming = true; });
        REQUIRE(ogg.ok);
        audio = DecodeAudio(ogg.Find("")->data);
        REQUIRE(audio.has_value());
        CHECK(audio->codec == AudioCodec::Ogg);
        CHECK(audio->channels == 2);
        CHECK(audio->sampleRate == 44100);
        CHECK(audio->streaming);
        CHECK(audio->GetDurationSeconds() == doctest::Approx(0.5).epsilon(0.05));

        const ImportRun mp3 = Import(tests::TestAssetPath("tone.mp3"));
        REQUIRE(mp3.ok);
        audio = DecodeAudio(mp3.Find("")->data);
        REQUIRE(audio.has_value());
        CHECK(audio->codec == AudioCodec::Mp3);
        CHECK(audio->channels == 1);
        CHECK(audio->GetDurationSeconds() == doctest::Approx(0.5).epsilon(0.15));

        tests::TempProject project;
        const fs::Path noise = project.Assets() / "noise.wav";
        fs::WriteText(noise, "RIFF? no");
        CHECK_FALSE(Import(noise).ok);
    }

    TEST_CASE("Fonts become a signed distance field atlas and glyph metrics")
    {
        const fs::Path font = fs::Path(AETHER_SAMPLE_PROJECT_DIR) / "Assets" / "Fonts" / "Roboto-Medium.ttf";
        const ImportRun run = Import(font, [](ReflectedObject& settings)
                                     {
                                         auto* fontSettings = settings.As<FontImportSettings>();
                                         fontSettings->characters = FontCharacters::Custom;
                                         fontSettings->customCharacters = "é€";
                                         fontSettings->pixelSize = 32.0f;
                                     });
        INFO(run.error);
        REQUIRE(run.ok);
        const std::optional<FontData> data = DecodeFont(run.Find("")->data);
        REQUIRE(data.has_value());
        CHECK(data->pixelSize == 32.0f);
        CHECK(data->ascent > 0.0f);
        CHECK(data->descent < 0.0f);
        CHECK(data->glyphs.size() == 95 + 2); // ASCII plus the two custom characters
        const FontGlyph* a = data->FindGlyph('A');
        REQUIRE(a != nullptr);
        CHECK(a->advance > 10.0f);
        CHECK(a->plane.w > a->plane.y); // top above bottom
        CHECK(a->uv.z > a->uv.x);
        CHECK(data->FindGlyph(0x20AC) != nullptr); // €
        CHECK_FALSE(data->kerning.empty());

        const ImportedAsset* atlas = run.Find("atlas");
        REQUIRE(atlas != nullptr);
        CHECK(data->atlas == atlas->guid);
        const std::optional<TextureData> texture = DecodeTexture(atlas->data);
        REQUIRE(texture.has_value());
        CHECK(texture->format == PixelFormat::R8);
        CHECK(texture->mips.size() == 1);
        // Inside the 'A' glyph's box there are pixels inside the outline (above 128) and outside it.
        u8 lowest = 255;
        u8 highest = 0;
        const u32 x0 = static_cast<u32>(a->uv.x * texture->width);
        const u32 x1 = static_cast<u32>(a->uv.z * texture->width);
        const u32 y0 = static_cast<u32>(a->uv.y * texture->height);
        const u32 y1 = static_cast<u32>(a->uv.w * texture->height);
        for (u32 y = y0; y < y1; ++y)
        {
            for (u32 x = x0; x < x1; ++x)
            {
                const u8 value = texture->MipData(0)[y * texture->width + x];
                lowest = std::min(lowest, value);
                highest = std::max(highest, value);
            }
        }
        CHECK(lowest < 64);
        CHECK(highest > 160);
    }
}
