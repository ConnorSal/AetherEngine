#pragma once

#include <string>
#include <string_view>

namespace aether
{

// Reference to an asset by its ID. Until the asset importer arrives (milestone 6) the ID is a name that the
// application registers, such as "builtin/Cube". Milestone 6 swaps the name for the asset's stable GUID, and
// a scene format upgrade step converts old files.
struct AssetRef
{
    std::string id;

    AssetRef() = default;
    explicit AssetRef(std::string_view assetId)
        : id(assetId)
    {
    }

    bool IsSet() const { return !id.empty(); }
    friend bool operator==(const AssetRef&, const AssetRef&) = default;
};

} // namespace aether
