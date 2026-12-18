#include "../assets/AssetTestUtils.h"

#include <aether/editor/AssetTools.h>
#include <aether/scene/Components.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <ostream>

using namespace aether;
using namespace aether::editor;
using tests::TempProject;

namespace
{

bool HasItem(const std::vector<AssetBrowserItem>& items, std::string_view name, AssetBrowserItem::Kind kind)
{
    return std::any_of(items.begin(), items.end(),
                       [&](const AssetBrowserItem& item) { return item.name == name && item.kind == kind; });
}

} // namespace

TEST_SUITE("Editor")
{
    TEST_CASE("Asset path helpers")
    {
        CHECK(ParentFolder("Models/Ship.gltf") == "Models");
        CHECK(ParentFolder("Ship.gltf") == "");
        CHECK(LastPathPart("Models/Ship.gltf") == "Ship.gltf");
        CHECK(MatchesSearch("Checker.PNG", "check"));
        CHECK(MatchesSearch("anything", ""));
        CHECK_FALSE(MatchesSearch("Checker.png", "wall"));
        CHECK(IsAssetTypeAccepted("Mesh", assets::AssetType::Mesh));
        CHECK_FALSE(IsAssetTypeAccepted("Mesh", assets::AssetType::Texture));
        CHECK(IsAssetTypeAccepted("", assets::AssetType::Font));
    }

    TEST_CASE("The Asset browser lists folders first, then files, and searches below a folder")
    {
        TempProject project;
        project.Add({"checker.png", "quad.gltf", "quad.bin"});
        project.Add({"box.fbx"}, "Models");
        std::filesystem::create_directories(project.Assets() / "Empty");

        assets::AssetDatabase database;
        REQUIRE(database.Open(project.root, tests::TestDatabaseDesc()));
        REQUIRE(database.WaitForImports());
        database.Update();

        const std::vector<AssetBrowserItem> root = ListAssets(database, "");
        REQUIRE(root.size() >= 4);
        CHECK(root[0].kind == AssetBrowserItem::Kind::Folder);
        CHECK(root[1].kind == AssetBrowserItem::Kind::Folder);
        CHECK(root[0].name == "Empty");
        CHECK(root[1].name == "Models");
        CHECK(HasItem(root, "checker.png", AssetBrowserItem::Kind::File));
        CHECK(HasItem(root, "quad.gltf", AssetBrowserItem::Kind::File));
        CHECK_FALSE(HasItem(root, "box.fbx", AssetBrowserItem::Kind::File)); // inside Models

        const auto gltf = std::find_if(root.begin(), root.end(),
                                       [](const AssetBrowserItem& item) { return item.name == "quad.gltf"; });
        REQUIRE(gltf != root.end());
        CHECK(gltf->type == assets::AssetType::Model);
        CHECK(gltf->hasSubAssets);
        const std::vector<AssetBrowserItem> inside = ListSubAssets(database, gltf->file);
        CHECK(std::any_of(inside.begin(), inside.end(),
                          [](const AssetBrowserItem& item) { return item.type == assets::AssetType::Mesh; }));

        const std::vector<AssetBrowserItem> models = ListAssets(database, "Models");
        CHECK(HasItem(models, "box.fbx", AssetBrowserItem::Kind::File));

        // Search goes into subfolders and finds sub-assets.
        const std::vector<AssetBrowserItem> found = ListAssets(database, "", "box");
        CHECK(HasItem(found, "box.fbx", AssetBrowserItem::Kind::File));
        CHECK_FALSE(HasItem(found, "checker.png", AssetBrowserItem::Kind::File));

        // Asset fields list the built-in meshes first, then the project's meshes.
        const std::vector<AssetChoice> meshes = ListAssetChoices(&database, "Mesh");
        REQUIRE(meshes.size() > 3);
        CHECK(meshes[0].guid == builtin::kCube);
        CHECK(std::all_of(meshes.begin() + 3, meshes.end(), [&](const AssetChoice& choice)
                          { return database.GetAssetType(choice.guid) == assets::AssetType::Mesh; }));
        const std::vector<AssetChoice> textures = ListAssetChoices(&database, "Texture");
        CHECK(std::none_of(textures.begin(), textures.end(),
                           [](const AssetChoice& choice) { return choice.guid == builtin::kCube; }));
        CHECK_FALSE(textures.empty());
    }

    TEST_CASE("Instantiating a model creates its node hierarchy with mesh renderers")
    {
        RegisterSceneTypes();
        assets::ModelData model;
        assets::ModelNode body;
        body.name = "Body";
        body.position = {1.0f, 2.0f, 3.0f};
        body.parts.push_back({AssetGuid{1, 2}, AssetGuid{1, 3}});
        model.nodes.push_back(body);
        assets::ModelNode wheels;
        wheels.name = "Wheels";
        wheels.parent = 0;
        wheels.parts.push_back({AssetGuid{1, 4}, {}});
        wheels.parts.push_back({AssetGuid{1, 5}, {}});
        model.nodes.push_back(wheels);

        Scene scene;
        const Entity root = InstantiateModel(scene, model, "Car");
        REQUIRE(root);
        CHECK(scene.GetEntityName(root) == "Car");
        const Entity bodyEntity = scene.FindByName("Body");
        REQUIRE(bodyEntity);
        CHECK(scene.GetParent(bodyEntity) == root);
        CHECK(scene.GetTransform(bodyEntity).position.y == doctest::Approx(2.0f));
        const MeshRenderer* bodyRenderer = scene.TryGet<MeshRenderer>(bodyEntity);
        REQUIRE(bodyRenderer);
        CHECK(bodyRenderer->mesh.guid == AssetGuid{1, 2});
        CHECK(bodyRenderer->material.guid == AssetGuid{1, 3});

        const Entity wheelsEntity = scene.FindByName("Wheels");
        REQUIRE(wheelsEntity);
        CHECK(scene.GetParent(wheelsEntity) == bodyEntity);
        CHECK(scene.TryGet<MeshRenderer>(wheelsEntity) == nullptr); // two meshes: one child each
        const Entity second = scene.FindByName("Wheels (2)");
        REQUIRE(second);
        CHECK(scene.GetParent(second) == wheelsEntity);
        CHECK(scene.TryGet<MeshRenderer>(second)->mesh.guid == AssetGuid{1, 5});

        CHECK_FALSE(InstantiateModel(scene, {}, "Empty"));
        const Entity crate = InstantiateMesh(scene, builtin::kCube, "Crate");
        CHECK(scene.TryGet<MeshRenderer>(crate)->mesh.guid == builtin::kCube);
    }
}
