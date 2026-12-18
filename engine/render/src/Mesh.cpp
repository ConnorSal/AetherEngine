#include <aether/math/Common.h>
#include <aether/render/Mesh.h>

#include <cmath>

namespace aether::render
{

MeshData MakeCube(f32 size)
{
    struct Face
    {
        Vec3 normal;
        Vec3 right; // +u
        Vec3 up;    // +v goes down in texture space, so up = -v
    };
    // right x up == normal for every face, so the corners below wind counter-clockwise seen from outside.
    constexpr Face faces[] = {
        {{1, 0, 0}, {0, 0, -1}, {0, 1, 0}}, {{-1, 0, 0}, {0, 0, 1}, {0, 1, 0}},
        {{0, 1, 0}, {1, 0, 0}, {0, 0, -1}}, {{0, -1, 0}, {1, 0, 0}, {0, 0, 1}},
        {{0, 0, 1}, {1, 0, 0}, {0, 1, 0}},  {{0, 0, -1}, {-1, 0, 0}, {0, 1, 0}},
    };
    const f32 h = 0.5f * size;

    MeshData mesh;
    mesh.vertices.reserve(24);
    mesh.indices.reserve(36);
    for (const Face& face : faces)
    {
        const u32 base = static_cast<u32>(mesh.vertices.size());
        const Vec3 center = face.normal * h;
        const Vec3 r = face.right * h;
        const Vec3 u = face.up * h;
        mesh.vertices.push_back({center - r - u, face.normal, {0.0f, 1.0f}});
        mesh.vertices.push_back({center + r - u, face.normal, {1.0f, 1.0f}});
        mesh.vertices.push_back({center + r + u, face.normal, {1.0f, 0.0f}});
        mesh.vertices.push_back({center - r + u, face.normal, {0.0f, 0.0f}});
        for (const u32 i : {0u, 1u, 2u, 0u, 2u, 3u})
        {
            mesh.indices.push_back(base + i);
        }
    }
    return mesh;
}

MeshData MakeSphere(f32 radius, u32 segments, u32 rings)
{
    segments = segments < 3 ? 3 : segments;
    rings = rings < 2 ? 2 : rings;

    MeshData mesh;
    mesh.vertices.reserve(static_cast<usize>(segments + 1) * (rings + 1));
    for (u32 ring = 0; ring <= rings; ++ring)
    {
        const f32 v = static_cast<f32>(ring) / static_cast<f32>(rings);
        const f32 theta = v * math::kPi; // 0 at the north pole
        for (u32 segment = 0; segment <= segments; ++segment)
        {
            const f32 u = static_cast<f32>(segment) / static_cast<f32>(segments);
            const f32 phi = u * math::kTwoPi;
            const Vec3 normal = {std::sin(theta) * std::sin(phi), std::cos(theta),
                                 std::sin(theta) * std::cos(phi)};
            mesh.vertices.push_back({normal * radius, normal, {u, v}});
        }
    }

    const u32 stride = segments + 1;
    for (u32 ring = 0; ring < rings; ++ring)
    {
        for (u32 segment = 0; segment < segments; ++segment)
        {
            const u32 a = ring * stride + segment;
            const u32 b = a + stride;
            // a - a+1 on the upper ring, b - b+1 on the lower one; counter-clockwise from outside.
            if (ring != 0)
            {
                mesh.indices.insert(mesh.indices.end(), {a, b, a + 1});
            }
            if (ring != rings - 1)
            {
                mesh.indices.insert(mesh.indices.end(), {a + 1, b, b + 1});
            }
        }
    }
    return mesh;
}

MeshData MakePlane(f32 size)
{
    const f32 h = 0.5f * size;
    MeshData mesh;
    const Vec3 up = Vec3::Up();
    mesh.vertices = {
        {{-h, 0.0f, h}, up, {0.0f, 1.0f}},
        {{h, 0.0f, h}, up, {1.0f, 1.0f}},
        {{h, 0.0f, -h}, up, {1.0f, 0.0f}},
        {{-h, 0.0f, -h}, up, {0.0f, 0.0f}},
    };
    mesh.indices = {0, 1, 2, 0, 2, 3};
    return mesh;
}

MeshBounds ComputeBounds(const MeshData& mesh)
{
    if (mesh.vertices.empty())
    {
        return {};
    }
    MeshBounds bounds{mesh.vertices[0].position, mesh.vertices[0].position};
    for (const MeshVertex& vertex : mesh.vertices)
    {
        bounds.min = Min(bounds.min, vertex.position);
        bounds.max = Max(bounds.max, vertex.position);
    }
    return bounds;
}

} // namespace aether::render
