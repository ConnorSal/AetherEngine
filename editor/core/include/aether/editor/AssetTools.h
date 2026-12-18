#pragma once

#include <aether/assets/AssetData.h>
#include <aether/assets/AssetDatabase.h>
#include <aether/scene/Scene.h>

#include <string>
#include <string_view>
#include <vector>

// What the Asset browser shows and what dropping assets into a scene does, without any UI, so it is tested
// on every platform.
namespace aether::editor
{

// Drag and drop payload for assets dragged out of the Asset browser: one AssetGuid.
inline constexpr const char* kAssetPayload = "AE_ASSET";

struct AssetBrowserItem
{
    enum class Kind : u8
    {
        Folder,
        File,     // a source file under Assets/ (its main asset)
        SubAsset, // an asset inside a file: a model's mesh or material, a font's atlas
    };
    Kind kind = Kind::File;
    std::string name; // shown under the tile
    std::string path; // folder or file path relative to Assets/ ('/' separators)
    AssetGuid guid;   // the asset (files: the main asset); zero for folders
    AssetGuid file;   // the file it comes from; zero for folders
    assets::AssetType type = assets::AssetType::Unknown;
    assets::ImportStatus status = assets::ImportStatus::Imported;
    bool hasSubAssets = false;
};

// "Models/Ship.gltf" -> "Models"; "Ship.gltf" -> "".
std::string_view ParentFolder(std::string_view assetPath);
// The last part of a path: "Models/Ship.gltf" -> "Ship.gltf".
std::string_view LastPathPart(std::string_view assetPath);
// Case-insensitive substring match (an empty pattern matches everything).
bool MatchesSearch(std::string_view text, std::string_view pattern);

// The contents of `folder` ("" is the Assets folder itself): its folders first, then its files, each sorted
// by name. With `search`, every file and sub-asset below `folder` whose name matches, instead.
std::vector<AssetBrowserItem> ListAssets(const assets::AssetDatabase& database, std::string_view folder,
                                         std::string_view search = {});
// The assets inside a file (a model's meshes and materials), sorted by name.
std::vector<AssetBrowserItem> ListSubAssets(const assets::AssetDatabase& database, const AssetGuid& file);

// Asset reference fields: every asset of `type` ("Mesh", "Texture", "Material"; empty: any), with the
// built-in meshes first, then by display name.
struct AssetChoice
{
    AssetGuid guid;
    std::string name;
};
std::vector<AssetChoice> ListAssetChoices(const assets::AssetDatabase* database, std::string_view type);
// Whether an asset of `actual` type may go into a field that asks for `wanted` ("Mesh"...; empty: any).
bool IsAssetTypeAccepted(std::string_view wanted, assets::AssetType actual);

// Creates the objects of a model under `parent`: a root object named `name`, then one object per node
// with its transform, and a MeshRenderer for each mesh (a node with several meshes gets a child object for
// each). Returns the root (null for an empty model).
Entity InstantiateModel(Scene& scene, const assets::ModelData& model, std::string_view name,
                        Entity parent = {});
// One object with a MeshRenderer that draws `mesh`.
Entity InstantiateMesh(Scene& scene, const AssetGuid& mesh, std::string_view name, Entity parent = {});

} // namespace aether::editor
