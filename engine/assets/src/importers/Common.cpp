#include "Importers.h"

#include <aether/math/Vec.h>

#include <cstring>
#include <format>
#include <unordered_map>

namespace aether::assets::detail
{

void GenerateNormals(MeshData& mesh)
{
    for (MeshVertex& vertex : mesh.vertices)
    {
        vertex.normal = Vec3::Zero();
    }
    for (usize i = 0; i + 2 < mesh.indices.size(); i += 3)
    {
        MeshVertex& a = mesh.vertices[mesh.indices[i]];
        MeshVertex& b = mesh.vertices[mesh.indices[i + 1]];
        MeshVertex& c = mesh.vertices[mesh.indices[i + 2]];
        // Not normalized: larger triangles weigh more.
        const Vec3 faceNormal = Cross(b.position - a.position, c.position - a.position);
        a.normal = a.normal + faceNormal;
        b.normal = b.normal + faceNormal;
        c.normal = c.normal + faceNormal;
    }
    for (MeshVertex& vertex : mesh.vertices)
    {
        const f32 length = Length(vertex.normal);
        vertex.normal = length > 1e-12f ? vertex.normal * (1.0f / length) : Vec3{0.0f, 1.0f, 0.0f};
    }
}

void WeldVertices(const std::vector<MeshVertex>& corners, MeshData& mesh)
{
    struct Key
    {
        MeshVertex vertex;
        bool operator==(const Key& other) const
        {
            return std::memcmp(&vertex, &other.vertex, sizeof(MeshVertex)) == 0;
        }
    };
    struct KeyHash
    {
        usize operator()(const Key& key) const
        {
            const auto* bytes = reinterpret_cast<const u8*>(&key.vertex);
            u64 hash = 0xcbf29ce484222325ull;
            for (usize i = 0; i < sizeof(MeshVertex); ++i)
            {
                hash = (hash ^ bytes[i]) * 0x100000001b3ull;
            }
            return static_cast<usize>(hash);
        }
    };

    std::unordered_map<Key, u32, KeyHash> indexOf;
    indexOf.reserve(corners.size());
    mesh.vertices.clear();
    mesh.indices.clear();
    mesh.indices.reserve(corners.size());
    for (const MeshVertex& corner : corners)
    {
        const auto [it, inserted] = indexOf.try_emplace(Key{corner}, static_cast<u32>(mesh.vertices.size()));
        if (inserted)
        {
            mesh.vertices.push_back(corner);
        }
        mesh.indices.push_back(it->second);
    }
}

std::string UniqueNames::Make(std::string_view name)
{
    std::string unique(name);
    for (u32 copy = 2; !m_used.insert(unique).second; ++copy)
    {
        unique = std::format("{}#{}", name, copy);
    }
    return unique;
}

std::string DecodeUri(std::string_view uri)
{
    const auto hex = [](char c) -> int
    {
        if (c >= '0' && c <= '9')
        {
            return c - '0';
        }
        if (c >= 'a' && c <= 'f')
        {
            return c - 'a' + 10;
        }
        if (c >= 'A' && c <= 'F')
        {
            return c - 'A' + 10;
        }
        return -1;
    };
    std::string decoded;
    decoded.reserve(uri.size());
    for (usize i = 0; i < uri.size(); ++i)
    {
        if (uri[i] == '%' && i + 2 < uri.size() && hex(uri[i + 1]) >= 0 && hex(uri[i + 2]) >= 0)
        {
            decoded += static_cast<char>(hex(uri[i + 1]) * 16 + hex(uri[i + 2]));
            i += 2;
        }
        else
        {
            decoded += uri[i] == '\\' ? '/' : uri[i];
        }
    }
    return decoded;
}

} // namespace aether::assets::detail
