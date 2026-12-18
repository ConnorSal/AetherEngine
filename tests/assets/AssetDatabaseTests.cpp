#include <aether/assets/AssetDatabase.h>
#include <aether/jobs/JobSystem.h>
#include <aether/scene/Components.h>
#include <aether/scene/SceneSerializer.h>

#include "AssetTestUtils.h"
#include <doctest/doctest.h>

#include <algorithm>
#include <filesystem>
#include <ostream>

using namespace aether;
using namespace aether::assets;
using tests::TempProject;

namespace
{

AssetGuid ReadMetaGuid(const fs::Path& meta)
{
    const std::optional<std::string> text = fs::ReadText(meta);
    REQUIRE(text.has_value());
    const usize at = text->find("guid: ");
    REQUIRE(at != std::string::npos);
    const std::optional<AssetGuid> guid = AssetGuid::Parse(text->substr(at + 6, 32));
    REQUIRE(guid.has_value());
    return *guid;
}

// Collects what the database reports as changed.
struct ChangeLog
{
    explicit ChangeLog(AssetDatabase& database)
    {
        database.AddChangeListener([this](std::span<const AssetGuid> guids)
                                   { changed.insert(changed.end(), guids.begin(), guids.end()); });
    }
    bool Has(const AssetGuid& guid) const
    {
        return std::find(changed.begin(), changed.end(), guid) != changed.end();
    }
    std::vector<AssetGuid> changed;
};

} // namespace

TEST_SUITE("Assets")
{
    TEST_CASE("A project's assets get .meta files with GUIDs and are imported into the cache")
    {
        TempProject project;
        project.Add({"checker.png", "quad.gltf", "quad.bin", "beep.wav"});
        project.Add({"box.fbx"}, "Models");
        fs::WriteText(project.Assets() / "notes.txt", "not an asset");

        AssetDatabase database;
        REQUIRE(database.Open(project.root, tests::TestDatabaseDesc()));
        REQUIRE(database.WaitForImports());
        CHECK(fs::Exists(project.root / "Library" / "AssetIndex.yaml"));
        CHECK(fs::Exists(project.root / ".gitignore"));
        CHECK(fs::Exists(project.Assets() / "checker.png.meta"));
        CHECK(fs::Exists(project.Assets() / "Models" / "box.fbx.meta"));
        CHECK_FALSE(fs::Exists(project.Assets() / "notes.txt.meta")); // no importer: not an asset
        CHECK_FALSE(fs::Exists(project.Assets() / "quad.bin.meta"));  // part of the glTF

        REQUIRE(database.GetRecords().size() == 4);
        CHECK(database.GetStats().imported == 4);
        CHECK(database.GetStats().failed == 0);
        CHECK(database.GetFolders() == std::vector<std::string>{"Models"});

        const AssetRecord* checker = database.FindByPath("checker.png");
        REQUIRE(checker != nullptr);
        CHECK(checker->guid == ReadMetaGuid(project.Assets() / "checker.png.meta"));
        CHECK(checker->type == AssetType::Texture);
        CHECK(checker->status == ImportStatus::Imported);
        CHECK(database.FindByPath("Models/box.fbx")->type == AssetType::Model);

        // The model's texture reference is the checker.png asset; its meshes are found by their GUIDs.
        const AssetRecord* quad = database.FindByPath("quad.gltf");
        REQUIRE(quad != nullptr);
        const std::optional<std::vector<u8>> materialBytes =
            database.LoadArtifact(AssetGuid::Derive(quad->guid, "material/Floor"));
        REQUIRE(materialBytes.has_value());
        CHECK(DecodeMaterial(*materialBytes)->baseColorTexture == checker->guid);
        const std::optional<AssetInfo> mesh = database.Find(AssetGuid::Derive(quad->guid, "mesh/Quad"));
        REQUIRE(mesh.has_value());
        CHECK(mesh->type == AssetType::Mesh);
        CHECK(mesh->name == "quad.gltf/mesh/Quad");
        CHECK(mesh->file == quad);
        CHECK(database.GetAssetType(mesh->guid) == AssetType::Mesh);
        CHECK(DecodeMesh(*database.LoadArtifact(mesh->guid)).has_value());
        CHECK(DecodeTexture(*database.LoadArtifact(checker->guid)).has_value());

        CHECK(database.FindAll(AssetType::Material).size() == 2); // Floor and Stone
        CHECK(database.GetDisplayName(builtin::kCube) == "Cube");
        CHECK(database.GetDisplayName(AssetGuid{}) == "None");
        CHECK(database.GetDisplayName(AssetGuid{9, 9}).starts_with("Missing"));
        CHECK(database.ToAssetPath(project.Assets() / "Models" / "box.fbx") == "Models/box.fbx");
        CHECK(database.ToAssetPath(project.root / "elsewhere.png").empty());
    }

    TEST_CASE("Reopening keeps GUIDs and imports nothing; without the index the cache answers")
    {
        TempProject project;
        project.Add({"checker.png", "quad.gltf", "quad.bin"});
        AssetGuid checkerGuid;
        {
            AssetDatabase database;
            REQUIRE(database.Open(project.root, tests::TestDatabaseDesc()));
            REQUIRE(database.WaitForImports());
            checkerGuid = database.FindByPath("checker.png")->guid;
        }
        {
            AssetDatabase database;
            REQUIRE(database.Open(project.root, tests::TestDatabaseDesc()));
            REQUIRE(database.WaitForImports());
            CHECK(database.FindByPath("checker.png")->guid == checkerGuid);
            CHECK(database.GetStats().imported == 0);
            CHECK(database.GetStats().cacheHits == 0); // the index says everything is current
            CHECK(database.LoadArtifact(checkerGuid).has_value());
        }
        std::filesystem::remove(project.root / "Library" / "AssetIndex.yaml");
        {
            AssetDatabase database;
            REQUIRE(database.Open(project.root, tests::TestDatabaseDesc()));
            REQUIRE(database.WaitForImports());
            CHECK(database.GetStats().imported == 0);
            CHECK(database.GetStats().cacheHits == 2); // content-addressed: same inputs, same entry
        }
        std::filesystem::remove_all(project.root / "Library");
        {
            AssetDatabase database;
            REQUIRE(database.Open(project.root, tests::TestDatabaseDesc()));
            REQUIRE(database.WaitForImports());
            CHECK(database.GetStats().imported == 2); // the Library is rebuilt from the sources
            CHECK(database.FindByPath("checker.png")->guid == checkerGuid);
        }
    }

    TEST_CASE("Changed files are imported again, and an earlier version comes back from the cache")
    {
        TempProject project;
        project.Add({"checker.png"});
        AssetDatabase database;
        REQUIRE(database.Open(project.root, tests::TestDatabaseDesc()));
        REQUIRE(database.WaitForImports());
        ChangeLog log(database);
        const AssetRecord* record = database.FindByPath("checker.png");
        const AssetGuid guid = record->guid;
        const u64 version = database.GetArtifactVersion(guid);
        const std::vector<u8> original = *fs::ReadBinary(project.Assets() / "checker.png");

        TempProject::Touch(project.Assets() / "checker.png",
                           *fs::ReadBinary(tests::TestAssetPath("wall_normal.png")));
        database.Refresh();
        REQUIRE(database.WaitForImports());
        CHECK(log.Has(guid));
        CHECK(database.GetArtifactVersion(guid) > version);
        CHECK(database.FindRecord(guid)->guid == guid); // same GUID after a change
        CHECK(DecodeTexture(*database.LoadArtifact(guid))->width == 4);
        CHECK(database.GetStats().imported == 2);

        TempProject::Touch(project.Assets() / "checker.png", original);
        database.Refresh();
        REQUIRE(database.WaitForImports());
        CHECK(database.GetStats().cacheHits == 1);
        CHECK(DecodeTexture(*database.LoadArtifact(guid))->width == 8);

        // Nothing changed: nothing happens.
        log.changed.clear();
        database.Refresh();
        CHECK_FALSE(database.IsImporting());
        CHECK(log.changed.empty());
    }

    TEST_CASE("Moved and renamed files keep their GUID, with or without their .meta file")
    {
        TempProject project;
        project.Add({"checker.png", "beep.wav"});
        AssetDatabase database;
        REQUIRE(database.Open(project.root, tests::TestDatabaseDesc()));
        REQUIRE(database.WaitForImports());
        const AssetGuid checker = database.FindByPath("checker.png")->guid;
        const AssetGuid beep = database.FindByPath("beep.wav")->guid;

        // Renamed outside the editor, the .meta left behind: the GUID follows the contents.
        std::filesystem::rename(project.Assets() / "checker.png", project.Assets() / "tiles.png");
        database.Refresh();
        REQUIRE(database.WaitForImports());
        CHECK(database.FindByPath("checker.png") == nullptr);
        REQUIRE(database.FindByPath("tiles.png") != nullptr);
        CHECK(database.FindByPath("tiles.png")->guid == checker);
        CHECK(ReadMetaGuid(project.Assets() / "tiles.png.meta") == checker);
        CHECK_FALSE(fs::Exists(project.Assets() / "checker.png.meta"));

        // Moved together with its .meta into a new folder.
        std::filesystem::create_directories(project.Assets() / "Sounds");
        std::filesystem::rename(project.Assets() / "beep.wav", project.Assets() / "Sounds" / "beep.wav");
        std::filesystem::rename(project.Assets() / "beep.wav.meta",
                                project.Assets() / "Sounds" / "beep.wav.meta");
        database.Refresh();
        REQUIRE(database.WaitForImports());
        REQUIRE(database.FindByPath("Sounds/beep.wav") != nullptr);
        CHECK(database.FindByPath("Sounds/beep.wav")->guid == beep);
        CHECK(database.GetRecords().size() == 2);

        // Moved by the editor.
        REQUIRE(database.Move(beep, "Audio/Beep.wav"));
        CHECK(fs::Exists(project.Assets() / "Audio" / "Beep.wav.meta"));
        CHECK(database.FindRecord(beep)->path == "Audio/Beep.wav");
        database.Refresh();
        REQUIRE(database.WaitForImports());
        CHECK(database.FindRecord(beep)->path == "Audio/Beep.wav");
        CHECK(database.GetStats().imported == 2); // a move is not a change
    }

    TEST_CASE("A copy made with its .meta gets a GUID of its own; a deleted file takes its .meta along")
    {
        TempProject project;
        project.Add({"checker.png"});
        AssetDatabase database;
        REQUIRE(database.Open(project.root, tests::TestDatabaseDesc()));
        REQUIRE(database.WaitForImports());
        ChangeLog log(database);
        const AssetGuid original = database.FindByPath("checker.png")->guid;

        std::filesystem::copy_file(project.Assets() / "checker.png", project.Assets() / "copy.png");
        std::filesystem::copy_file(project.Assets() / "checker.png.meta", project.Assets() / "copy.png.meta");
        database.Refresh();
        REQUIRE(database.WaitForImports());
        REQUIRE(database.FindByPath("copy.png") != nullptr);
        CHECK(database.FindByPath("checker.png")->guid == original);
        CHECK(database.FindByPath("copy.png")->guid != original);
        CHECK(ReadMetaGuid(project.Assets() / "copy.png.meta") == database.FindByPath("copy.png")->guid);

        std::filesystem::remove(project.Assets() / "checker.png");
        database.Refresh();
        CHECK(database.FindRecord(original) == nullptr);
        CHECK_FALSE(fs::Exists(project.Assets() / "checker.png.meta"));
        CHECK(log.Has(original));
        CHECK_FALSE(database.LoadArtifact(original).has_value());
    }

    TEST_CASE("Import settings live in the .meta file; changing them imports again")
    {
        TempProject project;
        project.Add({"checker.png"});
        AssetDatabase database;
        REQUIRE(database.Open(project.root, tests::TestDatabaseDesc()));
        REQUIRE(database.WaitForImports());
        const AssetGuid guid = database.FindByPath("checker.png")->guid;

        ReflectedObject settings = database.GetSettings(guid);
        REQUIRE(settings.As<TextureImportSettings>() != nullptr);
        CHECK(settings.As<TextureImportSettings>()->type == TextureType::Color);
        settings.As<TextureImportSettings>()->compression = TextureCompression::Uncompressed;
        settings.As<TextureImportSettings>()->generateMips = false;
        REQUIRE(database.SetSettings(guid, settings));
        REQUIRE(database.WaitForImports());
        const std::optional<TextureData> texture = DecodeTexture(*database.LoadArtifact(guid));
        REQUIRE(texture.has_value());
        CHECK(texture->format == PixelFormat::RGBA8_SRGB);
        CHECK(texture->mips.size() == 1);
        const std::string meta = *fs::ReadText(project.Assets() / "checker.png.meta");
        CHECK(meta.find("compression: Uncompressed") != std::string::npos);
        CHECK(meta.find("importer: Texture") != std::string::npos);

        // An edit of the .meta file from outside (a Git pull) is noticed too.
        std::string edited = meta;
        edited.replace(edited.find("generateMips: false"), 19, "generateMips: true");
        TempProject::Touch(project.Assets() / "checker.png.meta",
                           std::span<const u8>(reinterpret_cast<const u8*>(edited.data()), edited.size()));
        database.Refresh();
        REQUIRE(database.WaitForImports());
        CHECK(DecodeTexture(*database.LoadArtifact(guid))->mips.size() == 4);
    }

    TEST_CASE("A model is imported again when its .bin buffer changes")
    {
        TempProject project;
        project.Add({"checker.png", "quad.gltf", "quad.bin"});
        AssetDatabase database;
        REQUIRE(database.Open(project.root, tests::TestDatabaseDesc()));
        REQUIRE(database.WaitForImports());
        const AssetRecord* quad = database.FindByPath("quad.gltf");
        REQUIRE(quad->fileDependencies == std::vector<std::string>{"quad.bin"});
        const AssetGuid mesh = AssetGuid::Derive(quad->guid, "mesh/Quad");
        const u64 version = database.GetArtifactVersion(mesh);

        std::vector<u8> bin = *fs::ReadBinary(project.Assets() / "quad.bin");
        bin[0] ^= 0x40; // moves the first vertex
        TempProject::Touch(project.Assets() / "quad.bin", bin);
        database.Refresh();
        REQUIRE(database.WaitForImports());
        CHECK(database.GetArtifactVersion(mesh) > version);
    }

    TEST_CASE("A file that fails to import is reported, and keeps what it had")
    {
        TempProject project;
        project.Add({"checker.png"});
        AssetDatabase database;
        REQUIRE(database.Open(project.root, tests::TestDatabaseDesc()));
        REQUIRE(database.WaitForImports());
        const AssetGuid guid = database.FindByPath("checker.png")->guid;

        const std::string garbage = "half-written file";
        TempProject::Touch(project.Assets() / "checker.png",
                           std::span<const u8>(reinterpret_cast<const u8*>(garbage.data()), garbage.size()));
        database.Refresh();
        REQUIRE(database.WaitForImports());
        const AssetRecord* record = database.FindRecord(guid);
        CHECK(record->status == ImportStatus::Failed);
        CHECK_FALSE(record->error.empty());
        CHECK(database.GetStats().failed == 1);
        CHECK(database.LoadArtifact(guid).has_value()); // the last good import stays usable

        // Fixed: imported again.
        TempProject::Touch(project.Assets() / "checker.png",
                           *fs::ReadBinary(tests::TestAssetPath("checker.png")));
        database.Refresh();
        REQUIRE(database.WaitForImports());
        CHECK(database.FindRecord(guid)->status == ImportStatus::Imported);
    }

    TEST_CASE("The file watcher imports a changed file once it stops changing")
    {
        TempProject project;
        project.Add({"checker.png"});
        AssetDatabaseDesc desc = tests::TestDatabaseDesc();
        desc.watchFiles = true;
        desc.watchInterval = 0.5;
        AssetDatabase database;
        REQUIRE(database.Open(project.root, desc));
        REQUIRE(database.WaitForImports());
        ChangeLog log(database);

        project.Add({"beep.wav"});
        database.Update(0.1); // not time to look yet
        CHECK(database.FindByPath("beep.wav") == nullptr);
        database.Update(0.5); // seen, but it may still be being written
        CHECK(database.FindByPath("beep.wav") == nullptr);
        database.Update(0.5); // unchanged since: imported
        REQUIRE(database.WaitForImports());
        REQUIRE(database.FindByPath("beep.wav") != nullptr);
        CHECK(log.Has(database.FindByPath("beep.wav")->guid));
    }

    TEST_CASE("Reimport runs the importer even when the cache has the result")
    {
        TempProject project;
        project.Add({"checker.png"});
        AssetDatabase database;
        REQUIRE(database.Open(project.root, tests::TestDatabaseDesc()));
        REQUIRE(database.WaitForImports());
        database.ReimportAll();
        REQUIRE(database.WaitForImports());
        CHECK(database.GetStats().imported == 2);
        CHECK(database.GetStats().cacheHits == 0);
    }

    TEST_CASE("The sample project imports without errors")
    {
        // A copy, so the test never writes into the repository.
        TempProject project;
        std::filesystem::copy(fs::Path(AETHER_SAMPLE_PROJECT_DIR) / "Assets", project.Assets(),
                              std::filesystem::copy_options::recursive |
                                  std::filesystem::copy_options::overwrite_existing);
        AssetDatabase database;
        REQUIRE(database.Open(project.root, tests::TestDatabaseDesc()));
        REQUIRE(database.WaitForImports());
        CHECK(database.GetStats().failed == 0);
        CHECK(database.GetRecords().size() >= 5);
        for (const auto& record : database.GetRecords())
        {
            CAPTURE(record->path);
            CHECK(record->status == ImportStatus::Imported);
            for (const std::string& warning : record->warnings)
            {
                MESSAGE(record->path << ": " << warning);
            }
        }

        // The demo scene refers to the assets by the GUIDs in the committed .meta files.
        RegisterSceneTypes();
        Scene scene;
        const SceneLoadResult loaded = LoadSceneFromFile(scene, project.Assets() / "Scenes" / "Demo.scene");
        REQUIRE_MESSAGE(loaded.success, loaded.error);
        u32 meshes = 0;
        scene.Each<MeshRenderer>(
            [&](Entity, MeshRenderer& renderer)
            {
                ++meshes;
                CHECK((builtin::IsBuiltin(renderer.mesh.guid) ||
                       database.GetAssetType(renderer.mesh.guid) == AssetType::Mesh));
                if (renderer.material.IsSet())
                {
                    CHECK(database.GetAssetType(renderer.material.guid) == AssetType::Material);
                }
                if (renderer.baseColorTexture.IsSet())
                {
                    CHECK(database.GetAssetType(renderer.baseColorTexture.guid) == AssetType::Texture);
                }
            });
        CHECK(meshes >= 8);
    }
}
