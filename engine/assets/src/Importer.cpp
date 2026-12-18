#include <aether/assets/Importer.h>

#include "importers/Importers.h"

#include <algorithm>
#include <cctype>
#include <format>

namespace aether::assets
{

ImportContext::ImportContext(AssetGuid guid, std::string assetPath, fs::Path sourcePath,
                             std::span<const u8> source, const void* settings, PathResolver resolver,
                             jobs::JobSystem* jobs)
    : m_guid(guid)
    , m_assetPath(std::move(assetPath))
    , m_sourcePath(std::move(sourcePath))
    , m_source(source)
    , m_settings(settings)
    , m_resolver(std::move(resolver))
    , m_jobs(jobs)
{
}

AssetGuid ImportContext::ResolvePath(std::string_view relativePath) const
{
    return m_resolver ? m_resolver(relativePath) : AssetGuid{};
}

AssetGuid ImportContext::GuidFor(std::string_view name) const
{
    return name.empty() ? m_guid : AssetGuid::Derive(m_guid, name);
}

AssetGuid ImportContext::AddAsset(std::string_view name, AssetType type, std::vector<u8> data)
{
    std::string unique(name);
    for (u32 copy = 2;; ++copy)
    {
        const bool taken = std::any_of(m_results.begin(), m_results.end(),
                                       [&](const ImportedAsset& asset) { return asset.name == unique; });
        if (!taken)
        {
            break;
        }
        unique = std::format("{}#{}", name, copy);
    }
    ImportedAsset& asset = m_results.emplace_back();
    asset.guid = GuidFor(unique);
    asset.name = std::move(unique);
    asset.type = type;
    asset.data = std::move(data);
    return asset.guid;
}

void ImporterRegistry::Register(std::unique_ptr<IAssetImporter> importer)
{
    m_importers.push_back(std::move(importer));
}

const IAssetImporter* ImporterRegistry::FindByExtension(std::string_view extension) const
{
    if (extension.starts_with('.'))
    {
        extension.remove_prefix(1);
    }
    std::string lower(extension);
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](char c) { return static_cast<char>(std::tolower(static_cast<unsigned char>(c))); });
    for (const auto& importer : m_importers)
    {
        for (const std::string_view candidate : importer->GetExtensions())
        {
            if (candidate == lower)
            {
                return importer.get();
            }
        }
    }
    return nullptr;
}

const IAssetImporter* ImporterRegistry::FindByName(std::string_view name) const
{
    for (const auto& importer : m_importers)
    {
        if (importer->GetName() == name)
        {
            return importer.get();
        }
    }
    return nullptr;
}

std::unique_ptr<ImporterRegistry> ImporterRegistry::CreateDefault()
{
    RegisterImportSettingsTypes();
    auto registry = std::make_unique<ImporterRegistry>();
    registry->Register(detail::CreateTextureImporter());
    registry->Register(detail::CreateGltfImporter());
    registry->Register(detail::CreateFbxImporter());
    registry->Register(detail::CreateFontImporter());
    registry->Register(detail::CreateAudioImporter());
    registry->Register(detail::CreateSceneImporter());
    return registry;
}

} // namespace aether::assets
