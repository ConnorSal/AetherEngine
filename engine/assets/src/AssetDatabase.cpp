#include <aether/assets/AssetDatabase.h>
#include <aether/core/Log.h>
#include <aether/jobs/JobSystem.h>
#include <aether/reflection/Serialize.h>
#include <aether/reflection/Yaml.h>

#include "Binary.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <format>
#include <thread>
#include <unordered_set>

namespace aether::assets
{
namespace
{

constexpr std::string_view kLog = "Assets";
constexpr u32 kCacheMagic = 0x43494541u; // "AEIC"
constexpr u16 kCacheVersion = 1;
constexpr u32 kIndexVersion = 1;
// Part of every cache key: bump it to invalidate every cache entry at once.
constexpr std::string_view kKeySalt = "AetherImport/1";

namespace stdfs = std::filesystem;
using detail::BinaryReader;
using detail::BinaryWriter;

std::string ToUtf8(const fs::Path& path)
{
    const std::u8string text = path.generic_u8string();
    return std::string(text.begin(), text.end());
}

fs::Path FromUtf8(std::string_view text)
{
    return fs::Path(std::u8string(text.begin(), text.end()));
}

struct FileStamp
{
    u64 size = 0;
    i64 time = 0;
    bool exists = false;
};

FileStamp Stamp(const fs::Path& path)
{
    std::error_code error;
    FileStamp stamp;
    const auto size = stdfs::file_size(path, error);
    if (error)
    {
        return stamp;
    }
    const auto time = stdfs::last_write_time(path, error);
    if (error)
    {
        return stamp;
    }
    stamp.size = static_cast<u64>(size);
    stamp.time = static_cast<i64>(time.time_since_epoch().count());
    stamp.exists = true;
    return stamp;
}

// The folder part of an asset path, with a trailing '/', or empty.
std::string FolderOf(std::string_view assetPath)
{
    const usize slash = assetPath.find_last_of('/');
    return slash == std::string_view::npos ? std::string() : std::string(assetPath.substr(0, slash + 1));
}

// "Models/../Textures/a.png" -> "Textures/a.png". Empty when the path leaves the Assets folder.
std::string NormalizeAssetPath(std::string_view path)
{
    std::vector<std::string> parts;
    std::string part;
    const auto flush = [&]
    {
        if (part.empty() || part == ".")
        {
        }
        else if (part == "..")
        {
            if (parts.empty())
            {
                parts.push_back("..");
            }
            else
            {
                parts.pop_back();
            }
        }
        else
        {
            parts.push_back(part);
        }
        part.clear();
    };
    for (const char c : path)
    {
        if (c == '/' || c == '\\')
        {
            flush();
        }
        else
        {
            part += c;
        }
    }
    flush();
    std::string result;
    for (const std::string& p : parts)
    {
        if (p == "..")
        {
            return {};
        }
        result += result.empty() ? "" : "/";
        result += p;
    }
    return result;
}

struct MetaFile
{
    AssetGuid guid;
    std::string importer;
    refl::DataNode settings;
};

std::optional<MetaFile> ReadMeta(const fs::Path& path)
{
    const std::optional<std::string> text = fs::ReadText(path);
    if (!text)
    {
        return std::nullopt;
    }
    refl::YamlError error;
    const std::optional<refl::DataNode> root = refl::ParseYaml(*text, &error);
    if (!root)
    {
        AE_LOG_WARN(kLog, "{}:{}: {}", ToUtf8(path), error.line, error.message);
        return std::nullopt;
    }
    MetaFile meta;
    const refl::DataNode* guid = root->Find("guid");
    const std::optional<AssetGuid> parsed = guid ? AssetGuid::Parse(guid->Text()) : std::nullopt;
    if (!parsed || builtin::IsBuiltin(*parsed))
    {
        AE_LOG_WARN(kLog, "{}: no valid 'guid'", ToUtf8(path));
        return std::nullopt;
    }
    meta.guid = *parsed;
    if (const refl::DataNode* importer = root->Find("importer"))
    {
        meta.importer = importer->Text();
    }
    if (const refl::DataNode* settings = root->Find("settings"))
    {
        meta.settings = *settings;
    }
    return meta;
}

bool WriteMeta(const fs::Path& path, const MetaFile& meta)
{
    refl::DataNode root = refl::DataNode::MakeMap();
    root.Set("guid", refl::DataNode::MakeScalar(meta.guid.ToString()));
    root.Set("importer", refl::DataNode::MakeScalar(meta.importer));
    if (meta.settings.IsMap() && !meta.settings.Empty())
    {
        root.Set("settings", meta.settings);
    }
    return fs::WriteText(
        path, refl::WriteYaml(root, "AetherEngine asset settings. Keep this file next to its asset, and "
                                    "in version control:\nthe GUID is how scenes refer to the asset."));
}

ReflectedObject SettingsFrom(const IAssetImporter& importer, const refl::DataNode& data,
                             std::string_view assetPath)
{
    ReflectedObject settings(importer.GetSettingsType());
    if (settings)
    {
        if (data.IsMap())
        {
            std::vector<std::string> warnings;
            refl::SerializeContext context;
            context.warnings = &warnings;
            refl::DeserializeObject(*settings.GetType(), settings.Get(), data, context);
            for (const std::string& warning : warnings)
            {
                AE_LOG_WARN(kLog, "{}.meta: {}", assetPath, warning);
            }
        }
        else
        {
            importer.InitSettings(settings.Get(), assetPath);
        }
    }
    return settings;
}

refl::DataNode SettingsToData(const ReflectedObject& settings)
{
    return settings ? refl::SerializeObject(*settings.GetType(), settings.Get()) : refl::DataNode::MakeMap();
}

} // namespace

// A cache entry: every artifact of one import, plus the import's warnings.
struct AssetDatabase::CacheEntry
{
    struct Item
    {
        std::string name;
        AssetType type = AssetType::Unknown;
        AssetGuid guid;
        std::vector<u8> data;
    };
    std::vector<Item> items;
    std::vector<std::string> warnings;

    std::vector<u8> Encode() const
    {
        BinaryWriter writer;
        writer.Write(kCacheMagic);
        writer.Write(kCacheVersion);
        writer.Write(static_cast<u64>(items.size()));
        for (const Item& item : items)
        {
            writer.WriteString(item.name);
            writer.Write(static_cast<u8>(item.type));
            writer.WriteGuid(item.guid);
            writer.WriteBytes(item.data);
        }
        writer.Write(static_cast<u64>(warnings.size()));
        for (const std::string& warning : warnings)
        {
            writer.WriteString(warning);
        }
        return std::move(writer.Bytes());
    }

    static std::optional<CacheEntry> Decode(std::span<const u8> bytes)
    {
        BinaryReader reader(bytes);
        if (reader.Read<u32>() != kCacheMagic || reader.Read<u16>() != kCacheVersion)
        {
            return std::nullopt;
        }
        CacheEntry entry;
        const u64 count = reader.ReadCount(33);
        for (u64 i = 0; i < count && reader.Ok(); ++i)
        {
            Item item;
            item.name = reader.ReadString();
            item.type = static_cast<AssetType>(reader.Read<u8>());
            item.guid = reader.ReadGuid();
            const std::span<const u8> data = reader.ReadBytes();
            item.data.assign(data.begin(), data.end());
            entry.items.push_back(std::move(item));
        }
        const u64 warningCount = reader.ReadCount(8);
        for (u64 i = 0; i < warningCount && reader.Ok(); ++i)
        {
            entry.warnings.push_back(reader.ReadString());
        }
        if (!reader.Ok() || !reader.AtEnd())
        {
            return std::nullopt;
        }
        return entry;
    }
};

// What an import job hands back to the main thread.
struct AssetDatabase::ImportResult
{
    AssetGuid guid;
    u32 generation = 0;
    bool ok = false;
    bool cacheHit = false;
    std::string error;
    std::vector<std::string> warnings;
    std::vector<SubAsset> assets;
    Hash128 cacheKey;
    Hash128 sourceHash;
    FileStamp source;
    std::vector<std::string> fileDependencies;
    std::vector<i64> fileDependencyTimes;
    f64 seconds = 0.0;
};

std::string_view AssetRecord::GetFileName() const
{
    const usize slash = path.find_last_of('/');
    return slash == std::string::npos ? std::string_view(path) : std::string_view(path).substr(slash + 1);
}

AssetDatabase::AssetDatabase() = default;

AssetDatabase::~AssetDatabase()
{
    Close();
}

bool AssetDatabase::Open(const fs::Path& projectRoot, const AssetDatabaseDesc& desc)
{
    Close();
    RegisterImportSettingsTypes();
    std::error_code error;
    const fs::Path root = stdfs::absolute(projectRoot, error).lexically_normal();
    m_desc = desc;
    m_jobs = desc.jobs ? desc.jobs : &jobs::JobSystem::Default();
    if (!desc.importers)
    {
        m_ownedImporters = ImporterRegistry::CreateDefault();
    }
    m_importers = desc.importers ? desc.importers : m_ownedImporters.get();

    m_assetsFolder = root / "Assets";
    m_libraryFolder = root / "Library";
    if (!fs::CreateDirectories(m_assetsFolder) || !fs::CreateDirectories(m_libraryFolder / "ImportCache"))
    {
        AE_LOG_ERROR(kLog, "Could not create the project folders in '{}'", ToUtf8(root));
        return false;
    }
    m_root = root;
    // The Library folder is generated: keep it out of Git.
    const fs::Path gitignore = m_root / ".gitignore";
    if (!fs::Exists(gitignore))
    {
        fs::WriteText(gitignore,
                      "# Generated by AetherEngine: the import cache. Safe to delete.\nLibrary/\n");
    }

    LoadIndex();
    Refresh();
    AE_LOG_INFO(kLog, "Project '{}': {} assets{}", ToUtf8(m_root), m_records.size(),
                IsImporting() ? std::format(", importing {}", GetPendingImportCount()) : std::string());
    return true;
}

void AssetDatabase::Close()
{
    if (m_root.empty())
    {
        return;
    }
    // Let running imports finish: they write into the cache folder.
    while (!m_running.empty())
    {
        {
            std::lock_guard lock(m_resultsMutex);
            for (const auto& result : m_results)
            {
                m_running.erase(result->guid);
            }
            m_results.clear();
        }
        if (!m_running.empty())
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    }
    if (m_indexDirty)
    {
        SaveIndex();
    }
    m_records.clear();
    m_byGuid.clear();
    m_byPath.clear();
    m_subAssets.clear();
    m_folders.clear();
    m_rerun.clear();
    m_unsettled.clear();
    m_pathSnapshot.reset();
    {
        std::lock_guard lock(m_entryMutex);
        m_lastEntry.reset();
        m_lastEntryKey = {};
    }
    m_root.clear();
    m_assetsFolder.clear();
    m_libraryFolder.clear();
    m_ownedImporters.reset();
    m_importers = nullptr;
    m_stats = {};
}

fs::Path AssetDatabase::GetAbsolutePath(std::string_view assetPath) const
{
    return m_assetsFolder / FromUtf8(assetPath);
}

std::string AssetDatabase::ToAssetPath(const fs::Path& absolutePath) const
{
    std::error_code error;
    const fs::Path relative = stdfs::relative(stdfs::absolute(absolutePath, error), m_assetsFolder, error);
    if (error || relative.empty())
    {
        return {};
    }
    const std::string text = ToUtf8(relative);
    return text.starts_with("..") ? std::string() : text;
}

fs::Path AssetDatabase::GetCachePath(const Hash128& key) const
{
    const std::string name = key.ToString();
    return m_libraryFolder / "ImportCache" / name.substr(0, 2) / (name + ".bin");
}

// Index
// ---------------------------------------------------------------------------------------------------------

void AssetDatabase::LoadIndex()
{
    const fs::Path indexPath = m_libraryFolder / "AssetIndex.yaml";
    const std::optional<std::string> text = fs::Exists(indexPath) ? fs::ReadText(indexPath) : std::nullopt;
    if (!text)
    {
        return;
    }
    const std::optional<refl::DataNode> root = refl::ParseYaml(*text);
    const refl::DataNode* version = root ? root->Find("version") : nullptr;
    const refl::DataNode* assets = root ? root->Find("assets") : nullptr;
    if (!version || version->AsInt() != kIndexVersion || !assets || !assets->IsSequence())
    {
        return; // an index from another version: everything is looked at again (the cache still helps)
    }
    const auto text_ = [](const refl::DataNode& node, std::string_view key) -> std::string
    {
        const refl::DataNode* value = node.Find(key);
        return value ? value->Text() : std::string();
    };
    const auto number = [](const refl::DataNode& node, std::string_view key) -> i64
    {
        const refl::DataNode* value = node.Find(key);
        return value ? value->AsInt().value_or(0) : 0;
    };
    for (usize i = 0; i < assets->Size(); ++i)
    {
        const refl::DataNode& node = assets->At(i);
        auto record = std::make_unique<AssetRecord>();
        const std::optional<AssetGuid> guid = AssetGuid::Parse(text_(node, "guid"));
        if (!guid)
        {
            continue;
        }
        record->guid = *guid;
        record->path = text_(node, "path");
        record->importer = text_(node, "importer");
        record->importerVersion = static_cast<u32>(number(node, "importerVersion"));
        record->type = AssetTypeFromString(text_(node, "type")).value_or(AssetType::Unknown);
        record->status = text_(node, "status") == "Failed" ? ImportStatus::Failed : ImportStatus::Imported;
        record->error = text_(node, "error");
        record->cacheKey = Hash128::Parse(text_(node, "cacheKey")).value_or(Hash128{});
        record->sourceHash = Hash128::Parse(text_(node, "sourceHash")).value_or(Hash128{});
        record->sourceSize = static_cast<u64>(number(node, "sourceSize"));
        record->sourceTime = number(node, "sourceTime");
        record->metaSize = static_cast<u64>(number(node, "metaSize"));
        record->metaTime = number(node, "metaTime");
        record->version = 1;
        if (const refl::DataNode* files = node.Find("fileDependencies"); files && files->IsSequence())
        {
            for (usize f = 0; f < files->Size(); ++f)
            {
                record->fileDependencies.push_back(
                    files->At(f).Find("path") ? files->At(f).Find("path")->Text() : "");
                record->fileDependencyTimes.push_back(number(files->At(f), "time"));
            }
        }
        if (const refl::DataNode* subs = node.Find("assets"); subs && subs->IsSequence())
        {
            for (usize s = 0; s < subs->Size(); ++s)
            {
                SubAsset sub;
                sub.guid = AssetGuid::Parse(text_(subs->At(s), "guid")).value_or(AssetGuid{});
                sub.name = text_(subs->At(s), "name");
                sub.type = AssetTypeFromString(text_(subs->At(s), "type")).value_or(AssetType::Unknown);
                record->assets.push_back(std::move(sub));
            }
        }
        if (const refl::DataNode* warnings = node.Find("warnings"); warnings && warnings->IsSequence())
        {
            for (usize w = 0; w < warnings->Size(); ++w)
            {
                record->warnings.push_back(warnings->At(w).Text());
            }
        }
        // An entry whose artifacts are gone from the cache is imported again.
        if (record->status == ImportStatus::Imported && !fs::Exists(GetCachePath(record->cacheKey)) &&
            record->type != AssetType::Scene)
        {
            record->status = ImportStatus::Pending;
        }
        if (!m_byGuid.contains(record->guid))
        {
            m_byGuid[record->guid] = record.get();
            m_records.push_back(std::move(record));
        }
    }
    SortRecords();
    RebuildLookup();
}

void AssetDatabase::SaveIndex()
{
    refl::DataNode root = refl::DataNode::MakeMap();
    root.Set("version", refl::DataNode::MakeScalar(std::to_string(kIndexVersion)));
    refl::DataNode assets = refl::DataNode::MakeSequence();
    for (const auto& record : m_records)
    {
        refl::DataNode node = refl::DataNode::MakeMap();
        node.Set("guid", refl::DataNode::MakeScalar(record->guid.ToString()));
        node.Set("path", refl::DataNode::MakeString(record->path));
        node.Set("importer", refl::DataNode::MakeScalar(record->importer));
        node.Set("importerVersion", refl::DataNode::MakeScalar(std::to_string(record->importerVersion)));
        node.Set("type", refl::DataNode::MakeScalar(ToString(record->type)));
        node.Set("status",
                 refl::DataNode::MakeScalar(record->status == ImportStatus::Failed ? "Failed" : "Imported"));
        if (!record->error.empty())
        {
            node.Set("error", refl::DataNode::MakeString(record->error));
        }
        node.Set("cacheKey", refl::DataNode::MakeScalar(record->cacheKey.ToString()));
        node.Set("sourceHash", refl::DataNode::MakeScalar(record->sourceHash.ToString()));
        node.Set("sourceSize", refl::DataNode::MakeScalar(std::to_string(record->sourceSize)));
        node.Set("sourceTime", refl::DataNode::MakeScalar(std::to_string(record->sourceTime)));
        node.Set("metaSize", refl::DataNode::MakeScalar(std::to_string(record->metaSize)));
        node.Set("metaTime", refl::DataNode::MakeScalar(std::to_string(record->metaTime)));
        if (!record->fileDependencies.empty())
        {
            refl::DataNode files = refl::DataNode::MakeSequence();
            for (usize i = 0; i < record->fileDependencies.size(); ++i)
            {
                refl::DataNode file = refl::DataNode::MakeMap();
                file.Set("path", refl::DataNode::MakeString(record->fileDependencies[i]));
                file.Set("time", refl::DataNode::MakeScalar(std::to_string(record->fileDependencyTimes[i])));
                files.Append(std::move(file));
            }
            node.Set("fileDependencies", std::move(files));
        }
        refl::DataNode subs = refl::DataNode::MakeSequence();
        for (const SubAsset& sub : record->assets)
        {
            refl::DataNode item = refl::DataNode::MakeMap();
            item.Set("guid", refl::DataNode::MakeScalar(sub.guid.ToString()));
            item.Set("name", refl::DataNode::MakeString(sub.name));
            item.Set("type", refl::DataNode::MakeScalar(ToString(sub.type)));
            subs.Append(std::move(item));
        }
        node.Set("assets", std::move(subs));
        if (!record->warnings.empty())
        {
            refl::DataNode warnings = refl::DataNode::MakeSequence();
            for (const std::string& warning : record->warnings)
            {
                warnings.Append(refl::DataNode::MakeString(warning));
            }
            node.Set("warnings", std::move(warnings));
        }
        assets.Append(std::move(node));
    }
    root.Set("assets", std::move(assets));
    fs::WriteText(
        m_libraryFolder / "AssetIndex.yaml",
        refl::WriteYaml(root, "Generated by AetherEngine. Safe to delete: the project is scanned again."));
    m_indexDirty = false;
}

void AssetDatabase::SortRecords()
{
    std::sort(m_records.begin(), m_records.end(),
              [](const std::unique_ptr<AssetRecord>& a, const std::unique_ptr<AssetRecord>& b)
              { return a->path < b->path; });
}

void AssetDatabase::RebuildLookup()
{
    m_byGuid.clear();
    m_byPath.clear();
    m_subAssets.clear();
    auto snapshot = std::make_shared<PathSnapshot>();
    for (const auto& record : m_records)
    {
        m_byGuid[record->guid] = record.get();
        m_byPath[record->path] = record.get();
        (*snapshot)[record->path] = record->guid;
        for (usize i = 0; i < record->assets.size(); ++i)
        {
            m_subAssets[record->assets[i].guid] = {record.get(), i};
        }
    }
    m_pathSnapshot = std::move(snapshot);
}

AssetRecord* AssetDatabase::FindMutable(const AssetGuid& file)
{
    const auto it = m_byGuid.find(file);
    return it != m_byGuid.end() ? it->second : nullptr;
}

// Scanning
// ---------------------------------------------------------------------------------------------------------

void AssetDatabase::Refresh()
{
    if (IsOpen())
    {
        Scan(false);
    }
}

void AssetDatabase::Scan(bool settle)
{
    struct Found
    {
        std::string path;
        FileStamp stamp;
        const IAssetImporter* importer = nullptr;
    };
    std::vector<Found> files;
    std::unordered_set<std::string> metaFiles;
    std::vector<std::string> folders;

    std::error_code error;
    for (stdfs::recursive_directory_iterator
             it(m_assetsFolder, stdfs::directory_options::skip_permission_denied, error),
         end;
         it != end; it.increment(error))
    {
        if (error)
        {
            break;
        }
        const fs::Path& path = it->path();
        const std::string name = ToUtf8(path.filename());
        if (name.starts_with('.') || name.starts_with('~'))
        {
            if (it->is_directory(error))
            {
                it.disable_recursion_pending(); // .git, editor temp folders
            }
            continue;
        }
        const std::string assetPath = ToUtf8(stdfs::relative(path, m_assetsFolder, error));
        if (it->is_directory(error))
        {
            folders.push_back(assetPath);
            continue;
        }
        if (assetPath.ends_with(kMetaExtension))
        {
            metaFiles.insert(assetPath.substr(0, assetPath.size() - kMetaExtension.size()));
            continue;
        }
        const IAssetImporter* importer = m_importers->FindByExtension(ToUtf8(path.extension()));
        if (!importer)
        {
            continue;
        }
        files.push_back({assetPath, Stamp(path), importer});
    }
    std::sort(folders.begin(), folders.end());
    m_folders = std::move(folders);

    std::unordered_set<std::string> present;
    for (const Found& file : files)
    {
        present.insert(file.path);
    }

    // Records whose file is gone. They may be moves: a new file with the same contents takes over the GUID.
    std::vector<AssetRecord*> vanished;
    for (const auto& record : m_records)
    {
        if (!present.contains(record->path))
        {
            vanished.push_back(record.get());
        }
    }

    std::vector<AssetGuid> changed;
    bool structureChanged = false;
    std::unordered_set<AssetGuid> adopted;
    // Imports start after the lookup tables are rebuilt, so they resolve paths of files found in this scan.
    std::vector<AssetGuid> toImport;

    for (const Found& file : files)
    {
        AssetRecord* record = nullptr;
        if (const auto it = m_byPath.find(file.path); it != m_byPath.end())
        {
            record = it->second;
        }
        const fs::Path absolute = GetAbsolutePath(file.path);
        const fs::Path metaPath = FromUtf8(file.path + std::string(kMetaExtension));
        const fs::Path metaAbsolute = m_assetsFolder / metaPath;
        const FileStamp metaStamp = Stamp(metaAbsolute);

        const bool known = record && record->sourceSize == file.stamp.size &&
                           record->sourceTime == file.stamp.time && record->metaSize == metaStamp.size &&
                           record->metaTime == metaStamp.time &&
                           record->importerVersion == file.importer->GetVersion() &&
                           record->importer == file.importer->GetName();
        bool dependencyChanged = false;
        if (record && known)
        {
            for (usize i = 0; i < record->fileDependencies.size(); ++i)
            {
                if (Stamp(GetAbsolutePath(record->fileDependencies[i])).time !=
                    record->fileDependencyTimes[i])
                {
                    dependencyChanged = true;
                }
            }
        }
        if (known && !dependencyChanged)
        {
            if (record->status == ImportStatus::Pending)
            {
                toImport.push_back(record->guid);
            }
            m_unsettled.erase(file.path);
            continue;
        }

        // Something is new or different. The file watcher waits until a file stops changing (an editor
        // saving it, a copy in progress) before it imports it.
        if (settle)
        {
            const std::pair<u64, i64> stamp{file.stamp.size, file.stamp.time + metaStamp.time};
            const auto it = m_unsettled.find(file.path);
            if (it == m_unsettled.end() || it->second != stamp)
            {
                m_unsettled[file.path] = stamp;
                continue;
            }
        }
        m_unsettled.erase(file.path);

        std::optional<MetaFile> meta = metaStamp.exists ? ReadMeta(metaAbsolute) : std::nullopt;
        bool writeMeta = false;
        if (!meta)
        {
            meta = MetaFile{};
            // A moved or renamed file (without its .meta): take over the GUID of a vanished record with the
            // same contents, so references to it keep working.
            if (!vanished.empty())
            {
                if (const std::optional<std::vector<u8>> bytes = fs::ReadBinary(absolute))
                {
                    const Hash128 hash = HashBytes(*bytes);
                    for (AssetRecord* gone : vanished)
                    {
                        if (gone->sourceHash == hash && !adopted.contains(gone->guid) &&
                            gone->importer == file.importer->GetName())
                        {
                            meta->guid = gone->guid;
                            if (const std::optional<MetaFile> old = ReadMeta(
                                    m_assetsFolder / FromUtf8(gone->path + std::string(kMetaExtension))))
                            {
                                meta->settings = old->settings;
                            }
                            AE_LOG_INFO(kLog, "'{}' looks like '{}' moved: it keeps its GUID", file.path,
                                        gone->path);
                            break;
                        }
                    }
                }
            }
            if (!meta->guid)
            {
                meta->guid = AssetGuid::Generate();
            }
            meta->importer = std::string(file.importer->GetName());
            meta->settings = SettingsToData(SettingsFrom(*file.importer, meta->settings, file.path));
            writeMeta = true;
        }
        else if (meta->importer != file.importer->GetName())
        {
            meta->importer = std::string(file.importer->GetName());
            meta->settings = SettingsToData(SettingsFrom(*file.importer, refl::DataNode(), file.path));
            writeMeta = true;
        }

        // Two files with one GUID (a file copied together with its .meta): the copy gets a new GUID.
        AssetRecord* owner = FindMutable(meta->guid);
        if (owner && owner != record && owner->path != file.path && present.contains(owner->path) &&
            !adopted.contains(meta->guid))
        {
            AE_LOG_WARN(kLog,
                        "'{}' has the same GUID as '{}' (copied with its .meta file?); it gets a new GUID",
                        file.path, owner->path);
            meta->guid = AssetGuid::Generate();
            writeMeta = true;
            owner = nullptr;
        }
        if (writeMeta && !WriteMeta(metaAbsolute, *meta))
        {
            AE_LOG_ERROR(kLog, "Could not write '{}'", ToUtf8(metaAbsolute));
            continue;
        }
        const FileStamp newMetaStamp = Stamp(metaAbsolute);

        if (record && record->guid != meta->guid)
        {
            // The .meta now holds another GUID (replaced in Git): the old asset is gone, a new one appears.
            for (const SubAsset& sub : record->assets)
            {
                changed.push_back(sub.guid);
            }
            changed.push_back(record->guid);
            const AssetRecord* old = record;
            std::erase_if(m_records, [old](const std::unique_ptr<AssetRecord>& r) { return r.get() == old; });
            record = nullptr;
            RebuildLookup();
        }
        if (!record && owner)
        {
            // A vanished record taken over by this file (moved, possibly with its .meta).
            record = owner;
            if (record->path != file.path)
            {
                AE_LOG_INFO(kLog, "'{}' moved to '{}'", record->path, file.path);
                record->path = file.path;
            }
            adopted.insert(record->guid);
        }
        if (!record)
        {
            auto created = std::make_unique<AssetRecord>();
            created->guid = meta->guid;
            created->path = file.path;
            created->type = file.importer->GetMainType();
            record = created.get();
            m_records.push_back(std::move(created));
            adopted.insert(record->guid);
        }
        record->importer = std::string(file.importer->GetName());
        record->importerVersion = file.importer->GetVersion();
        record->type = file.importer->GetMainType();
        record->metaSize = newMetaStamp.size;
        record->metaTime = newMetaStamp.time;
        structureChanged = true;
        toImport.push_back(record->guid);
    }

    // Records still vanished: the files were deleted. Their .meta files go too (unless something else
    // adopted them).
    for (AssetRecord* gone : vanished)
    {
        if (adopted.contains(gone->guid) || present.contains(gone->path))
        {
            continue;
        }
        const fs::Path metaPath = m_assetsFolder / FromUtf8(gone->path + std::string(kMetaExtension));
        if (fs::Exists(metaPath) && !fs::Exists(GetAbsolutePath(gone->path)))
        {
            fs::Remove(metaPath);
        }
        AE_LOG_INFO(kLog, "'{}' was removed", gone->path);
        for (const SubAsset& sub : gone->assets)
        {
            changed.push_back(sub.guid);
        }
        changed.push_back(gone->guid);
        m_rerun.erase(gone->guid);
        std::erase_if(m_records, [gone](const std::unique_ptr<AssetRecord>& r) { return r.get() == gone; });
        structureChanged = true;
    }

    // .meta files without an asset (left behind by a delete outside the editor) are removed once the asset
    // is known to be gone, so the folder stays clean.
    for (const std::string& metaOf : metaFiles)
    {
        if (!present.contains(metaOf) && !fs::Exists(GetAbsolutePath(metaOf)) &&
            m_importers->FindByExtension(ToUtf8(FromUtf8(metaOf).extension())) && !settle)
        {
            const fs::Path metaPath = m_assetsFolder / FromUtf8(metaOf + std::string(kMetaExtension));
            if (!fs::IsDirectory(GetAbsolutePath(metaOf)))
            {
                AE_LOG_INFO(kLog, "Removing '{}.meta': its asset is gone", metaOf);
                fs::Remove(metaPath);
            }
        }
    }

    if (structureChanged)
    {
        SortRecords();
        RebuildLookup();
        m_indexDirty = true;
    }
    for (const AssetGuid& guid : toImport)
    {
        if (AssetRecord* record = FindMutable(guid))
        {
            QueueImport(*record, false);
        }
    }
    if (!changed.empty())
    {
        Notify(std::move(changed));
    }
}

// Importing
// ---------------------------------------------------------------------------------------------------------

void AssetDatabase::QueueImport(AssetRecord& record, bool force)
{
    if (m_running.contains(record.guid))
    {
        m_rerun[record.guid] = true;
        return;
    }
    const IAssetImporter* importer = m_importers->FindByName(record.importer);
    if (!importer)
    {
        return;
    }
    const fs::Path metaPath = m_assetsFolder / FromUtf8(record.path + std::string(kMetaExtension));
    const std::optional<MetaFile> meta = ReadMeta(metaPath);
    ReflectedObject settings = SettingsFrom(*importer, meta ? meta->settings : refl::DataNode(), record.path);
    const std::string settingsText = refl::WriteYaml(
        [&]
        {
            refl::DataNode root = refl::DataNode::MakeMap();
            root.Set("settings", SettingsToData(settings));
            return root;
        }());

    const u32 generation = ++m_generation;
    m_running[record.guid] = generation;
    record.status = record.status == ImportStatus::Failed ? ImportStatus::Failed : ImportStatus::Pending;

    struct Job
    {
        AssetGuid guid;
        u32 generation = 0;
        std::string assetPath;
        fs::Path absolutePath;
        fs::Path assetsFolder;
        fs::Path cachePath; // filled once the key is known
        const IAssetImporter* importer = nullptr;
        ReflectedObject settings;
        std::string settingsText;
        std::shared_ptr<const PathSnapshot> paths;
        bool force = false;
    };
    auto job = std::make_shared<Job>();
    job->guid = record.guid;
    job->generation = generation;
    job->assetPath = record.path;
    job->absolutePath = GetAbsolutePath(record.path);
    job->assetsFolder = m_assetsFolder;
    job->importer = importer;
    job->settings = std::move(settings);
    job->settingsText = settingsText;
    job->paths = m_pathSnapshot;
    job->force = force;
    const fs::Path libraryFolder = m_libraryFolder;
    jobs::JobSystem* jobSystem = m_jobs;

    m_jobs->Schedule(
        [this, job, libraryFolder, jobSystem]
        {
            const auto start = std::chrono::steady_clock::now();
            auto result = std::make_unique<ImportResult>();
            result->guid = job->guid;
            result->generation = job->generation;
            const auto finish = [&]
            {
                result->seconds =
                    std::chrono::duration<f64>(std::chrono::steady_clock::now() - start).count();
                std::lock_guard lock(m_resultsMutex);
                m_results.push_back(std::move(result));
            };

            result->source = Stamp(job->absolutePath);
            const std::optional<std::vector<u8>> source = fs::ReadBinary(job->absolutePath);
            if (!source)
            {
                result->error = "could not read the file (is another program writing it?)";
                finish();
                return;
            }
            result->sourceHash = HashBytes(*source);

            // The cache key: everything the result depends on.
            const std::string folder = FolderOf(job->assetPath);
            const ImportDependencies dependencies =
                job->importer->GetDependencies(*source, job->absolutePath);
            Hasher key;
            key.Add(kKeySalt)
                .Add(job->importer->GetName())
                .Add(static_cast<u64>(job->importer->GetVersion()));
            key.Add(job->guid.ToString()).Add(job->settingsText);
            key.Add(std::span<const u8>(*source));
            for (const std::string& dependency : dependencies.assets)
            {
                const std::string path = NormalizeAssetPath(folder + dependency);
                const auto it = job->paths ? job->paths->find(path) : PathSnapshot::const_iterator{};
                const bool found = job->paths && it != job->paths->end();
                key.Add(path).Add(found ? it->second.ToString() : std::string("missing"));
            }
            for (const std::string& dependency : dependencies.files)
            {
                const std::string path = NormalizeAssetPath(folder + dependency);
                const fs::Path absolute = job->assetsFolder / FromUtf8(path);
                result->fileDependencies.push_back(path);
                result->fileDependencyTimes.push_back(Stamp(absolute).time);
                const std::optional<std::vector<u8>> bytes = fs::ReadBinary(absolute);
                key.Add(path).Add(bytes ? HashBytes(*bytes).ToString() : std::string("missing"));
            }
            result->cacheKey = key.Finish();

            const std::string keyText = result->cacheKey.ToString();
            const fs::Path cachePath =
                libraryFolder / "ImportCache" / keyText.substr(0, 2) / (keyText + ".bin");
            if (!job->force)
            {
                if (const std::optional<std::vector<u8>> cached =
                        fs::Exists(cachePath) ? fs::ReadBinary(cachePath) : std::nullopt)
                {
                    if (std::optional<CacheEntry> entry = CacheEntry::Decode(*cached))
                    {
                        for (const CacheEntry::Item& item : entry->items)
                        {
                            result->assets.push_back({item.guid, item.name, item.type});
                        }
                        result->warnings = std::move(entry->warnings);
                        result->ok = true;
                        result->cacheHit = true;
                        finish();
                        return;
                    }
                }
            }

            const auto resolve = [job, folder](std::string_view relative) -> AssetGuid
            {
                const std::string path = NormalizeAssetPath(folder + std::string(relative));
                if (!job->paths)
                {
                    return {};
                }
                const auto it = job->paths->find(path);
                return it != job->paths->end() ? it->second : AssetGuid{};
            };
            ImportContext context(job->guid, job->assetPath, job->absolutePath, *source, job->settings.Get(),
                                  resolve, jobSystem);
            const bool ok = job->importer->Import(context) && context.GetError().empty();
            result->warnings = std::move(context.GetWarnings());
            if (!ok)
            {
                result->error =
                    context.GetError().empty() ? std::string("the import failed") : context.GetError();
                finish();
                return;
            }

            CacheEntry entry;
            std::vector<ImportedAsset>& imported = context.GetResults();
            // The main asset first.
            std::stable_partition(imported.begin(), imported.end(),
                                  [](const ImportedAsset& asset) { return asset.name.empty(); });
            if (imported.empty() || !imported.front().name.empty())
            {
                // Importers without artifacts (scenes) still have their main asset.
                ImportedAsset main;
                main.guid = job->guid;
                main.type = job->importer->GetMainType();
                imported.insert(imported.begin(), std::move(main));
            }
            for (ImportedAsset& asset : imported)
            {
                result->assets.push_back({asset.guid, asset.name, asset.type});
                entry.items.push_back({std::move(asset.name), asset.type, asset.guid, std::move(asset.data)});
            }
            entry.warnings = result->warnings;
            if (!fs::WriteBinary(cachePath, entry.Encode()))
            {
                result->error = std::format("could not write the cache entry '{}'", ToUtf8(cachePath));
                finish();
                return;
            }
            result->ok = true;
            finish();
        });
}

void AssetDatabase::ApplyResult(ImportResult& result)
{
    const auto running = m_running.find(result.guid);
    if (running == m_running.end() || running->second != result.generation)
    {
        return;
    }
    m_running.erase(running);
    AssetRecord* record = FindMutable(result.guid);
    if (!record)
    {
        m_rerun.erase(result.guid);
        return; // deleted while importing
    }

    std::vector<AssetGuid> changed;
    if (result.ok)
    {
        const bool different =
            record->cacheKey != result.cacheKey || record->status != ImportStatus::Imported;
        if (different)
        {
            for (const SubAsset& sub : record->assets)
            {
                changed.push_back(sub.guid);
            }
            for (const SubAsset& sub : result.assets)
            {
                changed.push_back(sub.guid);
            }
            ++record->version;
        }
        record->status = ImportStatus::Imported;
        record->error.clear();
        record->assets = std::move(result.assets);
        record->cacheKey = result.cacheKey;
        result.cacheHit ? ++m_stats.cacheHits : ++m_stats.imported;
        AE_LOG_INFO(kLog, "{} '{}' ({} asset{}{})", result.cacheHit ? "Loaded from the cache:" : "Imported",
                    record->path, record->assets.size(), record->assets.size() == 1 ? "" : "s",
                    result.cacheHit ? "" : std::format(", {:.2f} s", result.seconds));
    }
    else
    {
        record->status = ImportStatus::Failed;
        record->error = result.error;
        ++m_stats.failed;
        AE_LOG_ERROR(kLog, "Could not import '{}': {}", record->path, result.error);
        changed.push_back(record->guid); // the Asset browser shows the failure
    }
    record->warnings = std::move(result.warnings);
    for (const std::string& warning : record->warnings)
    {
        if (!result.cacheHit)
        {
            AE_LOG_WARN(kLog, "'{}': {}", record->path, warning);
        }
    }
    record->sourceHash = result.sourceHash;
    record->sourceSize = result.source.size;
    record->sourceTime = result.source.time;
    record->fileDependencies = std::move(result.fileDependencies);
    record->fileDependencyTimes = std::move(result.fileDependencyTimes);
    const FileStamp meta = Stamp(m_assetsFolder / FromUtf8(record->path + std::string(kMetaExtension)));
    record->metaSize = meta.size;
    record->metaTime = meta.time;
    m_indexDirty = true;

    // Sub-asset lookup.
    std::erase_if(m_subAssets, [record](const auto& entry) { return entry.second.first == record; });
    for (usize i = 0; i < record->assets.size(); ++i)
    {
        m_subAssets[record->assets[i].guid] = {record, i};
    }
    if (!changed.empty())
    {
        std::lock_guard lock(m_entryMutex);
        m_lastEntry.reset();
        m_lastEntryKey = {};
    }

    if (const auto rerun = m_rerun.find(result.guid); rerun != m_rerun.end())
    {
        m_rerun.erase(rerun);
        QueueImport(*record, false);
    }
    if (!changed.empty())
    {
        std::sort(changed.begin(), changed.end());
        changed.erase(std::unique(changed.begin(), changed.end()), changed.end());
        Notify(std::move(changed));
    }
}

void AssetDatabase::Update(f64 deltaSeconds)
{
    if (!IsOpen())
    {
        return;
    }
    std::vector<std::unique_ptr<ImportResult>> results;
    {
        std::lock_guard lock(m_resultsMutex);
        results.swap(m_results);
    }
    for (const auto& result : results)
    {
        ApplyResult(*result);
    }

    if (m_desc.watchFiles && deltaSeconds > 0.0)
    {
        m_watchTimer += deltaSeconds;
        if (m_watchTimer >= m_desc.watchInterval)
        {
            m_watchTimer = 0.0;
            Scan(true);
        }
    }
    if (m_indexDirty && m_running.empty())
    {
        SaveIndex();
    }
}

bool AssetDatabase::WaitForImports(f64 timeoutSeconds)
{
    const auto start = std::chrono::steady_clock::now();
    while (true)
    {
        Update(0.0);
        if (m_running.empty())
        {
            return true;
        }
        if (std::chrono::duration<f64>(std::chrono::steady_clock::now() - start).count() > timeoutSeconds)
        {
            return false;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
}

u32 AssetDatabase::GetPendingImportCount() const
{
    return static_cast<u32>(m_running.size());
}

void AssetDatabase::Reimport(const AssetGuid& file)
{
    if (AssetRecord* record = FindMutable(file))
    {
        QueueImport(*record, true);
    }
}

void AssetDatabase::ReimportAll()
{
    for (const auto& record : m_records)
    {
        QueueImport(*record, true);
    }
}

// Queries
// ---------------------------------------------------------------------------------------------------------

const AssetRecord* AssetDatabase::FindRecord(const AssetGuid& file) const
{
    const auto it = m_byGuid.find(file);
    return it != m_byGuid.end() ? it->second : nullptr;
}

const AssetRecord* AssetDatabase::FindByPath(std::string_view assetPath) const
{
    const auto it = m_byPath.find(NormalizeAssetPath(assetPath));
    return it != m_byPath.end() ? it->second : nullptr;
}

std::optional<AssetInfo> AssetDatabase::Find(const AssetGuid& guid) const
{
    if (builtin::IsBuiltin(guid))
    {
        const std::string_view name = builtin::GetName(guid);
        if (name.empty())
        {
            return std::nullopt;
        }
        AssetInfo info;
        info.guid = guid;
        info.type = AssetType::Mesh;
        info.name = std::string(name);
        return info;
    }
    const auto it = m_subAssets.find(guid);
    if (it != m_subAssets.end())
    {
        const auto [record, index] = it->second;
        const SubAsset& sub = record->assets[index];
        AssetInfo info;
        info.guid = guid;
        info.type = sub.type;
        info.name = sub.name.empty() ? std::string(record->GetFileName())
                                     : std::format("{}/{}", record->GetFileName(), sub.name);
        info.file = record;
        info.asset = &sub;
        return info;
    }
    if (const AssetRecord* record = FindRecord(guid))
    {
        AssetInfo info;
        info.guid = guid;
        info.type = record->type;
        info.name = std::string(record->GetFileName());
        info.file = record;
        return info;
    }
    return std::nullopt;
}

std::vector<AssetInfo> AssetDatabase::FindAll(AssetType type) const
{
    std::vector<AssetInfo> found;
    for (const auto& record : m_records)
    {
        for (const SubAsset& sub : record->assets)
        {
            if (sub.type == type)
            {
                if (std::optional<AssetInfo> info = Find(sub.guid))
                {
                    found.push_back(std::move(*info));
                }
            }
        }
    }
    return found;
}

std::string AssetDatabase::GetDisplayName(const AssetGuid& guid) const
{
    if (!guid)
    {
        return "None";
    }
    if (const std::optional<AssetInfo> info = Find(guid))
    {
        return info->name;
    }
    return std::format("Missing ({})", guid.ToString().substr(0, 8));
}

std::vector<std::string> AssetDatabase::GetFolders() const
{
    return m_folders;
}

ReflectedObject AssetDatabase::GetSettings(const AssetGuid& file) const
{
    const AssetRecord* record = FindRecord(file);
    const IAssetImporter* importer = record ? m_importers->FindByName(record->importer) : nullptr;
    if (!importer)
    {
        return {};
    }
    const std::optional<MetaFile> meta =
        ReadMeta(m_assetsFolder / FromUtf8(record->path + std::string(kMetaExtension)));
    return SettingsFrom(*importer, meta ? meta->settings : refl::DataNode(), record->path);
}

bool AssetDatabase::SetSettings(const AssetGuid& file, const ReflectedObject& settings)
{
    AssetRecord* record = FindMutable(file);
    if (!record || !settings)
    {
        return false;
    }
    MetaFile meta;
    meta.guid = record->guid;
    meta.importer = record->importer;
    meta.settings = SettingsToData(settings);
    const fs::Path metaPath = m_assetsFolder / FromUtf8(record->path + std::string(kMetaExtension));
    if (!WriteMeta(metaPath, meta))
    {
        return false;
    }
    const FileStamp stamp = Stamp(metaPath);
    record->metaSize = stamp.size;
    record->metaTime = stamp.time;
    QueueImport(*record, false);
    return true;
}

bool AssetDatabase::Move(const AssetGuid& file, std::string_view newAssetPath)
{
    AssetRecord* record = FindMutable(file);
    const std::string target = NormalizeAssetPath(newAssetPath);
    if (!record || target.empty() || m_byPath.contains(target) || fs::Exists(GetAbsolutePath(target)))
    {
        return false;
    }
    std::error_code error;
    const fs::Path from = GetAbsolutePath(record->path);
    const fs::Path to = GetAbsolutePath(target);
    stdfs::create_directories(to.parent_path(), error);
    stdfs::rename(from, to, error);
    if (error)
    {
        AE_LOG_ERROR(kLog, "Could not move '{}' to '{}': {}", record->path, target, error.message());
        return false;
    }
    stdfs::rename(m_assetsFolder / FromUtf8(record->path + std::string(kMetaExtension)),
                  m_assetsFolder / FromUtf8(target + std::string(kMetaExtension)), error);
    record->path = target;
    const FileStamp stamp = Stamp(to);
    record->sourceTime = stamp.time;
    record->sourceSize = stamp.size;
    SortRecords();
    RebuildLookup();
    m_indexDirty = true;
    Notify({record->guid});
    return true;
}

bool AssetDatabase::CreateFolder(std::string_view assetPath)
{
    const std::string path = NormalizeAssetPath(assetPath);
    if (path.empty() || !fs::CreateDirectories(GetAbsolutePath(path)))
    {
        return false;
    }
    if (std::find(m_folders.begin(), m_folders.end(), path) == m_folders.end())
    {
        m_folders.push_back(path);
        std::sort(m_folders.begin(), m_folders.end());
    }
    return true;
}

// Artifacts
// ---------------------------------------------------------------------------------------------------------

std::optional<std::vector<u8>> AssetDatabase::LoadArtifact(const AssetGuid& guid) const
{
    const auto it = m_subAssets.find(guid);
    if (it == m_subAssets.end())
    {
        return std::nullopt;
    }
    const AssetRecord& record = *it->second.first;
    if (!record.cacheKey.IsValid())
    {
        return std::nullopt;
    }

    std::shared_ptr<const CacheEntry> entry;
    {
        std::lock_guard lock(m_entryMutex);
        if (m_lastEntry && m_lastEntryKey == record.cacheKey)
        {
            entry = m_lastEntry;
        }
    }
    if (!entry)
    {
        const std::optional<std::vector<u8>> bytes = fs::ReadBinary(GetCachePath(record.cacheKey));
        std::optional<CacheEntry> decoded = bytes ? CacheEntry::Decode(*bytes) : std::nullopt;
        if (!decoded)
        {
            return std::nullopt;
        }
        entry = std::make_shared<const CacheEntry>(std::move(*decoded));
        std::lock_guard lock(m_entryMutex);
        m_lastEntry = entry;
        m_lastEntryKey = record.cacheKey;
    }
    for (const CacheEntry::Item& item : entry->items)
    {
        if (item.guid == guid)
        {
            if (item.data.empty())
            {
                return std::nullopt;
            }
            return item.data;
        }
    }
    return std::nullopt;
}

u64 AssetDatabase::GetArtifactVersion(const AssetGuid& guid) const
{
    const auto it = m_subAssets.find(guid);
    return it != m_subAssets.end() ? it->second.first->version : 0;
}

AssetType AssetDatabase::GetAssetType(const AssetGuid& guid) const
{
    if (builtin::IsBuiltin(guid))
    {
        return builtin::GetName(guid).empty() ? AssetType::Unknown : AssetType::Mesh;
    }
    const auto it = m_subAssets.find(guid);
    return it != m_subAssets.end() ? it->second.first->assets[it->second.second].type : AssetType::Unknown;
}

// Listeners
// ---------------------------------------------------------------------------------------------------------

u32 AssetDatabase::AddChangeListener(ChangeListener listener)
{
    const u32 id = m_nextListener++;
    m_listeners.emplace_back(id, std::move(listener));
    return id;
}

void AssetDatabase::RemoveChangeListener(u32 id)
{
    std::erase_if(m_listeners, [id](const auto& entry) { return entry.first == id; });
}

void AssetDatabase::Notify(std::vector<AssetGuid> changed)
{
    // Listeners may add or remove listeners: call a copy.
    const auto listeners = m_listeners;
    for (const auto& [id, listener] : listeners)
    {
        listener(changed);
    }
}

} // namespace aether::assets
