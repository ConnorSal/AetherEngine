#include <aether/render/Mesh.h>

#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>

using namespace aether;
using namespace aether::render;

namespace
{

// Every triangle must wind counter-clockwise seen from outside: its geometric normal points the same way
// as the vertex normals.
void CheckOutwardWinding(const MeshData& mesh)
{
    REQUIRE(mesh.indices.size() % 3 == 0);
    for (usize i = 0; i < mesh.indices.size(); i += 3)
    {
        const MeshVertex& a = mesh.vertices[mesh.indices[i]];
        const MeshVertex& b = mesh.vertices[mesh.indices[i + 1]];
        const MeshVertex& c = mesh.vertices[mesh.indices[i + 2]];
        const Vec3 faceNormal = Cross(b.position - a.position, c.position - a.position);
        const Vec3 vertexNormal = a.normal + b.normal + c.normal;
        CHECK(Dot(faceNormal, vertexNormal) > 0.0f);
    }
}

} // namespace

TEST_SUITE("Mesh")
{
    TEST_CASE("Cube")
    {
        const MeshData cube = MakeCube(2.0f);
        CHECK(cube.vertices.size() == 24);
        CHECK(cube.indices.size() == 36);
        for (const MeshVertex& v : cube.vertices)
        {
            CHECK(math::ApproxEqual(Length(v.normal), 1.0f));
            CHECK(std::max({std::fabs(v.position.x), std::fabs(v.position.y), std::fabs(v.position.z)}) ==
                  doctest::Approx(1.0f));
        }
        CheckOutwardWinding(cube);
    }

    TEST_CASE("Sphere")
    {
        const MeshData sphere = MakeSphere(0.5f, 16, 8);
        CHECK(sphere.vertices.size() == 17 * 9);
        for (const MeshVertex& v : sphere.vertices)
        {
            CHECK(Length(v.position) == doctest::Approx(0.5f));
        }
        CheckOutwardWinding(sphere);
    }

    TEST_CASE("Plane faces up")
    {
        const MeshData plane = MakePlane(1.0f);
        CHECK(plane.indices.size() == 6);
        CheckOutwardWinding(plane);
        CHECK(plane.vertices[0].normal == Vec3::Up());
    }
}
