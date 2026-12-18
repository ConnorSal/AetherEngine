#pragma once

#include <aether/math/Vec.h>

#include <vector>

namespace aether::render
{

// Vertex layout read by Mesh.hlsl (a StructuredBuffer<MeshVertex>, pulled with SV_VertexID).
struct MeshVertex
{
    Vec3 position;
    Vec3 normal;
    Vec2 uv;
};
static_assert(sizeof(MeshVertex) == 32, "MeshVertex must match the HLSL struct");

struct MeshData
{
    std::vector<MeshVertex> vertices;
    std::vector<u32> indices; // counter-clockwise triangles face outwards
};

// Axis-aligned box around a mesh, in the mesh's own space.
struct MeshBounds
{
    Vec3 min;
    Vec3 max;
};

MeshBounds ComputeBounds(const MeshData& mesh);

// Procedural meshes until the glTF importer arrives in milestone 6. All are centred on the origin.
MeshData MakeCube(f32 size = 1.0f);
MeshData MakeSphere(f32 radius = 0.5f, u32 segments = 32, u32 rings = 16);
// Square in the XZ plane facing +Y.
MeshData MakePlane(f32 size = 1.0f);

} // namespace aether::render
