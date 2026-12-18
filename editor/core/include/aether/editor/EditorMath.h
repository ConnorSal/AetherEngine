#pragma once

#include <aether/math/Mat4.h>
#include <aether/math/Quat.h>
#include <aether/math/Vec.h>

#include <optional>

// Geometry for the Scene view: rays, intersections and the projection between the world and the pixels of
// the view. Screen positions are in pixels with the origin at the top-left corner (ImGui's convention).

namespace aether::editor
{

struct Ray
{
    Vec3 origin;
    Vec3 direction; // unit length

    Vec3 At(f32 t) const { return origin + direction * t; }
};

struct Aabb
{
    Vec3 min;
    Vec3 max;

    Vec3 Center() const { return (min + max) * 0.5f; }
    Vec3 Extent() const { return max - min; }
};

// Distance along the ray to the plane, if the ray hits it in front of its origin.
std::optional<f32> IntersectRayPlane(const Ray& ray, Vec3 planePoint, Vec3 planeNormal);
// Distance along the ray to the box (0 when the origin is inside), if it hits.
std::optional<f32> IntersectRayAabb(const Ray& ray, const Aabb& box);
// Distance along the ray to a box placed in the world by `world` (any affine matrix), measured in world
// units.
std::optional<f32> IntersectRayOrientedBox(const Ray& ray, const Aabb& localBox, const Mat4& world);
// The parameter t of the point on the line origin + t * direction (direction of unit length) closest to the
// ray. Nothing when the two are nearly parallel.
std::optional<f32> ClosestPointOnLine(Vec3 lineOrigin, Vec3 lineDirection, const Ray& ray);
// Distance from p to the segment ab, in 2D.
f32 DistanceToSegment(Vec2 p, Vec2 a, Vec2 b);

// A camera looking at the world through a rectangle of the screen.
class SceneView
{
public:
    SceneView() = default;
    SceneView(const Mat4& view, const Mat4& projection, Vec2 viewportMin, Vec2 viewportSize);

    const Mat4& GetView() const { return m_view; }
    const Mat4& GetProjection() const { return m_projection; }
    const Mat4& GetViewProjection() const { return m_viewProjection; }
    Vec3 GetCameraPosition() const { return m_cameraPosition; }
    Vec3 GetCameraForward() const { return m_cameraForward; }
    Vec3 GetCameraRight() const { return m_cameraRight; }
    Vec3 GetCameraUp() const { return m_cameraUp; }
    Vec2 GetViewportMin() const { return m_viewportMin; }
    Vec2 GetViewportSize() const { return m_viewportSize; }
    bool Contains(Vec2 screen) const;

    // Screen position of a world point. Nothing for points behind the camera.
    std::optional<Vec2> WorldToScreen(Vec3 world) const;
    // The ray through a screen position, starting on the near plane.
    Ray ScreenToRay(Vec2 screen) const;
    // How many pixels one world unit covers at `world`, across the view (for gizmos of constant screen size).
    f32 PixelsPerUnit(Vec3 world) const;
    // Screen positions of a world segment, cut at the near plane. False when it is entirely behind the
    // camera.
    bool ProjectSegment(Vec3 a, Vec3 b, Vec2& screenA, Vec2& screenB) const;

private:
    Vec2 ClipToScreen(Vec4 clip) const;

    Mat4 m_view;
    Mat4 m_projection;
    Mat4 m_viewProjection;
    Mat4 m_inverseViewProjection;
    Vec3 m_cameraPosition;
    Vec3 m_cameraForward = {0.0f, 0.0f, -1.0f};
    Vec3 m_cameraRight = {1.0f, 0.0f, 0.0f};
    Vec3 m_cameraUp = {0.0f, 1.0f, 0.0f};
    Vec2 m_viewportMin;
    Vec2 m_viewportSize = {1.0f, 1.0f};
};

// World position and rotation of a matrix (scale removed).
void DecomposeWorld(const Mat4& world, Vec3& position, Quat& rotation);

} // namespace aether::editor
