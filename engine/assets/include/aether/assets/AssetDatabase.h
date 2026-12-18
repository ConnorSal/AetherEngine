#pragma once

#include <aether/assets/AssetData.h>
#include <aether/assets/Hash.h>
#include <aether/assets/Importer.h>

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace aether::jobs
{
class JobSystem;
}

namespace aether::assets
{

// Where the engine gets imported data from. The editor's AssetDatabase is one; the player build (milestone
// 10) reads packed files through the same interface.
class IAssetProvider
{
public:
    virtual ~IAssetProvider() = default;
    // The encoded artifact (see AssetData.h) of any asset: a file's main asset or one inside it.
    virtual std::optional<std::vector<u8>> LoadArtifact(const AssetGuid& guid) const = 0;
    // Changes every time the asset is imported again, so caches of loaded data know to reload. 0: unknown.
    virtual u64 GetArtifactVersion(const AssetGuid& guid) const = 0;
    virtual AssetType GetAssetType(const AssetGuid& guid) const = 0;
};

enum class ImportStatus : u8
{
    Pending,  // waiting to be imported (new, changed, or the settings changed)
    Imported, // the artifacts are current
    Failed,   // the last import failed (error says why); artifacts from an earlier import are kept
};

// An asset inside a file (or the file's main asset, with an empty name).
struct SubAsset
{
    AssetGuid guid;
    std::string name; // "mesh/Body", "material/Metal", "atlas"; empty for the main asset
    AssetType type = AssetType::Unknown;
};

// One source file under Assets/ and what importing it produced.
struct AssetRecord
{
    AssetGuid guid;
    std::string path; // relative to the Assets folder, '/' separators: "Models/Ship.gltf"
    std::string importer;
    u32 importerVersion = 0;
    AssetType type = AssetType::Unknown;
    ImportStatus status = ImportStatus::Pending;
    std::string error;
    std::vector<std::string> warnings;
    std::vector<SubAsset> assets; // everything the last good import produced (the main asset first)
    u64 version = 0;              // bumped on every import that changed the artifacts

    // What the last import was based on (to tell when to import again).
    Hash128 cacheKey;   // key of the cache entry holding the artifacts
    Hash128 sourceHash; // contents of the source file
    u64 sourceSize = 0;
    i64 sourceTime = 0;
    u64 metaSize = 0;
    i64 metaTime = 0;
    std::vector<std::string> fileDependencies; // relative to the Assets folder
    std::vector<i64> fileDependencyTimes;

    std::string_view GetFileName() const;
};

// Any asset, found by GUID.
struct AssetInfo
{
    AssetGuid guid;
    AssetType type = AssetType::Unknown;
    std::string name;                  // file name, or "file name/sub-asset name"
    const AssetRecord* file = nullptr; // the file it comes from (null for built-in assets)
    const SubAsset* asset = nullptr;
};

struct AssetDatabaseDesc
{
    jobs::JobSystem* jobs = nullptr;             // where imports run; null: jobs::JobSystem::Default()
    const ImporterRegistry* importers = nullptr; // null: the engine's importers
    bool watchFiles = true;                      // look for changed files in Update()
    f64 watchInterval = 0.5;                     // seconds between looks
};

// The editor's view of a project's assets (spec: every asset gets a stable GUID, the import cache is
// content-addressed, and a file watcher re-imports changed files).
//
//   <project>/Assets/            the source files, each with a .meta file beside it (keep both in Git)
//   <project>/Library/           generated, safe to delete: the import cache and the asset index
//
// Every file an importer understands gets a .meta file holding its GUID and import settings. Importing runs
// on the job system; the cache entry for an import is named by a hash of everything the result depends on
// (the source bytes, the settings, the importer version and the GUIDs of referenced files), so the same
// inputs are never imported twice, also after switching branches back and forth.
//
// All calls from the main thread. Call Update() every frame: it applies finished imports, watches the files
// and tells listeners what changed.
class AssetDatabase final : public IAssetProvider
{
public:
    AssetDatabase();
    ~AssetDatabase() override;
    AE_NON_COPYABLE(AssetDatabase);

    // Opens (and creates, if needed) the project at `projectRoot`, then scans it and queues the imports the
    // index doesn't already cover.
    bool Open(const fs::Path& projectRoot, const AssetDatabaseDesc& desc = {});
    void Close(); // waits for running imports
    bool IsOpen() const { return !m_root.empty(); }

    const fs::Path& GetProjectRoot() const { return m_root; }
    const fs::Path& GetAssetsFolder() const { return m_assetsFolder; }
    const fs::Path& GetLibraryFolder() const { return m_libraryFolder; }
    fs::Path GetAbsolutePath(std::string_view assetPath) const;
    // "C:/Game/Assets/Models/Ship.gltf" -> "Models/Ship.gltf"; empty when outside the Assets folder.
    std::string ToAssetPath(const fs::Path& absolutePath) const;
    fs::Path GetCachePath(const Hash128& key) const;

    // Looks for new, changed, moved and deleted files now and queues their imports.
    void Refresh();
    // Applies finished imports, watches files (when enabled) and calls the change listeners.
    void Update(f64 deltaSeconds = 0.0);
    // Blocks until every queued import is done (tests, command-line tools). False on timeout.
    bool WaitForImports(f64 timeoutSeconds = 600.0);
    u32 GetPendingImportCount() const;
    bool IsImporting() const { return GetPendingImportCount() > 0; }

    void Reimport(const AssetGuid& file);
    void ReimportAll();

    // Queries. Records are sorted by path.
    std::span<const std::unique_ptr<AssetRecord>> GetRecords() const { return m_records; }
    const AssetRecord* FindRecord(const AssetGuid& file) const;
    const AssetRecord* FindByPath(std::string_view assetPath) const;
    std::optional<AssetInfo> Find(const AssetGuid& guid) const;
    std::vector<AssetInfo> FindAll(AssetType type) const;
    // "Ship.gltf/mesh/Body", "Crate.png", "Cube" (built-in), or "Missing (guid)".
    std::string GetDisplayName(const AssetGuid& guid) const;
    // Folders under Assets/ (relative, '/' separators, sorted), including empty ones.
    std::vector<std::string> GetFolders() const;

    // Import settings. Changing them writes the .meta file and imports the asset again.
    ReflectedObject GetSettings(const AssetGuid& file) const;
    bool SetSettings(const AssetGuid& file, const ReflectedObject& settings);

    // File operations that keep the .meta file with its asset.
    bool Move(const AssetGuid& file, std::string_view newAssetPath);
    bool CreateFolder(std::string_view assetPath);

    // IAssetProvider
    std::optional<std::vector<u8>> LoadArtifact(const AssetGuid& guid) const override;
    u64 GetArtifactVersion(const AssetGuid& guid) const override;
    AssetType GetAssetType(const AssetGuid& guid) const override;

    // Called from Update() with every asset GUID whose artifacts changed or disappeared (files and the assets
    // inside them).
    using ChangeListener = std::function<void(std::span<const AssetGuid> changed)>;
    u32 AddChangeListener(ChangeListener listener);
    void RemoveChangeListener(u32 id);

    // For the editor's status bar.
    struct Stats
    {
        u32 imported = 0;  // imports run since Open
        u32 cacheHits = 0; // imports answered from the cache
        u32 failed = 0;
    };
    const Stats& GetStats() const { return m_stats; }

    static constexpr std::string_view kMetaExtension = ".meta";

private:
    struct ImportResult;
    struct CacheEntry;
    using PathSnapshot = std::unordered_map<std::string, AssetGuid>;

    void LoadIndex();
    void SaveIndex();
    void Scan(bool settle);
    void QueueImport(AssetRecord& record, bool force);
    void ApplyResult(ImportResult& result);
    void SortRecords();
    void RebuildLookup();
    AssetRecord* FindMutable(const AssetGuid& file);
    void Notify(std::vector<AssetGuid> changed);

    fs::Path m_root;
    fs::Path m_assetsFolder;
    fs::Path m_libraryFolder;
    AssetDatabaseDesc m_desc;
    std::unique_ptr<ImporterRegistry> m_ownedImporters;
    const ImporterRegistry* m_importers = nullptr;
    jobs::JobSystem* m_jobs = nullptr;

    std::vector<std::unique_ptr<AssetRecord>> m_records;
    std::unordered_map<AssetGuid, AssetRecord*> m_byGuid;
    std::unordered_map<std::string, AssetRecord*> m_byPath;
    std::unordered_map<AssetGuid, std::pair<AssetRecord*, usize>>
        m_subAssets; // GUID -> file, index in assets
    std::vector<std::string> m_folders;
    std::shared_ptr<const PathSnapshot> m_pathSnapshot; // path -> GUID, for imports on job threads

    // The last cache entry read (a model's meshes and materials are loaded one after the other).
    mutable std::mutex m_entryMutex;
    mutable Hash128 m_lastEntryKey;
    mutable std::shared_ptr<const CacheEntry> m_lastEntry;

    // Imports in flight: keyed by file GUID. A file that changes while it imports is imported again after.
    std::unordered_map<AssetGuid, u32> m_running; // GUID -> import generation
    std::unordered_map<AssetGuid, bool> m_rerun;
    u32 m_generation = 0;
    mutable std::mutex m_resultsMutex;
    std::vector<std::unique_ptr<ImportResult>> m_results;

    // File watching: what changed in the last look, waiting for the file to settle.
    std::unordered_map<std::string, std::pair<u64, i64>> m_unsettled;
    f64 m_watchTimer = 0.0;
    bool m_indexDirty = false;

    std::vector<std::pair<u32, ChangeListener>> m_listeners;
    u32 m_nextListener = 1;
    Stats m_stats;
};

} // namespace aether::assets
