#pragma once

#include <aether/assets/AssetData.h>
#include <aether/assets/ImportSettings.h>
#include <aether/platform/FileSystem.h>

#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace aether::jobs
{
class JobSystem;
}

namespace aether::assets
{

// One artifact an import produced. The file's main asset has an empty name and the file's GUID; the others
// ("mesh/Body", "material/Metal") get GUIDs derived from the file's GUID and their name.
struct ImportedAsset
{
    std::string name;
    AssetType type = AssetType::Unknown;
    AssetGuid guid;
    std::vector<u8> data;
};

// What an importer gets to work with, and where it puts its results. Importers run on job threads: they
// touch nothing but the context.
class ImportContext
{
public:
    // Maps a path relative to the asset's folder (a texture a model uses) to that file's GUID; unset when no
    // such asset exists.
    using PathResolver = std::function<AssetGuid(std::string_view relativePath)>;

    ImportContext(AssetGuid guid, std::string assetPath, fs::Path sourcePath, std::span<const u8> source,
                  const void* settings, PathResolver resolver, jobs::JobSystem* jobs);

    const AssetGuid& GetGuid() const { return m_guid; }
    // Relative to the project's Assets folder, with '/' separators: "Models/Ship.gltf".
    const std::string& GetAssetPath() const { return m_assetPath; }
    const fs::Path& GetSourcePath() const { return m_sourcePath; }
    std::span<const u8> GetSource() const { return m_source; }
    template<refl::Reflected T>
    const T& GetSettings() const
    {
        return *static_cast<const T*>(m_settings);
    }
    jobs::JobSystem* GetJobs() const { return m_jobs; }

    AssetGuid ResolvePath(std::string_view relativePath) const;

    // Adds an artifact and returns its GUID. Names are made unique ("mesh/Cube" twice: the second becomes
    // "mesh/Cube#2").
    AssetGuid AddAsset(std::string_view name, AssetType type, std::vector<u8> data);
    // The GUID AddAsset would give `name` (for references between artifacts made in any order).
    AssetGuid GuidFor(std::string_view name) const;

    void Warn(std::string message) { m_warnings.push_back(std::move(message)); }
    void Fail(std::string message) { m_error = std::move(message); }

    std::vector<ImportedAsset>& GetResults() { return m_results; }
    std::vector<std::string>& GetWarnings() { return m_warnings; }
    const std::string& GetError() const { return m_error; }

private:
    AssetGuid m_guid;
    std::string m_assetPath;
    fs::Path m_sourcePath;
    std::span<const u8> m_source;
    const void* m_settings = nullptr;
    PathResolver m_resolver;
    jobs::JobSystem* m_jobs = nullptr;
    std::vector<ImportedAsset> m_results;
    std::vector<std::string> m_warnings;
    std::string m_error;
};

// Other files an import depends on, relative to the asset's folder with '/' separators.
struct ImportDependencies
{
    // Assets referred to by GUID (the textures of a model). Their GUIDs are part of the cache key, so an
    // artifact never refers to a stale GUID.
    std::vector<std::string> assets;
    // Files whose bytes are read during the import (the .bin buffers of a .gltf). Their contents are part of
    // the cache key, and a change to one imports this asset again.
    std::vector<std::string> files;
};

class IAssetImporter
{
public:
    virtual ~IAssetImporter() = default;

    // Stored in .meta files: "Texture", "Gltf", "Fbx", "Font", "Audio", "Scene".
    virtual std::string_view GetName() const = 0;
    // Bump when the importer's output changes: every asset it imported is imported again (the version is part
    // of the cache key).
    virtual u32 GetVersion() const = 0;
    // Lowercase, without the dot.
    virtual std::span<const std::string_view> GetExtensions() const = 0;
    virtual AssetType GetMainType() const = 0;
    // The settings type (null: no settings).
    virtual const refl::TypeInfo* GetSettingsType() const { return nullptr; }
    // Adjusts fresh default settings for a new file (a texture named "*_normal.png" becomes a normal map).
    virtual void InitSettings(void* /*settings*/, std::string_view /*assetPath*/) const {}
    // Other files this one needs, relative to its folder. See ImportDependencies.
    virtual ImportDependencies GetDependencies(std::span<const u8> /*source*/,
                                               const fs::Path& /*sourcePath*/) const
    {
        return {};
    }
    // Returns false (with context.Fail) when the file can't be imported.
    virtual bool Import(ImportContext& context) const = 0;
};

class ImporterRegistry
{
public:
    ImporterRegistry() = default;
    AE_NON_COPYABLE(ImporterRegistry);

    void Register(std::unique_ptr<IAssetImporter> importer);
    // `extension` with or without the dot, any case.
    const IAssetImporter* FindByExtension(std::string_view extension) const;
    const IAssetImporter* FindByName(std::string_view name) const;
    std::span<const std::unique_ptr<IAssetImporter>> GetAll() const { return m_importers; }

    // The engine's importers: textures, glTF and FBX models, fonts, audio and scenes.
    static std::unique_ptr<ImporterRegistry> CreateDefault();

private:
    std::vector<std::unique_ptr<IAssetImporter>> m_importers;
};

} // namespace aether::assets
