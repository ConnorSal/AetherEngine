#include <aether/editor/AssetTools.h>
#include <aether/scene/Components.h>

#include <algorithm>
#include <cctype>
#include <format>

namespace aether::editor
{
namespace
{

char Lower(char c)
{
    return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
}

bool LessByName(std::string_view a, std::string_view b)
{
    return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(),
                                        [](char x, char y) { return Lower(x) < Lower(y); });
}

bool IsInside(std::string_view path, std::string_view folder)
{
    return folder.empty() ||
           (path.size() > folder.size() && path.starts_with(folder) && path[folder.size()] == '/');
}

AssetBrowserItem FileItem(const assets::AssetRecord& record)
{
    AssetBrowserItem item;
    item.kind = AssetBrowserItem::Kind::File;
    item.name = std::string(record.GetFileName());
    item.path = record.path;
    item.guid = record.guid;
    item.file = record.guid;
    item.type = record.type;
    item.status = record.status;
    item.hasSubAssets = std::any_of(record.assets.begin(), record.assets.end(),
                                    [](const assets::SubAsset& sub) { return !sub.name.empty(); });
    return item;
}

AssetBrowserItem SubAssetItem(const assets::AssetRecord& record, const assets::SubAsset& sub)
{
    AssetBrowserItem item;
    item.kind = AssetBrowserItem::Kind::SubAsset;
    const usize slash = sub.name.find('/');
    item.name = slash == std::string::npos ? sub.name : sub.name.substr(slash + 1);
    item.path = record.path;
    item.guid = sub.guid;
    item.file = record.guid;
    item.type = sub.type;
    item.status = record.status;
    return item;
}

} // namespace

std::string_view ParentFolder(std::string_view assetPath)
{
    const usize slash = assetPath.find_last_of('/');
    return slash == std::string_view::npos ? std::string_view() : assetPath.substr(0, slash);
}

std::string_view LastPathPart(std::string_view assetPath)
{
    const usize slash = assetPath.find_last_of('/');
    return slash == std::string_view::npos ? assetPath : assetPath.substr(slash + 1);
}

bool MatchesSearch(std::string_view text, std::string_view pattern)
{
    if (pattern.empty())
    {
        return true;
    }
    const auto it = std::search(text.begin(), text.end(), pattern.begin(), pattern.end(),
                                [](char a, char b) { return Lower(a) == Lower(b); });
    return it != text.end();
}

std::vector<AssetBrowserItem> ListAssets(const assets::AssetDatabase& database, std::string_view folder,
                                         std::string_view search)
{
    std::vector<AssetBrowserItem> folders;
    std::vector<AssetBrowserItem> files;
    if (!search.empty())
    {
        for (const auto& record : database.GetRecords())
        {
            if (!IsInside(record->path, folder))
            {
                continue;
            }
            if (MatchesSearch(record->GetFileName(), search))
            {
                files.push_back(FileItem(*record));
            }
            for (const assets::SubAsset& sub : record->assets)
            {
                if (!sub.name.empty() && MatchesSearch(sub.name, search))
                {
                    files.push_back(SubAssetItem(*record, sub));
                }
            }
        }
        for (const std::string& path : database.GetFolders())
        {
            if (IsInside(path, folder) && MatchesSearch(LastPathPart(path), search))
            {
                AssetBrowserItem item;
                item.kind = AssetBrowserItem::Kind::Folder;
                item.name = std::string(LastPathPart(path));
                item.path = path;
                folders.push_back(std::move(item));
            }
        }
    }
    else
    {
        for (const std::string& path : database.GetFolders())
        {
            if (ParentFolder(path) == folder && path != folder)
            {
                AssetBrowserItem item;
                item.kind = AssetBrowserItem::Kind::Folder;
                item.name = std::string(LastPathPart(path));
                item.path = path;
                folders.push_back(std::move(item));
            }
        }
        for (const auto& record : database.GetRecords())
        {
            if (ParentFolder(record->path) == folder)
            {
                files.push_back(FileItem(*record));
            }
        }
    }
    const auto byName = [](const AssetBrowserItem& a, const AssetBrowserItem& b)
    { return LessByName(a.name, b.name); };
    std::stable_sort(folders.begin(), folders.end(), byName);
    std::stable_sort(files.begin(), files.end(), byName);
    folders.insert(folders.end(), std::make_move_iterator(files.begin()),
                   std::make_move_iterator(files.end()));
    return folders;
}

std::vector<AssetBrowserItem> ListSubAssets(const assets::AssetDatabase& database, const AssetGuid& file)
{
    std::vector<AssetBrowserItem> items;
    if (const assets::AssetRecord* record = database.FindRecord(file))
    {
        for (const assets::SubAsset& sub : record->assets)
        {
            if (!sub.name.empty())
            {
                items.push_back(SubAssetItem(*record, sub));
            }
        }
    }
    std::stable_sort(items.begin(), items.end(), [](const AssetBrowserItem& a, const AssetBrowserItem& b)
                     { return a.type != b.type ? a.type < b.type : LessByName(a.name, b.name); });
    return items;
}

bool IsAssetTypeAccepted(std::string_view wanted, assets::AssetType actual)
{
    if (wanted.empty())
    {
        return actual != assets::AssetType::Unknown;
    }
    return assets::ToString(actual) == wanted;
}

std::vector<AssetChoice> ListAssetChoices(const assets::AssetDatabase* database, std::string_view type)
{
    std::vector<AssetChoice> choices;
    if (type.empty() || type == "Mesh")
    {
        for (const AssetGuid& guid : {builtin::kCube, builtin::kPlane, builtin::kSphere})
        {
            choices.push_back({guid, std::string(builtin::GetName(guid))});
        }
    }
    if (!database)
    {
        return choices;
    }
    std::vector<AssetChoice> found;
    for (const auto& record : database->GetRecords())
    {
        for (const assets::SubAsset& sub : record->assets)
        {
            if (IsAssetTypeAccepted(type, sub.type))
            {
                found.push_back({sub.guid, database->GetDisplayName(sub.guid)});
            }
        }
    }
    std::stable_sort(found.begin(), found.end(),
                     [](const AssetChoice& a, const AssetChoice& b) { return LessByName(a.name, b.name); });
    choices.insert(choices.end(), found.begin(), found.end());
    return choices;
}

Entity InstantiateModel(Scene& scene, const assets::ModelData& model, std::string_view name, Entity parent)
{
    if (model.nodes.empty())
    {
        return {};
    }
    const Entity root = scene.CreateEntity(name, parent);
    std::vector<Entity> created(model.nodes.size());
    for (usize i = 0; i < model.nodes.size(); ++i)
    {
        const assets::ModelNode& node = model.nodes[i];
        const bool validParent = node.parent >= 0 && static_cast<usize>(node.parent) < i;
        const Entity nodeParent = validParent ? created[static_cast<usize>(node.parent)] : root;
        const Entity entity =
            scene.CreateEntity(node.name.empty() ? std::string("Node") : node.name, nodeParent);
        created[i] = entity;
        Transform& transform = scene.GetTransform(entity);
        transform.position = node.position;
        transform.rotation = node.rotation;
        transform.scale = node.scale;

        const auto addRenderer = [&](Entity target, const assets::ModelPart& part)
        {
            MeshRenderer& renderer = scene.Add<MeshRenderer>(target);
            renderer.mesh = AssetRef(part.mesh);
            renderer.material = AssetRef(part.material);
            renderer.baseColor = {1.0f, 1.0f, 1.0f, 1.0f};
        };
        if (node.parts.size() == 1)
        {
            addRenderer(entity, node.parts[0]);
        }
        else
        {
            for (usize p = 0; p < node.parts.size(); ++p)
            {
                const Entity child =
                    scene.CreateEntity(std::format("{} ({})", scene.GetEntityName(entity), p + 1), entity);
                addRenderer(child, node.parts[p]);
            }
        }
    }
    return root;
}

Entity InstantiateMesh(Scene& scene, const AssetGuid& mesh, std::string_view name, Entity parent)
{
    const Entity entity = scene.CreateEntity(name, parent);
    MeshRenderer& renderer = scene.Add<MeshRenderer>(entity);
    renderer.mesh = AssetRef(mesh);
    renderer.baseColor = {0.8f, 0.8f, 0.8f, 1.0f};
    return entity;
}

} // namespace aether::editor
